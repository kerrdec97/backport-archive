"""Encrypt the archive list into docs/data.enc.json for the website.

  python tools/build_site.py

The password is "site_password" in private/config.json. Without it nobody can
read the game list or the download links: the page only shows a lock screen.
(Cover images in docs/covers are not encrypted.)
Change the password by editing config.json and running this again.
"""
import base64
import json
import os
import time

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.pbkdf2 import PBKDF2HMAC

from archive_common import (CONFIG_PATH, COVERS, DOCS, PRIVATE, fail, load_config, load_games,
                            load_json, save_json)

ITERATIONS = 310_000
PUBLIC_BUILD_KEYS = ("file", "tier", "version", "size", "added", "sha256", "viking", "vault")
PUBLIC_DLC_KEYS = ("file", "version", "contents", "size", "added", "sha256", "viking", "vault")


def b64(b: bytes) -> str:
    return base64.b64encode(b).decode()


def main():
    cfg = load_config()
    pw = cfg.get("site_password", "")
    if len(pw) < 8:
        fail('set "site_password" (8+ characters) in private/config.json first')
    data = load_games()
    vaults = load_json(PRIVATE / "vaults.json", {})
    for g in data["games"]:
        v = vaults.get(g["id"])
        if v:
            for x in g["builds"] + g.get("dlc", []):
                if x.get("viking") and not x.get("vault"):
                    x["vault"] = v["url"]
    games = []
    for g in data["games"]:
        games.append({
            "id": g["id"], "title": g["title"], "region": g.get("region", ""),
            "publisher": g.get("publisher", ""), "notes": g.get("notes", ""),
            "cover": (COVERS / f"{g['id']}.webp").exists(),
            "bg": (COVERS / f"{g['id']}_bg.webp").exists(),
            "builds": [{k: b.get(k, "") for k in PUBLIC_BUILD_KEYS} for b in g["builds"]],
            "dlc": [{k: d.get(k, "") for k in PUBLIC_DLC_KEYS} for d in g.get("dlc", [])],
        })
    payload = json.dumps({"built": time.strftime("%Y-%m-%d %H:%M"), "games": games},
                         ensure_ascii=False, separators=(",", ":")).encode()
    # The salt stays the same between builds, so a device that ticked
    # "Remember" stays unlocked after updates (until the password changes).
    if not cfg.get("site_salt"):
        cfg["site_salt"] = b64(os.urandom(16))
        save_json(CONFIG_PATH, cfg)
    salt, iv = base64.b64decode(cfg["site_salt"]), os.urandom(12)
    key = PBKDF2HMAC(algorithm=hashes.SHA256(), length=32, salt=salt,
                     iterations=ITERATIONS).derive(pw.encode())
    ct = AESGCM(key).encrypt(iv, payload, None)
    save_json(DOCS / "data.enc.json", {"v": 1, "kdf": "PBKDF2-SHA256", "iter": ITERATIONS,
                                       "salt": b64(salt), "iv": b64(iv), "data": b64(ct)})
    items = [x for g in games for x in g["builds"] + g["dlc"]]
    linked = sum(1 for x in items if x["vault"] or x["viking"])
    print(f"Wrote docs/data.enc.json: {len(games)} games, {len(items)} files "
          f"({sum(len(g['dlc']) for g in games)} DLC packs), {linked} with download links.")


if __name__ == "__main__":
    main()
