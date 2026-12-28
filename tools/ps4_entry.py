"""PS4 listings: add a game from its param.sfo, tick what the site shows, attach links.

  python tools/ps4_entry.py add "<param.sfo>" ["<update's param.sfo>"] [--fw 5.05]
  python tools/ps4_entry.py add CUSA26605 --title "The Pedestrian" --base 01.00 --update 01.01
  python tools/ps4_entry.py tick CUSA26605 Base Update "Update and backport" --tab tests [--off]
  python tools/ps4_entry.py link CUSA26605 Backport https://vikingfile.com/f/XXXXXXXXXX --tab tests
  python tools/ps4_entry.py link CUSA26605 "Restore files" "D:\\files\\restore.zip" --tab ps4 [--fw 5.05 --console PS4]
  python tools/ps4_entry.py move CUSA26605 Backport --to ps4 [--fw 5.05 --console PS4]
  python tools/ps4_entry.py move CUSA26605 Backport --to tests
  python tools/ps4_entry.py rename CUSA26605 "Restore files" "Original files" --tab ps4
  python tools/ps4_entry.py remove CUSA26605 Backport --tab tests

Every game has the same four rows on both tabs of the site ("PS4" = ps4, "PS4 backport tests" = tests): Base,
Update, Backport, Update and backport. A row is on the site only when it is ticked, and a game is on a tab only
when something is ticked there. Links under any other name are extra rows.
add     puts the game in the list with its name and versions; nothing is ticked yet. Give the update's param.sfo
        too when there is one. --fw is the lowest PS4 firmware the backport is made for (5.05 for a new game).
        Running it again updates the versions of the rows that have no link yet.
tick    shows rows on the site, or with --off hides them. A hidden link is kept. A ticked row without a link says
        "Link coming soon"; Base and Update show their version and never have a download.
link    attaches a VikingFile link, or a file on this PC, which upload_viking.py uploads, and ticks its row.
        Full base game and update packages are refused: everyone with the site password could download them.
        --fw and --console: what it was tested on and works. Without them the site says "Released", not "Confirmed".
        --replace: the row's present link makes way.
move    puts a row under "PS4", or back under "PS4 backport tests" (its "works" reports go then).
remove  takes the link off; the row stays ticked, and the file stays on VikingFile.
The uploader app's "Links" window runs these. Every command prints the game's rows as one JSON line at the end.
confirm_test.py does the same as move --to ps4, with a --date. Afterwards run
fetch_covers.py, fetch_details.py <ID>, linkvault_sync.py,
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

from archive_common import (PRIVATE, PS4_PARTS, PS4_ROWS, PS4_TABS, ListLock, all_items, fail, game_index, human_size,
                            is_listing, is_ps4, load_config, load_games, load_json, parse_name, ps4_name, reports_of,
                            save_games, save_json)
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


def now():
    return {"added": time.strftime("%Y-%m-%d"), "added_at": time.strftime("%Y-%m-%d %H:%M")}


def made_for(game) -> dict:
    """The version and firmware of this game's backport."""
    like = (game["tests"] + game["builds"] or [{}])[0]
    known, own = game.get("originals", {}), game.get("ps4", {})
    return {"version": own.get("version") or like.get("version") or known.get("update") or known.get("base", ""),
            "target": own.get("target") or like.get("target") or like.get("tier") or "PS4 5.05+"}


def listing(game, name, tab) -> dict:
    """A ticked row without a link. Its file name is only a key for links and reports, so it is never used twice."""
    info, taken = made_for(game), {x["file"] for x in all_items(game)}
    file = stem = f"{game['id']} {name} ({PS4_TABS[tab]})"
    n = 1
    while file in taken:
        n += 1
        file = f"{stem} {n}"
    kind = {"target": info["target"], "status": "Waiting for testing"} if tab == "tests" else {"tier": info["target"]}
    return {"file": file, "viking": "", "vault": "", "size": 0, "version": info["version"], "label": name, "named": True} | kind | now()


