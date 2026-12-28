"""Download cover art for every game that has none yet.

  python tools/fetch_covers.py          only games without a cover
  python tools/fetch_covers.py --all    fetch again for every game
  python tools/fetch_covers.py CUSA26605   just these games

Source: prosperopatches.com (PS4 games: orbispatches.com), looked up by title ID. Saves
docs/covers/<ID>.webp (square cover) and docs/covers/<ID>_bg.webp (wide
background), resized so the repo stays small. Also fills in the region and
publisher in games.json when they are empty.
"""
import html
import io
import json
import re
import sys
import time
import urllib.request

from PIL import Image

from archive_common import COVERS, PRIVATE, ListLock, load_games, load_json, patches_site, save_games

UA = {"User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) backport-archive"}
# First two letters of the store content ID. "B" codes are the newer publisher IDs of the same
# region; IP is Sony's worldwide publisher ID (one release for every region).
REGIONS = {"EP": "Europe", "EB": "Europe", "UP": "USA", "UB": "USA", "JP": "Japan", "JB": "Japan",
           "HP": "Asia", "HB": "Asia", "KP": "Korea", "KB": "Korea", "IP": "All regions"}


def get(url: str) -> bytes:
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def save_image(raw: bytes, dest, max_w: int, quality: int):
    im = Image.open(io.BytesIO(raw)).convert("RGB")
    if im.width > max_w:
        im = im.resize((max_w, round(im.height * max_w / im.width)), Image.LANCZOS)
    im.save(dest, "WEBP", quality=quality, method=6)


def store_images(cid: str):
    """Official art from the PlayStation Store page: (square cover, wide background)."""
    from fetch_details import UA as BROWSER_UA, walk
    req = urllib.request.Request(f"https://store.playstation.com/en-gb/product/{cid}", headers={"User-Agent": BROWSER_UA})
    with urllib.request.urlopen(req, timeout=30) as r:
        page = r.read().decode("utf-8", "replace")
    roles = {}
    for b in re.findall(r'<script[^>]*type="application/json"[^>]*>(.*?)</script>', page, re.S):
        try:
            o = json.loads(b)
        except ValueError:
            continue
        for x in walk(o):
            if x.get("type") == "IMAGE" and x.get("role") and x.get("url"):
                roles.setdefault(x["role"], x["url"])
    cover = roles.get("MASTER") or roles.get("GAMEHUB_COVER_ART")
    bg = roles.get("SIXTEEN_BY_NINE_BANNER") or roles.get("BACKGROUND_LAYER_ART") or roles.get("SCREENSHOT")
    return cover, bg


def store_fallback(gid: str) -> str:
    """When prosperopatches has no art, use the store page found by fetch_details.py."""
    cid = load_json(PRIVATE / "details.json", {}).get(gid, {}).get("content_id")
    if not cid:
        return ""
    cover, bg = store_images(cid)
    got = []
    if cover:
        save_image(get(cover + "?w=512"), COVERS / f"{gid}.webp", 512, 82)
        got.append("cover (store)")
    if bg and not (COVERS / f"{gid}_bg.webp").exists():
        save_image(get(bg + "?w=1280"), COVERS / f"{gid}_bg.webp", 1280, 70)
        got.append("background (store)")
    return ", ".join(got)


def fetch_one(game) -> str:
    gid = game["id"]
    site = patches_site(gid)
    page = get(f"https://{site}/{gid}").decode("utf-8", "replace")
    urls = set(re.findall(r"https://cdn\." + re.escape(site) + r"/titles/[^\"')\s]+?/(?:icon0|pic0)\.(?:webp|png|jpg)", page))
    icon = next((u for u in urls if "/icon0." in u), None)
    pic = next((u for u in urls if "/pic0." in u), None)
    got = []
    if icon:
        save_image(get(icon), COVERS / f"{gid}.webp", 512, 82)
        got.append("cover")
    if pic:
        save_image(get(pic), COVERS / f"{gid}_bg.webp", 1280, 70)
        got.append("background")
    m = re.search(r"([A-Z]{2})\d{4}-" + gid + r"_00-", page)
    if m and not game.get("region"):
        game["region"] = REGIONS.get(m.group(1), m.group(1))
    # The first link to the publisher's page is a small "View" link next to the heading:
    # take the first one that is a real name.
    names = [html.unescape(x).strip() for x in re.findall(r'href="/[A-Z]{2}\d{4}"[^>]*>\s*([^<]{2,80}?)\s*</a>', page)]
    names = [x for x in names if x.lower() != "view"]
    if names and (not game.get("publisher") or game.get("publisher") == "View"):
        game["publisher"] = names[0]
    return ", ".join(got) or "no images on the page"


def merge_save(data):
    """Save only region/publisher, into a fresh copy of the list, under the shared lock,
    so links the uploader saved meanwhile are kept."""
    found = {g["id"]: g for g in data["games"]}
    with ListLock():
        fresh = load_games()
        for g in fresh["games"]:
            src = found.get(g["id"], {})
            for k in ("region", "publisher"):
                if src.get(k) and (not g.get(k) or g.get(k) == "View"):
                    g[k] = src[k]
        save_games(fresh)


def main():
    redo = "--all" in sys.argv
    COVERS.mkdir(parents=True, exist_ok=True)
    data = load_games()
    ids = {a.upper() for a in sys.argv[1:] if re.fullmatch(r"(PPSA|CUSA)\d{5}", a, re.IGNORECASE)}
    todo = [g for g in data["games"] if (g["id"] in ids if ids else redo or not (COVERS / f"{g['id']}.webp").exists())]
    print(f"{len(todo)} games to fetch")
    missing = []
    for i, g in enumerate(todo, 1):
        try:
            res = fetch_one(g)
        except Exception as e:  # one bad page must not stop the rest
            res = f"failed ({e})"
        if not (COVERS / f"{g['id']}.webp").exists():
            try:
                res += "; " + (store_fallback(g["id"]) or "no store art")
            except Exception as e:
                res += f"; store art failed ({e})"
        if not (COVERS / f"{g['id']}.webp").exists():
            missing.append(f"{g['id']} {g['title']}")
        print(f"[{i}/{len(todo)}] {g['id']} {g['title']}: {res}")
        if i % 10 == 0:
            merge_save(data)
        time.sleep(1.0)
    merge_save(data)
    if missing:
        print("\nNo cover found for (the site shows a placeholder; drop a square image at "
              "docs/covers/<ID>.webp to fix):")
        print("\n".join("  " + m for m in missing))


if __name__ == "__main__":
    main()
