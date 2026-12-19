"""Shared helpers for the PS5 backport archive tools.

Everything private lives in ../private (git-ignored):
  config.json  - password, VikingFile user hash, backport folders
  games.json   - the archive list (titles, builds, links)
The public site lives in ../docs (served by GitHub Pages).
"""
import json
import os
import re
import sys
from pathlib import Path

# Titles include Japanese, Chinese and accented names: never crash printing them.
for _s in (sys.stdout, sys.stderr):
    try:
        _s.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

ROOT = Path(__file__).resolve().parent.parent
PRIVATE = ROOT / "private"
DOCS = ROOT / "docs"
COVERS = DOCS / "covers"
CONFIG_PATH = PRIVATE / "config.json"
GAMES_PATH = PRIVATE / "games.json"

DEFAULT_CONFIG = {
    "_help": "Private settings. This file never goes to GitHub.",
    "site_password": "",
    "viking_user_hash": "",
    "viking_folder": "PS5 Backports",
    "backport_dirs": [r"C:\Users\Decla\Documents\BACKPORT\backports"],
    "dlc_dirs": [r"C:\Users\Decla\Documents\BACKPORT\backports\WORKING DLC"],
}

# DLC folder: "The Chant (PPSA03618 01.005.000)"
DLC_DIR_RE = re.compile(r"^(?P<title>.+?)\s*\((?P<id>PPSA\d{5})\s+(?P<ver>\d{2}\.\d{3}\.\d{3})\)$", re.IGNORECASE)
DLC_ZIPS = PRIVATE / "dlc_zips"


def all_items(game):
    """Every uploadable file of a game: backport builds, then DLC packs."""
    return list(game.get("builds", [])) + list(game.get("dlc", []))

# "FW 4xx PPSA28502 Pure Pool Pro (01.011.000) backport files.zip"
NAME_RE = re.compile(
    r"^(?P<tier>.+?)\s+(?P<id>PPSA\d{5})\s+(?P<title>.+?)\s+\((?P<ver>\d{2}\.\d{3}\.\d{3})\)\s+backport files\.zip$",
    re.IGNORECASE,
)


def normalise_tier(raw: str) -> str:
    t = raw.lower().replace(" ", "")
    if "pro" in t:
        return "PS5 Pro 9.xx+"
    if t.startswith("fw5") or "+" in t:
        return "FW 5.xx+"
    if "standalone" in t:
        return "FW 4.xx standalone"
    if t.startswith("fw4"):
        return "FW 4.xx"
    return raw.strip()


def parse_name(filename: str):
    m = NAME_RE.match(filename)
    if not m:
        return None
    return {
        "tier": normalise_tier(m.group("tier")),
        "id": m.group("id").upper(),
        "title": m.group("title").strip(),
        "version": m.group("ver"),
    }


def load_json(path: Path, default):
    if not path.exists():
        return default
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def save_json(path: Path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)
        f.write("\n")
    os.replace(tmp, path)


def load_config():
    cfg = load_json(CONFIG_PATH, None)
    if cfg is None:
        save_json(CONFIG_PATH, DEFAULT_CONFIG)
        cfg = dict(DEFAULT_CONFIG)
    for k, v in DEFAULT_CONFIG.items():
        cfg.setdefault(k, v)
    return cfg


def load_games():
    return load_json(GAMES_PATH, {"games": []})


def new_game(gid: str, title: str):
    return {"id": gid, "title": title, "region": "", "publisher": "", "notes": "",
            "builds": [], "dlc": []}


def save_games(data):
    for g in data["games"]:
        g.setdefault("builds", [])
        g.setdefault("dlc", [])
    data["games"].sort(key=lambda g: g["title"].casefold())
    save_json(GAMES_PATH, data)


def game_index(data):
    return {g["id"]: g for g in data["games"]}


def human_size(n: int) -> str:
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if n < 1024 or unit == "TB":
            return f"{n:.0f} {unit}" if unit in ("B", "KB") else f"{n:.1f} {unit}"
        n /= 1024


def fail(msg: str):
    print("ERROR: " + msg, file=sys.stderr)
    sys.exit(1)
