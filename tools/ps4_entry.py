"""PS4 listings: add a game from its param.sfo now, then as many named links as needed.

  python tools/ps4_entry.py add "<param.sfo>" ["<update's param.sfo>"] [--fw 5.05]
  python tools/ps4_entry.py add CUSA26605 --title "The Pedestrian" --base 01.00 --update 01.01
  python tools/ps4_entry.py link CUSA26605 "Backport 1" https://vikingfile.com/f/XXXXXXXXXX
  python tools/ps4_entry.py link CUSA26605 "DLC test" "D:\\files\\my test.zip"
  python tools/ps4_entry.py link CUSA26605 "Restore files" "D:\\files\\restore.zip" --ps4 [--fw 5.05 --console PS4]
  python tools/ps4_entry.py move CUSA26605 "Backport 1" --to ps4 [--fw 5.05 --console PS4]
  python tools/ps4_entry.py move CUSA26605 "Backport 1" --to tests
  python tools/ps4_entry.py rename CUSA26605 "Backport 1" "Backport 1 (saves fixed)"
  python tools/ps4_entry.py remove CUSA26605 "Backport 1"

add     puts the game under "PS4" and "PS4 backport tests" with its name and version, and "Link coming soon". Give the
        update's param.sfo too (or alone) when there is one. --fw is the lowest PS4 firmware the
        backport is made for (default 5.05). Running it again updates the listing. The site shows the
        original base and update versions this was given; without them it shows only the backport.
link    adds a link under any name: a VikingFile link, or a file on this PC, which upload_viking.py
        uploads. Full base game and update packages are refused: everyone with the site password
        could download them. It goes under "PS4 backport tests", or with --ps4 under "PS4".
        --fw and --console: what it was tested on and works. Without them the site says "Released", not "Confirmed".
        --confirmed: this is the file of the backport that was confirmed before it had a link.
move    puts a tested link under "PS4", or back under "PS4 backport tests" (its "works" reports go then).
remove  takes a link off the list; the file stays on VikingFile.
The uploader app's "Links" window runs link, move, rename and remove. Every command prints the game's links
as one JSON line at the end.
confirm_test.py does the same as move --to ps4, with a --date. Afterwards run fetch_covers.py, fetch_details.py <ID>, linkvault_sync.py,
build_site.py and publish_site.py (the app's Upload & publish does all of these).
"""
import argparse
import json
import re
import shutil
import struct
import sys
import tempfile
import time
import zipfile
from pathlib import Path

from archive_common import (PRIVATE, ListLock, all_items, fail, game_index, human_size, is_listing, is_ps4,
                            load_config, load_games, load_json, parse_name, save_games, save_json)
from scan_backports import get_game, sha256_of
from upload_viking import API, post_form


def read_sfo(b: bytes) -> dict:
    if b[:4] != b"\0PSF":
        fail("not a param.sfo")
    keys, data, count = struct.unpack_from("<III", b, 8)
    out = {}
    for i in range(count):
        k, fmt, size, _, d = struct.unpack_from("<HHIII", b, 20 + i * 16)
        name = b[keys + k:b.index(b"\0", keys + k)].decode()
        raw = b[data + d:data + d + size]
        out[name] = struct.unpack("<I", raw)[0] if fmt == 0x0404 else raw.split(b"\0")[0].decode("utf-8", "replace")
    return out


def clean_title(t: str) -> str:
    return re.sub(r"\s+", " ", re.sub(r"[™®©]", "", t)).strip()


def listing(file, version, target):
    return {"file": file, "viking": "", "vault": "", "size": 0, "status": "Waiting for testing", "version": version,
            "target": target, "label": "backport files", "added": time.strftime("%Y-%m-%d"),
            "added_at": time.strftime("%Y-%m-%d %H:%M")}


def listing_file(gid, title, version, fw):
    safe = re.sub(r"\s+", " ", re.sub(r'[<>:"/\\|?*]', " ", title)).strip()
    return f"PS4 {fw} {gid} {safe} ({version}) backport files.zip"


def show(game):
    """The game's links as the app reads them."""
    rows = [(x, True) for x in game["builds"]] + [(x, False) for x in game["tests"] if not is_listing(x)]
    print(json.dumps([{"file": x["file"], "name": x.get("label") or "Backport update", "size": x.get("size", 0),
                       "confirmed": done, "waiting": is_listing(x)} for x, done in rows], ensure_ascii=False))