def ps4_rows(game) -> list:
    """What the app's links window shows: for each tab the four fixed rows, then the links with other names."""
    compat, known, rows = load_json(PRIVATE / "compat.json", {}), game.get("originals", {}), []
    for tab, part in PS4_PARTS.items():
        for kind in ("base", "update"):
            rows.append({"tab": tab, "kind": kind, "name": kind.capitalize(), "version": known.get(kind, ""),
                         "shown": kind in game.get("show", {}).get(tab, [])})
        items = list(game[part])
        for name in PS4_ROWS:
            x = next((i for i in items if ps4_name(i) == name), None)
            if not x:
                rows.append({"tab": tab, "kind": "link", "name": name, "shown": False})
                continue
            items.remove(x)
            rows.append(link_row(tab, x, compat))
        rows += [link_row(tab, x, compat) for x in items]  # the other names
    return rows


def link_row(tab, x, compat) -> dict:
    works = [r for r in reports_of(x["file"], compat) if r.get("result") == "Works"]
    return {"tab": tab, "kind": "link", "name": ps4_name(x), "file": x["file"], "size": x.get("size", 0),
            "shown": not x.get("hidden"), "linked": not is_listing(x), "version": x.get("version", ""),
            "works": ", ".join(f"{r.get('console', '')} {r.get('fw', '')}".strip() for r in works)}


def show(game):
    print(json.dumps(ps4_rows(game), ensure_ascii=False))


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
    if not is_ps4(gid or "-"):
        fail("give a param.sfo of a PS4 game, or its title ID (CUSA...)")
    versions |= {k: v for k, v in (("base", a.base), ("update", a.update)) if v}
    with ListLock():
        data = load_games()
        idx = game_index(data)
        known = idx.get(gid, {}).get("originals", {})
        title = title or idx.get(gid, {}).get("title", "")
        # Only the base or only the update given: the other stays, unless this base is already newer than that update.
        originals = {"base": versions.get("base") or known.get("base", ""), "update": versions.get("update") or known.get("update", "")}
        if not versions.get("update") and originals["update"] <= versions.get("base", ""):
            originals["update"] = ""
        version = a.version or originals["update"] or originals["base"]
        if not (title and version):
            fail("give a param.sfo, or a title ID with --title and --base or --update")
        game = get_game(data, idx, gid, title)
        for part in PS4_PARTS.values():
            game.setdefault(part, [])
        if any(originals.values()):  # what people own: the base game and its update, or one full download
            game["originals"] = originals
        target = f"PS4 {firmware(a.fw)}+" if a.fw else made_for(game)["target"]
        game["ps4"] = {"version": version, "target": target}
        for part, field in (("tests", "target"), ("builds", "tier")):
            for x in game[part]:
                if is_listing(x):  # a finished link stays what it was made for
                    x.update({"version": version, field: target})
        save_games(data)
        print(f"in the list: {title} ({gid}) {version}, {target}; original base {originals['base'] or 'not known'}, "
              f"original update {originals['update'] or 'none'}; "
              + ("its rows stay as they are" if any(r["shown"] for r in ps4_rows(game)) else "nothing is ticked yet"))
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
    game = game_index(data).get(gid.upper()) or fail(f"{gid.upper()} is not in the list yet")
    for part in PS4_PARTS.values():
        game.setdefault(part, [])
    return game


def find_row(game, name, tab=""):
    """(tab, entry) by its exact file name (what the app sends), or by its name on the site."""
    rows = [(t, x) for t, part in PS4_PARTS.items() if not tab or t == tab for x in game[part]]
    hits = ([r for r in rows if r[1]["file"] == name]
            or [r for r in rows if ps4_name(r[1]).lower() == name.strip().lower()])
    if len(hits) != 1:
        fail(f'{len(hits) or "no"} row{"s" if hits else ""} called "{name}"' + ("; give the tab or the file name" if hits else ""))
    return hits[0]


def by_name(game, tab, name):
    return next((x for x in game[PS4_PARTS[tab]] if ps4_name(x).lower() == name.lower()), None)


