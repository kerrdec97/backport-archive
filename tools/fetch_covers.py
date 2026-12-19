"""Download cover art for every game that has none yet.

  python tools/fetch_covers.py          only games without a cover
  python tools/fetch_covers.py --all    fetch again for every game

Source: prosperopatches.com, looked up by title ID. Saves
docs/covers/<ID>.webp (square cover) and docs/covers/<ID>_bg.webp (wide
background), resized so the repo stays small. Also fills in the region and
publisher in games.json when they are empty.
"""
import html
import io
import re
import sys
import time
import urllib.request

from PIL import Image

from archive_common import COVERS, load_games, save_games

UA = {"User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) backport-archive"}
REGIONS = {"EP": "EUR", "UP": "USA", "JP": "JPN", "HP": "ASIA", "KP": "KOR"}


def get(url: str) -> bytes:
    req = urllib.request.Request(url, headers=UA)
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def save_image(raw: bytes, dest, max_w: int, quality: int):
    im = Image.open(io.BytesIO(raw)).convert("RGB")
    if im.width > max_w:
        im = im.resize((max_w, round(im.height * max_w / im.width)), Image.LANCZOS)
    im.save(dest, "WEBP", quality=quality, method=6)


def fetch_one(game) -> str:
    gid = game["id"]
    page = get(f"https://prosperopatches.com/{gid}").decode("utf-8", "replace")
    urls = set(re.findall(r"https://cdn\.prosperopatches\.com/titles/[^\"')\s]+?/(?:icon0|pic0)\.(?:webp|png|jpg)", page))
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
    m = re.search(r'href="/[A-Z]{2}\d{4}"[^>]*>\s*([^<]{2,80}?)\s*</a>', page)
    if m and not game.get("publisher"):
        game["publisher"] = html.unescape(m.group(1)).strip()
    return ", ".join(got) or "no images on the page"


def main():
    redo = "--all" in sys.argv
    COVERS.mkdir(parents=True, exist_ok=True)
    data = load_games()
    todo = [g for g in data["games"] if redo or not (COVERS / f"{g['id']}.webp").exists()]
    print(f"{len(todo)} games to fetch")
    missing = []
    for i, g in enumerate(todo, 1):
        try:
            res = fetch_one(g)
        except Exception as e:  # one bad page must not stop the rest
            res = f"failed ({e})"
        if not (COVERS / f"{g['id']}.webp").exists():
            missing.append(f"{g['id']} {g['title']}")
        print(f"[{i}/{len(todo)}] {g['id']} {g['title']}: {res}")
        if i % 10 == 0:
            save_games(data)
        time.sleep(1.0)
    save_games(data)
    if missing:
        print("\nNo cover found for (the site shows a placeholder; drop a square image at "
              "docs/covers/<ID>.webp to fix):")
        print("\n".join("  " + m for m in missing))


if __name__ == "__main__":
    main()
