"""Move a test build that a tester confirmed into the library.

  python tools/confirm_test.py PPSA21567 --fw 13.60 --console "PS5 Pro" --date 2026-12-22 [--file "<part of the name>"]

The ZIP moves from TESTING to the main backports folder under the normal name, its
entry moves from the game's test builds to its builds (link, checksum and PSSR mark
kept), and the report is written to private/compat.json. A build that already has
that name is replaced: its file goes to backports/_superseded, nothing is deleted.
A PS4 test's note was about testing, so only its "Needs:" line stays with the ZIP. A PS4 entry
made by ps4_entry.py can be confirmed before its ZIP or link is there.
Afterwards run linkvault_sync.py, build_site.py and publish_site.py.
"""
import argparse
import re
import shutil
import sys
from pathlib import Path

from archive_common import (PRIVATE, ListLock, fail, is_ps4, load_config, load_games, load_json, parse_name,
                            save_games, save_json)
from scan_backports import TIER_ORDER, side_notes
from upload_viking import API, post_form


def main():
    a = argparse.ArgumentParser()
    a.add_argument("id")
    a.add_argument("--fw", required=True)
    a.add_argument("--console", required=True)
    a.add_argument("--date", required=True)
    a.add_argument("--file", default="")
    a = a.parse_args()
    cfg = load_config()
    with ListLock():
        data = load_games()
        game = next((g for g in data["games"] if g["id"] == a.id.upper()), None) or fail(f"{a.id} is not in the list")
        hits = [t for t in game["tests"] if a.file.lower() in t["file"].lower()]
        if len(hits) != 1:
            fail(f"{len(hits)} test builds match; name one with --file: {[t['file'] for t in game['tests']]}")
        item = hits[0]
        name = re.sub(r"backport files.*\.zip$", "backport files.zip", item["file"], flags=re.IGNORECASE)
        info = parse_name(name) or fail(f"cannot make a library name from {item['file']}")
        ps4 = is_ps4(a.id)
        src = Path(item.get("local_path") or cfg["ps4_test_dirs"][0], "" if item.get("local_path") else item["file"])
        has_file = src.is_file()
        main_dir = Path(cfg["ps4_dirs" if ps4 else "backport_dirs"][0])
        dst = main_dir / name
        if not ps4 and not (has_file and item.get("viking")):
            fail(f"the test build's file or link is missing: {src}")
        old = next((b for b in game["builds"] if b["file"] == name), None)
        if dst.exists() != bool(old and (not ps4 or old.get("local_path"))):
            fail(f"the list and the folder disagree about {dst}")
        if name != item["file"] and item.get("viking"):  # same upload, normal name, so its link stays valid
            r = post_form(f"{API}/rename-file", {"hash": item["viking"].rsplit("/", 1)[1],
                                                 "user": cfg["viking_user_hash"].strip(), "filename": name})
            if r.get("error") != "success":
                fail(f"VikingFile did not rename the file: {r}")
        # An earlier PS4 test under the plain name (V1, when V2 is the one that works) makes way for this one.
        earlier = next((t for t in game["tests"] if ps4 and t is not item and t["file"].lower() == name.lower()), None)
        if earlier:
            z = Path(earlier["local_path"]) if earlier.get("local_path") else None
            if z and z.is_file():
                to = main_dir / "_superseded" / f"{dst.stem} (test, replaced {a.date}).zip"
                if to.exists():
                    fail(f"already there: {to}")
                to.parent.mkdir(parents=True, exist_ok=True)
                for n in side_notes(z):
                    shutil.move(n, to.with_name(f"{to.stem} notes.txt"))
                shutil.move(z, to)
            game["tests"].remove(earlier)
            print(f"the earlier test {earlier['file']} is no longer listed")
        notes = [] if not has_file else side_notes(src) if ps4 else src.parent.glob(src.stem + "*.txt")
        if old and not dst.exists():
            game["builds"].remove(old)
        elif old:
            keep = main_dir / "_superseded" / f"{dst.stem} (replaced {a.date}).zip"
            if keep.exists():
                fail(f"already there: {keep}")
            keep.parent.mkdir(exist_ok=True)
            for n in side_notes(dst) if ps4 else []:
                shutil.move(n, keep.with_name(f"{keep.stem} {n.stem[len(dst.stem):].strip()}.txt"))
            shutil.move(dst, keep)
            game["builds"].remove(old)
            print(f"replaced; the old file is {keep}")
        main_dir.mkdir(parents=True, exist_ok=True)
        if has_file:
            shutil.move(src, dst)
        for n in notes:
            done = PRIVATE / "confirmed_notes"
            done.mkdir(exist_ok=True)
            shutil.move(n, done / n.name)
        if ps4 and has_file and item.get("needs"):
            (main_dir / f"{dst.stem} notes.txt").write_text(f"Needs: {item['needs']}\n", encoding="utf-8")
        game["tests"].remove(item)
        new = {k: v for k, v in item.items() if k not in ("label", "target", "notes", "status")}
        new |= {"file": name, "tier": info["tier"]} | ({"local_path": str(dst)} if has_file else {})
        if old:
            new["viking_old"] = old.get("viking", "")
        game["builds"].append(new)
        game["builds"].sort(key=lambda b: (TIER_ORDER.get(b["tier"], 9), b["version"]))
        save_games(data)
        compat = load_json(PRIVATE / "compat.json", {})
        report = {"fw": a.fw, "console": a.console, "result": "Works", "date": a.date}
        # A replaced build's reports were about the older file.
        compat[name] = ([] if old else [r for r in compat.get(name, []) if r != report]) + [report]
        save_json(PRIVATE / "compat.json", compat)
    print(f"{name}: in the library as {info['tier']}, {'uses PSSR' if new.get('pssr') == 'yes' else 'no PSSR mark'}")


if __name__ == "__main__":
    sys.exit(main())
