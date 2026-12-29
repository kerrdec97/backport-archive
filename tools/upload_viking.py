"""Upload archive files that have no VikingFile link yet.

  python tools/upload_viking.py            upload everything still missing a link
  python tools/upload_viking.py --dry-run  only list what would be uploaded
  python tools/upload_viking.py --limit 5  stop after 5 uploads
  python tools/upload_viking.py --only list.txt   only the files named in list.txt (one per line)

Needs "viking_user_hash" in private/config.json (VikingFile > your account),
so the files land in your account, in the folder named by "viking_folder".
Each link is saved to games.json as soon as its upload finishes, so the
script can be stopped and run again at any time.
Afterwards private/linkvault_paste.txt lists every VikingFile link, ready to
paste into LinkVault.
"""
import io
import json
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

from archive_common import (PRIVATE, all_items, fail, human_size, is_listing, is_ps4, load_config, load_games,
                            update_item)
from scan_backports import sha256_of

API = "https://vikingfile.com/api"
UA = "backport-archive/1.0"


def post_form(url: str, fields) -> dict:
    body = urllib.parse.urlencode(fields).encode()
    req = urllib.request.Request(url, data=body, headers={
        "User-Agent": UA, "Content-Type": "application/x-www-form-urlencoded"})
    with urllib.request.urlopen(req, timeout=120) as r:
        return json.loads(r.read())


def part_blocks(f, remaining):
    while remaining:
        block = f.read(min(remaining, 1024 * 1024))
        if not block:
            raise EOFError("file ended during upload")
        remaining -= len(block)
        yield block


def put_part(url: str, f, length: int) -> str:
    start = f.tell()
    for attempt in range(4):
        try:
            f.seek(start)
            req = urllib.request.Request(url, data=part_blocks(f, length), method="PUT",
                                         headers={"User-Agent": UA, "Content-Length": str(length)})
            with urllib.request.urlopen(req, timeout=1800) as r:
                etag = r.headers.get("ETag", "")
            if not etag:
                raise RuntimeError("upload server returned no ETag")
            return etag
        except Exception as e:
            if attempt == 3:
                raise
            print(f"    part failed ({e}), retrying...")
            time.sleep(5 * (attempt + 1))


