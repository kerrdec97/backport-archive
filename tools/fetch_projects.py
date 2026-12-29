"""Collect the tool / project pages for the site from GitHub into private/projects.json.

  python tools/fetch_projects.py

For each public repository in PROJECTS: description, latest releases (notes, downloads),
the README's features and requirements sections, and its first screenshot. Uses the gh CLI
(already signed in) so private-network rate limits do not apply. Projects without a public
repository can be described by hand in LOCAL. build_site.py puts the result in
the encrypted list.
"""
import base64
import json
import re
import subprocess
import sys
import time

from archive_common import PRIVATE, save_json

OWNER = "kerrdec97"
# slug, repo, category, short name. Order = order on the Tools page.
# Only finished, public projects go on the site. Add more here later; private or unfinished tools stay off.
PROJECTS = [
    ("backport-gui", "PS5-Backport-GUI", "Backporting", "PS5 Backport GUI"),
    ("exfat-builder", "ps5-exfat-builder", "Images & packages", "exFAT Image Builder"),
    ("date-time-sync", "ps5-date-time-sync", "Payloads", "PS5 Time & Date Sync"),
    ("gta6-save-transfer", "gta6-save-transfer", "Payloads", "GTA VI Save Transfer"),
]
# One-line summaries for the cards, written from each project's own README.
SUMMARY = {
    "backport-gui": "Backports PS5 games to older firmware: scans your game folders, applies only fixes confirmed on "
                    "hardware and verifies every build before it is written.",
    "exfat-builder": "Builds exFAT, FFPKG, PFS and installable FPKG images from PS5 game dumps, with the built-in "
                     "backport engine, DLC packages, image tools and a PS5 FTP manager.",
    "date-time-sync": "Standalone PS5 payload that restores the console's date and time from public NTP servers.",
    "gta6-save-transfer": "PS5 payload that copies your GTA VI save data from PPSA38500 into your PPSA01547 save, "
                          "with a backup first.",
}
FEATURE_HEADS = ("features", "what it does", "about")
REQ_HEADS = ("requirements", "before you start")

# Projects with no public repository, described by hand: {slug: {...}}. Only finished, public tools.
LOCAL = {}


def gh(path):
    out = subprocess.run(["gh", "api", path], capture_output=True, text=True, encoding="utf-8")
    if out.returncode:
        raise RuntimeError(out.stderr.strip()[:200])
    return json.loads(out.stdout)


def sections(md):
    """README split into (heading, level, body) by ## / ### headings. Emoji are dropped from headings."""
    parts, head, level, buf = [], "", 1, []
    for line in md.splitlines():
        m = re.match(r"^(#{1,3})\s+(.*)", line)
        if m:
            parts.append((head, level, "\n".join(buf).strip()))
            head = re.sub(r"[^\w\s&'’().,:/+-]", "", m.group(2)).strip()
            level, buf = len(m.group(1)), []
        else:
            buf.append(line)
    parts.append((head, level, "\n".join(buf).strip()))
    return parts


def clean_md(md, repo, branch):
    """HTML images become markdown images with absolute URLs; other HTML tags are dropped."""
    raw = f"https://raw.githubusercontent.com/{OWNER}/{repo}/{branch}/"

    def absolute(u):
        return u if re.match(r"https?://", u) else raw + u.lstrip("./")

    md = re.sub(r'<img[^>]*?src="([^"]+)"[^>]*?(?:alt="([^"]*)")?[^>]*>',
                lambda m: f"![{m.group(2) or ''}]({absolute(m.group(1))})", md)
    md = re.sub(r"!\[([^\]]*)\]\((?!https?://)([^)]+)\)", lambda m: f"![{m.group(1)}]({absolute(m.group(2))})", md)
    md = re.sub(r"\]\((?!https?://|#)([^)]+)\)", lambda m: f"]({f'https://github.com/{OWNER}/{repo}/blob/{branch}/'}{m.group(1).lstrip('./')})", md)
    md = re.sub(r"</?(p|div|br|center|details|summary|sub|sup|a)[^>]*>", "", md)
    return re.sub(r"\n{3,}", "\n\n", md).strip()


def pick(parts, heads):
    """The first section whose heading matches, trying the headings in order of preference."""
    for h in heads:
        for head, level, body in parts:
            if (head.lower().startswith(h) or h in head.lower()) and body:
                return body
    return ""