def add(a):
    gid, title, versions = "", a.title, {}
    for src in a.what:
        if re.fullmatch(r"CUSA\d{5}", src, re.IGNORECASE):
            gid = src.upper()
            continue
        sfo = read_sfo(Path(src).read_bytes())
        if gid and sfo["TITLE_ID"] != gid:
            fail(f"these are two different games: {gid} and {sfo['TITLE_ID']}")
        gid, title = sfo["TITLE_ID"], title or clean_title(sfo["TITLE"])
        versions["update" if sfo.get("CATEGORY", "").startswith("gp") else "base"] = sfo["APP_VER"]
    versions |= {k: v for k, v in (("base", a.base), ("update", a.update)) if v}
    known = game_index(load_games()).get(gid, {}).get("originals", {})
    # Only the base or only the update given: the other stays, unless this base is already newer than that update.
    originals = {"base": versions.get("base") or known.get("base", ""), "update": versions.get("update") or known.get("update", "")}
    if not versions.get("update") and originals["update"] <= versions.get("base", ""):
        originals["update"] = ""
    version = a.version or originals["update"] or originals["base"]
    if not (gid and title and version):
        fail("give a param.sfo, or a title ID with --title and --base or --update")
    # The name the ZIP will have, so a later scan of the real file fills in this same entry.
    file = listing_file(gid, title, version, a.fw)
    info = parse_name(file) or fail(f"cannot make a file name from this: {file}")
    with ListLock():
        data = load_games()
        idx = game_index(data)
        if any(b["file"] == file for b in idx.get(gid, {}).get("builds", [])):
            fail(f"this backport is already confirmed: {file}")
        game = get_game(data, idx, gid, title)
        if any(originals.values()):  # what people own: the base game and its update, or one full download
            game["originals"] = originals
        tests = game.setdefault("tests", [])
        linked = [t for t in tests if not is_listing(t)]
        for t in linked:
            t.update({"version": version, "target": info["tier"]})
        if not linked:
            game["tests"] = [listing(file, version, info["tier"])]
        save_games(data)
        print(f"listed under PS4 and PS4 backport tests: {title} ({gid}) {version}, {info['tier']}; "
              f"original base {originals['base'] or 'not known'}, original update {originals['update'] or 'none'}")
        show(game)


