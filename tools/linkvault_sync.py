"""Put every game's VikingFile links into LinkVault: one vault per PS5 game, one per PS4 link.

  python tools/linkvault_sync.py           create/update vaults, then start re-upload to your hosts
  python tools/linkvault_sync.py --status  show which hosts each vault is still missing
  python tools/linkvault_sync.py --limit 1 only the first game (for a test)

Needs "linkvault_api_key" in private/config.json (link-vault.org > API).
Vaults are recorded in private/vaults.json (game ID -> slug, URL), so a game
already in a vault is only updated when its links change. build_site.py
reads that file and shows the vault as each game's "Mirrors" button.
Re-upload copies the files to the target hosts set in your LinkVault account.
"""
import hashlib
import json
import sys
import time
import urllib.error
import urllib.request

from archive_common import PRIVATE, fail, load_config, load_games, load_json, save_json, vault_groups

API = "https://link-vault.org"
VAULTS = PRIVATE / "vaults.json"
REUPLOAD_GAP = 6.5  # LinkVault allows 10 re-upload starts a minute


def call(method, path, key, body=None):
    data = json.dumps(body).encode() if body is not None else None
    for attempt in range(6):
        req = urllib.request.Request(API + path, data=data, method=method, headers={
            "X-API-Key": key, "Content-Type": "application/json", "User-Agent": "backport-archive/1.0"})
        try:
            with urllib.request.urlopen(req, timeout=60) as r:
                return r.status, json.loads(r.read() or b"{}")
        except urllib.error.HTTPError as e:
            try:
                payload = json.loads(e.read() or b"{}")
            except ValueError:
                payload = {}
            if e.code == 429 or e.code >= 500:
                wait = int(e.headers.get("Retry-After") or 10 * (attempt + 1))
                print(f"    LinkVault {e.code}, waiting {wait}s...")
                time.sleep(wait)
                continue
            return e.code, payload
        except urllib.error.URLError as e:
            print(f"    network error ({e.reason}), retrying...")
            time.sleep(10 * (attempt + 1))
    return 0, {"error": "gave up after retries"}


def find_slug(obj):
    if isinstance(obj, dict):
        if isinstance(obj.get("slug"), str):
            return obj["slug"]
        for v in obj.values():
            s = find_slug(v)
            if s:
                return s
    return None


def status(key, vaults):
    for gid, v in vaults.items():
        code, r = call("GET", f"/api/container/{v['slug']}/missing-hosts", key)
        print(f"{gid} {v['title']}: {json.dumps(r) if code == 200 else f'error {code} {r}'}")


def main():
    cfg = load_config()
    key = cfg.get("linkvault_api_key", "").strip()
    if not key:
        fail('put your LinkVault API key in "linkvault_api_key" in private/config.json')
    vaults = load_json(VAULTS, {})
    if "--status" in sys.argv:
        return status(key, vaults)
    limit = int(sys.argv[sys.argv.index("--limit") + 1]) if "--limit" in sys.argv else None
    data = load_games()
    titles = load_json(PRIVATE / "titles.json", {})  # same display names as the site
    done = 0
    last_reupload = 0.0
    for g, vid, name, items in [(g, *v) for g in data["games"] for v in vault_groups(g)]:
        links = [x["viking"] for x in items]
        sig = hashlib.sha1("\n".join(links).encode()).hexdigest()
        have = vaults.get(vid)
        shown = titles.get(g["id"], {}).get("title") or g["title"]
        title = f"{shown}{' - ' + name if name else ''} ({g['id']})"[:150]
        if have and have.get("sig") == sig and have.get("title") == title:
            continue
        links_changed = not have or have.get("sig") != sig
        if limit is not None and done >= limit:
            break
        body = {"title": title, "rawLinks": "\n".join(links)}
        if not links_changed:
            # Rename only: send the vault's own link list back unchanged.
            code, cur = call("GET", f"/api/container/{have['slug']}", key)
            if code != 200 or not isinstance(cur, dict) or "rawLinks" not in cur:
                print(f"{g['id']}: could not read the vault to rename it ({code})")
                continue
            body["rawLinks"] = cur["rawLinks"]
        if have:
            code, r = call("PUT", f"/api/container/{have['slug']}", key, body)
            slug = have["slug"]
        else:
            code, r = call("POST", "/api/container", key, body)
            slug = find_slug(r)
        if code != 200 or not slug:
            print(f"{g['id']} {g['title']}: FAILED ({code}) {r}")
            continue
        vaults[vid] = {"slug": slug, "url": f"{API}/c/{slug}", "title": title, "sig": sig,
                           "links": len(links), "updated": time.strftime("%Y-%m-%d %H:%M")}
        save_json(VAULTS, vaults)
        print(f"{g['id']} {g['title']}: {'updated' if have else 'created'} {API}/c/{slug} ({len(links)} links)")
        done += 1
        if not links_changed:
            continue  # only the name changed: the copies already exist
        # Ask LinkVault to copy the files to the other hosts.
        gap = REUPLOAD_GAP - (time.time() - last_reupload)
        if gap > 0:
            time.sleep(gap)
        code, r = call("POST", "/api/v1/reupload", key, {"slug": slug})
        last_reupload = time.time()
        if code not in (200, 409):
            print(f"    re-upload not started ({code}): {r}")
    print(f"\n{done} vaults created or updated. {len(vaults)} vaults in private/vaults.json.")


if __name__ == "__main__":
    main()
