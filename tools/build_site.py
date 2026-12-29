"""Encrypt the archive list into docs/data.enc.json for the website.

  python tools/build_site.py

The password is "site_password" in private/config.json. Without it nobody can
read the game list or the download links: the page only shows a lock screen.
(Cover images in docs/covers are not encrypted.)
Change the password by editing config.json and running this again.
"""
import base64
import json
import re
import unicodedata
import os
import time

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.pbkdf2 import PBKDF2HMAC

from archive_common import (CONFIG_PATH, COVERS, DOCS, PRIVATE, PS4_PARTS, PS4_TABS, fail, load_config, load_games,
                            is_ps4, load_json, ps4_sorted, reports_of, save_json, typed_name, vault_groups)

ITERATIONS = 310_000
PUBLIC_BUILD_KEYS = ("file", "tier", "version", "size", "added", "added_at", "sha256", "vault", "tested", "pssr",
                     "notes", "label")  # notes, label: PS4
PUBLIC_DLC_KEYS = ("file", "version", "contents", "size", "added", "added_at", "sha256", "vault", "tested")
PUBLIC_TEST_KEYS = ("file", "version", "label", "target", "status", "notes", "contents", "size", "added", "added_at",
                    "sha256", "vault", "tested", "pssr")  # pssr: "yes" / "no", read from the build's own files
PUBLIC_FIX_KEYS = ("file", "version", "label", "status", "notes", "size", "added", "added_at", "sha256", "vault",
                   "tested")
PUBLIC_DETAIL_KEYS = ("store_url", "tagline", "description", "release", "publisher", "rating", "rating_count",
                      "age_rating", "age_rating_img", "age_descriptors", "genres", "trailer", "screenshots",
                      "hltb_id", "hltb_main", "hltb_plus", "hltb_100", "hltb_score")


def b64(b: bytes) -> str:
    return base64.b64encode(b).decode()


REGION_ORDER = ["Europe", "UK", "USA", "Asia", "Japan", "Korea", "All regions"]


def fold_title(s: str) -> str:
    s = unicodedata.normalize("NFKD", s)
    s = "".join(c for c in s if not unicodedata.combining(c))
    return re.sub(r"[^a-z0-9]+", " ", s.lower()).strip()


def group_versions(games, groups):
    """One card per game: title IDs with the same name (other regions), or joined by hand in
    private/groups.json ({"PPSA05999": "PPSA03984"}: member -> main ID), become one entry.
    The main one gives the cover and details: the hand-picked ID, else the European version."""
    by_id = {g["id"]: g for g in games}
    key = {}
    for g in games:
        key[g["id"]] = "id:" + groups[g["id"]] if groups.get(g["id"]) in by_id else (
            # The PS4 and PS5 versions of a game never share a card.
            ("t:ps4:" if is_ps4(g["id"]) else "t:") + fold_title(g["title"]))
    for main_id in set(groups.values()):
        if main_id in by_id:
            key[main_id] = "id:" + main_id
    buckets = {}
    for g in games:
        buckets.setdefault(key[g["id"]], []).append(g)
    out = []
    for k, members in buckets.items():
        def rank(g):
            if k == "id:" + g["id"]:
                return (0, 0, 0)
            reg = REGION_ORDER.index(g["region"]) if g["region"] in REGION_ORDER else len(REGION_ORDER)
            return (1, 0 if g["cover"] else 1, reg)
        members.sort(key=rank)
        main = dict(members[0])
        if not main["details"].get("description"):
            main["details"] = next((m["details"] for m in members if m["details"].get("description")), main["details"])
        main["versions"] = [{"id": m["id"], "region": m["region"],
                             "title": m["title"] if fold_title(m["title"]) != fold_title(main["title"]) else ""}
                            for m in members]
        for part in ("builds", "dlc", "fixes", "tests", "originals"):
            main[part] = [x for m in members for x in m[part]]
        main["notes"] = "\n".join(m["notes"] for m in members if m["notes"])
        out.append(main)
    return out


