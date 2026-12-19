"""Commit and push the site, then wait until GitHub Pages serves the new list.

  python tools/publish_site.py [--message "Add Pure Pool Pro"] [--no-wait]

Only public files are committed (private/ is git-ignored). When nothing
changed it says so and pushes any commits that were not pushed yet.
"""
import json
import subprocess
import sys
import time
import urllib.request

from archive_common import DOCS, ROOT, fail
from archive_status import site_url


def git(*args, check=True):
    r = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    if check and r.returncode:
        fail(f"git {' '.join(args)} failed:\n{(r.stderr or r.stdout).strip()}")
    return r


def main():
    msg = sys.argv[sys.argv.index("--message") + 1] if "--message" in sys.argv else ""
    msg = msg.strip() or time.strftime("Archive update %Y-%m-%d %H:%M")
    # Never publish an ignored file by accident: check private/ is still ignored.
    if git("check-ignore", "-q", "private/config.json", check=False).returncode != 0:
        fail("private/ is not git-ignored any more; refusing to publish. Check .gitignore.")
    git("add", "-A")
    if git("diff", "--cached", "--quiet", check=False).returncode == 0:
        print("Nothing new to commit.")
    else:
        git("commit", "-q", "-m", msg)
        print(f"Committed: {msg}")
    ahead = git("rev-list", "--count", "@{u}..HEAD", check=False).stdout.strip()
    if ahead in ("", "0"):
        print("GitHub already has everything.")
        return
    print("Pushing to GitHub...")
    git("push", "-q")
    print("Pushed.")
    if "--no-wait" in sys.argv:
        return
    url = site_url()
    if not url:
        return
    want = json.loads((DOCS / "data.enc.json").read_text(encoding="utf-8"))["iv"]
    tries = 36
    for i in range(1, tries + 1):
        print(f"[{i}/{tries}] waiting for GitHub Pages to show the update...")
        try:
            req = urllib.request.Request(f"{url}data.enc.json?t={time.time():.0f}",
                                         headers={"Cache-Control": "no-cache", "User-Agent": "backport-archive/1.0"})
            with urllib.request.urlopen(req, timeout=30) as r:
                if json.loads(r.read()).get("iv") == want:
                    print(f"The site is updated: {url}")
                    return
        except Exception:
            pass
        time.sleep(10)
    print("GitHub Pages has not shown the update yet; it usually appears within a few minutes.")


if __name__ == "__main__":
    main()
