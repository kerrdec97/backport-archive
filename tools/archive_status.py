"""The archive's state as one JSON object, for the uploader app.

  python tools/archive_status.py

Prints {"config": ..., "site": ..., "games": [...]} to stdout. Each file gets a
state: "missing" (no longer on disk, never uploaded), "new" (not on VikingFile
yet), "uploaded" (on VikingFile, not in its LinkVault vault yet), "ready" (in
the vault, not on the published site yet) or "published".
Also keeps small JPG covers in private/thumbs/ (the app cannot read WebP).
Secrets are never printed: only whether each one is set.
"""
import base64
import hashlib
import json
import subprocess
from pathlib import Path

from archive_common import (COVERS, PRIVATE, PS4_PARTS, ROOT, all_items, is_listing, is_ps4, load_config, load_games,
                            load_json, ps4_name, reports_of, typed_name, vault_groups)

THUMBS = PRIVATE / "thumbs"


def git(*args):
    r = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True)
    return r.returncode, r.stdout


def site_url():
    code, out = git("remote", "get-url", "origin")
    url = out.decode().strip()
    if code or "github.com" not in url:
        return ""
    owner_repo = url.split("github.com", 1)[1].strip("/:").removesuffix(".git")
    owner, _, repo = owner_repo.partition("/")
    return f"https://{owner.lower()}.github.io/{repo}/"


def published_files(password):
    """The list GitHub is serving (origin/main): {file name: (part of the game, name, test reports)} of the download
    links, when it was built, and the PS4 rows it shows."""
    code, raw = git("show", "origin/main:docs/data.enc.json")
    if code or not password:
        return None, "", set()
    try:
        from cryptography.hazmat.primitives import hashes
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM
        from cryptography.hazmat.primitives.kdf.pbkdf2 import PBKDF2HMAC
        blob = json.loads(raw)
        b = base64.b64decode
        key = PBKDF2HMAC(algorithm=hashes.SHA256(), length=32, salt=b(blob["salt"]),
                         iterations=blob["iter"]).derive(password.encode())
        data = json.loads(AESGCM(key).decrypt(b(blob["iv"]), b(blob["data"]), None))
    except Exception:
        return None, "", set()
    files = {x["file"]: (k, x.get("label", ""), x.get("tested", [])) for g in data["games"] for k in ("builds", "dlc", "fixes", "tests")
             for x in g.get(k, []) if x.get("vault")}
    rows = {(x["pid"], k, x["file"], x.get("label", ""), x.get("version", ""), x.get("target") or x.get("tier"))
            for g in data["games"] if is_ps4(g["id"]) for k in PS4_PARTS.values() for x in g.get(k, [])}
    rows |= {(o["pid"], tab, kind, o.get(kind, "")) for g in data["games"] for o in g.get("originals", [])
             for tab, kinds in o.get("show", {}).items() for kind in kinds}
    return files, data.get("built", ""), rows


def ticked_rows(games):
    """The same PS4 rows as published_files, from the list on this PC."""
    games = [g for g in games if is_ps4(g["id"])]
    return ({(g["id"], k, x["file"], typed_name(x), x.get("version", ""), x.get("target") or x.get("tier"))
             for g in games for k in PS4_PARTS.values() for x in g.get(k, []) if not x.get("hidden")}
            | {(g["id"], tab, kind, g.get("originals", {}).get(kind, "")) for g in games
               for tab, kinds in g.get("show", {}).items() for kind in kinds})


def make_thumbs(ids):
    try:
        from PIL import Image
    except ImportError:
        return
    THUMBS.mkdir(exist_ok=True)
    for gid in ids:
        src, dst = COVERS / f"{gid}.webp", THUMBS / f"{gid}.jpg"
        if src.exists() and (not dst.exists() or dst.stat().st_mtime < src.stat().st_mtime):
            try:
                im = Image.open(src).convert("RGB")
                im.thumbnail((256, 256))
                im.save(dst, "JPEG", quality=86)
            except Exception:
                pass


