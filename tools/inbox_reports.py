"""What is new in the private report inbox, and which attached files are here.

  python tools/inbox_reports.py          open reports with their attached files
  python tools/inbox_reports.py --all    closed ones too

Attached files sit in the owner's VikingFile account. VikingFile has no download
command and its page asks for a human check, so each file needs one click by the
owner. Once it is in a Downloads folder this script finds it (by its
"Report <number> - " name and exact size) and copies it to private/reports/<number>/.
"""
import json
import re
import shutil
import subprocess
import sys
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


def find_download(number, size):
    for home in sorted(Path("C:/Users").iterdir()):
        folder = home / "Downloads"
        try:
            for p in folder.glob(f"Report {number} - *"):
                if p.is_file() and p.stat().st_size == size:
                    return p
        except OSError:
            continue
    return None


def main():
    files = None
    for i in issues("all" if "--all" in sys.argv else "open"):
        print(f"\n#{i['number']} [{i['state']}] {i['title']}  {i['createdAt'][:16].replace('T', ' ')} UTC")
        for m in re.finditer(r"\*\*(Test build|Which build|Result|Your console|Your firmware|What does it do|What happened|Details)\*\*\n((?:> .*\n?)+)", i["body"]):
            print(f"    {m[1]}: {' '.join(x[2:].strip() for x in m[2].splitlines())}")
        links = [m.groups() for c in i["comments"] for m in LINK.finditer(c["body"])]
        if "form with 0" not in i["body"] and "file(s):" in i["body"] and not links:
            print("    FILES: the sender's upload was not finished")
        for url, key in links:
            files = account_files() if files is None else files
            if key not in files:
                print(f"    FILE  no longer in the VikingFile account: {url}")
                continue
            name, size = files[key]
            folder = PRIVATE / "reports" / str(i["number"])
            dest = folder / re.sub(r"[^\w .()-]", "_", name)
            if not (dest.is_file() and dest.stat().st_size == size):
                got = find_download(i["number"], size)
                if not got:
                    print(f"    FILE  needs one click to download: {name} ({human_size(size)})  {url}")
                    continue
                folder.mkdir(parents=True, exist_ok=True)
                shutil.copy2(got, dest)
            print(f"    FILE  here: {dest}")


if __name__ == "__main__":
    main()
