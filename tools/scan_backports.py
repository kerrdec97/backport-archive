"""Add backports and DLC packs to the archive list (private/games.json).

  python tools/scan_backports.py              scan the folders in config.json
  python tools/scan_backports.py a.zip b.zip  add just these backport ZIPs

Backports: the ZIPs at the top of each "backport_dirs" folder, named like
  FW 4xx PPSA28502 Pure Pool Pro (01.011.000) backport files.zip
DLC: each sub-folder of a "dlc_dirs" folder, named like
  The Chant (PPSA03618 01.005.000)
is packed into one ZIP in private/dlc_zips (the file that gets uploaded).
A ZIP placed directly in a dlc_dirs folder is used as it is, if its name
holds the title ID (for example "PPSA34299_WWE2K26 DLC_UNLOCK_ALL.zip").
Fixes: a ZIP in a "fix_dirs" folder, named like
  PPSA01547 Grand Theft Auto VI (01.003.001) Please Wait fix.zip
is a confirmed fix that goes with that game's backport. A text file next to it
whose name starts with the ZIP's name ("... Please Wait fix notes.txt") is shown as its note.
PS4: a ZIP in a "ps4_dirs" (confirmed) or "ps4_test_dirs" (needs testers) folder, named like
  PS4 5.05 CUSA26605 The Pedestrian (01.01) backport files.zip
(5.05 = the lowest PS4 firmware it is made for). A later test build of the same game needs its own
name: "... backport files V2.zip". The text file next to it is its note.

Existing links and notes are kept. Files that have gone from the drive stay
in the list: that is the point of the archive.
"""
import glob
import hashlib
import os
import re
import sys
import time
import zipfile
import zlib
from pathlib import Path

from archive_common import (DLC_DIR_RE, DLC_ZIPS, PRIVATE, ListLock, all_items, fail, game_index, human_size, is_listing,
                            is_ps4, load_config, load_games, load_json, new_game, parse_name, ps4_name, save_games, save_json)

TIER_ORDER = {"FW 4.xx": 0, "FW 4.xx standalone": 1, "FW 5.xx+": 2, "PS5 Pro 9.xx+": 3}