def clean_name(name):
    name = re.sub(r"\s+", " ", name).strip()
    if not name or len(name) > 60 or re.search("[<>]", name):
        fail("type a name of 1 to 60 characters, without < or >")
    if name.lower() in ("base", "update"):
        fail(f"{name.capitalize()} shows the version only. Full base game and update packages can't go on the site: everyone "
             "with the site password could download them. Send those to your tester directly")
    return next((r for r in PS4_ROWS if r.lower() == name.lower()), name)


def firmware(fw):
    fw = fw.strip()
    if fw and not re.fullmatch(r"\d{1,2}\.\d{2}", fw):
        fail(f"type the firmware like 5.05, not {fw}")
    return fw


def holds(x, path):
    """This entry already has this very file, not an older version of it from the same place."""
    return not x.get("viking") or (x.get("size") == path.stat().st_size
                                   and (not x.get("sha256") or x["sha256"] == sha256_of(path)))


def tested_on(a):
    """The report typed with a link: [] when no firmware was given."""
    fw = firmware(a.fw)
    return [{"fw": fw, "console": a.console, "result": "Works", "date": time.strftime("%Y-%m-%d")}] if fw else []


def drop_reports(file):
    """Reports are about one file, not about a later one with its name."""
    compat = load_json(PRIVATE / "compat.json", {})
    if compat.pop(file, None) is not None:
        save_json(PRIVATE / "compat.json", compat)


def hand_reports(empty, x):
    """An empty row makes way for a link with its name: what was reported on that row is about this link."""
    compat = load_json(PRIVATE / "compat.json", {})
    if empty["file"] in compat:
        compat[x["file"]] = compat.get(x["file"], []) + compat.pop(empty["file"])
        save_json(PRIVATE / "compat.json", compat)


def refuse_scanned(x, what):
    """The scan would list this file again."""
    cfg, path = load_config(), Path(x.get("local_path") or "-")
    dirs = [Path(d) for k in ("ps4_test_dirs", "ps4_dirs", "test_dirs", "backport_dirs") for d in cfg.get(k, [])]
    if parse_name(path.name) and path.is_file() and any(d.is_dir() and path.parent.samefile(d) for d in dirs):
        fail(f"{path.name} is in {path.parent}, so it would be found and listed again. "
             f"Move it out of that folder first, then {what} it here")


def tick(a):
    with ListLock():
        data = load_games()
        game = find_game(data, a.id)
        done = []
        for name in a.names:
            kind = name.strip().lower()
            if kind in ("base", "update"):
                tabs = game.setdefault("show", {})
                if not a.off and kind == "update" and not game.get("originals", {}).get("update") and game.get("originals", {}).get("base"):
                    fail("this game has no separate update")
                on = [k for k in ("base", "update") if (k in tabs.get(a.tab, []) if k != kind else not a.off)]
                tabs[a.tab] = on
                done.append(kind.capitalize())
                continue
            fixed = next((r for r in PS4_ROWS if r.lower() == kind), None)
            rows = game[PS4_PARTS[a.tab]]
            if fixed and not by_name(game, a.tab, fixed):
                if not a.off:
                    rows.append(listing(game, fixed, a.tab))
                done.append(fixed)
                continue
            _, x = find_row(game, name, a.tab)
            done.append(ps4_name(x))
            if not a.off:
                x.pop("hidden", None)
            elif is_listing(x) and not load_json(PRIVATE / "compat.json", {}).get(x["file"]):
                rows.remove(x)
            else:
                x["hidden"] = True
        save_games(data)
        print(f'{", ".join(done)}: {"not shown" if a.off else "shown"} under {PS4_TABS[a.tab]}')
        show(game)