def main():
    cfg = load_config()
    data = load_games()
    vaults = load_json(PRIVATE / "vaults.json", {})
    titles = load_json(PRIVATE / "titles.json", {})
    groups = load_json(PRIVATE / "groups.json", {})
    compat = load_json(PRIVATE / "compat.json", {})
    pub, built, pub_rows = published_files(cfg.get("site_password", ""))
    _, dirty = git("status", "--porcelain", "--", "docs")
    _, ahead = git("rev-list", "--count", "origin/main..HEAD")
    make_thumbs([g["id"] for g in data["games"]])

    games = []
    for g in data["games"]:
        ps4 = is_ps4(g["id"])
        vault_of = {}
        for vid, _, group in vault_groups(g):
            v = vaults.get(vid)
            sig = hashlib.sha1("\n".join(x["viking"] for x in group).encode()).hexdigest()
            for x in group:
                vault_of[id(x)] = (v, bool(v) and v.get("sig") == sig)
        items = []
        for kind, part in (("build", "builds"), ("dlc", "dlc"), ("fix", "fixes"), ("test", "tests")):
            for x in g.get(part, []):
                local = x.get("local_path", "")
                on_disk = bool(local) and Path(local).exists()
                v, vault_ok = vault_of.get(id(x), (None, False))
                if ps4 and x.get("hidden"):
                    state = "hidden"
                elif ps4 and is_listing(x):
                    state = "listing"
                elif not x.get("viking"):
                    state = "new" if on_disk else "missing"
                elif not vault_ok:
                    state = "uploaded"
                elif pub is not None and (x["file"] not in pub or ps4 and pub[x["file"]]
                                          != (part, typed_name(x), reports_of(x["file"], compat))):
                    state = "ready"
                else:
                    state = "published"
                items.append({
                    "file": x["file"], "kind": kind, "tier": "Fix" if kind == "fix" else x.get("tier", ""),
                    "label": ps4_name(x) if ps4 else x.get("label", ""), "version": x.get("version", ""),
                    "size": x.get("size", 0), "added": x.get("added", ""),
                    "local_path": local, "on_disk": on_disk, "state": state,
                    "viking": x.get("viking", ""), "vault": v["url"] if (v and x.get("viking")) else "",
                })
        thumb = THUMBS / f"{g['id']}.jpg"
        games.append({
            "id": g["id"], "title": titles.get(g["id"], {}).get("title") or g["title"],
            "region": g.get("region", ""), "group": groups.get(g["id"], ""),
            "thumb": str(thumb) if thumb.exists() else "", "items": items,
        })
    # Taken off the list, but still on the site: that needs a publish too.
    listed = {x["file"] for g in data["games"] for x in all_items(g)}
    gone = [f for f in pub or {} if f not in listed] or pub is not None and pub_rows != ticked_rows(data["games"])
    out = {
        "config": {
            "password_set": len(cfg.get("site_password", "")) >= 8,
            "viking_set": bool(cfg.get("viking_user_hash", "").strip()),
            "linkvault_set": bool(cfg.get("linkvault_api_key", "").strip()),
            "backport_dirs": cfg.get("backport_dirs", []),
            "dlc_dirs": cfg.get("dlc_dirs", []),
            "test_dirs": cfg.get("test_dirs", []),
            "fix_dirs": cfg.get("fix_dirs", []),
            "ps4_dirs": cfg.get("ps4_dirs", []),
            "ps4_test_dirs": cfg.get("ps4_test_dirs", []),
        },
        "site": {
            "url": site_url(), "built": built, "readable": pub is not None,
            "unsaved_changes": bool(dirty.strip() or gone), "unpushed_commits": int(ahead.strip() or 0),
        },
        "games": games,
    }
    print(json.dumps(out, ensure_ascii=False))


if __name__ == "__main__":
    main()
