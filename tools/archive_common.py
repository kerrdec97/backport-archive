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
    "test_dirs": [r"C:\Users\Decla\Documents\BACKPORT\backports\TESTING"],
    # Confirmed fixes that go with a game's backport (a payload, a patch): shown on the game's page.
    "fix_dirs": [r"C:\Users\Decla\Documents\BACKPORT\backports\FIXES"],
    # PS4 backports (CUSA title IDs): confirmed ones, and builds that still need a console test.
    "ps4_dirs": [r"C:\Users\Decla\Documents\BACKPORT\backports\PS4"],
    "ps4_test_dirs": [r"C:\Users\Decla\Documents\BACKPORT\backports\PS4 TESTING"],
}

# DLC folder: "The Chant (PPSA03618 01.005.000)"
DLC_DIR_RE = re.compile(r"^(?P<title>.+?)\s*\((?P<id>PPSA\d{5})\s+(?P<ver>\d{2}\.\d{3}\.\d{3})\)$", re.IGNORECASE)
DLC_ZIPS = PRIVATE / "dlc_zips"


def all_items(game):
    """Every uploadable file of a game: backport builds, DLC packs, fixes, test builds."""
    return (list(game.get("builds", [])) + list(game.get("dlc", [])) + list(game.get("fixes", []))
            + list(game.get("tests", [])))


# The two PS4 tabs of the site, and the list each one shows. Every game has the same rows on both: Base and Update
# (game["show"], a version without a download), these two, and links under any other name.
PS4_TABS = {"tests": "PS4 backport tests", "ps4": "PS4"}
PS4_PARTS = {"tests": "tests", "ps4": "builds"}
PS4_ROWS = ("Backport", "Update and backport")


def is_listing(x) -> bool:
    """A ticked PS4 row that has no link and no file yet: the site says "Link coming soon"."""
    return not (x.get("viking") or x.get("local_path") or x.get("stamp"))


def typed_name(x) -> str:
    """The name the owner typed for a PS4 link in the uploader app; empty for a file found by the scan."""
    return x.get("label", "") if x.get("named") else ""


def ps4_name(x) -> str:
    """What the site calls a PS4 link; a file found by the scan is a backport."""
    return typed_name(x) or "Backport"


def reports_of(file, compat) -> list:
    """The test reports of one file that the site shows."""
    return [r for r in compat.get(file, []) if isinstance(r, dict) and (r.get("fw") or r.get("console"))]


def ps4_sorted(rows) -> list:
    """Backport, Update and backport, then the other names in the order they were added."""
    return sorted(rows, key=lambda x: PS4_ROWS.index(ps4_name(x)) if ps4_name(x) in PS4_ROWS else len(PS4_ROWS))


def vault_groups(game):
    """Which links share one LinkVault page: (key in vaults.json, name to add to the title, items).
    PS5: one page per game. PS4: one page per link, because each has its own name on the site."""
    linked = [x for x in all_items(game) if x.get("viking") and not x.get("hidden")]
    if not is_ps4(game["id"]):
        return [(game["id"], "", linked)] if linked else []
    return [(f"{game['id']}:{x['viking'].rsplit('/', 1)[1]}", typed_name(x), [x]) for x in linked]


# "FW 4xx PPSA28502 Pure Pool Pro (01.011.000) backport files.zip"
NAME_RE = re.compile(
    r"^(?P<tier>.+?)\s+(?P<id>PPSA\d{5})\s+(?P<title>.+?)\s+\((?P<ver>\d{2}\.\d{3}\.\d{3})\)\s+backport files\.zip$",
    re.IGNORECASE,
)
# "PS4 5.05 CUSA26605 The Pedestrian (01.01) backport files.zip"; a later test build adds a
# label: "... backport files V2.zip"
PS4_NAME_RE = re.compile(
    r"^PS4\s+(?P<fw>\d{1,2}\.\d{2})\s+(?P<id>CUSA\d{5})\s+(?P<title>.+?)\s+\((?P<ver>\d{2}\.\d{2})\)\s+backport files(?P<label>(?:\s.+?)?)\.zip$",
    re.IGNORECASE,
)


def is_ps4(gid: str) -> bool:
    return gid.upper().startswith("CUSA")


def patches_site(gid: str) -> str:
    """The patch listing that knows this title ID (same page layout for both consoles)."""
    return "orbispatches.com" if is_ps4(gid) else "prosperopatches.com"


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
    m = PS4_NAME_RE.match(filename)
    if m:
        return {"tier": f"PS4 {m.group('fw')}+", "id": m.group("id").upper(),
                "title": m.group("title").strip(), "version": m.group("ver"), "label": m.group("label").strip()}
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
            "builds": [], "dlc": [], "fixes": [], "tests": []}


def save_games(data):
    for g in data["games"]:
        g.setdefault("builds", [])
        g.setdefault("dlc", [])
        g.setdefault("fixes", [])
        g.setdefault("tests", [])
    data["games"].sort(key=lambda g: g["title"].casefold())
    save_json(GAMES_PATH, data)


class ListLock:
    """Only one script changes games.json at a time (uploader, scanner, ...)."""

    def __init__(self, timeout=1800):
        self.path = PRIVATE / "games.lock"
        self.timeout = timeout

    def __enter__(self):
        import time
        start = time.time()
        while True:
            try:
                self.fd = os.open(self.path, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
                return self
            except (FileExistsError, PermissionError):
                # A lock left by a stopped script is cleared. Windows refuses to delete one that is still in
                # use; elsewhere only a lock older than 10 minutes counts as left behind.
                try:
                    if os.name == "nt" or time.time() - self.path.stat().st_mtime > 600:
                        self.path.unlink()
                        continue
                except OSError:
                    pass
                if time.time() - start > self.timeout:
                    fail("games.json is locked by another script (private/games.lock)")
                time.sleep(0.5)

    def __exit__(self, *exc):
        os.close(self.fd)
        try:
            self.path.unlink(missing_ok=True)
        except PermissionError:
            pass  # a waiting script has already cleared it and taken its turn


def update_item(file_name: str, **fields):
    """Change one file's entry without overwriting anyone else's changes."""
    with ListLock():
        data = load_games()
        for g in data["games"]:
            for x in all_items(g):
                if x["file"] == file_name:
                    x.update(fields)
                    save_games(data)
                    return True
    return False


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
