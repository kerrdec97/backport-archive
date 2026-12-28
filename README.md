# Backport Archive

A private archive of PS5 and PS4 backports and DLC packs: a cover-art website on GitHub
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
- `test_dirs`: folders of test builds for the **Testing** tab (default `BACKPORT\backports\TESTING`).
- `ps4_dirs`, `ps4_test_dirs`: folders of PS4 backport ZIPs for the **PS4** (confirmed) and **PS4 backport tests** pages
  (default `BACKPORT\backports\PS4` and `BACKPORT\backports\PS4 TESTING`).
- `linkvault_api_key`: your LinkVault API key (link-vault.org > API).

## The uploader app (Windows)

`uploader\dist\Backport Archive Uploader 1.4.exe` does everything below with one button:

1. Drop new backport files, DLC packs or test builds on the window (or onto the EXE), or use the
   Add buttons. They are copied into your backports / WORKING DLC / TESTING folders.
   Non-ZIP files go in an `Uploader files` subfolder so loose notes stay out of the queue.
   Automatic sorting uses the title ID in the filename. For a PS4 file with any name, drop it on
   the selected game in Library. The selected game takes precedence over IDs in the filename.
2. They show under **Waiting to go online**. Untick any you want to keep back.
3. Press **Upload & publish**: find new files, covers, game details, upload to VikingFile,
   LinkVault vaults, build the site, publish to GitHub (and wait until the site shows it).
   **Stop** is safe: the next run carries on where it stopped.

**PS4 games:** on **Library**, pick a PS4 game (tick **PS4 only** to see just those) and press **Add or edit
links**. The window has the site's two PS4 tabs, **PS4 backport tests** and **PS4**, each with the same four rows:
**Base**, **Update**, **Backport**, **Update and backport**. Only ticked rows are on the site, and a game is on a tab
only when something is ticked there.

- To attach something, pick a row (or type any other name, for example "DLC test"), paste a VikingFile link, choose a
  file or drop one on the row, and press **Add**. A ticked row without a link says "Link coming soon" on the site.
- Under **PS4**, give the console and firmware it works on, or leave the firmware empty and the site says "Released"
  instead of "Confirmed". **Move to PS4** does the same for a link that is already under the tests.
- **Base** and **Update** show their version and a **Send test result** button. To attach any file, use
  a download row or type a new row name. Files are uploaded as supplied, without inspecting package or ZIP contents.
- Unticking a row with a link hides it and keeps the link. Each link gets its own LinkVault page.

Press **Upload & publish** when done.

**Library** shows every game with its LinkVault links (open or copy). **Settings** holds the
folders, Python, and the site password / VikingFile hash / LinkVault key (saved only in
`private\config.json`). The app runs the Python tools below, so Python with `cryptography` and
`Pillow` must be installed. Build it with `uploader\build.cmd` (VS 2022 + static Qt 6).

## Adding new backports by hand

```
python tools/scan_backports.py      # find new ZIPs and DLC folders
python tools/fetch_covers.py        # covers for new games
python tools/fetch_details.py       # trailer, ratings, time to beat for new games
python tools/upload_viking.py       # upload new files to VikingFile
python tools/linkvault_sync.py      # one LinkVault vault per PS5 game or PS4 link + copy to your hosts
python tools/build_site.py          # re-encrypt the list for the site
git add -A && git commit -m "Add new backports" && git push
```

`upload_viking.py` reuses files already in your VikingFile account (same name
and size) instead of uploading them twice. `linkvault_sync.py` makes one vault
per game from its VikingFile links, records it in `private/vaults.json`, and asks
LinkVault to copy the files to the hosts set in your LinkVault account. The site
shows only the vault, as a **LinkVault** button; VikingFile and the other hosts
are picked on the vault page. A file has no button until its game's vault exists.
Scripts that change `games.json` take turns (`private/games.lock`), so the
uploader can run while you scan new files.

Names the scanner understands:

- Backport: `FW 4xx PPSA28502 Pure Pool Pro (01.011.000) backport files.zip`
  (`FW 4xx`, `FW 4.xx standalone`, `FW 5xx +`, `PS5 PRO 9xx`)
- DLC folder: `The Chant (PPSA03618 01.005.000)`, packed into one ZIP per folder.
- Test build: a ZIP or a folder in `TESTING` whose name holds the title ID, e.g.
  `Phantom Blade Zero (PPSA34579 01.304.642) PRO PSSR fix V3`. A folder is packed into one ZIP.
  The text after `)` is the label; "PRO" in the name marks it as a PS5 Pro test.
  A `.txt` whose name has NOTES/TEST/README/HOW becomes the "what to test" notes, and a
  `STATUS.txt` (first line, e.g. `Works on Pro`) sets the status (default *Needs testers*).
- PS4 backport: `PS4 5.05 CUSA26605 The Pedestrian (01.01) backport files.zip`; 5.05 is the lowest PS4 firmware
  it is made for. Put it in `PS4 TESTING` until a tester confirms it, then run `confirm_test.py CUSA26605 --fw 5.05
  --console PS4 --date YYYY-MM-DD`, which moves it to `PS4`. A later test of the same game needs its own name (`... backport files V2.zip`);
  confirming it takes the `V2` off again. A text file whose name starts with the ZIP's name is
  its note. Confirming a test archives that note, because it was about testing.
  To list a game before anything is ready, run `ps4_entry.py add "<param.sfo>"`. Then tick its rows and add links in
  the uploader app (see **PS4 games** above), or with `ps4_entry.py tick` and `ps4_entry.py link`.
  When one is confirmed, run `confirm_test.py CUSA26605 --file "Update and backport" ...`; it keeps its name.
  A new ZIP in these folders fills the game's ticked **Backport** row when that has no link yet.

## Game details

`fetch_details.py` looks each title ID up on prosperopatches.com (store ID; PS4 games: orbispatches.com), the
PlayStation Store (official trailer, star rating, PEGI rating, genres, release
date, description, screenshots) and HowLongToBeat (hours to beat). Results are
kept in `private/details.json`. When prosperopatches has no cover, `fetch_covers.py`
uses the store's official art instead.

Hand-made fixes, all in `private/`:

- `store_overrides.json`: `{"PPSA26136": "UP6312-PPSA26136_00-..."}`, the store page to
  use when a game's own store ID is delisted or listed under another title ID.
- `titles.json`: `{"PPSA32310": {"title": "English name", "native": "original name"}}`,
  the name shown on the site (the original is shown under it and is searchable).
- `groups.json`: `{"PPSA05999": "PPSA03984"}`, shows a title ID inside another game's card
  (art books, soundtracks). Title IDs with the same name (other regions) join one card
  on their own; the European one gives the cover.

## Messages from people

The site's *Request a backport*, *Report an issue* and *Send test result* forms
build a message, copy it, and open Telegram (@deckerr977), or tell the person to
send it to `scottish_deckerr` on Discord. Nothing is sent from the site itself.

## Preview locally

```
python -m http.server 8765 --bind 127.0.0.1 --directory docs
```

Then open http://127.0.0.1:8765.

Covers come from prosperopatches.com (PS4 games: orbispatches.com) by title ID. For a game without one,
put a square image at `docs/covers/<ID>.webp` and run `build_site.py`.