def link(a):
    report = tested_on(a)
    part = PS4_PARTS[a.tab]
    if report and a.tab == "tests":
        fail("a link under PS4 backport tests has no firmware it works on yet")
    gid, what, name = a.id.upper(), a.what.strip().strip('"'), clean_name(a.name)
    new = {"viking": "", "vault": ""} | now()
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
        rows, there = game[part], by_name(game, a.tab, name)
        if there and not is_listing(there) and not a.replace:
            fail(f'"{name}" already has a link under {PS4_TABS[a.tab]}')
        if there and not is_listing(there):
            refuse_scanned(there, "replace")
        others = [(t, x) for t, p in PS4_PARTS.items() for x in game[p] if x is not there]
        if new["viking"] and any(x.get("viking") == new["viking"] for x in [x for _, x in others] + ([there] if there else [])):
            fail("this link is already on this game")
        same = next(((t, x) for t, x in others if path and Path(x.get("local_path") or "-").exists()
                     and path.samefile(x["local_path"]) and holds(x, path)), None)
        if same and a.tab == same[0] == "tests" and not same[1].get("named"):  # found by the scan before: it takes the name
            if there:
                rows.remove(there)
            same[1].update({"label": name, "named": True})
            same[1].pop("hidden", None)
            save_games(data)
            if there and is_listing(there):
                hand_reports(there, same[1])
            elif there:
                drop_reports(there["file"])
            print(f'named "{name}": {same[1]["file"]}')
            return show(game)
        if same:
            fail(f'this file is already under {PS4_TABS[same[0]]} as "{ps4_name(same[1])}"'
                 + (". Pick it in the list and move it to PS4" if (same[0], a.tab) == ("tests", "ps4") else ""))
        # The row that is filled makes way; every other file name in the list stays different,
        # because links and test reports are kept by file name.
        taken = {x["file"].lower() for g in data["games"] for x in all_items(g) if x is not there}
        stem, dot, ext = file.rpartition(".") if "." in file else (file, "", "")
        n = 1
        while file.lower() in taken:
            file = f"{stem} ({name}{'' if n == 1 else f' {n}'}){dot}{ext}"
            n += 1
        info = made_for(game)
        new |= {"file": file, "label": name, "named": True, "version": info["version"]}
        new |= {"tier": info["target"]} if a.tab == "ps4" else {"target": info["target"], "status": "Needs testers"}
        # The reports of a row that was confirmed before it had a link belong to this file; those of a replaced link do not.
        compat = load_json(PRIVATE / "compat.json", {})
        kept = compat.get(there["file"], []) if there and is_listing(there) else []
        kept = kept + [r for r in report if not any((k.get("fw"), k.get("console")) == (r["fw"], r["console"]) for k in kept)]
        if kept or file in compat:
            compat[file] = kept
            save_json(PRIVATE / "compat.json", compat)  # both names until the list is saved, so a stop loses nothing
        if there:
            rows[next(i for i, x in enumerate(rows) if x is there)] = new
        else:
            rows.append(new)
        save_games(data)
        if there and there["file"] != file:
            drop_reports(there["file"])
        print(f'{"replaced" if there and not is_listing(there) else "added"} "{name}" for {game["title"]} under {PS4_TABS[a.tab]}: '
              f'{file}, {human_size(new["size"])}')
        show(game)


def move(a):
    report = tested_on(a)
    if a.to == "ps4":
        from confirm_test import confirm
        _, x = find_row(find_game(load_games(), a.id), a.name, "tests")
        confirm(a.id, report[0]["fw"] if report else "", a.console, time.strftime("%Y-%m-%d"), x["file"], exact=True)
        game = find_game(load_games(), a.id)
        works = link_row("ps4", by_name(game, "ps4", ps4_name(x)), load_json(PRIVATE / "compat.json", {}))["works"]
        rest = [r["name"] for r in ps4_rows(game) if r["tab"] == "tests" and r["shown"]]
        print(f'"{ps4_name(x)}" is now shown under PS4, ' + (f"confirmed on {works}" if works else "without a test result")
              + (f'. {" and ".join(rest)} {"is" if len(rest) == 1 else "are"} still ticked under {PS4_TABS["tests"]}'
                 if rest and set(rest) <= {"Base", "Update"} else ""))
        return show(game)
    if report:
        fail("a link under PS4 backport tests has no firmware it works on yet")
    with ListLock():
        data = load_games()
        game = find_game(data, a.id)
        _, x = find_row(game, a.name, "ps4")
        if not x.get("named"):
            fail("this one was found in the PS4 folder, so it would be listed there again. Give it a name of its own first (Rename)")
        there = by_name(game, "tests", ps4_name(x))
        if there and not is_listing(there):
            fail(f'"{ps4_name(x)}" already has a link under PS4 backport tests. Rename or remove one of them first')
        if there:
            game["tests"].remove(there)
        game["builds"].remove(x)
        x.pop("hidden", None)
        x.update({"target": x.pop("tier"), "status": "Waiting for testing" if is_listing(x) else "Needs testers"})
        game["tests"].append(x)
        save_games(data)
        compat = load_json(PRIVATE / "compat.json", {})
        if x["file"] in compat:
            compat[x["file"]] = [r for r in compat[x["file"]] if r.get("result") != "Works"]
            save_json(PRIVATE / "compat.json", compat)
        if there:
            hand_reports(there, x)
        print(f'"{ps4_name(x)}" is shown under PS4 backport tests again')
        show(game)


