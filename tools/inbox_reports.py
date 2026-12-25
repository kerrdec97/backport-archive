"""What is new in the private report inbox, and which attached files are here.

  python tools/inbox_reports.py          open reports with their attached files
  python tools/inbox_reports.py --all    closed ones too
  python tools/inbox_reports.py --get [number ...]
                                         open the page of every file that is not here yet, wait
                                         for the owner's clicks and file each one as it lands
  python tools/inbox_reports.py --clean  closed reports: what is still kept for them
  python tools/inbox_reports.py --resolve number [number ...]
                                         the same for these reports; closes them as well
      add --yes to --clean or --resolve to delete what they list (it cannot be undone)

Attached files sit in the owner's VikingFile account and nowhere else: not in LinkVault, which
would copy them to other hosts. VikingFile has no download command and its page asks for a human
check, so each file needs one click by the owner. Once it is in a Downloads folder or at the top
of a drive (the owner's download manager saves to E:), this script finds it by its
"Report <number> - " name and exact size and copies it to private/reports/<number>/.
"""
import json
import re
import shutil
import subprocess
import sys
import time
import webbrowser
from pathlib import Path

from archive_common import PRIVATE, human_size, load_config
from upload_viking import API, post_form

REPO = "kerrdec97/backport-inbox"
FOLDER = "Backport reports"
LINK = re.compile(r"\]\((https://(?:www\.)?vikingfile\.com/f/(\w+))\)")


def issues(state):
    r = subprocess.run(["gh", "issue", "list", "-R", REPO, "--state", state, "--limit", "300", "--json",
                        "number,title,state,labels,createdAt,body,comments"],
                       capture_output=True, text=True, encoding="utf-8", check=True)
    return sorted(json.loads(r.stdout), key=lambda i: i["number"])


def account_files():
    """Size and name of every attached file, by its VikingFile id."""
    user, out, page, pages = load_config()["viking_user_hash"].strip(), {}, 1, 1
    while page <= pages:
        r = post_form(f"{API}/list-files", {"user": user, "page": page, "path": FOLDER})
        pages = int(r.get("maxPages") or 1)
        out.update({f["hash"]: (f["name"], int(f["size"])) for f in r.get("files", [])})
        page += 1
    return out


def downloads(number, sizes):
    """Downloaded files of one report: in every Downloads folder, and on the drives where a download manager may put them."""
    places = [home / "Downloads" for home in sorted(Path("C:/Users").iterdir())]
    for drive in (Path(f"{c}:/") for c in "DEFGHIJKLMNOPQRSTUVWXYZ"):
        places += [drive, drive / "Downloads"]
    found = []
    for folder in places:
        try:
            found += [p for p in sorted(folder.glob(f"Report {number} - *")) if p.is_file() and p.stat().st_size in sizes]
        except OSError:
            continue
    return found


def find_download(number, size):
    return next(iter(downloads(number, {size})), None)


def here(number, name, size):
    """The file's place in private/reports, and whether it is there now (fetched from Downloads if possible)."""
    folder = PRIVATE / "reports" / str(number)
    dest = folder / re.sub(r"[^\w .()-]", "_", name)
    if not (dest.is_file() and dest.stat().st_size == size):
        got = find_download(number, size)
        if not got:
            return dest, False
        folder.mkdir(parents=True, exist_ok=True)
        shutil.copy2(got, dest)
    return dest, True


def number_of(name):
    m = re.match(r"Report (\d+) - ", name)
    return int(m[1]) if m else None


def get(numbers, minutes=15):
    rows = [i["number"] for i in issues("open")]
    want = {k: (number_of(n), n, s) for k, (n, s) in account_files().items() if number_of(n) in (numbers or rows)}
    want = {k: v for k, v in want.items() if not here(*v)[1]}
    if not want:
        print("Every attached file is already here.")
        return
    for key, (_, name, size) in want.items():
        print(f"Opening: {name} ({human_size(size)})")
        webbrowser.open(f"https://vikingfile.com/f/{key}")
    print(f"Press Download on each page. Waiting up to {minutes} minutes...")
    end = time.time() + minutes * 60
    while want and time.time() < end:
        time.sleep(2)
        for key, row in list(want.items()):
            dest, ok = here(*row)
            if ok:
                print(f"Here: {dest}")
                del want[key]
    for _, name, _ in want.values():
        print(f"Not downloaded: {name}")