def main():
    cfg = load_config()
    # ARCHIVE_TEST_PASSWORD: local testing only; publish with the real password.
    pw = os.environ.get("ARCHIVE_TEST_PASSWORD") or cfg.get("site_password", "")
    if len(pw) < 8:
        fail('set "site_password" (8+ characters) in private/config.json first')
    data = load_games()
    vaults = load_json(PRIVATE / "vaults.json", {})
    details = load_json(PRIVATE / "details.json", {})
    # private/titles.json: English display names for games whose file name is in another
    # language or carries junk; the original name is kept as "native" (shown and searchable).
    titles = load_json(PRIVATE / "titles.json", {})
    # private/compat.json (optional): real test reports per file name, e.g.
    # {"FW 4xx PPSA28502 ... .zip": [{"fw": "9.60", "console": "PS5", "result": "Works", "date": "2026-12-17"}]}
    # The site only says a build was tested when a report is listed here.
    compat = load_json(PRIVATE / "compat.json", {})
    for g in data["games"]:
        for x in g["builds"] + g.get("dlc", []) + g.get("fixes", []) + g.get("tests", []):
            x["tested"] = reports_of(x["file"], compat)
    # Only the LinkVault link is published: the vault page lists VikingFile and the other hosts.
    for g in data["games"]:
        if is_ps4(g["id"]):  # only the rows that are ticked in the uploader app
            for part in PS4_PARTS.values():
                g[part] = [x | {"label": typed_name(x)} for x in ps4_sorted(g.get(part, [])) if not x.get("hidden")]
        for vid, _, items in vault_groups(g):
            for x in items:
                if vid in vaults and not x.get("vault"):
                    x["vault"] = vaults[vid]["url"]
    games = []
    for g in data["games"]:
        if is_ps4(g["id"]) and not (g["builds"] or g["tests"] or any(g.get("show", {}).values())):
            continue  # nothing is ticked yet
        def tag(rows, keys):
            return [dict({k: r.get(k, "") for k in keys}, pid=g["id"]) for r in rows]
        games.append({
            "id": g["id"], "title": titles.get(g["id"], {}).get("title") or g["title"],
            "native": titles.get(g["id"], {}).get("native", ""), "region": g.get("region", ""),
            "publisher": g.get("publisher", ""), "notes": g.get("notes", ""),
            # PS4: the firmware the untouched game asks for (its param.sfo), shown next to the backport's
            "original_fw": g.get("original_fw", "") if is_ps4(g["id"]) else "",
            "cover": (COVERS / f"{g['id']}.webp").exists(),
            "bg": (COVERS / f"{g['id']}_bg.webp").exists(),
            "builds": tag(g["builds"], PUBLIC_BUILD_KEYS),
            "dlc": tag(g.get("dlc", []), PUBLIC_DLC_KEYS),
            "fixes": tag(g.get("fixes", []), PUBLIC_FIX_KEYS),
            "originals": [dict({k: g.get("originals", {}).get(k, "") for k in ("base", "update")}, pid=g["id"],
                               show={t: g.get("show", {}).get(t, []) for t in PS4_TABS})]
                         if is_ps4(g["id"]) and any(g.get("show", {}).values()) else [],
            "tests": tag(g.get("tests", []), PUBLIC_TEST_KEYS),
            "details": {k: v for k, v in details.get(g["id"], {}).items() if k in PUBLIC_DETAIL_KEYS},
        })
    games = group_versions(games, load_json(PRIVATE / "groups.json", {}))
    # Tool / project pages (tools/fetch_projects.py); empty until that has run.
    projects = load_json(PRIVATE / "projects.json", {}).get("projects", [])
    payload = json.dumps({"built": time.strftime("%Y-%m-%d %H:%M"), "games": games, "projects": projects},
                         ensure_ascii=False, separators=(",", ":")).encode()
    # The salt stays the same between builds, so a device that ticked
    # "Remember" stays unlocked after updates (until the password changes).
    if not cfg.get("site_salt"):
        cfg["site_salt"] = b64(os.urandom(16))
        save_json(CONFIG_PATH, cfg)
    salt, iv = base64.b64decode(cfg["site_salt"]), os.urandom(12)
    key = PBKDF2HMAC(algorithm=hashes.SHA256(), length=32, salt=salt,
                     iterations=ITERATIONS).derive(pw.encode())
    items = [x for g in games for x in g["builds"] + g["dlc"] + g["fixes"] + g["tests"]]
    # Same list as the one already there (same password too)? Keep that file, so a run with
    # nothing new makes no change to publish.
    out = DOCS / "data.enc.json"
    old = load_json(out, {})
    try:
        if old.get("salt") == b64(salt) and old.get("iter") == ITERATIONS:
            prev = json.loads(AESGCM(key).decrypt(base64.b64decode(old["iv"]), base64.b64decode(old["data"]), None))
            new = json.loads(payload)
            if prev.get("games") == new["games"] and prev.get("projects", []) == new["projects"]:
                print(f"The site list is unchanged ({len(games)} games, {len(items)} files); nothing to rebuild.")
                return
    except Exception:
        pass  # different password or an old format: write a new file
    ct = AESGCM(key).encrypt(iv, payload, None)
    save_json(out, {"v": 1, "kdf": "PBKDF2-SHA256", "iter": ITERATIONS,
                    "salt": b64(salt), "iv": b64(iv), "data": b64(ct)})
    linked = sum(1 for x in items if x["vault"])
    print(f"Wrote docs/data.enc.json: {len(games)} games, {len(items)} files "
          f"({sum(len(g['dlc']) for g in games)} DLC packs), {linked} with download links.")


if __name__ == "__main__":
    main()