def sha256_of(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(4 * 1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def get_game(data, idx, gid, title):
    game = idx.get(gid)
    if game is None:
        game = new_game(gid, title)
        data["games"].append(game)
        idx[gid] = game
    game.setdefault("dlc", [])
    game.setdefault("fixes", [])
    return game


def upsert(items, path: Path, extra: dict, stamp=None) -> str:
    """Add or refresh the entry for one file. stamp = what marks it unchanged."""
    st = path.stat()
    stamp = stamp or f"{st.st_size}:{int(st.st_mtime)}"
    item = next((b for b in items if b["file"] == path.name), None)
    if item and item.get("stamp") == stamp:
        item["local_path"] = str(path)
        item.setdefault("added_at", time.strftime("%Y-%m-%d %H:%M", time.localtime(st.st_mtime)))
        item.update(extra)
        return "same"
    sha = sha256_of(path)
    if item and item.get("sha256") == sha:  # only its date changed (copied to another drive): the link still holds it
        item.update(extra)
        item.update({"stamp": stamp, "local_path": str(path)})
        return "same"
    status = "new" if item is None else "changed"
    if item is None:
        item = {"file": path.name, "viking": "", "vault": ""}
        items.append(item)
    elif item.get("viking") and item.get("stamp"):  # no stamp: added by ps4_entry.py before the file was here
        # The file changed after it was uploaded: the old link holds the old file.
        item["viking_old"] = item["viking"]
        item["viking"] = ""
    item.update(extra)
    item.update({"size": st.st_size, "stamp": stamp, "sha256": sha,
                 "added": time.strftime("%Y-%m-%d", time.localtime(st.st_mtime)),
                 # date and time, so the site's "Recently uploaded" row keeps same-day uploads in order
                 "added_at": time.strftime("%Y-%m-%d %H:%M", time.localtime(st.st_mtime)),
                 "local_path": str(path)})
    return status


def add_backport(data, idx, path: Path) -> str:
    info = parse_name(path.name)
    if not info and path.parent.name == "Uploader files":
        info = parse_name(path.stem + ".zip")
        if not info:
            parsed = parse_test_name(path.name, idx)
            if parsed:
                gid, title, version, _ = parsed
                info = {"id": gid, "title": title, "version": version, "tier": test_target(path.name)}
    if not info:
        return "skip"
    if is_ps4(info["id"]):
        return add_ps4(data, idx, path)
    game = get_game(data, idx, info["id"], info["title"])
    r = upsert(game["builds"], path, {"tier": info["tier"], "version": info["version"]})
    game["builds"].sort(key=lambda b: (TIER_ORDER.get(b["tier"], 9), b["version"]))
    return r


def side_notes(path: Path) -> list:
    """The text files that belong to this ZIP: named after it, and not after a longer-named ZIP next to it."""
    longer = [z.stem.lower() for z in path.parent.glob(glob.escape(path.stem) + "*.zip") if z.stem != path.stem]
    return [t for t in sorted(path.parent.glob(glob.escape(path.stem) + "*.txt"))
            if not any(t.name.lower().startswith(z) for z in longer)]


def in_ps4_library(path: Path) -> bool:
    """Only a PS4 ZIP in a "ps4_dirs" folder counts as confirmed; anywhere else it is a test."""
    return path.resolve().parent in [Path(d).resolve() for d in load_config()["ps4_dirs"]]


def add_ps4(data, idx, path: Path, test=False) -> str:
    """A PS4 backport ZIP: the backport only. People bring their own base game and update."""
    info = parse_name(path.name)
    if not info or not is_ps4(info["id"]):
        return "skip"
    test = test or not in_ps4_library(path)
    if info["label"] and not test:
        print(f'A confirmed PS4 build has no text after "backport files": {path.name}')
        return "skip"
    # A link with a typed name is the owner's own entry: the scan never renames it or adds a second one.
    named = next((b for b in all_items(idx.get(info["id"], {})) if b.get("named") and b["file"].lower() == path.name.lower()), None)
    if named and named["file"] == path.name and Path(named.get("local_path") or "-").exists() \
            and path.samefile(named["local_path"]):
        return upsert([named], path, {})  # a new version of the ZIP is uploaded again, under the same typed name
    if named:
        print(f'Already in the list as "{named["label"]}": {path.name}')
        return "same"
    # Links and test reports are kept by file name, so a test and a confirmed build never share one.
    other = (idx.get(info["id"]) or {}).get("builds" if test else "tests", [])
    if any(b["file"].lower() == path.name.lower() for b in other):
        print(f'A confirmed build already has this name; call the new test "{path.stem} V2.zip"' if test
              else "This is still listed as a test: put it back and run confirm_test.py to move it")
        return "skip"
    extra = {"version": info["version"]}
    extra |= {"target": info["tier"], "label": f"backport files {info['label']}".strip()} if test else {"tier": info["tier"]}
    game = get_game(data, idx, info["id"], info["title"])
    rows = game.setdefault("tests" if test else "builds", [])
    # The ticked "Backport" row that waits for its link takes this file, with the reports it already has.
    row = next((x for x in rows if is_listing(x) and ps4_name(x) == "Backport"), None)
    if row and not any(x["file"] == path.name for x in rows):
        compat = load_json(PRIVATE / "compat.json", {})
        if row["file"] in compat:
            compat[path.name] = compat.pop(row["file"])
            save_json(PRIVATE / "compat.json", compat)
        row["file"] = path.name
        for k in ("named", "label", "status", "hidden"):  # from here on it is a scanned ZIP like any other
            row.pop(k, None)
    side = side_notes(path)
    if side:
        extra["notes"] = side[0].read_text(encoding="utf-8-sig", errors="replace").strip()[:1500]
    r = upsert(rows, path, extra)
    if test:
        next(d for d in rows if d["file"] == path.name).setdefault("status", "Needs testers")
    return r


def add_ps4_test(data, idx, path: Path) -> str:
    return add_ps4(data, idx, path, test=True)


def describe_folder(files, root: Path) -> str:
    pkgs = sum(1 for f in files if f.suffix.lower() == ".pkg")
    zips = sum(1 for f in files if f.suffix.lower() == ".zip")
    parts = []
    if zips:
        parts.append(f"{zips} backport ZIP{'s' if zips > 1 else ''}")
    if pkgs:
        parts.append(f"{pkgs} DLC package{'s' if pkgs > 1 else ''}")
    others = [f for f in files if f.suffix.lower() not in (".pkg", ".zip", ".txt")]
    if others:
        parts.append(f"{len(others)} other file{'s' if len(others) > 1 else ''}")
    return ", ".join(parts)


def keep_pack(old, out: Path, folder: Path, files, stamp: str):
    """When only the dates in the folder changed, the packed ZIP and its link stay as they are."""
    if not old or old.get("stamp") == stamp or not out.exists():
        return

    def crc(p: Path) -> int:
        n = 0
        with open(p, "rb") as f:
            while chunk := f.read(1 << 22):
                n = zlib.crc32(chunk, n)
        return n
    with zipfile.ZipFile(out) as z:
        packed = {i.filename: (i.file_size, i.CRC) for i in z.infolist()}
    names = {f"{folder.name}/{p.relative_to(folder).as_posix()}": p for p in files}
    if packed.keys() == names.keys() and all(p.stat().st_size == packed[n][0] for n, p in names.items()) \
            and all(crc(p) == packed[n][1] for n, p in names.items()):
        old["stamp"] = stamp


def add_dlc_folder(data, idx, folder: Path) -> str:
    m = DLC_DIR_RE.match(folder.name)
    if not m:
        return "skip"
    gid, title, ver = m.group("id").upper(), m.group("title").strip(), m.group("ver")
    files = sorted(p for p in folder.rglob("*") if p.is_file())
    if not files:
        return "skip"
    stamp = hashlib.sha1("|".join(
        f"{p.relative_to(folder).as_posix()}:{p.stat().st_size}:{int(p.stat().st_mtime)}" for p in files
    ).encode()).hexdigest()
    game = get_game(data, idx, gid, title)
    DLC_ZIPS.mkdir(parents=True, exist_ok=True)
    out = DLC_ZIPS / f"{title} ({gid} {ver}) DLC pack.zip"
    old = next((d for d in game["dlc"] if d["file"] == out.name), None)
    keep_pack(old, out, folder, files, stamp)
    if not out.exists() or not old or old.get("stamp") != stamp:
        tmp = out.with_suffix(".tmp")
        # Stored, not compressed: the contents are already ZIPs and PKGs.
        with zipfile.ZipFile(tmp, "w", zipfile.ZIP_STORED, allowZip64=True) as z:
            for p in files:
                z.write(p, f"{folder.name}/{p.relative_to(folder).as_posix()}")
        tmp.replace(out)
    # Date the pack by its newest file, not by when it was packed.
    newest = max(p.stat().st_mtime for p in files)
    os.utime(out, (newest, newest))
    r = upsert(game["dlc"], out, {"version": ver, "contents": describe_folder(files, folder),
                                  "source": str(folder)}, stamp=stamp)
    item = next(d for d in game["dlc"] if d["file"] == out.name)
    item["added"] = time.strftime("%Y-%m-%d", time.localtime(newest))
    return r


def add_dlc_zip(data, idx, path: Path) -> str:
    m = re.search(r"PPSA\d{5}", path.name, re.IGNORECASE)
    if not m:
        return "skip"
    gid = m.group(0).upper()
    title = re.sub(r"[_\s]+", " ", path.stem.replace(m.group(0), "")).strip(" -_") or gid
    game = get_game(data, idx, gid, title)
    ver = re.search(r"\d{2}\.\d{3}\.\d{3}", path.name)
    return upsert(game["dlc"], path, {"version": ver.group(0) if ver else "", "contents": "DLC files"})


NOTE_NAMES = re.compile(r"note|test|readme|how|info", re.IGNORECASE)


def parse_test_name(name: str, idx):
    """'Phantom Blade Zero (PPSA34579 01.304.642) PRO PSSR fix V3' -> id, title, version, label."""
    m = re.search(r"PPSA\d{5}", name, re.IGNORECASE)
    if not m:
        return None
    gid = m.group(0).upper()
    ver = re.search(r"\d{2}\.\d{3}\.\d{3}", name)
    known = idx.get(gid)
    # "PS5 PRO 9xx PPSA28180 Days Gone Remastered (01.036.178) ...": the name follows the title ID.
    std = parse_name(re.sub(r"(?i)( backport files).*$", r"\1", name.removesuffix(".zip")) + ".zip")
    title = known["title"] if known else std["title"] if std else (re.split(r"\(|PPSA\d{5}", name, flags=re.IGNORECASE)[0].strip(" -_") or gid)
    label = re.sub(r"\.zip$", "", name, flags=re.IGNORECASE)
    after = re.split(r"\)", label, maxsplit=1)
    label = after[1].strip(" -_") if len(after) > 1 and after[1].strip(" -_") else label
    return gid, title, ver.group(0) if ver else "", label


def test_target(text: str) -> str:
    t = text.lower()
    if re.search(r"\bpro\b", t):
        return "PS5 Pro"
    if re.search(r"fw ?5|5xx|5\.xx", t):
        return "FW 5.xx+"
    if re.search(r"fw ?4|4xx|4\.xx", t):
        return "FW 4.xx"
    return "Any PS5"


def read_notes(paths) -> str:
    for p in paths:
        if p.suffix.lower() == ".txt" and NOTE_NAMES.search(p.stem):
            return p.read_text(encoding="utf-8", errors="replace").strip()[:1500]
    return ""


def read_status(paths, default="Needs testers") -> str:
    for p in paths:
        if p.name.lower() == "status.txt":
            return p.read_text(encoding="utf-8", errors="replace").strip().splitlines()[0][:40] or default
    return default


def add_test_folder(data, idx, folder: Path) -> str:
    info = parse_test_name(folder.name, idx)
    files = sorted(p for p in folder.rglob("*") if p.is_file())
    if not info or not files:
        return "skip"
    gid, title, ver, label = info
    stamp = hashlib.sha1("|".join(
        f"{p.relative_to(folder).as_posix()}:{p.stat().st_size}:{int(p.stat().st_mtime)}" for p in files
    ).encode()).hexdigest()
    game = get_game(data, idx, gid, title)
    game.setdefault("tests", [])
    out_dir = DLC_ZIPS.parent / "test_zips"
    out_dir.mkdir(parents=True, exist_ok=True)
    out = out_dir / f"{folder.name} TEST.zip"
    old = next((d for d in game["tests"] if d["file"] == out.name), None)
    keep_pack(old, out, folder, files, stamp)
    if not out.exists() or not old or old.get("stamp") != stamp:
        tmp = out.with_suffix(".tmp")
        with zipfile.ZipFile(tmp, "w", zipfile.ZIP_STORED, allowZip64=True) as z:
            for p in files:
                z.write(p, f"{folder.name}/{p.relative_to(folder).as_posix()}")
        tmp.replace(out)
    newest = max(p.stat().st_mtime for p in files)
    os.utime(out, (newest, newest))
    extra = {"version": ver, "label": label, "target": test_target(folder.name + " " + " ".join(p.name for p in files)),
             "notes": read_notes(files), "contents": describe_folder(files, folder), "source": str(folder)}
    status = read_status(files, (old or {}).get("status", "Needs testers"))
    r = upsert(game["tests"], out, extra, stamp=stamp)
    item = next(d for d in game["tests"] if d["file"] == out.name)
    item["status"] = status
    item["added"] = time.strftime("%Y-%m-%d", time.localtime(newest))
    return r


def add_test_zip(data, idx, path: Path) -> str:
    if is_ps4((parse_name(path.name) or {}).get("id", "")):
        return add_ps4(data, idx, path, test=True)
    info = parse_test_name(path.name, idx)
    if not info:
        return "skip"
    gid, title, ver, label = info
    game = get_game(data, idx, gid, title)
    game.setdefault("tests", [])
    side = [] if path.parent.name == "Uploader files" else list(path.parent.glob(path.stem + "*.txt"))
    old = next((d for d in game["tests"] if d["file"] == path.name), None)
    r = upsert(game["tests"], path, {"version": ver, "label": label, "target": test_target(path.name),
                                     "notes": side[0].read_text(encoding="utf-8", errors="replace").strip()[:1500] if side else ""})
    item = next(d for d in game["tests"] if d["file"] == path.name)
    item.setdefault("status", (old or {}).get("status", "Needs testers"))
    return r


def add_fix_zip(data, idx, path: Path) -> str:
    """A confirmed fix for a game (not a backport build): its own section on the game's page."""
    info = parse_test_name(path.name, idx)
    if not info:
        return "skip"
    gid, title, ver, label = info
    game = get_game(data, idx, gid, title)
    side = sorted(path.parent.glob(path.stem + "*.txt"))
    notes = side[0].read_text(encoding="utf-8", errors="replace").strip()[:1500] if side else ""
    r = upsert(game["fixes"], path, {"version": ver, "label": label, "notes": notes})
    item = next(d for d in game["fixes"] if d["file"] == path.name)
    item.setdefault("status", "Confirmed working")
    return r


def main():
    cfg = load_config()
    with ListLock():
        scan(cfg)


def scan(cfg):
    data = load_games()
    idx = game_index(data)
    jobs = []
    if len(sys.argv) > 1:
        jobs = [(add_backport, Path(p)) for p in sys.argv[1:]]
    else:
        # Only explicitly added files go here. Keep loose notes out of the upload queue.
        for key, fn in (("backport_dirs", add_backport), ("dlc_dirs", add_dlc_zip), ("test_dirs", add_test_zip)):
            for root in cfg.get(key, []):
                picked = Path(root) / "Uploader files"
                if picked.is_dir():
                    jobs += [(fn, p) for p in sorted(picked.iterdir()) if p.is_file()]
        for d in map(Path, cfg["backport_dirs"]):
            if not d.is_dir():
                print(f"Folder not found, skipped: {d}")
                continue
            jobs += [(add_backport, p) for p in sorted(d.iterdir())
                     if p.is_file() and p.suffix.lower() == ".zip"]
        for d in map(Path, cfg.get("dlc_dirs", [])):
            if not d.is_dir():
                print(f"DLC folder not found, skipped: {d}")
                continue
            for p in sorted(d.iterdir()):
                if p.name == "Uploader files":
                    continue
                if p.is_dir():
                    jobs.append((add_dlc_folder, p))
                elif p.suffix.lower() == ".zip":
                    jobs.append((add_dlc_zip, p))
        for d in map(Path, cfg.get("test_dirs", [])):
            d.mkdir(parents=True, exist_ok=True)
            for p in sorted(d.iterdir()):
                if p.name == "Uploader files":
                    continue
                if p.is_dir():
                    jobs.append((add_test_folder, p))
                elif p.suffix.lower() == ".zip":
                    jobs.append((add_test_zip, p))
        for d in map(Path, cfg.get("fix_dirs", [])):
            d.mkdir(parents=True, exist_ok=True)
            jobs += [(add_fix_zip, p) for p in sorted(d.iterdir()) if p.is_file() and p.suffix.lower() == ".zip"]
        for key, fn in (("ps4_dirs", add_ps4), ("ps4_test_dirs", add_ps4_test)):
            for d in map(Path, cfg.get(key, [])):
                d.mkdir(parents=True, exist_ok=True)
                jobs += [(fn, p) for p in sorted(d.iterdir()) if p.is_file() and p.suffix.lower() == ".zip"]
    if not jobs:
        fail("nothing to scan")
    counts = {"new": 0, "changed": 0, "same": 0, "skip": 0}
    for fn, p in jobs:
        if not p.exists():
            print(f"Not found: {p}")
            continue
        r = fn(data, idx, p)
        counts[r] += 1
        if r == "skip":
            print(f"{'Skipped' if is_ps4((parse_name(p.name) or {}).get('id', '')) else 'Name not recognised, skipped'}: {p.name}")
        elif r != "same":
            print(f"{r:8} {p.name}")
    save_games(data)
    builds = [b for g in data["games"] for b in g["builds"]]
    dlc = [d for g in data["games"] for d in g["dlc"]]
    tests = [d for g in data["games"] for d in g.get("tests", [])]
    fixes = [d for g in data["games"] for d in g.get("fixes", [])]
    total = sum(x["size"] for x in builds + dlc + tests + fixes)
    print(f"\n{counts['new']} new, {counts['changed']} changed, {counts['same']} unchanged, "
          f"{counts['skip']} skipped. Archive: {len(data['games'])} games, {len(builds)} backports, "
          f"{len(dlc)} DLC packs, {len(fixes)} fix{"" if len(fixes) == 1 else "es"}, {len(tests)} test builds, {human_size(total)}.")


if __name__ == "__main__":
    main()