def rename(a):
    with ListLock():
        data = load_games()
        game = find_game(data, a.id)
        tab, x = find_row(game, a.name, a.tab)
        old, name = ps4_name(x), clean_name(a.new)
        if is_listing(x):
            fail(f'"{old}" has no link yet')
        there = by_name(game, tab, name)
        if there and there is not x:
            if not is_listing(there):
                fail(f'"{name}" already has a link under {PS4_TABS[tab]}')
            game[PS4_PARTS[tab]].remove(there)
        x.update({"label": name, "named": True})
        save_games(data)
        if there and there is not x:
            hand_reports(there, x)
        print(f'renamed "{old}" to "{name}"')
        show(game)


def remove(a):
    with ListLock():
        data = load_games()
        game = find_game(data, a.id)
        tab, x = find_row(game, a.name, a.tab)
        name, rows = ps4_name(x), game[PS4_PARTS[tab]]
        if is_listing(x):
            fail(f'"{name}" has no link yet. Untick it to take it off the site')
        refuse_scanned(x, "remove")
        i = next(i for i, y in enumerate(rows) if y is x)
        stays = name in PS4_ROWS and not x.get("hidden") and not any(y is not x and ps4_name(y) == name for y in rows)
        rows[i:i + 1] = [listing(game, name, tab)] if stays else []
        save_games(data)
        drop_reports(x["file"])
        print(f'took the link off "{name}"' + ("; the file itself is still on VikingFile" if x.get("viking") else ""))
        show(game)


def links(a):
    show(find_game(load_games(), a.id))


def main():
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="cmd", required=True)
    q = sub.add_parser("add")
    q.add_argument("what", nargs="+")
    for o in ("title", "version", "base", "update"):
        q.add_argument("--" + o, default="")
    q.add_argument("--fw", default="")
    q.set_defaults(fn=add)
    for cmd, fn, args in (("link", link, ("id", "name", "what")), ("rename", rename, ("id", "name", "new")), ("tick", tick, ("id",)),
                          ("move", move, ("id", "name")), ("remove", remove, ("id", "name")), ("links", links, ("id",))):
        q = sub.add_parser(cmd)
        for x in args:
            q.add_argument(x)
        if cmd == "tick":
            q.add_argument("names", nargs="+")
            q.add_argument("--off", action="store_true")
        if cmd in ("tick", "link", "rename", "remove"):
            optional = cmd in ("rename", "remove")  # there the name alone is enough when only one tab has it
            q.add_argument("--tab", choices=tuple(PS4_TABS), required=not optional, default="")
        if cmd == "link":
            q.add_argument("--replace", action="store_true")
        if cmd == "move":
            q.add_argument("--to", choices=tuple(PS4_TABS), required=True)
        if cmd in ("link", "move"):
            q.add_argument("--fw", default="")
            q.add_argument("--console", choices=("PS4", "PS4 Pro", "PS5"), default="PS4")
        q.set_defaults(fn=fn)
    a = p.parse_args()
    a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
