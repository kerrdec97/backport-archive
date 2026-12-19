# Backport Archive

A private archive of PS5 backports and DLC packs: a cover-art website on GitHub
Pages and a few Python scripts that keep it up to date.

The game list and every download link are **encrypted** with your password
(AES-256-GCM, key from PBKDF2-SHA256). The site is public on the web, but
without the password a visitor only sees the lock screen. The cover images in
`docs/covers` are not encrypted.

## Folders

| Folder | What | On GitHub? |
|---|---|---|
| `docs/` | The website (GitHub Pages serves this folder) | yes |
| `docs/covers/` | Cover art, `<ID>.webp` + `<ID>_bg.webp` | yes |
| `docs/data.enc.json` | The encrypted game list | yes |
| `tools/` | The scripts below | yes |
| `private/` | `config.json` (password, VikingFile hash), `games.json` (plain list), `dlc_zips/` | **never** (git-ignored) |

## Settings: `private/config.json`

- `site_password`: the website password (8+ characters).
- `viking_user_hash`: your VikingFile user hash, so uploads go into your account.
- `viking_folder`: the VikingFile folder the uploads go into.
- `backport_dirs`: folders whose top-level backport ZIPs are archived.
- `dlc_dirs`: folders whose sub-folders (`Title (PPSA12345 01.000.000)`) become DLC packs.

## Adding new backports

```
python tools/scan_backports.py      # find new ZIPs and DLC folders
python tools/fetch_covers.py        # covers for new games
python tools/upload_viking.py       # upload new files to VikingFile
python tools/build_site.py          # re-encrypt the list for the site
git add -A && git commit -m "Add new backports" && git push
```

`upload_viking.py` also writes `private/linkvault_paste.txt` with every
VikingFile link, ready to paste into LinkVault. Put each LinkVault link into
the `vault` field of its file in `private/games.json`; the site shows it as the
main **Mirrors** button, with VikingFile as the fallback.

Names the scanner understands:

- Backport: `FW 4xx PPSA28502 Pure Pool Pro (01.011.000) backport files.zip`
  (`FW 4xx`, `FW 4.xx standalone`, `FW 5xx +`, `PS5 PRO 9xx`)
- DLC folder: `The Chant (PPSA03618 01.005.000)`, packed into one ZIP per folder.

## Preview locally

```
python -m http.server 8765 --bind 127.0.0.1 --directory docs
```

Then open http://127.0.0.1:8765.

Covers come from prosperopatches.com by title ID. For a game without one,
put a square image at `docs/covers/<ID>.webp` and run `build_site.py`.
