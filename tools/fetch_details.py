"""Fetch game details from real sources into private/details.json.

  python tools/fetch_details.py          games without details yet
  python tools/fetch_details.py --all    fetch again for every game
  python tools/fetch_details.py --retry  fetch again for games that got no store details or hours
  python tools/fetch_details.py PPSA28502 PPSA12544   just these games

Sources:
  prosperopatches.com  - the game's PlayStation Store content ID (by title ID; PS4: orbispatches.com)
  PlayStation Store    - official trailer, star rating, age rating (PEGI/ESRB...),
                         genres, release date, publisher, description, screenshots
  HowLongToBeat        - hours to beat (main story / main + extras / completionist)
build_site.py puts these into the encrypted list; the site shows them in each
game's panel. Nothing here changes games.json, so it can run beside the uploader.
"""
import difflib
import html
import json
import re
import sys
import time
import urllib.error
import urllib.request

from archive_common import PRIVATE, load_games, load_json, patches_site, save_json

DETAILS = PRIVATE / "details.json"
UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36"
LOCALES = {"EP": "en-gb", "UP": "en-us", "JP": "ja-jp", "HP": "en-hk", "KP": "ko-kr"}


def get(url, headers=None, data=None, timeout=30):
    req = urllib.request.Request(url, data=data, headers={"User-Agent": UA, **(headers or {})})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


# ---------- content ID ----------
def content_ids(gid: str):
    """Every store ID under this title ID, most likely base game first."""
    page = get(f"https://{patches_site(gid)}/{gid}").decode("utf-8", "replace")
    ids = re.findall(r"\b([A-Z]{2}\d{4}-" + gid + r"_00-[A-Z0-9]{16})\b", page)
    # The base game's ID is the one that appears most (add-ons each appear once or twice).
    return sorted(set(ids), key=lambda i: -ids.count(i))


NOT_ENGLISH = re.compile(r"[\u3040-\u30ff\u4e00-\u9fff\uac00-\ud7af]")  # Japanese, Chinese, Korean
GAME_KINDS = {"FULL_GAME", "PREMIUM_EDITION", "GAME_BUNDLE", "BUNDLE", None}


# ---------- PlayStation Store ----------
def walk(o):
    if isinstance(o, dict):
        yield o
        for v in o.values():
            yield from walk(v)
    elif isinstance(o, list):
        for v in o:
            yield from walk(v)


def store_details(cid: str, locale: str = ""):
    locale = locale or LOCALES.get(cid[:2], "en-us")
    url = f"https://store.playstation.com/{locale}/product/{cid}"
    req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept-Language": locale})
    with urllib.request.urlopen(req, timeout=30) as r:
        if "/error" in r.geturl():
            return {}
        page = r.read().decode("utf-8", "replace")
    blobs = []
    for b in re.findall(r'<script[^>]*type="application/json"[^>]*>(.*?)</script>', page, re.S):
        try:
            blobs.append(json.loads(b))
        except ValueError:
            pass
    d = {"store_url": url}
    videos, shots, genres = [], [], []
    for o in (x for b in blobs for x in walk(b)):
        tn = o.get("__typename")
        if tn == "StarRating" and "rating" not in d and o.get("totalRatingsCount"):
            d["rating"] = round(float(o.get("averageRating") or 0), 2)
            d["rating_count"] = int(o.get("totalRatingsCount") or 0)
        elif tn == "ProductContentRating" and o.get("authority") and "age_rating" not in d:
            d["age_rating"] = o.get("description") or o.get("name", "").replace("_", " ")
            d["age_rating_img"] = o.get("url") or ""
            desc = [x.get("description") for x in (o.get("descriptors") or []) if isinstance(x, dict) and x.get("description")]
            if desc:
                d["age_descriptors"] = desc[:6]
        elif tn == "Media" and o.get("url"):
            if o.get("type") == "VIDEO":
                videos.append((0 if o.get("role") == "TRAILER" else 1, o["url"]))
            elif o.get("role") == "SCREENSHOT":
                shots.append(o["url"])
        elif tn == "Product" and o.get("id") == cid:
            d["kind"] = o.get("storeDisplayClassification")
            for x in o.get("descriptions") or []:
                if x.get("type") == "LONG" and x.get("value"):
                    d["description"] = x["value"]
                elif x.get("type") == "SHORT" and x.get("value"):
                    d.setdefault("tagline", x["value"])
            if o.get("localizedGenres"):
                genres = [g["value"] for g in o["localizedGenres"] if g.get("value")]
            if o.get("releaseDate"):
                d["release"] = o["releaseDate"][:10]
            if o.get("publisherName"):
                d["publisher"] = o["publisherName"]
        elif "releaseDate" in o and "release" not in d and o.get("releaseDate") and o.get("id") in (cid, None):
            d["release"] = str(o["releaseDate"])[:10]
    if not genres:
        for o in (x for b in blobs for x in walk(b)):
            if o.get("localizedGenres"):
                genres = [g["value"] for g in o["localizedGenres"] if g.get("value")]
                break
    if genres:
        d["genres"] = list(dict.fromkeys(genres))[:4]
    if videos:
        d["trailer"] = sorted(videos)[0][1]
    if shots:
        d["screenshots"] = list(dict.fromkeys(shots))[:8]
    if "description" in d:
        text = re.sub(r"<br\s*/?>", "\n", d["description"])
        text = html.unescape(re.sub(r"<[^>]+>", "", text)).strip()
        d["description"] = text[:1400] + ("…" if len(text) > 1400 else "")
    return d