def upload(path: Path, user: str, folder: str, name: str) -> str:
    size = path.stat().st_size
    info = post_form(f"{API}/get-upload-url", {"size": size})
    if "partSize" not in info or not info.get("urls"):
        raise RuntimeError(f"VikingFile did not provide upload URLs: {info.get('message') or info.get('error') or 'unknown error'}")
    part_size = int(info["partSize"])
    if part_size <= 0 or len(info["urls"]) != max(1, (size + part_size - 1) // part_size):
        raise RuntimeError("VikingFile returned an invalid part count or size")
    parts = []
    with open(path, "rb") as f:
        for n, url in enumerate(info["urls"], 1):
            length = min(part_size, size - f.tell())
            print(f"    part {n}/{len(info['urls'])} ({human_size(length)})")
            parts.append((n, put_part(url, f, length)))
    fields = [("key", info["key"]), ("uploadId", info["uploadId"]),
              ("name", name), ("user", user)]
    if folder:
        fields.append(("path", folder))
    for i, (n, etag) in enumerate(parts):
        fields += [(f"parts[{i}][PartNumber]", n), (f"parts[{i}][ETag]", etag)]
    return complete(fields, user, folder, name, size)


# about 100 minutes in all: a file sent at full speed stays well inside VikingFile's upload lifetime (about 3 hours)
COMPLETE_WAITS = (60, 120, 240, 480, 900)  # tries while VikingFile finishes other uploads but not this one
OUTAGE_WAIT, OUTAGE_LIMIT = 600, 12 * 3600   # while it finishes no upload at all


def service_up() -> bool:
    """1 KB anonymous upload, one try at finishing it: does VikingFile finish any upload right now?"""
    try:
        info = post_form(f"{API}/get-upload-url", {"size": 1024})
        etag = put_part(info["urls"][0], io.BytesIO(b"\0" * 1024), 1024)
        done = post_form(f"{API}/complete-upload", [("key", info["key"]), ("uploadId", info["uploadId"]),
                         ("name", "probe.bin"), ("user", ""), ("parts[0][PartNumber]", 1), ("parts[0][ETag]", etag)])
        return bool(done.get("url"))
    except Exception:
        return False


def complete(fields, user: str, folder: str, name: str, size: int) -> str:
    """Finish a multipart upload. VikingFile can answer 500 here for hours (29 Dec 2026: every upload, even 1 KB),
    while the parts stay uploaded: wait and ask again instead of sending the whole file again.
    While a 1 KB test upload is refused too (an outage), keep waiting, up to 12 hours, without using up the tries;
    give up after the tries only when the test upload works but this file is still refused.
    Before each new try, look whether the file arrived after all."""
    err, tries, outage_since = None, 0, None
    while True:
        try:
            done = post_form(f"{API}/complete-upload", fields)
        except OSError as e:  # HTTP errors, lost connections and timeouts
            if isinstance(e, urllib.error.HTTPError) and e.code < 500:
                raise
            err = e
        else:
            if not done.get("url"):
                raise RuntimeError(f"complete-upload gave no link: {done}")
            return done["url"]
        if service_up():
            outage_since = None
            if tries >= len(COMPLETE_WAITS):
                raise RuntimeError(f"complete-upload kept failing: {err}")
            wait = COMPLETE_WAITS[tries]
            tries += 1
            print(f"    complete-upload failed ({err}), asking again in {wait // 60} min...")
        else:
            outage_since = outage_since or time.time()
            if time.time() - outage_since > OUTAGE_LIMIT:
                raise RuntimeError(f"VikingFile finished no upload for 12 hours: {err}")
            wait = OUTAGE_WAIT
            print(f"    complete-upload failed ({err}); VikingFile refuses even a 1 KB test upload, "
                  f"asking again in {wait // 60} min...")
        time.sleep(wait)
        if user:
            try:
                link = existing_files(user, folder).get((name, size))
            except Exception:
                link = None
            if link:
                print("    the file arrived after all")
                return link


def existing_files(user: str, folder: str = ""):
    """Everything already in the VikingFile account, keyed by (name, size).
    The top level does not list what is inside a folder, so the upload folder is listed as well."""
    found = {}
    for extra in ({}, {"path": folder}) if folder else ({},):
        page, pages = 1, 1
        while page <= pages:
            r = post_form(f"{API}/list-files", {"user": user, "page": page, **extra})
            if "files" not in r:
                raise RuntimeError(f"list-files failed: {r}")
            pages = int(r.get("maxPages") or 1)
            for f in r["files"]:
                found.setdefault((f["name"], int(f["size"])), f"https://vikingfile.com/f/{f['hash']}")
            page += 1
    return found


def write_paste_list(data):
    lines = []
    for g in data["games"]:
        for b in all_items(g):
            if b.get("viking"):
                lines.append(b["viking"])
    (PRIVATE / "linkvault_paste.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return len(lines)


def main():
    dry = "--dry-run" in sys.argv
    limit = int(sys.argv[sys.argv.index("--limit") + 1]) if "--limit" in sys.argv else None
    only = None
    if "--only" in sys.argv:
        only = set(Path(sys.argv[sys.argv.index("--only") + 1]).read_text(encoding="utf-8").splitlines()) - {""}
    cfg = load_config()
    user = cfg.get("viking_user_hash", "").strip()
    if not user and not dry:
        fail('put your VikingFile user hash in "viking_user_hash" in private/config.json '
             '(an empty hash would upload anonymously, outside your account)')
    data = load_games()
    todo = [(g, b) for g in data["games"] for b in all_items(g)
            if not b.get("viking") and not (is_ps4(g["id"]) and (is_listing(b) or b.get("hidden"))) and (only is None or b["file"] in only)]
    if user:
        # Reuse files already in the account (same name and size) instead of uploading twice.
        have = existing_files(user, cfg.get("viking_folder", ""))
        reused = 0
        for g, b in todo:
            link = have.get((b["file"], int(b["size"])))
            # A PS4 link takes any file, so the same name and size can still be a newer file.
            if link and not is_ps4(g["id"]):
                b["viking"] = link
                update_item(b["file"], viking=link)
                reused += 1
        if reused:
            print(f"{reused} files were already on VikingFile; their links were reused.")
        todo = [(g, b) for g, b in todo if not b.get("viking")]
    if limit:
        todo = todo[:limit]
    print(f"{len(todo)} files to upload, {human_size(sum(b['size'] for _, b in todo))}")
    done = 0
    for i, (g, b) in enumerate(todo, 1):
        path = Path(b.get("local_path", ""))
        print(f"[{i}/{len(todo)}] {b['file']}")
        if dry:
            continue
        if not path.is_file():
            print("    local file is gone, skipped")
            continue
        try:
            if is_ps4(g["id"]):  # picked from any folder, so no scan has noticed a change since
                update_item(b["file"], size=path.stat().st_size, sha256=sha256_of(path))
            b["viking"] = upload(path, user, cfg.get("viking_folder", ""), b["file"])
            b["uploaded"] = time.strftime("%Y-%m-%d %H:%M")
            # Save only this file's link, so other scripts' changes are kept.
            update_item(b["file"], viking=b["viking"], uploaded=b["uploaded"])
            done += 1
            print(f"    {b['viking']}")
        except Exception as e:
            print(f"    FAILED: {e}")
    n = write_paste_list(load_games())
    print(f"\n{done} uploaded. private/linkvault_paste.txt now lists {n} VikingFile links.")


if __name__ == "__main__":
    main()