def package_kind(f) -> str | None:
    """None = not a package; else its category (gd base game, gp update, ac DLC), or "?" when unreadable."""
    head = f.read(0x20)
    if head[:4] == b"\x7fFIH":  # a PS5 package
        return "ps5"
    if head[:4] != b"\x7fCNT":
        return None
    count, table = struct.unpack_from(">I", head, 0x10)[0], struct.unpack_from(">I", head, 0x18)[0]
    f.seek(table)
    rows = f.read(32 * min(count, 4096))
    for i in range(len(rows) // 32):
        kind, _, _, _, offset, size = struct.unpack_from(">6I", rows, i * 32)
        if kind == 0x1000:
            f.seek(offset)
            sfo = f.read(size)
            return (read_sfo(sfo).get("CATEGORY", "") if sfo[:4] == b"\0PSF" else "") or "?"
    return "?"


def is_dlc_name(name: str) -> bool:
    std = re.search(r"-A(\d{4})-V\d{4}", name, re.IGNORECASE)  # A0000 = DLC, A0100 and up = game or update
    if std:
        return std.group(1) == "0000"
    return "dlc" in name.lower() and not re.search(r"(full|base)[ _.-]*game", name, re.IGNORECASE)


def refuse_full_game(name: str, path: Path | None = None):
    """Base game and update packages never go on the site; DLC packages and everything else may.
    Looks at what a file is, also inside a ZIP; a link (and a RAR) can only be judged by its name."""
    def check(shown: str, kind: str | None):
        base = re.split(r"[\\/]", shown)[-1]
        if kind is None and not re.search(r"\.pkg(\.\d+)?$", base, re.IGNORECASE):
            return
        unknown = kind in (None, "?")
        if is_dlc_name(base) if unknown else kind.startswith("ac"):
            return
        fail(f"{shown}: Full base game and update packages can't go on the site: everyone with the site password "
             "could download them. Send those to your tester directly."
             + (' If this is a DLC package, put "DLC" in its file name.' if unknown else ""))
    if not path:
        return check(name, None)
    with open(path, "rb") as f:
        check(name, package_kind(f))
    def look_inside(shown: str, archive, depth: int):
        with zipfile.ZipFile(archive) as z:
            for n in z.infolist():
                inner = f"{shown}, {n.filename}"
                try:
                    with z.open(n) as f:
                        check(inner, package_kind(f))
                    if depth and n.filename.lower().endswith(".zip"):
                        with z.open(n) as f, tempfile.TemporaryFile() as tmp:
                            shutil.copyfileobj(f, tmp, 1 << 20)
                            if zipfile.is_zipfile(tmp):
                                look_inside(inner, tmp, depth - 1)
                except (RuntimeError, NotImplementedError, zipfile.BadZipFile):  # protected or damaged
                    check(inner, None)

    if zipfile.is_zipfile(path):
        look_inside(name, path, 3)


def find_game(data, gid):
    if not is_ps4(gid):
        fail(f"{gid} is not a PS4 title ID (CUSA...)")
    return game_index(data).get(gid.upper()) or fail(f"{gid.upper()} has no listing yet")


def find_link(game, name, parts=("tests", "builds")):
    """By its exact file name (what the app sends), or by the name on the site."""
    rows = [t for part in parts for t in game[part] if not is_listing(t)]
    hits = ([t for t in rows if t["file"] == name]
            or [t for t in rows if t.get("label", "").lower() == name.strip().lower()])
    if len(hits) != 1:
        fail(f'{len(hits) or "no"} link{"s" if hits else ""} called "{name}"' + ("; give the file name" if hits else ""))
    return hits[0]


def free_name(game, name, but=None):
    name = re.sub(r"\s+", " ", name).strip()
    if not name or len(name) > 60 or re.search("[<>]", name):
        fail("type a name of 1 to 60 characters, without < or >")
    if any(x is not but and not is_listing(x) and x.get("label", "").lower() == name.lower()
           for x in game["builds"] + game["tests"]):
        fail(f'this game already has a link called "{name}"')
    return name


def keep_place(game, removed=None):
    """A PS4 game stays under PS4 backport tests until one of its links is confirmed, also when it has no test link."""
    compat = load_json(PRIVATE / "compat.json", {})
    if game["tests"] or any(is_listing(b) or compat.get(b["file"]) for b in game["builds"]):
        return
    like = removed or (game["builds"] or [{}])[0]
    target = like.get("tier") or like.get("target") or "PS4 5.05+"
    fw = re.search(r"\d+\.\d+", target)
    file = listing_file(game["id"], game["title"], like.get("version", ""), fw.group(0) if fw else "5.05")
    if not any(b["file"].lower() == file.lower() for b in game["builds"]):  # that build is the backport itself
        game["tests"] = [listing(file, like.get("version", ""), target)]


def holds(x, path):
    """This entry already has this very file, not an older version of it from the same place."""
    return not x.get("viking") or (x.get("size") == path.stat().st_size
                                   and (not x.get("sha256") or x["sha256"] == sha256_of(path)))


def tested_on(a):
    """The report typed with a link: [] when no firmware was given."""
    fw = a.fw.strip()
    if fw and not re.fullmatch(r"\d{1,2}\.\d{2}", fw):
        fail(f"type the firmware like 5.05, not {fw}")
    return [{"fw": fw, "console": a.console, "result": "Works", "date": time.strftime("%Y-%m-%d")}] if fw else []


def link(a):
    report = tested_on(a)
    if report and not (a.ps4 or a.confirmed):
        fail("a link under PS4 backport tests has no firmware it works on yet")
    gid, what = a.id.upper(), a.what.strip().strip('"')
    new = {"viking": "", "vault": "", "status": "Needs testers", "added": time.strftime("%Y-%m-%d"),
           "added_at": time.strftime("%Y-%m-%d %H:%M")}
    path = None if re.match(r"https?://", what) else Path(what)
    m = re.fullmatch(r"(?:https?://)?(?:www\.)?vikingfile\.com/f/(\w+)/?(?:[?#].*)?", what, re.IGNORECASE)
    if m:
        try:
            r = post_form(f"{API}/check-file", {"hash": m.group(1)})
        except (OSError, ValueError):
            fail("could not reach VikingFile. Check the internet connection and press Add again")
        r = r[0] if isinstance(r, list) else r
        if not r.get("exist"):
            fail(f"VikingFile does not have this file: {what}")
        path, file = None, r["name"]
        refuse_full_game(file)
        new |= {"viking": f"https://vikingfile.com/f/{m.group(1)}", "size": int(r["size"]),
                "uploaded": time.strftime("%Y-%m-%d %H:%M")}
    elif path and path.is_file():
        path = path.resolve()
        file = path.name
        refuse_full_game(file, path)
        new |= {"local_path": str(path), "size": path.stat().st_size}  # upload_viking.py adds the checksum
    elif not path or re.match(r"(www\.)?[\w-]+(\.[\w-]+)+/", what):
        fail("only VikingFile links work here (https://vikingfile.com/f/...). For anything else, choose the file itself")
    else:
        fail(f"file not found: {what}")
    ids = set(re.findall(r"(?:CUSA|PPSA)\d{5}", file.upper()))
    if ids and gid not in ids:
        fail(f"{file} is named for {', '.join(sorted(ids))}, not for this game ({gid})")
    with ListLock():
        data = load_games()
        game = find_game(data, gid)
        name = free_name(game, a.name)
        if new["viking"] and any(x.get("viking") == new["viking"] for x in all_items(game)):
            fail("this link is already on this game")
        waiting = next((b for b in game["builds"] if is_listing(b)), None)
        if a.confirmed and not waiting:
            fail("no confirmed backport of this game is waiting for a link")
        same, done = (next((t for t in game[part] if path and Path(t.get("local_path") or "-").exists()
                            and path.samefile(t["local_path"])), None) for part in ("tests", "builds"))
        if done and done is not waiting and holds(done, path):
            fail(f'this file is already under PS4 as "{done.get("label") or "Backport update"}"')
        if same and a.ps4 and holds(same, path):
            fail(f'this file is already under PS4 backport tests as "{same["label"]}". Pick it in the list and move it to PS4')
        if same and not a.ps4 and (a.confirmed or same.get("named") and not same.get("viking")):
            fail(f'this file is already under PS4 backport tests as "{same["label"]}"')
        if same and not a.ps4 and not same.get("named"):  # found by the scan before: that entry takes the name
            same.update({"label": name, "named": True})
            save_games(data)
            print(f'named "{name}": {same["file"]}')
            return show(game)
        like = (game["tests"] or game["builds"] or [{}])[0]
        # The entry that is filled in or makes way; every other file name in the list stays different,
        # because links and test reports are kept by file name.
        # A link under PS4 with no report leaves the game's place under PS4 backport tests: its backport still waits.
        # Not when this file has the very name of that place, or the next scan would list the file there too.
        gives_way = [waiting] if a.confirmed else [t for t in game["tests"] if is_listing(t) and (
            report or not a.ps4 or t["file"].lower() == file.lower())]
        taken = {x["file"].lower() for g in data["games"] for x in all_items(g) if not any(x is t for t in gives_way)}
        stem, dot, ext = file.rpartition(".") if "." in file else (file, "", "")
        n = 1
        while file.lower() in taken:
            file = f"{stem} ({name}{'' if n == 1 else f' {n}'}){dot}{ext}"
            n += 1
        new |= {"file": file, "label": name, "named": True}
        compat = load_json(PRIVATE / "compat.json", {})  # the reports are kept by file name
        if a.confirmed:
            old = waiting["file"]
            known = compat.get(old, [])
            compat[file] = known + [r for r in report if not any((k.get("fw"), k.get("console")) == (r["fw"], r["console"]) for k in known)]
            save_json(PRIVATE / "compat.json", compat)  # both names until the list is saved, so a stop loses nothing
            del new["status"]
            waiting.update(new)
        else:
            new |= {"version": like.get("version", ""), "tier" if a.ps4 else "target": like.get("target") or like.get("tier", "")}
            game["tests"] = [t for t in game["tests"] if not any(t is w for w in gives_way)]
            if a.ps4:
                del new["status"]
            if compat.pop(file, None) is not None or report:  # reports of an earlier file with this name are not about this one
                compat |= {file: report} if report else {}
                save_json(PRIVATE / "compat.json", compat)
            game["builds" if a.ps4 else "tests"].append(new)
        save_games(data)
        if a.confirmed and old != file:
            del compat[old]
            save_json(PRIVATE / "compat.json", compat)
        print(f'added "{name}" to {game["title"]} under {"PS4" if a.ps4 or a.confirmed else "PS4 backport tests"}: '
              f'{file}, {human_size(new["size"])}')
        show(game)


def move(a):
    report = tested_on(a)
    if a.to == "ps4":
        from confirm_test import confirm
        x = find_link(find_game(load_games(), a.id), a.name, ("tests",))
        confirm(a.id, report[0]["fw"] if report else "", a.console, time.strftime("%Y-%m-%d"), x["file"], exact=True)
        print(f'"{x.get("label") or "Backport update"}" is now under PS4'
              + (f', confirmed on {a.console} {report[0]["fw"]}' if report else ", without a test result"))
        with ListLock():
            data = load_games()
            game = find_game(data, a.id)
            keep_place(game)
            save_games(data)
            return show(game)
    if report:
        fail("a link under PS4 backport tests has no firmware it works on yet")
    with ListLock():
        data = load_games()
        game = find_game(data, a.id)
        x = find_link(game, a.name, ("builds",))
        if not x.get("named"):
            fail("this one was found in the PS4 folder, so it would be listed there again. Give it a name of its own first (Rename)")
        game["builds"].remove(x)
        x.update({"target": x.pop("tier"), "status": "Needs testers"})
        game["tests"] = [t for t in game["tests"] if not is_listing(t)] + [x]
        save_games(data)
        compat = load_json(PRIVATE / "compat.json", {})
        if x["file"] in compat:
            compat[x["file"]] = [r for r in compat[x["file"]] if r.get("result") != "Works"]
            save_json(PRIVATE / "compat.json", compat)
        print(f'"{x["label"]}" is back under PS4 backport tests')
        show(game)


def rename(a):
    with ListLock():
        data = load_games()
        game = find_game(data, a.id)
        x = find_link(game, a.name)
        old = x.get("label", "")
        x.update({"label": free_name(game, a.new, but=x), "named": True})
        save_games(data)
        print(f'renamed "{old or "Backport update"}" to "{x["label"]}"')
        show(game)


def remove(a):
    with ListLock():
        data = load_games()
        game = find_game(data, a.id)
        x = find_link(game, a.name)
        cfg, zip_path = load_config(), Path(x.get("local_path") or "-")
        scanned = [Path(d) for k in ("ps4_test_dirs", "ps4_dirs", "test_dirs", "backport_dirs") for d in cfg.get(k, [])]
        if parse_name(zip_path.name) and zip_path.is_file() and any(d.is_dir() and zip_path.parent.samefile(d) for d in scanned):
            fail(f"this file is in {zip_path.parent}, so it would be found and listed again. "
                 "Move it out of that folder first, then remove it here")
        game["tests" if any(x is t for t in game["tests"]) else "builds"].remove(x)
        keep_place(game, x)
        save_games(data)
        compat = load_json(PRIVATE / "compat.json", {})
        if compat.pop(x["file"], None) is not None:  # they were about this file, not about a later one with its name
            save_json(PRIVATE / "compat.json", compat)
        name = x.get("label") or "Backport update"
        print(f'removed "{name}"; the file itself is still on VikingFile' if x.get("viking") else f'removed "{name}"')
        show(game)


def links(a):
    show(find_game(load_games(), a.id))


def main():
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="cmd", required=True)
    q = sub.add_parser("add")
    q.add_argument("what", nargs="+")
    q.add_argument("--title", default="")
    q.add_argument("--version", default="")
    q.add_argument("--base", default="")
    q.add_argument("--update", default="")
    q.add_argument("--fw", default="5.05")
    q.set_defaults(fn=add)
    for cmd, fn, args in (("link", link, ("id", "name", "what")), ("rename", rename, ("id", "name", "new")),
                          ("move", move, ("id", "name")), ("remove", remove, ("id", "name")), ("links", links, ("id",))):
        q = sub.add_parser(cmd)
        for x in args:
            q.add_argument(x)
        if cmd == "link":
            to = q.add_mutually_exclusive_group()
            to.add_argument("--confirmed", action="store_true")
            to.add_argument("--ps4", action="store_true")
        if cmd == "move":
            q.add_argument("--to", choices=("ps4", "tests"), required=True)
        if cmd in ("link", "move"):
            q.add_argument("--fw", default="")
            q.add_argument("--console", choices=("PS4", "PS4 Pro", "PS5"), default="PS4")
        q.set_defaults(fn=fn)
    a = p.parse_args()
    a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