def platforms(names):
    s = " ".join(names).lower()
    out = []
    if re.search(r"\.exe|win(64|dows)", s):
        out.append("Windows")
    if "linux" in s or "appimage" in s:
        out.append("Linux")
    if "macos" in s:
        out.append("macOS")
    if ".elf" in s:
        out.append("PS5 payload")
    return out


def fetch(slug, repo, category, name):
    if not repo:
        d = dict(LOCAL[slug])
        d["description"] = SUMMARY.get(slug) or d["description"]
        d.update(slug=slug, name=name, category=category, repo="", url="", releases=[], downloads=[], released="",
                 intro=d["description"], issues="", docs="", stars=0, licence="", updated="", image="", screenshots=[])
        return d
    info = gh(f"repos/{OWNER}/{repo}")
    branch = info.get("default_branch") or "main"
    try:
        readme = base64.b64decode(gh(f"repos/{OWNER}/{repo}/readme")["content"]).decode("utf-8", "replace")
    except Exception:
        readme = ""
    readme = clean_md(readme, repo, branch)
    parts = sections(readme)
    # The signed-in gh also lists unpublished drafts, and GitHub's order is by commit date: neither may decide the version.
    rels = [r for r in gh(f"repos/{OWNER}/{repo}/releases?per_page=30") if not r.get("draft")]
    rels = sorted(rels, key=lambda r: r.get("published_at") or "", reverse=True)[:6]
    releases = [{"tag": r["tag_name"], "name": r.get("name") or r["tag_name"], "date": (r.get("published_at") or "")[:10],
                 "prerelease": r.get("prerelease", False), "url": r["html_url"],
                 "notes_md": clean_md(r.get("body") or "", repo, branch)[:6000]} for r in rels]
    latest = next((r for r in rels if not r.get("prerelease")), rels[0] if rels else None)
    downloads = [{"name": a["name"], "size": a["size"], "url": a["browser_download_url"]}
                 for a in (latest or {}).get("assets", [])]
    images = re.findall(r"!\[[^\]]*\]\((https://[^)\s]+\.(?:png|jpe?g|webp|gif))\)", readme, re.I)
    intro = next((b for h, lv, b in parts if b and not b.startswith(("|", "!", "<", "#", "-", "*", ">", "[!["))), "")
    intro = re.sub(r"\s+", " ", re.sub(r"[*_`]|\[([^\]]*)\]\([^)]*\)", r"\1", intro.split("\n\n")[0])).strip()
    return {
        "slug": slug, "name": name, "category": category, "repo": repo, "url": info["html_url"],
        "description": SUMMARY.get(slug) or info.get("description") or intro[:300],
        # The README's first paragraph, unless that is an install step rather than a description.
        "intro": SUMMARY.get(slug, "") if re.match(r"(\d+\.|download|run |install|html)", intro, re.I) or not intro else intro[:600],
        "version": (latest or {}).get("tag_name", "").replace("testing-", ""),
        "released": ((latest or {}).get("published_at") or "")[:10],
        "status": "Testing beta" if "test" in (latest or {}).get("tag_name", "") else "Released",
        "issues": info["html_url"] + "/issues" if info.get("has_issues") else "",
        "docs": info["html_url"] + "#readme",
        "stars": info.get("stargazers_count", 0),
        "licence": (info.get("license") or {}).get("spdx_id") or "",
        "updated": (info.get("pushed_at") or "")[:10],
        "platforms": platforms([a["name"] for a in (latest or {}).get("assets", [])]),
        "features_md": pick(parts, FEATURE_HEADS)[:9000],
        "requirements_md": pick(parts, REQ_HEADS)[:3000],
        "image": images[0] if images else "",
        "screenshots": images[:6],
        "releases": releases,
        "downloads": downloads,
    }


def main():
    out = []
    for slug, repo, category, name in PROJECTS:
        try:
            p = fetch(slug, repo, category, name)
            out.append(p)
            print(f"[{len(out)}/{len(PROJECTS)}] {name}: {p.get('version') or '-'}, {len(p['releases'])} releases, "
                  f"{len(p['downloads'])} downloads")
        except Exception as e:
            print(f"{name}: skipped ({e})")
        time.sleep(0.3)
    save_json(PRIVATE / "projects.json", {"fetched": time.strftime("%Y-%m-%d %H:%M"), "projects": out})
    print(f"Saved private/projects.json: {len(out)} projects.")


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