# ---------- HowLongToBeat ----------
_hltb_token = {"t": None, "at": 0}


def hltb_search(title: str):
    if not _hltb_token["t"] or time.time() - _hltb_token["at"] > 600:
        init = get(f"https://howlongtobeat.com/api/search/site/init?t={int(time.time() * 1000)}",
                   {"Referer": "https://howlongtobeat.com/"})
        _hltb_token.update(t=json.loads(init)["token"], at=time.time())
    clean = re.sub(r"[™®©]|\(.*?\)|-.*?(Edition|Version)\b.*$", " ", title, flags=re.IGNORECASE)
    terms = [w for w in re.split(r"[\s:]+", clean) if w]
    body = {"searchType": "games", "searchTerms": terms, "searchPage": 1, "size": 8,
            "searchOptions": {"games": {"userId": 0, "platform": "", "sortCategory": "popular", "rangeCategory": "main",
                                        "rangeTime": {"min": None, "max": None},
                                        "gameplay": {"perspective": "", "flow": "", "genre": "", "difficulty": ""},
                                        "rangeYear": {"min": "", "max": ""}, "modifier": ""},
                              "users": {"sortCategory": "postcount"}, "lists": {"sortCategory": "follows"},
                              "filter": "", "sort": 0, "randomizer": 0}, "useCache": True}
    r = json.loads(get("https://howlongtobeat.com/api/search/site", {
        "Content-Type": "application/json", "Referer": "https://howlongtobeat.com/",
        "Origin": "https://howlongtobeat.com", "x-auth-token": _hltb_token["t"]}, json.dumps(body).encode()))
    norm = lambda s: re.sub(r"[^a-z0-9]+", " ", s.lower()).strip()
    best, score = None, 0.0
    for g in r.get("data", []):
        s = difflib.SequenceMatcher(None, norm(clean), norm(g.get("game_name", ""))).ratio()
        if s > score:
            best, score = g, s
    if not best or score < 0.72:
        return None
    hours = lambda v: round((v or 0) / 3600, 1) or None
    out = {"hltb_id": best["game_id"], "hltb_name": best["game_name"], "hltb_match": round(score, 2),
           "hltb_main": hours(best.get("comp_main")), "hltb_plus": hours(best.get("comp_plus")),
           "hltb_100": hours(best.get("comp_100"))}
    if best.get("review_score"):
        out["hltb_score"] = best["review_score"]
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    redo = "--all" in sys.argv
    details = load_json(DETAILS, {})
    games = load_games()["games"]
    retry = "--retry" in sys.argv  # games that came back without store details or hours
    todo = [g for g in games if (g["id"] in args) or (not args and (redo or g["id"] not in details or (
        retry and not (details[g["id"]].get("rating") or details[g["id"]].get("description")) or (
            retry and not details[g["id"]].get("hltb_id")))))]
    op = PRIVATE / "store_overrides.json"
    overrides = json.load(open(op, encoding="utf-8")) if op.exists() else {}
    titles = load_json(PRIVATE / "titles.json", {})
    print(f"{len(todo)} games to fetch")
    for i, g in enumerate(todo, 1):
        d = {"fetched": time.strftime("%Y-%m-%d")}
        notes = []
        try:
            # private/store_overrides.json: store IDs matched by hand (by name in the store search)
            # for games whose own ID is delisted or listed under another title ID.
            fixed = overrides.get(g["id"])
            ids = [fixed] if fixed else content_ids(g["id"])
            if not ids:
                notes.append("no store ID")
            # The first ID can be delisted or an add-on: try the others until a game page answers.
            for cid in ids[:8]:
                s = {}
                # English first: the UK/US store also lists most Japanese and Asian releases in
                # English. The game's own store is the fallback.
                own = LOCALES.get(cid[:2], "en-us")
                order = list(dict.fromkeys(["en-gb", "en-us", own] if own.startswith("en") else ["en-gb", "en-us", "en-hk", own]))
                fallback = {}
                for loc in order:
                    try:
                        s = store_details(cid, loc)
                    except urllib.error.HTTPError:
                        s = {}
                    if s.get("rating") or s.get("description"):
                        if not NOT_ENGLISH.search((s.get("description") or "") + " ".join(s.get("genres") or [])):
                            break
                        fallback = fallback or s
                    s = {}
                s = s or fallback
                if (s.get("rating") or s.get("description")) and s.get("kind") in GAME_KINDS:
                    d["content_id"] = cid
                    d.update(s)
                    break
                time.sleep(0.5)
            else:
                if ids:
                    notes.append(f"no store page for {len(ids[:8])} IDs")
        except Exception as e:
            notes.append(f"store: {e}")
        time.sleep(0.8)
        try:
            try:
                h = hltb_search(titles.get(g["id"], {}).get("title") or g["title"])
            except urllib.error.HTTPError as e:
                if e.code != 403:
                    raise
                _hltb_token["t"] = None  # token expired: get a new one and try once more
                time.sleep(3)
                h = hltb_search(titles.get(g["id"], {}).get("title") or g["title"])
            if h:
                d.update(h)
            else:
                notes.append("no HLTB match")
        except Exception as e:
            notes.append(f"hltb: {e}")
        details[g["id"]] = d
        save_json(DETAILS, details)
        got = [k for k in ("trailer", "rating", "age_rating", "hltb_main", "genres") if d.get(k)]
        print(f"[{i}/{len(todo)}] {g['id']} {g['title']}: {', '.join(got) or 'nothing'}"
              + (f"  ({'; '.join(notes)})" if notes else ""))
        time.sleep(0.8)


if __name__ == "__main__":
    main()