def kept(number, account):
    """Everything still kept for one report: its files in the account, here and where they were downloaded."""
    remote = {k: v for k, v in account.items() if number_of(v[0]) == number}
    folder, local = PRIVATE / "reports" / str(number), []
    if folder.is_dir():
        local = [p for p in sorted(folder.iterdir()) if p.is_file() and number_of(p.name) == number]
    sizes = {s for _, s in remote.values()} | {p.stat().st_size for p in local}
    local += downloads(number, sizes)
    return remote, local


def clean(numbers, close, yes):
    account, todo = account_files(), 0
    known = {i["number"]: i for i in issues("all")}
    for number in numbers if close else [n for n, i in known.items() if i["state"] == "CLOSED"]:
        issue = known.get(number)
        if not issue:
            print(f"#{number}: there is no such report")
            continue
        remote, local = kept(number, account)
        if not (remote or local or (close and issue["state"] == "OPEN")):
            continue
        todo += 1
        print(f"\n#{number} [{issue['state']}] {issue['title']}")
        for name, size in remote.values():
            print(f"    VikingFile: {name} ({human_size(size)})")
        for p in local:
            print(f"    this PC:    {p} ({human_size(p.stat().st_size)})")
        if not yes:
            continue
        user = load_config()["viking_user_hash"].strip()
        for key in remote:
            post_form(f"{API}/delete-file", {"hash": key, "user": user})
        left = [v[0] for k, v in account_files().items() if k in remote] if remote else []
        if left:
            # Keep the copies here and the report open, so that nothing is half done without a word.
            print(f"    NOT deleted on VikingFile, nothing else was touched: {', '.join(left)}")
            continue
        for p in local:
            p.unlink()
        folder = PRIVATE / "reports" / str(number)
        if folder.is_dir():
            rest = sorted(p.name for p in folder.iterdir())
            if rest:
                print(f"    left alone in {folder}: {', '.join(rest)}")
            else:
                folder.rmdir()
        if close and issue["state"] == "OPEN":
            subprocess.run(["gh", "issue", "close", str(number), "-R", REPO, "--reason", "completed"], check=True, capture_output=True)
        print("    deleted" + (", report closed" if close else ""))
    if not todo:
        print("Nothing is kept for these reports.")
    elif not yes:
        print("\nNothing was deleted. Add --yes to delete these files for good" + (" and close the reports." if close else "."))


def main():
    numbers = [int(a.lstrip("#")) for a in sys.argv[1:] if a.lstrip("#").isdigit()]
    if "--get" in sys.argv:
        return get(numbers)
    if "--resolve" in sys.argv and not numbers:
        sys.exit("Which report? For example: python tools/inbox_reports.py --resolve 28")
    if "--resolve" in sys.argv or "--clean" in sys.argv:
        return clean(numbers, "--resolve" in sys.argv, "--yes" in sys.argv)
    files = None
    for i in issues("all" if "--all" in sys.argv else "open"):
        print(f"\n#{i['number']} [{i['state']}] {i['title']}  {i['createdAt'][:16].replace('T', ' ')} UTC")
        for m in re.finditer(r"\*\*(Test build|Which build|Result|Your console|Your firmware|What does it do|What happened|Details)\*\*\n((?:> .*\n?)+)", i["body"]):
            print(f"    {m[1]}: {' '.join(x[2:].strip() for x in m[2].splitlines())}")
        links = [m.groups() for c in i["comments"] for m in LINK.finditer(c["body"])]
        for why in (m[1] for c in i["comments"] for m in re.finditer(r"\*\*Did not arrive:\*\* (.+)", c["body"])):
            print(f"    FILES did not arrive: {why}")
        if "file(s):" in i["body"] and not i["comments"]:
            print("    FILES: the sender's upload was not finished")
        for url, key in links:
            files = account_files() if files is None else files
            if key not in files:
                print(f"    FILE  no longer in the VikingFile account: {url}")
                continue
            name, size = files[key]
            dest, ok = here(i["number"], name, size)
            if not ok:
                print(f"    FILE  needs one click to download: {name} ({human_size(size)})  {url}")
                continue
            print(f"    FILE  here: {dest}")


if __name__ == "__main__":
    main()
