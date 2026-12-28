"""Move a test build that a tester confirmed into the library.

  python tools/confirm_test.py PPSA21567 --fw 13.60 --console "PS5 Pro" --date 2026-12-22 [--file "<part of the name>"]

The ZIP moves from TESTING to the main backports folder under the normal name, its
entry moves from the game's test builds to its builds (link, checksum and PSSR mark
kept), and the report is written to private/compat.json. A build that already has
that name is replaced: its file goes to backports/_superseded, nothing is deleted.
A PS4 row ticked in the uploader app can be confirmed before its link is there; PS4 rows keep their name
("Update and backport"), and --file takes the name too.
Afterwards run linkvault_sync.py, build_site.py and publish_site.py.
"""
import argparse
import re
import shutil
import sys
from pathlib import Path

from archive_common import (PRIVATE, ListLock, all_items, fail, is_listing, is_ps4, load_config, load_games, load_json,
                            parse_name, ps4_name, save_games, save_json)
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
    print(confirm(a.id, a.fw, a.console, a.date, a.file))


def confirm(gid, fw, console, date, file="", exact=False):
    """exact: file is the whole file name. No fw: it moves without a test report, and the site says "Released"."""
    cfg = load_config()
    with ListLock():
        data = load_games()
        game = next((g for g in data["games"] if g["id"] == gid.upper()), None) or fail(f"{gid} is not in the list")
        hits = [t for t in game["tests"] if t["file"] == file] if exact else (
            [t for t in game["tests"] if is_ps4(gid) and file and file.lower() == t.get("label", "").lower()]
            or [t for t in game["tests"] if not (file and t.get("named")) and file.lower() in t["file"].lower()])
        if len(hits) != 1:
            fail(f"{len(hits)} test builds match; name one with --file: "
                 f"{[t['label'] if t.get('named') else t['file'] for t in game['tests']]}")
        item = hits[0]
        # A PS4 link with a typed name: the file is the owner's own, so nothing is renamed or moved.
        named = bool(item.get("named"))
        name = item["file"] if named else re.sub(r"backport files.*\.zip$", "backport files.zip", item["file"], flags=re.IGNORECASE)
        clash = next((x for x in all_items(game) if x is not item and x.get("named") and x["file"].lower() == name.lower()), None)
        if clash:
            fail(f'the link "{clash["label"]}" already uses the file name {name}. Give this test a name of its own first: '
                 f'ps4_entry.py rename {game["id"]} "{item["file"]}" "<name>"')
        info = {"tier": item["target"]} if named else parse_name(name) or fail(f"cannot make a library name from {item['file']}")
        ps4 = is_ps4(gid)
        src = Path(item.get("local_path") or cfg["ps4_test_dirs"][0], "" if item.get("local_path") else item["file"])
        has_file = src.is_file() and not named
        main_dir = Path(cfg["ps4_dirs" if ps4 else "backport_dirs"][0])
        dst = main_dir / name
        if not ps4 and not (has_file and item.get("viking")):
            fail(f"the test build's file or link is missing: {src}")
        old = next((b for b in game["builds"] if b["file"] == name), None)
        if not named and dst.exists() != bool(old and (not ps4 or old.get("local_path"))):
            fail(f"the list and the folder disagree about {dst}")
        # The same row under PS4: an empty one makes way (with its reports), one with a link is the owner's to decide.
        twin = next((b for b in game["builds"] if ps4 and b is not old and ps4_name(b).lower() == ps4_name(item).lower()), None)
        if twin and not is_listing(twin) and (named or twin.get("named")):
            fail(f'"{ps4_name(item)}" already has a link under PS4. Rename or remove one of them first')
        if name != item["file"] and item.get("viking"):  # same upload, normal name, so its link stays valid
            try:
                r = post_form(f"{API}/rename-file", {"hash": item["viking"].rsplit("/", 1)[1],
                                                     "user": cfg["viking_user_hash"].strip(), "filename": name})
            except (OSError, ValueError):
                fail("could not reach VikingFile. Check the internet connection and try again")
            if r.get("error") != "success":
                fail(f"VikingFile did not rename the file: {r}")
        # An earlier PS4 test under the plain name (V1, when V2 is the one that works) makes way for this one.
        earlier = next((t for t in game["tests"] if ps4 and t is not item and t["file"].lower() == name.lower()), None)
        if earlier:
            z = Path(earlier["local_path"]) if earlier.get("local_path") else None
            if z and z.is_file():
                to = main_dir / "_superseded" / f"{dst.stem} (test, replaced {date}).zip"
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
            keep = main_dir / "_superseded" / f"{dst.stem} (replaced {date}).zip"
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
        game["tests"].remove(item)
        twin = twin if twin and is_listing(twin) else None
        if twin:
            game["builds"].remove(twin)
        new = {k: v for k, v in item.items() if k not in ("target", "notes", "status", "needs", "hidden") + (() if named else ("label",))}
        new |= {"file": name, "tier": info["tier"]} | ({"local_path": str(dst)} if has_file else {})
        if old:
            new["viking_old"] = old.get("viking", "")
        game["builds"].append(new)
        game["builds"].sort(key=lambda b: (TIER_ORDER.get(b["tier"], 9), b["version"]))
        save_games(data)
        compat = load_json(PRIVATE / "compat.json", {})
        if twin:
            compat[name] = compat.get(name, []) + compat.pop(twin["file"], [])
        report = [{"fw": fw, "console": console, "result": "Works", "date": date}] if fw else []
        # A replaced build's reports were about the older file.
        compat[name] = ([] if old else [r for r in compat.get(name, []) if r not in report]) + report
        save_json(PRIVATE / "compat.json", compat)
    return f"{name}: in the library as {info['tier']}, {'uses PSSR' if new.get('pssr') == 'yes' else 'no PSSR mark'}"


if __name__ == "__main__":
    sys.exit(main())
