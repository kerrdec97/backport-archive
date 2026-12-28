"""PS4 entries without the file: add a game from its param.sfo now, its link later.

  python tools/ps4_entry.py add "<param.sfo>" ["<update's param.sfo>"] [--fw 5.05]
  python tools/ps4_entry.py add CUSA26605 --title "The Pedestrian" --version 01.01
  python tools/ps4_entry.py link CUSA26605 https://vikingfile.com/f/XXXXXXXXXX

add   puts the game under "PS4 tests" with its name, version and the base game and update people
      need, and "Link coming soon". Give the update's param.sfo too (or alone) when there is one.
      --fw is the lowest PS4 firmware the backport is made for (default 5.05), --needs replaces the
      "You need your own copy" text. Running it again updates the entry.
link  sets the download of the backport files ZIP, after asking VikingFile for its name and size.
      A package (.pkg) is refused: the archive holds backport files, never the game or its update.
When a tester confirms it: confirm_test.py CUSA26605 --fw 5.05 --console PS4 --date YYYY-MM-DD.
Afterwards run fetch_covers.py, fetch_details.py <ID>, linkvault_sync.py, build_site.py, publish_site.py.
"""
import argparse
import re
import struct
import sys
import time
from pathlib import Path

from archive_common import ListLock, all_items, fail, game_index, human_size, load_games, parse_name, save_games
from scan_backports import get_game
from upload_viking import API, post_form


def read_sfo(path: Path) -> dict:
    b = path.read_bytes()
    if b[:4] != b"\0PSF":
        fail(f"not a param.sfo: {path}")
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


def add(a):
    gid, title, versions = "", a.title, {}
    for src in a.what:
        if re.fullmatch(r"CUSA\d{5}", src, re.IGNORECASE):
            gid = src.upper()
            continue
        sfo = read_sfo(Path(src))
        if gid and sfo["TITLE_ID"] != gid:
            fail(f"these are two different games: {gid} and {sfo['TITLE_ID']}")
        gid, title = sfo["TITLE_ID"], title or clean_title(sfo["TITLE"])
        versions["update" if sfo.get("CATEGORY", "").startswith("gp") else "base"] = sfo["APP_VER"]
    version = a.version or versions.get("update") or versions.get("base")
    if not (gid and title and version):
        fail("give a param.sfo, or a title ID with --title and --version")
    needs = a.needs or f"{title} {gid}, base game {versions.get('base', '01.00')}" + (
        f" and official update {version}" if version != versions.get("base", "01.00") else "")
    # The name the ZIP will have, so a later scan of the real file fills in this same entry.
    safe = re.sub(r"\s+", " ", re.sub(r'[<>:"/\\|?*]', " ", title)).strip()
    file = f"PS4 {a.fw} {gid} {safe} ({version}) backport files.zip"
    info = parse_name(file) or fail(f"cannot make a file name from this: {file}")
    with ListLock():
        data = load_games()
        idx = game_index(data)
        if any(b["file"] == file for b in idx.get(gid, {}).get("builds", [])):
            fail(f"already confirmed and in PS4 backports: {file}")
        game = get_game(data, idx, gid, title)
        tests = game.setdefault("tests", [])
        item = next((t for t in tests if t["file"] == file), None)
        new = item is None
        if new:
            item = {"file": file, "viking": "", "vault": "", "size": 0, "status": "Waiting for testing",
                    "added": time.strftime("%Y-%m-%d"), "added_at": time.strftime("%Y-%m-%d %H:%M")}
            tests.append(item)
        item.update({"version": version, "target": info["tier"], "label": "backport files", "needs": needs})
        save_games(data)
    print(f"{'added' if new else 'updated'} under PS4 tests: {title} ({gid}) {version}, {info['tier']}\n  needs: {needs}")


def link(a):
    m = re.fullmatch(r"https://(?:www\.)?vikingfile\.com/f/(\w+)", a.url.strip())
    if not m:
        fail("give the VikingFile link (https://vikingfile.com/f/...); linkvault_sync.py makes the LinkVault page from it")
    r = post_form(f"{API}/check-file", {"hash": m.group(1)})
    r = r[0] if isinstance(r, list) else r
    if not r.get("exist"):
        fail(f"VikingFile does not have this file: {a.url}")
    if not r["name"].lower().endswith(".zip"):
        fail(f"this is not a backport files ZIP: {r['name']} ({human_size(int(r['size']))})")
    with ListLock():
        data = load_games()
        game = game_index(data).get(a.id.upper()) or fail(f"{a.id} is not in the list")
        rows = [x for x in all_items(game) if a.file.lower() in x["file"].lower()]
        if len(rows) != 1:
            fail(f"{len(rows)} entries match; name one with --file: {[x['file'] for x in all_items(game)]}")
        x = rows[0]
        if x.get("stamp") and x["size"] != int(r["size"]):
            fail(f"the ZIP on this PC is {human_size(x['size'])}, the one behind the link {human_size(int(r['size']))}")
        x.update({"viking": f"https://vikingfile.com/f/{m.group(1)}", "size": int(r["size"]),
                  "uploaded": time.strftime("%Y-%m-%d %H:%M")})
        save_games(data)
    print(f"link set: {x['file']}\n  behind it: {r['name']}, {human_size(int(r['size']))}")


def main():
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="cmd", required=True)
    q = sub.add_parser("add")
    q.add_argument("what", nargs="+")
    q.add_argument("--title", default="")
    q.add_argument("--version", default="")
    q.add_argument("--fw", default="5.05")
    q.add_argument("--needs", default="")
    q.set_defaults(fn=add)
    q = sub.add_parser("link")
    q.add_argument("id")
    q.add_argument("url")
    q.add_argument("--file", default="")
    q.set_defaults(fn=link)
    a = p.parse_args()
    a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
