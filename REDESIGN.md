# Backport Archive redesign (branch `redesign`, local only)

## Audit: what exists today
- **Static site** in `docs/` (GitHub Pages): `index.html`, `app.js`, `style.css`, `covers/`.
- **Data**: `tools/build_site.py` encrypts one JSON list into `docs/data.enc.json`
  (PBKDF2-SHA256 + AES-GCM, password in `private/config.json`). The page decrypts it in
  the browser; "Remember" keeps the key on the device (same salt across builds).
- **Per game**: id, title, native title, region, publisher, cover / background flags,
  `builds[]` (file, tier, version, size, added, sha256, vault), `dlc[]`, `tests[]`,
  `details` (PS Store + HowLongToBeat), `versions[]` (other title IDs on the same card).
- **Firmware tiers in the data**: `FW 4.xx`, `FW 4.xx standalone`, `FW 5.xx+`, `PS5 Pro 9.xx+`.
- **Downloads**: LinkVault vault per title ID only (no direct host links).
- **Features to keep**: lock screen + Remember + Lock; search (title, native, ID, other IDs,
  genres, labels; accent / punctuation folding); firmware filter; link filter (auto-hidden);
  sort (A-Z, Z-A, newest, rating, size, ID); Random; `/` and Ctrl+F; deep links `#PPSA12345`;
  request / report / test-result forms (copy + Telegram / Discord); Ko-fi, Telegram, Discord;
  SHA-256 copy; trailers, screenshots, HowLongToBeat; Testing tab; DLC tab; version headings.
- **Not in the data**: firmware a build was actually tested on, the original game's firmware
  requirement, separate game updates. The new design must not invent these.

## Plan
1. **Design system** (`style.css` rewritten): navy / near-black surfaces, one blue accent,
   system UI type scale, 4 / 8 px spacing grid, 6 px corners, flat surfaces with borders,
   no glow. Firmware colours: FW4+ green, FW5+ amber, PRO violet, test grey.
2. **App shell**: left sidebar (brand, sections, request / report, archive stats, support
   links, Lock); top bar with search, sort, grid / list toggle. Sidebar becomes a drawer on
   tablets and phones.
3. **Hash router** (keeps old links): `#/` home, `#/library`, `#/recent`, `#/top`, `#/dlc`,
   `#/testing`, `#/tools`, `#/tools/<slug>`, `#/game/<ID>`; old `#PPSA12345` opens the game.
4. **Pages**: home (featured hero from real artwork, quick access, firmware chips, recently
   added, top rated, tools, library preview); library (filters: firmware, genre, content
   type; sort; grid and list); game page (store-style: artwork, facts, media, compatibility,
   downloads grouped by firmware, DLC, test builds, other title IDs, related games); DLC
   page; Testing page; Tools index and project pages.
5. **Compatibility, one wording everywhere**: target firmware (from the build tier), hardware
   (base PS5 / Pro), status (release / experimental test), tested firmware only from
   `private/compat.json` when filled in; otherwise "No test reports recorded".
6. **Tool pages**: `tools/fetch_projects.py` reads the public GitHub repos (description,
   latest release, release notes, downloads, README features and requirements) into
   `private/projects.json`; `build_site.py` adds it to the encrypted list.
7. **Test**: every route, filter, sort, view, deep link, form, download link and page on
   desktop, tablet and phone; then rebuild with the real password for review.
