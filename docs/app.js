"use strict";
/* Backport Archive: one-page app over the encrypted archive list.
   Routes (hash): #/  #/library?q=&fw=&genre=&type=&sort=&view=  #/recent  #/top  #/dlc  #/testing
   #/ps4  #/ps4-tests  #/tools  #/tools/<slug>  #/game/<ID>. Old links (#PPSA12345) open the game page.
   PS4 games (CUSA IDs) live in state.ps4; state.games is PS5 only, so PS5 pages and counts never mix them in. */
(() => {
  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => [...el.querySelectorAll(s)];
  const KEY_STORE = "bpa.key.v1";
  const VIEW_STORE = "bpa.view.v1";
  const NEWS_STORE = "bpa.news.attachments";
  const TELEGRAM = "https://t.me/deckerr977";
  const INBOX = "https://backport-inbox.kerrdec97.workers.dev";
  const TURNSTILE_SITEKEY = "0x4AAAAAAG4ec4ElqkbJV3ab";
  const DISCORD = "scottish_deckerr";
  const KOFI = "https://ko-fi.com/deckerr97";
  const GUI_ISSUE = "https://github.com/kerrdec97/PS5-Backport-GUI/issues/new?template=bug_report.yml";
  const SUPPORT_TEXT = "Every backport here takes hours to make: finding the fix, building it and testing it, and I share them all for free. If they've helped you and you're able to, a tip on Ko-fi helps me keep it going. Thank you either way.";

  const state = { games: [], ps4: [], projects: [], built: "", byId: new Map() };

  // ---------- helpers ----------
  const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  const b64 = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));
  const toB64 = (buf) => btoa(String.fromCharCode(...new Uint8Array(buf)));
  const safeUrl = (u) => (/^https:\/\//i.test(u || "") ? u : "");
  const icon = (name, cls = "ic") => `<svg class="${cls}" aria-hidden="true"><use href="#i-${name}"/></svg>`;
  const plural = (n, one, many = one + "s") => `${n} ${n === 1 ? one : many}`;
  function size(n) {
    if (!n) return "—";
    const u = ["B", "KB", "MB", "GB", "TB"]; let i = 0;
    while (n >= 1000 && i < u.length - 1) { n /= 1024; i++; }
    return (i < 2 ? n.toFixed(0) : n.toFixed(1)) + " " + u[i];
  }
  // Search ignores case, accents and ™/®/punctuation: "yotei" finds "Ghost of Yōtei".
  const fold = (s) => String(s || "").normalize("NFKD").replace(/[\u0300-\u036f]/g, "").replace(/[’'`™®©]/g, "").replace(/[:;,.!?_/-]/g, " ").replace(/\s+/g, " ").toLowerCase();
  function hue(str) { let h = 0; for (const c of str) h = (h * 31 + c.charCodeAt(0)) % 360; return h; }
  function placeholder(title, id) {
    const initials = String(title).replace(/[^\p{L}\p{N} ]/gu, "").split(/\s+/).filter(Boolean).slice(0, 2).map((w) => [...w][0]).join("").toUpperCase() || "?";
    const h = hue(id || title);
    return `<div class="placeholder" style="background:linear-gradient(135deg,hsl(${h} 40% 26%),hsl(${(h + 40) % 360} 45% 14%))">${esc(initials)}</div>`;
  }
  const coverImg = (g, eager) => (g.cover ? `<img src="covers/${esc(g.id)}.webp" alt="" ${eager ? "" : 'loading="lazy"'} decoding="async">` : placeholder(g.title, g.id));
  const artImg = (g, eager) => (g.bg ? `<img src="covers/${esc(g.id)}_bg.webp" alt="" ${eager ? "" : 'loading="lazy"'} decoding="async">` : coverImg(g, eager));
  function toast(msg, ms = 2400) {
    const t = $("#toast"); t.textContent = msg; t.hidden = false;
    clearTimeout(toast.t); toast.t = setTimeout(() => (t.hidden = true), ms);
  }
  async function copy(text) {
    try { await navigator.clipboard.writeText(text); return true; }
    catch {
      const ta = document.createElement("textarea"); ta.value = text; document.body.appendChild(ta); ta.select();
      const ok = document.execCommand("copy"); ta.remove(); return ok;
    }
  }
  const when = (x) => x.added_at || x.added || "";
  const MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
  const shortDate = (s) => { const m = String(s || "").match(/^(\d{4})-(\d{2})-(\d{2})/); return m ? `${+m[3]} ${MONTHS[+m[2] - 1]} ${m[1]}` : ""; };
  const newestOf = (items) => items.reduce((a, b) => (when(b) > when(a) ? b : a), items[0]);
  const linked = (x) => !!safeUrl(x.vault);

  // ---------- firmware: one vocabulary for the whole site ----------
  // The build tier says which firmware a build is made for (its target). It does not say it was tested:
  // test reports come only from x.tested (private/compat.json).
  const TIERS = {
    fw4: { badge: "FW 4.xx+", name: "FW 4.xx+", target: "Firmware 4.xx and above", cls: "fw4",
      blurb: "Built for firmware 4.xx and every firmware above it, on PS5 and PS5 Pro." },
    fw5: { badge: "FW 5.xx+", name: "FW 5.xx+", target: "Firmware 5.xx and above", cls: "fw5",
      blurb: "Built for firmware 5.xx and every firmware above it, on PS5 and PS5 Pro." },
    pro: { badge: "PRO 9.xx+", name: "PS5 Pro 9.xx+", target: "PS5 Pro on firmware 9.xx and above", cls: "pro",
      blurb: "Keeps PS5 Pro features such as PSSR. Pro owners on 9.xx or above should use this build." },
  };
  // PS4 tiers carry their own firmware ("PS4 5.05+"), so the tier text is its own key.
  const tierKey = (t) => (/^PS4 /i.test(t) ? t : /pro/i.test(t) ? "pro" : /5/.test(t) ? "fw5" : "fw4");
  const tierInfo = (key) => TIERS[key] || { badge: key, name: key, target: `PS4 firmware ${key.replace(/^PS4 |\+$/g, "")} and above`, cls: "ps4" };
  const ps4Fw = (t) => (/^PS4 /i.test(t) ? parseFloat(t.slice(4)) : 0); // lowest firmware first
  const isStandalone = (t) => /standalone/i.test(t || "");
  const fwBadge = (key, extra = "") => `<span class="badge ${tierInfo(key).cls}" title="${esc(tierInfo(key).target)}">${esc(tierInfo(key).badge)}${extra}</span>`;
  function hardware(key, g) {
    if (g.ps4) return "Made for PS4 and PS4 Pro; for PS5, see the test reports";
    if (key === "pro") return "PS5 Pro only";
    return g.hasPro ? "PS5 (Pro owners: use the PRO 9.xx+ build)" : "PS5 and PS5 Pro";
  }
  const statusClass = (s) => (/work|confirm|pass|ok/i.test(s) && !/not|n't/i.test(s) ? "ok" : /fail|not|broken|n't/i.test(s) ? "bad" : /need|test|wait|pending/i.test(s) ? "need" : "info");
  function testedText(x) {
    const t = x.tested || [];
    if (!t.length) return `<span class="soft">No test reports recorded</span>`;
    return t.map((r) => `<span class="badge plain">${esc([r.fw, r.console].filter(Boolean).join(" · "))}${r.result ? " — " + esc(r.result) : ""}</span>`).join("");
  }

  // ---------- unlock ----------
  async function loadBlob() {
    const r = await fetch("data.enc.json", { cache: "no-store" });
    if (!r.ok) throw new Error("The archive list is not published yet.");
    return r.json();
  }
  async function deriveKey(pw, blob, extractable) {
    const base = await crypto.subtle.importKey("raw", new TextEncoder().encode(pw), "PBKDF2", false, ["deriveKey"]);
    return crypto.subtle.deriveKey({ name: "PBKDF2", hash: "SHA-256", salt: b64(blob.salt), iterations: blob.iter },
      base, { name: "AES-GCM", length: 256 }, extractable, ["decrypt"]);
  }
  async function decrypt(key, blob) {
    const plain = await crypto.subtle.decrypt({ name: "AES-GCM", iv: b64(blob.iv) }, key, b64(blob.data));
    return JSON.parse(new TextDecoder().decode(plain));
  }
  async function tryRemembered(blob) {
    try {
      const saved = JSON.parse(localStorage.getItem(KEY_STORE) || "null");
      if (!saved || saved.salt !== blob.salt) return null;
      const key = await crypto.subtle.importKey("raw", b64(saved.key), "AES-GCM", false, ["decrypt"]);
      return await decrypt(key, blob);
    } catch { return null; }
  }
  async function boot() {
    let blob;
    try { blob = await loadBlob(); } catch (e) { $("#lock-err").textContent = e.message; return; }
    const data = await tryRemembered(blob);
    if (data) return open(data);
    $("#pw").focus();
    $("#lock-form").addEventListener("submit", async (ev) => {
      ev.preventDefault();
      const btn = $("#unlock-btn"); btn.disabled = true; btn.textContent = "Unlocking…";
      const remember = $("#remember").checked;
      try {
        const key = await deriveKey($("#pw").value, blob, remember);
        const data = await decrypt(key, blob);
        if (remember) localStorage.setItem(KEY_STORE, JSON.stringify({ salt: blob.salt, key: toB64(await crypto.subtle.exportKey("raw", key)) }));
        open(data);
      } catch {
        $("#lock-err").textContent = "Wrong password.";
        const card = $("#lock-form"); card.classList.remove("shake"); void card.offsetWidth; card.classList.add("shake");
        $("#pw").select();
      } finally { btn.disabled = false; btn.textContent = "Unlock"; }
    });
  }

  // ---------- data ----------
  const GENRE_MERGE = { "Simulator": "Simulation", "シミュレーション": "Simulation", "アドベンチャー": "Adventure" };
  function open(data) {
    const all = data.games.map((g) => {
      g.originals = (g.originals || []).map((o) => ({ ...o, show: { tests: [], ps4: [], ...o.show } })); g.builds = g.builds || []; g.tests = g.tests || []; g.dlc = g.dlc || []; g.fixes = g.fixes || []; g.details = g.details || {};
      g.versions = g.versions && g.versions.length ? g.versions : [{ id: g.id, region: g.region, title: "" }];
      const items = [...g.builds, ...g.dlc, ...g.fixes, ...g.tests];
      const genres = [...new Set((g.details.genres || []).map((x) => GENRE_MERGE[x] || x))];
      const ps4 = /^CUSA/i.test(g.id);
      // PS4: the lowest firmware any of its links runs on (the backport's), shown beside the original game's own firmware
      const ps4Low = [...g.builds.map((b) => b.tier), ...g.tests.map((t) => t.target)].filter((t) => /^PS4 /i.test(t || "")).sort((a, b) => ps4Fw(a) - ps4Fw(b))[0];
      return {
        ...g, genres, ps4,
        original: ps4 && g.original_fw ? `PS4 ${g.original_fw}+` : "",
        hasBackport: ps4 && [...g.builds, ...g.tests].some((x) => /backport/i.test(x.label || "")),
        tiers: ps4 ? (ps4Low ? [ps4Low] : [])
          : [...new Set(g.builds.map((b) => tierKey(b.tier)))].sort((a, b) => Object.keys(TIERS).indexOf(a) - Object.keys(TIERS).indexOf(b) || ps4Fw(a) - ps4Fw(b)),
        hasPro: g.builds.some((b) => tierKey(b.tier) === "pro"),
        hasPssr: g.builds.some((b) => b.pssr === "yes"),
        _items: items,
        _search: fold([g.title, g.native, g.publisher, g.details.publisher, ...g.versions.map((v) => v.id + " " + v.title),
          genres.join(" "), items.map((x) => [x.version, x.label, x.file].join(" ")).join(" ")].join(" ")),
        _size: items.reduce((a, b) => a + (b.size || 0), 0),
        _version: g.builds.map((b) => b.version).filter(Boolean).sort().pop() || items.map((b) => b.version).filter(Boolean).sort().pop() || g.originals.map((o) => o.update || o.base).sort().pop() || "",
        _newest: items.length ? when(newestOf(items)) : "",
      };
    });
    state.games = all.filter((g) => !g.ps4);
    state.ps4 = all.filter((g) => g.ps4);
    state.byId = new Map();
    for (const g of all) for (const v of g.versions) state.byId.set(v.id, g);
    state.projects = data.projects || [];
    state.built = data.built;
    $("#lock").hidden = true; $("#app").hidden = false;
    $("#pw").value = "";
    fillShell();
    wire();
    if (/^#(PPSA|CUSA)\d{5}$/i.test(location.hash)) history.replaceState(null, "", "#/game/" + location.hash.slice(1).toUpperCase());
    route();
  }
  const gameOf = (id) => state.byId.get(String(id || "").toUpperCase());
  const testRows = (games = state.games) => games.flatMap((g) => g.tests.map((x, i) => ({ g, x, i }))).sort((a, b) => when(b.x).localeCompare(when(a.x)));
  const pssrBadge = (text) => `<span class="badge pro" title="This game uses PSSR, the PS5 Pro's AI upscaler">${text}</span>`;
  const testBadge = (x) => `<span class="badge hot">${/pro/i.test(x.target) ? "PS5 PRO TEST" : "NEEDS TESTING"}</span>${x.pssr === "yes" ? pssrBadge("USES PSSR") : ""}`;
  const testActions = ({ g, x, i }) => `${linked(x) ? `<a class="btn btn-hot btn-sm" href="${esc(x.vault)}" target="_blank" rel="noopener noreferrer">${icon("download")}Download</a>` : `<span class="not-up">Link coming soon</span>`}
    <button class="btn btn-sm" data-test-result="${esc(g.id)}:${i}">Send test result</button>`;
  // Each PS4 tab shows the rows ticked for it in the uploader app: Base, Update, Backport, Update and backport, then
  // links with other names. Base and Update are what people own already: they have no download, only a button to say
  // how the untouched game runs. part: "tests" = PS4 backport tests, "builds" = PS4, "" = either (the game page).
  const linkName = (g, x) => (g.ps4 ? x.label || "Backport" : "");
  const buildName = (g, x) => (!g.ps4 ? x.file : linked(x) ? `${linkName(g, x)} (${x.file})` : `${linkName(g, x)}, version ${x.version}${g.versions.length > 1 ? ` (${x.pid})` : ""}`);
  const shows = (o, kind, part) => [["tests", "tests"], ["builds", "ps4"]].some(([p, tab]) => (!part || p === part) && o.show[tab].includes(kind));
  const onTab = (g, part) => g[part].length > 0 || g.originals.some((o) => shows(o, "base", part) || shows(o, "update", part));
  const originalName = (g, o, part) => `Original game, no backport: ${["base", "update"].filter((k) => shows(o, k, part)).map((k) => `${k} ${o[k]}`.trim()).join(" + ")}${g.versions.length > 1 ? ` (${o.pid})` : ""}`;
  function originalRows(g, part) {
    const many = g.versions.length > 1;
    return g.originals.flatMap((o, i) => [["Base", "base"], ["Update", "update"]]
      .filter(([, k]) => shows(o, k, part)).map(([name, k], j, rows) => `<div class="ps4-link"><div><b>${name}</b>
            <div class="item-sub">${o[k] ? `<span>Version ${esc(o[k])}</span>` : ""}${many ? `<span class="mono">${esc(o.pid)}</span>` : ""}</div></div>
            <div class="ps4-link-act">${j === rows.length - 1 ? `<button class="btn btn-sm" data-original-result="${esc(g.id)}:${i}:${part}">Send test result</button>` : ""}</div></div>`)).join("");
  }
  // The details under a link's name, with its file when the card has that name twice (a scanned V2).
  function ps4Meta(g, x, rows) {
    return [(x.target || x.tier) && `For ${esc(x.target || x.tier)}`, x.version && `Version ${esc(x.version)}`,
      g.versions.length > 1 && `<span class="mono">${esc(x.pid)}</span>`, linked(x) && x.size && size(x.size), linked(x) && x.added && `Added ${esc(x.added)}`,
      linked(x) && x.status && x.status !== "Needs testers" && esc(x.status),
      linked(x) && rows.filter((y) => linkName(g, y) === linkName(g, x)).length > 1 && esc(x.file)].filter(Boolean).map((t) => `<span>${t}</span>`).join("");
  }
  // An empty row says nothing about how the backport runs, unless it was confirmed before its link was there.
  const ps4Status = (x) => (linked(x) || (x.tested || []).length ? groupStatus([x]) : "");
  const ps4Card = (g, what) => `<article class="panel item-card ${what === "tests" ? "test-card " : ""}ps4-card">
        <a class="item-art" href="#/game/${esc(g.id)}">${artImg(g)}</a>
        <div class="item-body">
          <h3><a href="#/game/${esc(g.id)}">${esc(g.title)}</a></h3>
          <div class="item-sub"><span class="mono">${esc(g.id)}</span>${g._version ? `<span>Version ${esc(g._version)}</span>` : ""}</div>
          <div class="ps4-links">${originalRows(g, what)}${g[what].map((x, i) => `<div class="ps4-link"><div><b>${esc(linkName(g, x))}</b>
            <div class="item-sub">${ps4Meta(g, x, g[what])}</div>
            ${x.notes ? `<div class="dl-notes">${esc(x.notes)}</div>` : ""}</div>
            <div class="ps4-link-act">${what === "tests" ? testActions({ g, x, i }) : `${ps4Status(x)}${downloadBtn(x)}`}</div></div>`).join("")}</div></div></article>`;
  const testCard = (r) => { const { g, x } = r; return `<article class="panel item-card test-card" data-pssr="${esc(x.pssr || "")}" data-find="${esc((g.title + " " + (x.pid || g.id)).toLowerCase())}">
        <a class="item-art" href="#/game/${esc(g.id)}">${artImg(g)}</a>
        <div class="item-body"><div class="hero-badges">${testBadge(x)}<span class="status ${statusClass(x.status)}">${esc(x.status || "Needs testers")}</span></div>
          <h3><a href="#/game/${esc(g.id)}">${esc(g.title)}</a></h3>
          <div class="item-sub"><span class="mono">${esc(x.pid || g.id)}</span>${x.target ? `<span>For ${esc(x.target)}</span>` : ""}${x.version ? `<span>Version ${esc(x.version)}</span>` : ""}${x.size ? `<span>${size(x.size)}</span>` : ""}${x.added ? `<span>Added ${esc(x.added)}</span>` : ""}</div>
          ${x.notes ? `<div class="dl-notes">${esc(x.notes)}</div>` : `<div class="item-sub"><span>${esc(x.file)}</span></div>`}</div>
        <div class="item-actions">${testActions(r)}</div></article>`; };

  function fillShell() {
    const g = state.games;
    const builds = g.reduce((a, x) => a + x.builds.length, 0);
    const dlc = g.reduce((a, x) => a + x.dlc.length, 0);
    const tests = g.reduce((a, x) => a + x.tests.length, 0);
    const total = g.reduce((a, x) => a + x._size, 0);
    $("#nc-library").textContent = g.filter((x) => x.builds.length).length;
    $("#nc-dlc").textContent = dlc || "";
    $("#nc-testing").textContent = tests || "";
    $("#nc-testing").classList.toggle("hot", tests > 0);
    const tb = $("#test-pill");
    tb.hidden = !tests;
    $("#test-pill-text").textContent = `${plural(tests, "build")} ${tests === 1 ? "needs" : "need"} testers`;
    $("#nc-tools").textContent = state.projects.length || "";
    // A browser can still hold the page from before the PS4 links were added.
    if ($("#nc-ps4") && $("#nc-ps4-tests")) {
      const ps4Tests = state.ps4.filter((x) => onTab(x, "tests")).length;
      $("#nc-ps4").textContent = state.ps4.filter((x) => onTab(x, "builds")).length || "";
      $("#nc-ps4-tests").textContent = ps4Tests || "";
      $("#nc-ps4-tests").classList.toggle("hot", ps4Tests > 0);
    }
    $("#side-stats").innerHTML = [[g.filter((x) => x.builds.length).length, "Games"], [builds, "Builds"], [dlc, "DLC packs"], [size(total), "Archived"]]
      .map(([n, l]) => `<div><b>${esc(n)}</b><span>${l}</span></div>`).join("");
    $("#built").textContent = `List updated ${state.built}`;
  }

  // ---------- components ----------
  const ratingHTML = (d) => (d.rating ? `<span class="rating" title="PlayStation Store rating">${icon("star")}${d.rating.toFixed(1)}</span>` : "");
  // PS4: what the untouched game asks for, next to the (lower) firmware its backport runs on
  const origBadge = (g) => (g.original ? `<span class="badge plain" title="The original game, without a backport, needs PS4 firmware ${esc(g.original_fw)} or up">ORIGINAL ${esc(g.original_fw)}+</span>` : "");
  function gameBadges(g, mode) {
    if (mode === "dlc") return `<span class="badge dlc">DLC</span>`;
    if (mode === "testing") return [...new Set(g.tests.map((t) => (/pro/i.test(t.target) ? "PRO TEST" : "TESTING")))].map((t) => `<span class="badge hot">${t}</span>`).join("");
    return g.tiers.map((k) => fwBadge(k)).join("") + origBadge(g) + (g.hasPssr ? pssrBadge("PSSR") : "") + (g.tests.length && mode !== "plain" ? `<span class="badge hot">TESTING</span>` : "");
  }
  function cardHTML(g, opts = {}) {
    const extra = g.versions.length > 1 ? `<span class="more-ids" title="${esc(g.versions.map((v) => v.id).join(", "))}">+${g.versions.length - 1}</span>` : "";
    const bottomLeft = opts.date ? esc(shortDate(g._newest)) : g._version ? "v" + esc(g._version) : "";
    return `<a class="card" href="#/game/${esc(g.id)}" title="${esc(g.title)}">
      <div class="card-art">${coverImg(g)}<div class="card-badges">${gameBadges(g, opts.mode)}</div>${g.notes ? `<span class="card-note" title="${esc(g.notes)}">${icon("info")}Note</span>` : ""}</div>
      <div class="card-body">
        <div class="card-title">${esc(g.title)}</div>
        <div class="card-meta"><span><span class="mono">${esc(g.id)}</span>${extra}</span>${ratingHTML(g.details)}</div>
        <div class="card-meta"><span>${bottomLeft}</span><span>${g.ps4 && !g._size ? "Link coming soon" : size(g._size)}</span></div>
      </div></a>`;
  }
  function listHTML(list, opts = {}) {
    const head = `<div class="list-row list-head"><span></span><span>Game</span><span class="hide-sm">Title ID</span><span class="hide-sm hide-md">Region</span><span class="hide-sm">Firmware</span><span class="num hide-sm hide-md">Size</span><span class="num">Rating</span></div>`;
    return `<div class="list">${head}${list.map((g) => `<a class="list-row" href="#/game/${esc(g.id)}">
      <span class="list-thumb">${coverImg(g)}</span>
      <span style="min-width:0"><div class="list-title">${esc(g.title)}</div><div class="list-sub">${esc([g._version && "v" + g._version, opts.date && "Added " + g._newest.slice(0, 10), (g.genres || []).slice(0, 2).join(", ")].filter(Boolean).join(" · "))}</div></span>
      <span class="list-cell mono hide-sm">${esc(g.id)}${g.versions.length > 1 ? ` +${g.versions.length - 1}` : ""}</span>
      <span class="list-cell hide-sm hide-md">${esc(g.region || "—")}</span>
      <span class="list-badges hide-sm">${gameBadges(g, opts.mode)}</span>
      <span class="list-cell num hide-sm hide-md">${size(g._size)}</span>
      <span class="list-cell num">${g.details.rating ? ratingHTML(g.details) : "—"}</span></a>`).join("")}</div>`;
  }
  const sectionHead = (title, right = "") => `<div class="section-head"><h2>${title}</h2>${right}</div>`;
  const emptyHTML = (ic, title, text = "") => `<div class="empty">${icon(ic)}<b>${title}</b>${text ? `<span>${text}</span>` : ""}</div>`;

  // ---------- router ----------
  function parseRoute() {
    const raw = location.hash.slice(1) || "/";
    if (/^(PPSA|CUSA)\d{5}$/i.test(raw)) return { name: "game", id: raw.toUpperCase(), params: new URLSearchParams() };
    const [path, qs] = (raw.startsWith("/") ? raw : "/").split("?");
    const parts = path.split("/").filter(Boolean).map(decodeURIComponent);
    const params = new URLSearchParams(qs || "");
    const name = parts[0] || "home";
    return { name, parts, params, id: parts[1] };
  }
  const VIEWS = {};
  let current = { name: "" };
  const scrollMem = new Map();
  let clickNav = false;
  function route() {
    const r = parseRoute();
    current = r;
    const view = VIEWS[r.name] || VIEWS.notfound;
    $$(".nav-link[data-nav]").forEach((a) => a.toggleAttribute("aria-current", false));
    const navKey = r.name === "game" ? "" : r.name === "tools" ? "tools" : r.name;
    const active = $(`.nav-link[data-nav="${navKey}"]`);
    if (active) active.setAttribute("aria-current", "page");
    const q = $("#q");
    if (document.activeElement !== q) q.value = ["library", "recent", "top"].includes(r.name) ? r.params.get("q") || "" : "";
    $$("#view video").forEach((v) => v.pause());
    view(r);
    closeDrawer();
    const key = location.hash;
    if (clickNav || !scrollMem.has(key)) window.scrollTo(0, 0); else window.scrollTo(0, scrollMem.get(key));
    clickNav = false;
  }
  function setParams(mut) {
    const r = parseRoute();
    const p = new URLSearchParams(r.params);
    mut(p);
    for (const [k, v] of [...p]) if (!v) p.delete(k);
    const qs = p.toString();
    history.replaceState(null, "", `#/${r.parts.join("/") || ""}${qs ? "?" + qs : ""}`);
    current = parseRoute();
    (VIEWS[current.name] || VIEWS.notfound)(current);
  }
  const setTitle = (t) => (document.title = t ? `${t} · Backport Archive` : "Backport Archive");

  // ---------- home ----------
  VIEWS.home = () => {
    setTitle("");
    const games = state.games.filter((g) => g.builds.length);
    const recent = [...state.games].filter((g) => g._items.length).sort((a, b) => b._newest.localeCompare(a._newest));
    const featured = recent.filter((g) => g.bg && g.builds.length).slice(0, 5);
    const top = [...games].filter((g) => g.details.rating && (g.details.rating_count || 0) >= 50).sort((a, b) => b.details.rating - a.details.rating || (b.details.rating_count || 0) - (a.details.rating_count || 0)).slice(0, 12);
    const tierCount = (k) => games.filter((g) => g.tiers.includes(k)).length;
    const dlcN = state.games.reduce((a, g) => a + g.dlc.length, 0);
    const testN = state.games.reduce((a, g) => a + g.tests.length, 0);
    const builds = games.reduce((a, g) => a + g.builds.length, 0);
    const az = [...games].sort((a, b) => a.title.localeCompare(b.title)).slice(0, 18);
    const genreCounts = {};
    games.forEach((g) => g.genres.forEach((x) => (genreCounts[x] = (genreCounts[x] || 0) + 1)));
    const genres = Object.entries(genreCounts).filter(([, n]) => n >= 2).sort((a, b) => b[1] - a[1]).slice(0, 12);

    $("#view").innerHTML = `
      ${featured.length ? `<section class="hero" id="hero" aria-roledescription="carousel" aria-label="Recently added">
        ${featured.map((g, i) => {
          const x = newestOf(g._items);
          return `<div class="hero-slide" data-slide="${i}" ${i ? "hidden" : ""} aria-label="${i + 1} of ${featured.length}">
            <div class="hero-art">${artImg(g, i === 0)}</div>
            <div class="hero-body">
              <span class="eyebrow">Recently added · ${esc(shortDate(when(x)))}</span>
              <h1 class="hero-title">${esc(g.title)}</h1>
              ${heroText(g) ? `<p class="hero-text">${esc(heroText(g))}</p>` : ""}
              <div class="hero-badges">${gameBadges(g)}${g._version ? `<span class="badge plain">v${esc(g._version)}</span>` : ""}</div>
              <div class="hero-actions"><a class="btn btn-primary btn-lg" href="#/game/${esc(g.id)}">View game ${icon("chev-r")}</a>
                <a class="btn btn-lg" href="#/recent">All recent releases</a></div>
            </div></div>`;
        }).join("")}
        ${featured.length > 1 ? `<div class="hero-ctrl"><button class="icon-btn" data-hero="-1" aria-label="Previous">${icon("chev-l")}</button>
          <div class="hero-dots">${featured.map((g, i) => `<button class="${i ? "" : "on"}" data-dot="${i}" aria-label="Show ${esc(g.title)}"></button>`).join("")}</div>
          <button class="icon-btn" data-hero="1" aria-label="Next">${icon("chev-r")}</button></div>` : ""}
      </section>` : ""}

      ${testN ? `<section class="test-band">
        <div class="test-band-head">
          <span class="test-band-icon">${icon("flask")}</span>
          <div><span class="eyebrow hot">Testers wanted</span>
            <h2>${plural(testN, "build")} ${testN === 1 ? "needs" : "need"} testing</h2>
            <p>${testN === 1 ? "This build isn't" : "These builds aren't"} confirmed on a console yet. A quick result from you, worked or didn't, tells me if a fix is ready for everyone with the same console.</p></div>
          <a class="btn" href="#/testing">How testing works ${icon("chev-r")}</a>
        </div>
        <div class="test-band-list">${testRows().slice(0, 4).map((r) => `<div class="test-mini">
          <a class="test-mini-art" href="#/game/${esc(r.g.id)}">${coverImg(r.g)}</a>
          <div class="test-mini-body">${testBadge(r.x)}<a class="test-mini-title" href="#/game/${esc(r.g.id)}">${esc(r.g.title)}</a>
            <span class="test-mini-sub">${esc([r.x.target && "For " + r.x.target, r.x.version && "v" + r.x.version].filter(Boolean).join(" · "))}</span></div>
          <div class="test-mini-actions">${testActions(r)}</div></div>`).join("")}</div>
      </section>` : ""}

      <div class="quick">
        <a class="panel quick-tile" href="#/library"><span class="quick-icon">${icon("library")}</span><span><b>Library</b><span>${plural(games.length, "game")} · ${plural(builds, "build")}</span></span>${icon("chev-r", "ic ic-go")}</a>
        <a class="panel quick-tile" href="#/dlc"><span class="quick-icon">${icon("dlc")}</span><span><b>DLC</b><span>${plural(dlcN, "DLC pack")}</span></span>${icon("chev-r", "ic ic-go")}</a>
        <a class="panel quick-tile ${testN ? "quick-hot" : ""}" href="#/testing"><span class="quick-icon">${icon("flask")}</span><span><b>Testing</b><span>${testN ? plural(testN, "build") + (testN === 1 ? " needs" : " need") + " testers" : "No open tests"}</span></span>${icon("chev-r", "ic ic-go")}</a>
        <a class="panel quick-tile" href="#/tools"><span class="quick-icon">${icon("tools")}</span><span><b>Tools</b><span>${plural(state.projects.length, "project")}</span></span>${icon("chev-r", "ic ic-go")}</a>
      </div>

      <section class="section">
        ${sectionHead("Browse by firmware")}
        <div class="fw-tiles">${Object.entries(TIERS).map(([k, t]) => `<a class="panel fw-tile ${t.cls}" href="#/library?fw=${k}">
          <div class="fw-tile-head"><h3>${t.name}</h3><span class="count">${plural(tierCount(k), "game")}</span></div>
          <p>${esc(t.blurb)}</p></a>`).join("")}</div>
      </section>

      <section class="section">
        ${sectionHead("Recently added", `<a class="text-link" href="#/recent">View all ${icon("chev-r")}</a>`)}
        <div class="row">${recent.slice(0, 12).map((g) => cardHTML(g, { date: true })).join("")}</div>
      </section>

      ${top.length ? `<section class="section">
        ${sectionHead("Top rated", `<a class="text-link" href="#/top">View all ${icon("chev-r")}</a>`)}
        <div class="row">${top.map((g) => cardHTML(g)).join("")}</div>
      </section>` : ""}

      ${state.projects.length ? `<section class="section">
        ${sectionHead("Tools and projects", `<a class="text-link" href="#/tools">All tools ${icon("chev-r")}</a>`)}
        <div class="tool-grid">${state.projects.slice(0, 4).map(toolCard).join("")}</div>
      </section>` : ""}

      <section class="section support">
        <span class="support-icon">${icon("kofi")}</span>
        <div><h3>Support the archive</h3><p>${esc(SUPPORT_TEXT)}</p></div>
        <a class="btn" href="${KOFI}" target="_blank" rel="noopener noreferrer">${icon("kofi")}Tip on Ko-fi</a>
      </section>

      <section class="section">
        ${sectionHead(`Library <span class="count">${plural(games.length, "game")}</span>`, `<a class="text-link" href="#/library">Open the library ${icon("chev-r")}</a>`)}
        ${genres.length ? `<div class="genres" style="margin-bottom:16px">${genres.map(([x, n]) => `<a class="genre" href="#/library?genre=${encodeURIComponent(x)}">${esc(x)} <span style="color:var(--faint);margin-left:6px">${n}</span></a>`).join("")}</div>` : ""}
        <div class="grid">${az.map((g) => cardHTML(g)).join("")}</div>
        <div style="display:flex;justify-content:center;margin-top:20px"><a class="btn btn-lg" href="#/library">View all ${games.length} games ${icon("chev-r")}</a></div>
      </section>`;
    wireHero();
  };
  function heroText(g) {
    const d = g.details, tag = (d.tagline || "").trim();
    let s = (d.description || "").trim();
    if (tag && s.toLowerCase().startsWith(tag.toLowerCase())) s = s.slice(tag.length).trim();
    return s.split(/\n+/).find((l) => l.length > 40) || s || tag;
  }
  function wireHero() {
    const hero = $("#hero"); if (!hero) return;
    const slides = $$(".hero-slide", hero), dots = $$("[data-dot]", hero);
    let i = 0;
    const show = (n) => {
      i = (n + slides.length) % slides.length;
      slides.forEach((s, k) => (s.hidden = k !== i));
      dots.forEach((d, k) => d.classList.toggle("on", k === i));
      const img = $("img[loading=lazy]", slides[i]); if (img) img.loading = "eager";
    };
    hero.addEventListener("click", (e) => {
      const b = e.target.closest("[data-hero]"); if (b) show(i + +b.dataset.hero);
      const d = e.target.closest("[data-dot]"); if (d) show(+d.dataset.dot);
    });
  }

  // ---------- library ----------
  const SORTS = { az: "Name A–Z", za: "Name Z–A", new: "Recently added", rating: "Highest rated", size: "Largest first", id: "Title ID" };
  const TYPES = { all: "All content", backports: "Backports", dlc: "DLC", testing: "Test builds" };
  function filterGames(p) {
    const q = fold(p.get("q") || "").trim();
    const fw = p.get("fw"), genre = p.get("genre"), type = p.get("type") || "all", links = p.get("links");
    let list = state.games.filter((g) => (type === "backports" ? g.builds.length : type === "dlc" ? g.dlc.length : type === "testing" ? g.tests.length : g._items.length));
    if (fw && TIERS[fw]) list = list.filter((g) => g.tiers.includes(fw));
    if (p.get("pssr")) list = list.filter((g) => g.hasPssr);
    if (genre) list = list.filter((g) => g.genres.includes(genre));
    if (links === "missing") list = list.filter((g) => g._items.some((x) => !linked(x)));
    if (q) list = list.filter((g) => q.split(" ").every((w) => g._search.includes(w)));
    const sort = p.get("sort") || "az";
    const by = {
      az: (a, b) => a.title.localeCompare(b.title),
      za: (a, b) => b.title.localeCompare(a.title),
      new: (a, b) => b._newest.localeCompare(a._newest) || a.title.localeCompare(b.title),
      rating: (a, b) => (b.details.rating || 0) - (a.details.rating || 0) || (b.details.rating_count || 0) - (a.details.rating_count || 0),
      size: (a, b) => b._size - a._size,
      id: (a, b) => a.id.localeCompare(b.id),
    }[sort] || ((a, b) => a.title.localeCompare(b.title));
    return list.sort(by);
  }
  function libraryView(r, preset) {
    const p = new URLSearchParams(r.params);
    if (preset.sort && !p.get("sort")) p.set("sort", preset.sort);
    const view = p.get("view") || localStorage.getItem(VIEW_STORE) || "grid";
    const list = filterGames(p);
    const words = fold(p.get("q") || "").trim().split(" ").filter(Boolean);
    const ps4Hits = words.length ? state.ps4.filter((g) => words.every((w) => g._search.includes(w))) : [];
    setTitle(preset.title);
    const genreCounts = {};
    state.games.forEach((g) => g.genres.forEach((x) => (genreCounts[x] = (genreCounts[x] || 0) + 1)));
    const genres = Object.keys(genreCounts).sort();
    const missing = state.games.some((g) => g._items.some((x) => !linked(x)));
    const fw = p.get("fw") || "", type = p.get("type") || "all";
    const chips = [];
    if (p.get("q")) chips.push(["q", `“${p.get("q")}”`]);
    if (fw) chips.push(["fw", TIERS[fw]?.name || fw]);
    if (p.get("pssr")) chips.push(["pssr", "PSSR"]);
    if (p.get("genre")) chips.push(["genre", p.get("genre")]);
    if (type !== "all") chips.push(["type", TYPES[type]]);
    if (p.get("links")) chips.push(["links", "No link yet"]);

    $("#view").innerHTML = `
      <div class="page-head"><div><h1>${esc(preset.title)}</h1><p class="page-sub">${esc(preset.sub)}</p></div></div>
      <div class="panel filters" role="toolbar" aria-label="Filters">
        <div class="seg" role="group" aria-label="Firmware">
          <button data-set="fw=" class="${fw ? "" : "on"}"><span class="lg">All firmware</span><span class="sm">All</span></button>
          ${Object.entries(TIERS).map(([k, t]) => `<button data-set="fw=${k}" class="${t.cls} ${fw === k ? "on" : ""}"><span class="lg">${t.name}</span><span class="sm">${t.badge}</span></button>`).join("")}
        </div>
        <div class="seg" role="group" aria-label="PSSR"><button data-set="pssr=${p.get("pssr") ? "" : "yes"}" class="pro ${p.get("pssr") ? "on" : ""}" aria-pressed="${!!p.get("pssr")}" title="Games with a PS5 Pro build that uses PSSR">PSSR</button></div>
        <select class="select" data-param="type" aria-label="Content type">${Object.entries(TYPES).map(([k, v]) => `<option value="${k}" ${type === k ? "selected" : ""}>${v}</option>`).join("")}</select>
        <select class="select" data-param="genre" aria-label="Genre"><option value="">All genres</option>${genres.map((x) => `<option ${p.get("genre") === x ? "selected" : ""}>${esc(x)}</option>`).join("")}</select>
        ${missing ? `<select class="select" data-param="links" aria-label="Download links"><option value="">All downloads</option><option value="missing" ${p.get("links") ? "selected" : ""}>No link yet</option></select>` : ""}
        <div class="filters-end">
        <select class="select" data-param="sort" aria-label="Sort">${Object.entries(SORTS).map(([k, v]) => `<option value="${k}" ${(p.get("sort") || "az") === k ? "selected" : ""}>${v}</option>`).join("")}</select>
        <div class="seg" role="group" aria-label="View">
          <button data-view="grid" class="${view === "grid" ? "on" : ""}" aria-label="Grid view" title="Grid view">${icon("grid")}</button>
          <button data-view="list" class="${view === "list" ? "on" : ""}" aria-label="List view" title="List view">${icon("list")}</button>
        </div></div>
      </div>
      ${ps4Hits.length ? `<div class="also-ps4"><span>Also on PS4:</span>${ps4Hits.slice(0, 8).map((g) => `<a class="genre" href="#/game/${esc(g.id)}">${esc(g.title)}</a>`).join("")}</div>` : ""}
      <div class="active-filters"><span>${plural(list.length, "result")}</span>${chips.map(([k, v]) => `<button class="chip-x" data-clear="${k}">${esc(v)}${icon("x")}</button>`).join("")}
        ${chips.length > 1 ? `<button class="text-link" data-clear="all">Clear all</button>` : ""}</div>
      ${list.length ? (view === "list" ? listHTML(list, { date: preset.date, mode: type === "dlc" ? "dlc" : type === "testing" ? "testing" : "" })
        : `<div class="grid">${list.map((g) => cardHTML(g, { date: preset.date || p.get("sort") === "new", mode: type === "dlc" ? "dlc" : type === "testing" ? "testing" : "" })).join("")}</div>`)
        : emptyHTML("search", "Nothing matches", `Try another search or <a href="#" data-clear="all">clear the filters</a>.`)}`;
  }
  VIEWS.library = (r) => libraryView(r, { title: "Library", sub: "Every game in the archive. Open a game for its builds, DLC and compatibility." });
  VIEWS.recent = (r) => libraryView(r, { title: "Recently added", sub: "Newest uploads first: backports, DLC packs and test builds.", sort: "new", date: true });
  VIEWS.top = (r) => libraryView(r, { title: "Top rated", sub: "Sorted by PlayStation Store rating.", sort: "rating" });

  // ---------- game page ----------
  const downloadBtn = (x) => (linked(x) ? `<a class="btn btn-primary btn-sm" href="${esc(x.vault)}" target="_blank" rel="noopener noreferrer" title="Opens the LinkVault page: pick VikingFile or another host there">${icon("download")}LinkVault</a>` : `<span class="not-up">Link coming soon</span>`);
  function downloadRow(x, g, kind, i) {
    const multi = g.versions.length > 1;
    const v = multi ? g.versions.find((y) => y.id === x.pid) : null;
    const meta = [
      x.version && `<span>Version ${esc(x.version)}</span>`, x.size && `<span>${size(x.size)}</span>`, x.added && `<span>Added ${esc(x.added)}</span>`,
      kind === "dlc" && x.contents && `<span>${esc(x.contents)}</span>`,
      v && `<span><span class="mono">${esc(v.id)}</span>${v.title ? " · " + esc(v.title) : ""}</span>`,
      x.sha256 && `<a href="#" class="copy-sha" data-sha="${esc(x.sha256)}" title="Copy the full SHA-256">${icon("copy")}SHA-256 ${esc(x.sha256.slice(0, 8))}…</a>`,
    ].filter(Boolean).join("");
    // PS4 links differ in what they are, so each has its own status: one tested link says nothing about the others.
    const actions = [g.ps4 && kind === "build" ? ps4Status(x) : "", downloadBtn(x)];
    if (kind === "test") actions.push(`<button class="btn btn-sm" data-result="${i}">Send test result</button>`);
    return `<div class="dl-row"><div style="min-width:0"><div class="dl-file">${esc(linkName(g, x) || x.file)}</div>
      <div class="dl-meta">${meta}${linkName(g, x) && linked(x) ? `<span>${esc(x.file)}</span>` : ""}</div>${(kind === "test" || kind === "fix" || g.ps4) && x.notes ? `<div class="dl-notes">${esc(x.notes)}</div>` : ""}
      ${kind !== "test" && (x.tested || []).length ? `<div class="dl-meta">Tested: ${testedText(x)}</div>` : ""}</div>
      <div class="dl-actions">${actions.join("")}</div></div>`;
  }
  function groupStatus(items) {
    const ok = items.flatMap((x) => x.tested || []).find((r) => /work|confirm|pass/i.test(r.result || "") && !/not|n't/i.test(r.result || ""));
    const bad = items.flatMap((x) => x.tested || []).find((r) => /not|n't|fail|broken/i.test(r.result || ""));
    if (bad) return `<span class="status bad" title="${esc(bad.result)}">Not working yet${bad.console ? " on " + esc(bad.console) : ""}</span>`;
    if (ok) return `<span class="status ok" title="Confirmed by a test report">Confirmed${ok.console ? " on " + esc(ok.console) : ""}</span>`;
    return `<span class="status" title="A released backport build. The tier says which firmware it targets; no test report is recorded for it yet.">Released</span>`;
  }
  function downloadsHTML(g) {
    const order = ["FW 4.xx", "FW 4.xx standalone", "FW 5.xx+", "PS5 Pro 9.xx+"];
    const groups = {};
    g.builds.forEach((b) => (groups[b.tier] = groups[b.tier] || []).push(b));
    const tiers = Object.keys(groups).sort((a, b) => (order.indexOf(a) + 1 || 9) - (order.indexOf(b) + 1 || 9) || ps4Fw(a) - ps4Fw(b));
    return tiers.map((t) => {
      const k = tierKey(t);
      const name = tierInfo(k).name + (isStandalone(t) ? " · standalone" : "");
      return `<div class="dl-group" id="dl-${esc(k.replace(/[^\w.]+/g, "-"))}${isStandalone(t) ? "-sa" : ""}">
        <div class="dl-head">${fwBadge(k)}${groups[t].some((x) => x.pssr === "yes") ? pssrBadge("USES PSSR") : ""}<div class="dl-head-text"><b>${esc(name)} build${groups[t].length > 1 ? "s" : ""}</b>
          <span>${esc(tierInfo(k).target)} · ${esc(hardware(k, g))}</span></div>
          ${g.ps4 ? "" : groupStatus(groups[t])}</div>
        ${groups[t].map((x) => downloadRow(x, g, "build")).join("")}</div>`;
    }).join("");
  }
  function compatHTML(g) {
    const reports = g._items.flatMap((x) => x.tested || []);
    const ps4Rows = g.ps4 ? `<div class="compat-row"><dt>Original firmware</dt><dd>${g.original ? `${fwBadge(g.original)}<span class="soft">the untouched game, no backport</span>` : `<span class="soft">Not recorded</span>`}</dd></div>
      <div class="compat-row"><dt>${g.hasBackport ? "Backport firmware" : "Runs on"}</dt><dd>${g.tiers.length ? `${g.tiers.map((k) => fwBadge(k)).join("")}<span class="soft">${g.hasBackport ? "with the backport" : "no backport needed"}</span>` : `<span class="soft">No link yet</span>`}</dd></div>` : "";
    return `<dl class="compat">
      ${g.ps4 ? ps4Rows : `<div class="compat-row"><dt>Backport targets</dt><dd>${g.tiers.length ? g.tiers.map((k) => fwBadge(k)).join("") : `<span class="soft">No release build yet</span>`}</dd></div>`}
      <div class="compat-row"><dt>Hardware</dt><dd><span class="soft">${g.ps4 ? "PS4 and PS4 Pro; for PS5, see the test reports" : g.tiers.length ? esc(g.hasPro ? (g.tiers.length > 1 ? "PS5, and PS5 Pro with the PRO 9.xx+ build" : "PS5 Pro") : "PS5 and PS5 Pro") : "—"}</span></dd></div>
      <div class="compat-row"><dt>Test reports</dt><dd>${reports.length ? reports.map((r) => `<span class="badge plain">${esc([r.fw, r.console].filter(Boolean).join(" · "))}${r.result ? " — " + esc(r.result) : ""}</span>`).join("") : `<span class="soft">None recorded yet</span>`}</dd></div>
      ${g.tests.length ? `<div class="compat-row"><dt>Experimental</dt><dd><span class="soft">${plural(g.tests.length, "test build")} waiting for results</span></dd></div>` : ""}
    </dl>`;
  }
  VIEWS.game = (r) => {
    const g = gameOf(r.id);
    if (!g) return VIEWS.notfound(r);
    if (g.id !== r.id && !g.versions.some((v) => v.id === r.id)) return VIEWS.notfound(r);
    setTitle(g.title);
    const d = g.details;
    const related = (() => {
      const pool = (g.ps4 ? state.ps4 : state.games).filter((x) => x !== g && (g.ps4 || x.builds.length));
      const same = pool.filter((x) => x.genres.some((y) => g.genres.includes(y)))
        .sort((a, b) => b.genres.filter((y) => g.genres.includes(y)).length - a.genres.filter((y) => g.genres.includes(y)).length || (b.details.rating || 0) - (a.details.rating || 0));
      return (same.length >= 4 ? same : [...same, ...pool.sort((a, b) => b._newest.localeCompare(a._newest))]).filter((x, i, a) => a.indexOf(x) === i).slice(0, 6);
    })();
    const shots = (d.screenshots || []).filter(safeUrl);
    const facts = [
      ["Title ID", g.versions.map((v) => v.id).join(", ")], ["Region", g.versions.length > 1 ? [...new Set(g.versions.map((v) => v.region).filter(Boolean))].join(", ") : g.region],
      ["Publisher", d.publisher || g.publisher], ["Game version", g._version], ["Released", d.release],
      ["Builds", g.builds.length ? String(g.builds.length) : ""], ["Fixes", g.fixes.length ? String(g.fixes.length) : ""], ["DLC packs", g.dlc.length ? String(g.dlc.length) : ""],
      ["Total size", size(g._size)], ["Last added", g._newest.slice(0, 10)],
    ].filter(([, v]) => v && v !== "—");
    const hl = [["Main story", d.hltb_main], ["Main + extras", d.hltb_plus], ["Completionist", d.hltb_100]];
    const sources = [];
    if (safeUrl(d.store_url)) sources.push(`<a href="${esc(d.store_url)}" target="_blank" rel="noopener noreferrer">PlayStation Store ${icon("ext")}</a>`);
    if (d.hltb_id) sources.push(`<a href="https://howlongtobeat.com/game/${encodeURIComponent(d.hltb_id)}" target="_blank" rel="noopener noreferrer">HowLongToBeat ${icon("ext")}</a>`);

    $("#view").innerHTML = `
      <section class="g-hero">
        <div class="g-hero-art">${g.bg ? `<img src="covers/${esc(g.id)}_bg.webp" alt="">` : ""}</div>
        <div class="g-hero-inner">
          <div class="g-cover">${coverImg(g, true)}</div>
          <div class="g-head">
            <nav class="crumbs" aria-label="Breadcrumb">${g.ps4 ? `<a href="#/ps4">PS4</a>` : `<a href="#/library">Library</a>`}${icon("chev-r")}<span>${esc(g.title)}</span></nav>
            <h1 class="g-title">${esc(g.title)}</h1>
            ${g.native ? `<div class="g-native">${esc(g.native)}</div>` : ""}
            <div class="g-meta">
              <span class="mono">${esc(g.id)}${g.versions.length > 1 ? ` +${g.versions.length - 1}` : ""}</span>
              ${g.region ? `<span class="sep"></span><span>${esc(g.region)}</span>` : ""}
              ${d.publisher || g.publisher ? `<span class="sep"></span><span>${esc(d.publisher || g.publisher)}</span>` : ""}
              ${d.rating ? `<span class="sep"></span>${ratingHTML(d)}<span style="color:var(--muted)">${Number(d.rating_count || 0).toLocaleString()} ratings</span>` : ""}
              ${d.age_rating ? `<span class="sep"></span><span class="age">${safeUrl(d.age_rating_img) ? `<img src="${esc(d.age_rating_img)}" alt="">` : ""}${esc(d.age_rating)}</span>` : ""}
            </div>
            <div class="hero-badges">${gameBadges(g, "plain")}${g._version ? `<span class="badge plain">v${esc(g._version)}</span>` : ""}</div>
            ${g.genres.length ? `<div class="genres">${g.genres.map((x) => (g.ps4 ? `<span class="genre">${esc(x)}</span>` : `<a class="genre" href="#/library?genre=${encodeURIComponent(x)}">${esc(x)}</a>`)).join("")}</div>` : ""}
            <div class="g-actions">
              ${g.builds.length ? `<a class="btn btn-primary btn-lg" href="#downloads" data-jump="downloads">${icon("download")}Downloads</a>` : ""}
              ${g.fixes.length ? `<a class="btn btn-lg" href="#fixes" data-jump="fixes">${icon("download")}Fixes</a>` : ""}
              ${g.dlc.length ? `<a class="btn btn-lg" href="#dlc" data-jump="dlc">${icon("dlc")}DLC</a>` : ""}
              ${g.tests.length ? `<a class="btn btn-lg btn-hot-outline" href="#testing" data-jump="testing">${icon("flask")}Help test</a>` : ""}
              <button class="btn btn-lg btn-ghost" data-report>${icon("flag")}Report an issue</button>
              <button class="btn btn-lg btn-ghost" data-copylink>${icon("copy")}Copy link</button>
            </div>
          </div>
        </div>
      </section>

      <div class="g-body">
        <div class="g-main">
          ${g.notes ? `<p class="notice warn game-note">${icon("info")}<span>${esc(g.notes)}</span></p>` : ""}
          ${d.description || hl.some(([, v]) => v) ? `<section class="g-section"><h2>About this game</h2>
            ${d.description ? `<p class="desc clamp" id="desc">${esc(d.description)}</p>${d.description.length > 420 ? `<button class="text-link read-more" data-more>Read more</button>` : ""}` : ""}
            ${hl.some(([, v]) => v) ? `<div class="hltb">${hl.map(([k, v]) => `<div><b>${v ? v + " h" : "—"}</b><span>${k}</span></div>`).join("")}</div>` : ""}
          </section>` : ""}

          ${originalRows(g, "") ? `<section class="g-section" id="original"><h2>Original game</h2>
            <div class="panel ps4-originals">${originalRows(g, "")}</div>
          </section>` : ""}

          ${g.builds.length ? `<section class="g-section" id="downloads"><h2>Downloads <span class="count">${plural(g.builds.length, "build")}</span></h2>
            ${downloadsHTML(g)}
            <p class="notice" style="margin-top:12px">${icon("info")}<span>Each download opens its <b>LinkVault</b> page, where you pick VikingFile or another mirror. Check the SHA-256 after downloading. Something wrong? See <a class="text-link" href="#/report">how to report it</a>.</span></p>
          </section>` : ""}

          ${g.fixes.length ? `<section class="g-section" id="fixes"><h2>Fixes <span class="count">${plural(g.fixes.length, "fix", "fixes")}</span></h2>
            <div class="dl-group">${g.fixes.map((x, i) => `<div class="dl-head" style="border-top:${i ? "1px solid var(--line)" : "0"}">
              <span class="badge plain">FIX</span>
              <div class="dl-head-text"><b>${esc(x.label || "Fix")}</b><span>An extra fix for this game. Read its note before you use it.</span></div>
              ${x.status ? `<span class="status ${statusClass(x.status)}">${esc(x.status)}</span>` : ""}</div>${downloadRow(x, g, "fix")}`).join("")}</div>
          </section>` : ""}

          ${safeUrl(d.trailer) || shots.length ? `<section class="g-section"><h2>Trailer and screenshots</h2><div class="media">
            ${safeUrl(d.trailer) ? `<div class="trailer"><video controls preload="none" playsinline ${g.bg ? `poster="covers/${esc(g.id)}_bg.webp"` : ""}><source src="${esc(d.trailer)}" type="video/mp4"></video></div>` : ""}
            ${shots.length ? `<div class="shots">${shots.map((u, i) => `<button class="shot" data-shot="${i}" aria-label="Open screenshot ${i + 1}"><img src="${esc(u)}?w=480" alt="" loading="lazy"></button>`).join("")}</div>` : ""}
          </div></section>` : ""}

          ${g.dlc.length ? `<section class="g-section" id="dlc"><h2>DLC <span class="count">${plural(g.dlc.length, "pack")}</span></h2>
            <div class="dl-group"><div class="dl-head"><span class="badge dlc">DLC</span><div class="dl-head-text"><b>DLC packs</b><span>Each pack is for the game version it lists; its contents line says what is inside.</span></div>
              <button class="btn btn-sm btn-ghost" style="margin-left:auto" data-request-dlc>${icon("plus")}Request more DLC</button></div>
            ${g.dlc.map((x) => downloadRow(x, g, "dlc")).join("")}</div>
          </section>` : ""}

          ${g.tests.length ? `<section class="g-section" id="testing"><h2>${g.ps4 ? "PS4 backport tests" : "Test builds"} <span class="count">${plural(g.tests.length, g.ps4 ? "link" : "build")}</span></h2>
            <p class="notice hot" style="margin-bottom:12px">${icon("flask")}<span><b>Testers wanted: not confirmed yet.</b> Try it and press <b>Send test result</b> with whether it worked, your console and firmware. Your result decides whether this fix is ready.</span></p>
            <div class="dl-group">${g.tests.map((x, i) => `<div class="dl-head" style="border-top:${i ? "1px solid var(--line)" : "0"}">
              ${testBadge(x)}
              <div class="dl-head-text"><b>${esc(x.target || "Test build")}</b><span>Made for testing; not a confirmed release</span></div>
              <span class="status ${statusClass(x.status)}">${esc(x.status || "Needs testers")}</span></div>${downloadRow(x, g, "test", i)}`).join("")}</div>
          </section>` : ""}

          ${g.versions.length > 1 ? `<section class="g-section"><h2>Title IDs in this entry</h2>
            <div class="dl-group">${g.versions.map((v) => `<div class="dl-row"><div><div class="dl-file mono">${esc(v.id)}</div><div class="dl-meta"><span>${esc(v.region || "")}</span>${v.title ? `<span>${esc(v.title)}</span>` : ""}
              <span>${plural(g._items.filter((x) => x.pid === v.id).length, "file")}</span></div></div></div>`).join("")}</div>
          </section>` : ""}
        </div>

        <aside class="g-side">
          <div class="panel side-panel"><h3>At a glance</h3><dl class="facts">${facts.map(([k, v]) => `<dt>${esc(k)}</dt><dd>${esc(v)}</dd>`).join("")}</dl></div>
          <div class="panel side-panel"><h3>Compatibility</h3>${compatHTML(g)}</div>
          ${sources.length ? `<div class="panel side-panel"><h3>Details from</h3><div class="side-links">${sources.join("")}</div></div>` : ""}
        </aside>
      </div>

      ${related.length ? `<section class="section">${sectionHead("More like this")}<div class="row${g.ps4 ? " few" : ""}">${related.map((x) => cardHTML(x)).join("")}</div></section>` : ""}`;
    state.shots = shots;
    state.page = g;
  };

  // ---------- DLC + testing pages ----------
  VIEWS.dlc = () => {
    setTitle("DLC");
    const rows = state.games.flatMap((g) => g.dlc.map((x) => ({ g, x }))).sort((a, b) => when(b.x).localeCompare(when(a.x)));
    $("#view").innerHTML = `<div class="page-head"><div><h1>DLC</h1><p class="page-sub">DLC packs for backported games. Each pack is made for the game version it lists and belongs to its base game's page.</p></div>
      <button class="btn btn-primary" data-open-form="dlc">${icon("plus")}Request DLC</button></div>
      ${rows.length ? `<div class="stack">${rows.map(({ g, x }) => `<article class="panel item-card">
        <a class="item-art" href="#/game/${esc(g.id)}">${artImg(g)}</a>
        <div class="item-body"><div class="hero-badges"><span class="badge dlc">DLC</span>${g.tiers.length ? `<span class="badge-note">Base game builds</span>${g.tiers.map((k) => fwBadge(k)).join("")}` : ""}</div>
          <h3><a href="#/game/${esc(g.id)}">${esc(g.title)}</a></h3>
          <div class="item-sub"><span class="mono">${esc(x.pid || g.id)}</span>${x.version ? `<span>For game version ${esc(x.version)}</span>` : ""}${x.contents ? `<span>${esc(x.contents)}</span>` : ""}<span>${size(x.size)}</span>${x.added ? `<span>Added ${esc(x.added)}</span>` : ""}</div>
          <div class="item-sub"><span>${esc(x.file)}</span></div></div>
        <div class="item-actions">${linked(x) ? `<a class="btn btn-primary btn-sm" href="${esc(x.vault)}" target="_blank" rel="noopener noreferrer">${icon("download")}LinkVault</a>` : `<span class="not-up">Link coming soon</span>`}
          <a class="btn btn-sm" href="#/game/${esc(g.id)}">Game page</a></div></article>`).join("")}</div>`
        : emptyHTML("dlc", "No DLC packs yet", `Want DLC for a game? <a href="#" data-open-form="dlc">Request it</a>.`)}`;
  };
  VIEWS.testing = () => {
    setTitle("Testing");
    const rows = testRows();
    const proN = rows.filter((r) => /pro/i.test(r.x.target)).length;
    const pssrN = rows.filter((r) => r.x.pssr === "yes").length;
    const step = (n, title, text) => `<div class="test-step"><span class="howto-n hot">${n}</span><div><b>${title}</b><span>${text}</span></div></div>`;
    $("#view").innerHTML = `
      <section class="test-hero">
        <div><span class="eyebrow hot">Testers wanted</span><h1>Help test new builds</h1>
          <p class="page-sub">These builds aren't confirmed on a console yet, for example PS5 Pro fixes that need a Pro to try. One result from you, whether it worked or not, can confirm a fix for everyone with the same console. Nothing here is marked as working until someone confirms it.</p></div>
        <div class="test-steps">
          ${step(1, "Download", "Open the build's LinkVault page and pick a mirror.")}
          ${step(2, "Try it", "Install it and play past the point the notes mention.")}
          ${step(3, "Send your result", "Press <b>Send test result</b>: worked or not, your console and firmware. Attach your logs if it failed.")}
        </div>
      </section>
      ${proN > 3 ? `<section class="panel pro-round">
        <div class="pro-round-text"><span class="eyebrow hot">PS5 Pro testing round · December 2026</span>
          <h2>I've changed how PS5 Pro builds are made</h2>
          <p>Until now a Pro build only told the game's main file that it was running on a PS5 Pro. The new method makes every game file and the graphics library give the same answer, so Pro modes and PSSR should stay available. <b>${plural(proN, "PS5 Pro build")}</b> below ${proN === 1 ? "was" : "were"} remade this way, and <b>most of them still need someone with a PS5 Pro to try them</b>.</p>
          <ul class="pro-round-list">
            <li><b>Who can test:</b> anyone with a PS5 Pro on firmware 9.00 or later. On a base PS5 or Slim, use the normal build on the game's page instead.</li>
            <li><b>What to check:</b> the game starts and plays, and its Pro graphics options or sharper image are there.</li>
            ${pssrN ? `<li><b>PSSR:</b> ${plural(pssrN, "build")} ${pssrN === 1 ? "is for a game that uses" : "are for games that use"} PSSR, marked <span class="badge pro">USES PSSR</span>. Look for a sharper image there. No PSSR was found in the others, so only their own Pro modes can change.</li>` : ""}
            <li><b>How to tell me:</b> press <b>Send test result</b> on the build you tried, or use the feedback box here. A "does not work" is just as useful as a "works".</li>
          </ul></div>
        <div class="pro-round-box"><b>Give feedback</b><span>Tell me which game you tried and how it went. It takes a minute and goes straight to me.</span>
          <button class="btn btn-hot" data-open-form="result">${icon("flask")}Send feedback</button>
          <a class="text-link" href="#/report">How to capture a log if it fails</a></div>
      </section>` : ""}
      ${rows.length > 8 ? `<div class="test-tools"><label class="search test-find">${icon("search")}<input id="test-q" type="search" placeholder="Find a game in the test list" autocomplete="off"></label>
        ${pssrN ? `<div class="seg" id="test-pssr" role="group" aria-label="Show"><button type="button" class="on" data-pssr="" aria-pressed="true">All ${rows.length}</button><button type="button" data-pssr="yes" aria-pressed="false">Uses PSSR ${pssrN}</button></div>` : ""}</div>` : ""}
      ${rows.length ? `<div class="stack" id="test-list">${rows.map(testCard).join("")}</div>`
        : emptyHTML("flask", "No test builds right now", `New fixes that need testing, like PS5 Pro builds, show up here. Follow on <a href="${TELEGRAM}" target="_blank" rel="noopener noreferrer">Telegram</a> to hear when one goes up.`)}
      <p class="notice" style="margin-top:16px">${icon("info")}<span>If a test build fails, a log makes the next attempt much more likely to work. See <a class="text-link" href="#/report">how to capture one</a>.</span></p>`;
    const tq = $("#test-q");
    const showTests = () => {
      const q = tq.value.trim().toLowerCase(), only = $("#test-pssr .on")?.dataset.pssr;
      $$("#test-list .test-card").forEach((c) => { c.hidden = (!!q && !c.dataset.find.includes(q)) || (!!only && c.dataset.pssr !== only); });
    };
    if (tq) tq.addEventListener("input", showTests);
    $$("#test-pssr button").forEach((b) => b.addEventListener("click", () => {
      $$("#test-pssr button").forEach((x) => { x.classList.toggle("on", x === b); x.setAttribute("aria-pressed", String(x === b)); });
      showTests();
    }));
  };

  // ---------- PS4 ----------
  // Same rule as the PS5 side: the download is the backport; people bring their own base game and update.
  const ps4Request = `<button class="btn" data-open-form="request" data-ps4>${icon("plus")}Request a PS4 backport</button>`;
  VIEWS.ps4 = () => {
    setTitle("PS4");
    const list = state.ps4.filter((g) => onTab(g, "builds")).sort((a, b) => a.title.localeCompare(b.title));
    $("#view").innerHTML = `<div class="page-head"><div><h1>PS4</h1>
        <p class="page-sub">PS4 games and their backports. Backports that still need a tester are under <a class="text-link" href="#/ps4-tests">PS4 backport tests</a>.</p></div>${ps4Request}</div>
      ${list.length ? `<div class="stack">${list.map((g) => ps4Card(g, "builds")).join("")}</div>` : emptyHTML("library", "No PS4 games yet", "They show up here when they are added.")}`;
  };
  VIEWS["ps4-tests"] = () => {
    setTitle("PS4 backport tests");
    const list = state.ps4.filter((g) => onTab(g, "tests")).sort((a, b) => b._newest.localeCompare(a._newest) || a.title.localeCompare(b.title));
    const step = (n, title, text) => `<div class="test-step"><span class="howto-n hot">${n}</span><div><b>${title}</b><span>${text}</span></div></div>`;
    $("#view").innerHTML = `
      <section class="test-hero">
        <div><span class="eyebrow hot">Testers wanted</span><h1>PS4 backport tests</h1>
          <p class="page-sub">These PS4 backports still need a result from a console. One from a PS4 on older firmware helps most; a PS5 that can run PS4 packages helps too. Nothing here is marked as working until someone confirms it.</p></div>
        <div class="test-steps">
          ${step(1, "Pick a game", "Choose one you own, in the version the entry shows.")}
          ${step(2, "Get the backport", "Download it and use it with the original game. Its name says what it is.")}
          ${step(3, "Send your result", "Press <b>Send test result</b> next to what you tried, the original game or the backport: worked or not, your console and firmware, and the error code if there was one.")}
        </div>
      </section>
      ${list.length ? `<div class="stack">${list.map((g) => ps4Card(g, "tests")).join("")}</div>` : emptyHTML("flask", "No PS4 backport tests right now", "New PS4 backports that need a tester show up here.")}`;
  };

  // ---------- tools ----------
  const TOOL_COLORS = { "Backporting": "#2357c6", "Images & packages": "#0f7a6a", "Libraries": "#6b47c2", "Payloads": "#9a5a12" };
  const TOOL_ICONS = { "Backporting": "chip", "Images & packages": "dlc", "Libraries": "library", "Payloads": "download" };
  // Tools without a screenshot get a plain tile: an icon for what the tool does, on its own colour.
  const TOOL_TILES = { "date-time-sync": ["clock", "#127a8a"], "gta6-save-transfer": ["copy", "#8a3b7a"] };
  const toolMono = (p) => {
    const [ic, c] = TOOL_TILES[p.slug] || [TOOL_ICONS[p.category] || "tools", TOOL_COLORS[p.category] || "var(--accent)"];
    return `<div class="tool-mono" style="--tool-c:${c}"><span>${icon(ic)}</span></div>`;
  };
  function toolCard(p) {
    return `<a class="panel tool-card" href="#/tools/${esc(p.slug)}">
      <div class="tool-art">${safeUrl(p.image) ? `<img src="${esc(p.image)}" alt="" loading="lazy">` : toolMono(p)}</div>
      <div class="tool-body">
        <div class="tool-top"><span class="eyebrow" style="font-size:11px">${esc(p.category)}</span>${p.version ? `<span class="version">${esc(p.version)}</span>` : ""}</div>
        <h3>${esc(p.name)}</h3>
        <p>${esc(p.description)}</p>
        <div class="tool-foot">${(p.platforms || []).map((x) => `<span class="tag">${esc(x)}</span>`).join("")}${p.repo ? "" : `<span class="tag">Private</span>`}</div>
      </div></a>`;
  }
  VIEWS.tools = (r) => {
    if (r.id) return toolPage(r.id);
    setTitle("Tools");
    const cats = [...new Set(state.projects.map((p) => p.category))];
    $("#view").innerHTML = `<div class="page-head"><div><h1>Tools and projects</h1><p class="page-sub">Released software for backporting, building game images and PS5 payloads. Versions and release notes come from each project's GitHub releases.</p></div></div>
      ${state.projects.length ? (state.projects.length > 6 ? cats.map((c) => `<section class="section">${sectionHead(esc(c))}<div class="tool-grid">${state.projects.filter((p) => p.category === c).map(toolCard).join("")}</div></section>`).join("")
        : `<div class="tool-grid">${state.projects.map(toolCard).join("")}</div>`)
        : emptyHTML("tools", "No projects listed yet", "Run tools/fetch_projects.py, then rebuild the site.")}`;
  };
  function toolPage(slug) {
    const p = state.projects.find((x) => x.slug === slug);
    if (!p) return VIEWS.notfound();
    setTitle(p.name);
    const latest = p.releases[0];
    const facts = [["Version", p.version], ["Released", p.released], ["Status", p.status], ["Platforms", (p.platforms || []).join(", ")],
      ["Licence", p.licence && p.licence !== "NOASSERTION" ? p.licence : ""], ["Last update", p.updated], ["Releases", p.releases.length ? String(p.releases.length) : ""]].filter(([, v]) => v);
    const shots = (p.screenshots || []).filter(safeUrl);
    $("#view").innerHTML = `
      <nav class="crumbs" aria-label="Breadcrumb"><a href="#/tools">Tools</a>${icon("chev-r")}<span>${esc(p.name)}</span></nav>
      <section class="panel t-head">
        <div class="t-logo">${toolMono(p)}</div>
        <div style="min-width:0">
          <span class="eyebrow">${esc(p.category)}</span>
          <h1>${esc(p.name)}</h1>
          <p class="page-sub">${esc(p.description)}</p>
          <div class="t-meta">${p.version ? `<span class="badge plain">${esc(p.version)}</span>` : ""}${p.status ? `<span>${esc(p.status)}</span>` : ""}${p.released ? `<span>Released ${esc(p.released)}</span>` : ""}${(p.platforms || []).map((x) => `<span class="tag">${esc(x)}</span>`).join("")}</div>
          <div class="t-actions">
            ${latest && safeUrl(latest.url) ? `<a class="btn btn-primary" href="${esc(latest.url)}" target="_blank" rel="noopener noreferrer">${icon("download")}Download ${esc(p.version)}</a>` : ""}
            ${safeUrl(p.url) ? `<a class="btn" href="${esc(p.url)}" target="_blank" rel="noopener noreferrer">${icon("github")}GitHub</a>` : ""}
            ${safeUrl(p.docs) ? `<a class="btn" href="${esc(p.docs)}" target="_blank" rel="noopener noreferrer">${icon("book")}Documentation</a>` : ""}
            ${safeUrl(p.issues) ? `<a class="btn btn-ghost" href="${esc(p.issues)}" target="_blank" rel="noopener noreferrer">${icon("flag")}Report an issue</a>` : ""}
          </div>
        </div>
      </section>
      ${p.repo ? "" : `<p class="notice" style="margin-top:14px">${icon("info")}<span><b>Private project.</b> This tool is not publicly released yet, so there is no download or repository link.</span></p>`}
      <div class="g-body">
        <div class="g-main">
          ${p.intro && p.intro !== p.description ? `<section class="g-section"><h2>Overview</h2><div class="md">${md(p.intro)}</div></section>` : ""}
          ${shots.length ? `<section class="g-section"><h2>Screenshots</h2><div class="shots${shots.length <= 2 ? " shots-big" : ""}">${shots.map((u, i) => `<button class="shot" data-shot="${i}" aria-label="Open screenshot ${i + 1}"><img src="${esc(u)}" alt="" loading="lazy"></button>`).join("")}</div></section>` : ""}
          ${p.features_md ? `<section class="g-section"><h2>Features</h2><div class="md">${md(p.features_md)}</div></section>` : ""}
          ${p.requirements_md ? `<section class="g-section"><h2>Requirements</h2><div class="md">${md(p.requirements_md)}</div></section>` : ""}
          ${p.credits_md ? `<section class="g-section"><h2>Credits</h2><div class="md">${md(p.credits_md)}</div></section>` : ""}
          ${p.downloads.length ? `<section class="g-section"><h2>Downloads <span class="count">${esc(p.version)}</span></h2><div class="panel assets">
            ${p.downloads.map((a) => `<div class="asset"><span class="asset-name">${esc(a.name)}</span><span class="soft hide-sm">${esc(assetPlatform(a.name))}</span><span class="soft num hide-sm">${size(a.size)}</span>
              ${safeUrl(a.url) ? `<a class="btn btn-sm" href="${esc(a.url)}" target="_blank" rel="noopener noreferrer">${icon("download")}Download</a>` : ""}</div>`).join("")}</div></section>` : ""}
          ${p.releases.length ? `<section class="g-section"><h2>Changelog</h2><div class="panel">${p.releases.map((rel, i) => `<div class="release">
            <div class="release-head"><b>${esc(rel.name)}</b>${rel.prerelease ? `<span class="badge test">PRE-RELEASE</span>` : i === 0 ? `<span class="badge plain">LATEST</span>` : ""}<span style="color:var(--muted);font-size:13px">${esc(rel.date)}</span>
              ${safeUrl(rel.url) ? `<a class="text-link" style="margin-left:auto;font-size:13px" href="${esc(rel.url)}" target="_blank" rel="noopener noreferrer">Release page ${icon("ext")}</a>` : ""}</div>
            ${rel.notes_md ? (i === 0 ? `<div class="md">${md(rel.notes_md)}</div>` : `<details><summary>Show release notes</summary><div class="md">${md(rel.notes_md)}</div></details>`) : `<span style="color:var(--muted);font-size:13px">No release notes.</span>`}
          </div>`).join("")}</div></section>` : ""}
        </div>
        <aside class="g-side">
          <div class="panel side-panel"><h3>Project</h3><dl class="facts">${facts.map(([k, v]) => `<dt>${esc(k)}</dt><dd>${esc(v)}</dd>`).join("")}</dl></div>
          ${p.repo ? `<div class="panel side-panel"><h3>Links</h3><div class="side-links">
            <a href="${esc(p.url)}" target="_blank" rel="noopener noreferrer">Repository ${icon("ext")}</a>
            ${safeUrl(p.url) ? `<a href="${esc(p.url)}/releases" target="_blank" rel="noopener noreferrer">All releases ${icon("ext")}</a>` : ""}
            ${safeUrl(p.issues) ? `<a href="${esc(p.issues)}" target="_blank" rel="noopener noreferrer">Issues ${icon("ext")}</a>` : ""}
            ${safeUrl(p.docs) ? `<a href="${esc(p.docs)}" target="_blank" rel="noopener noreferrer">README ${icon("ext")}</a>` : ""}</div></div>` : ""}
        </aside>
      </div>`;
    state.shots = shots;
  }
  function assetPlatform(n) {
    n = n.toLowerCase();
    if (/sha256|\.txt$|\.json$|licen/.test(n)) return "Checksums / notices";
    if (/\.elf$/.test(n)) return "PS5 payload";
    if (/macos|darwin/.test(n)) return /arm64/.test(n) ? "macOS (Apple silicon)" : "macOS (Intel)";
    if (/linux|appimage/.test(n)) return "Linux";
    if (/\.exe$|win/.test(n)) return "Windows";
    return "";
  }

  VIEWS.report = () => {
    setTitle("How to report");
    const step = (n, title, body) => `<li class="howto-step"><span class="howto-n">${n}</span><div><h3>${title}</h3>${body}</div></li>`;
    $("#view").innerHTML = `
      <div class="page-head"><div><h1>How to report a problem</h1>
        <p class="page-sub">A report with the right details and a log can usually be looked at straight away. Without them I have to ask, and it takes much longer.</p></div>
        <div class="g-actions"><button class="btn btn-primary" data-open-form="report">${icon("flag")}Report an issue</button></div></div>
      <div class="g-body">
        <div class="g-main">
          <section class="g-section"><h2>Where to report</h2>
            <div class="where">
              <div class="panel where-card"><span class="quick-icon">${icon("flag")}</span><div><b>Right here</b>
                <p>Fill in the report form, attach your log files and press <b>Send privately</b>. No account needed. Only I get it.</p>
                <button class="btn btn-primary btn-sm" data-open-form="report">${icon("flag")}Report an issue</button></div></div>
              <div class="panel where-card"><span class="quick-icon">${icon("github")}</span><div><b>GitHub issue form</b>
                <p>The PS5 Backport GUI form asks for each detail and log step by step. Needs a free GitHub account; issues there are public, so check your logs for anything personal first.</p>
                <a class="btn btn-sm" href="${GUI_ISSUE}" target="_blank" rel="noopener noreferrer">${icon("github")}Open the GitHub form</a></div></div>
            </div>
          </section>

          <section class="g-section"><h2>1. What to include</h2>
            <div class="panel side-panel"><ul class="checklist">
              <li><b>Game</b> and its <b>title ID</b> (PPSA…, or CUSA… for PS4) and <b>game version</b></li>
              <li><b>Which build</b> you used: the file name from this archive</li>
              <li>Your <b>console</b> (PS5 or PS5 Pro; PS4 or PS4 Pro for a PS4 backport) and <b>exact firmware</b> (for example 4.03, not "4.xx")</li>
              <li><b>What happens</b>: crash, black screen, freeze, stuck on a menu, no sound</li>
              <li><b>When</b> it happens: at boot, after the logo, on a menu, after a few minutes in game, after a cutscene</li>
              <li>Whether <b>other games</b> work on the same console and firmware</li>
            </ul></div>
            <p class="notice" style="margin-top:12px">${icon("info")}<span>Please don't send only "black screen" or "doesn't work": it fits dozens of different causes. The log is what tells them apart.</span></p>
          </section>

          <section class="g-section"><h2>2. Capture a log with PS5 Backport GUI</h2>
            <p class="lead" style="margin-bottom:14px">The free <a class="text-link" href="#/tools/backport-gui">PS5 Backport GUI</a> has a <b>Console Logs</b> tab (in <b>Diagnostics</b>) that records the console's log (the klog) and saves it as a ZIP.
              You need a jailbroken console with an ELF loader listening on port 9021 (the default), with the PC and console on the same network.</p>
            <ol class="howto">
              ${step(1, "Connect", `<p>Open <b>Console Logs</b>, enter your console's IP address and click <b>Connect</b>. With <i>Send klog + debug payloads on connect</i> ticked, it sends its payloads to the loader and starts showing the klog.</p>`)}
              ${step(2, "Reproduce the problem", `<p>Start the game and do whatever makes it go wrong.</p>`)}
              ${step(3, "Save the right capture", `<div class="howto-cases">
                <div><b>It crashes</b><span>When the console writes a crash dump, the tab downloads it by itself and saves a <code>…_crash_….zip</code>. Send that ZIP.</span></div>
                <div><b>Black screen, freeze or stuck on a menu</b><span>While it is stuck, click <b>Capture hang</b>, then <b>Save &amp; Zip logs</b>. Send that ZIP.</span></div>
                <div><b>Anything else</b><span>No sound, graphics problems or a PS5 Pro issue: click <b>Save &amp; Zip logs</b> after it happens.</span></div>
              </div>`)}
              ${step(4, "Find the ZIP", `<p>Logs are saved to <code>Desktop\\PS5 Logs</code>; <b>Open folder</b> takes you there.</p>`)}
            </ol>
            <p class="notice warn" style="margin-top:12px">${icon("info")}<span><b>Close any other klog tool first:</b> the console accepts one klog connection at a time. After updating the GUI, <b>restart your console</b> before sending its payloads, or the old payload keeps answering.</span></p>
          </section>

          <section class="g-section"><h2>3. If you can't capture a log</h2>
            <p class="lead">Say so in the report and why. Then send what you can: the error code, a photo or screenshot of the error, exactly when it happens, and whether other games or another firmware behave differently.</p>
          </section>

          <section class="g-section"><h2>4. Send it</h2>
            <ol class="howto">
              ${step(1, "Fill in the report form", `<p>Press <b>Report an issue</b> (or <b>Send test result</b> on a test build) and fill in what you know.</p>`)}
              ${step(2, "Attach your files", `<p>Choose or drop your log ZIPs, crash dumps, screenshots or a short video. Up to 5 files.</p>`)}
              ${step(3, "Send privately", `<p>Press <b>Send privately</b> and keep the page open until every file says Sent. Nothing is posted on this site. If a file won't upload, send it on <a class="text-link" href="https://t.me/deckerr977" target="_blank" rel="noopener noreferrer">Telegram @deckerr977</a> or Discord <b>scottish_deckerr</b> with your reference number.</p>`)}
            </ol>
          </section>
        </div>
        <aside class="g-side">
          <div class="panel side-panel"><h3>Files to send</h3><ul class="checklist small">
            <li>Crash dump ZIP</li><li>Hang capture ZIP</li><li>Klog ZIP (Save &amp; Zip logs)</li><li>Screenshots or photos of errors</li></ul></div>
          <div class="panel side-panel"><h3>Please don't send</h3><ul class="checklist small no">
            <li>Programs or scripts (<code>.exe</code>, <code>.bat</code>, <code>.js</code> and the like): they are deleted unopened</li>
            <li>Game files or game executables</li>
            <li>Passwords, account details or anything personal</li></ul>
            <p class="side-note">Log file names contain your console's IP address; renaming them is fine.</p></div>
          <div class="panel side-panel"><h3>A bug in the GUI itself?</h3><p class="side-note" style="margin:0">If PS5 Backport GUI fails to build, use its <a class="text-link" href="${GUI_ISSUE}" target="_blank" rel="noopener noreferrer">GitHub issue form</a> and attach its <b>Export logs</b> ZIP (top bar).</p></div>
        </aside>
      </div>`;
  };
  VIEWS.notfound = () => {
    setTitle("Not found");
    $("#view").innerHTML = emptyHTML("search", "That page is not in the archive", `<a href="#/">Go to the home page</a> or search above.`);
  };

  // ---------- markdown (READMEs, release notes): escaped first, a safe subset only ----------
  function inline(s) {
    const codes = [];
    s = esc(s).replace(/`([^`]+)`/g, (_, c) => `\u0000${codes.push(c) - 1}\u0000`);
    s = s.replace(/!\[([^\]]*)\]\((https:\/\/[^)\s]+)\)/g, '<img src="$2" alt="$1" loading="lazy">')
      .replace(/\[([^\]]+)\]\((https?:\/\/[^)\s]+)\)/g, '<a href="$2" target="_blank" rel="noopener noreferrer">$1</a>')
      .replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>").replace(/__([^_]+)__/g, "<strong>$1</strong>")
      .replace(/(^|[\s(])\*([^*\s][^*]*)\*(?=[\s).,:;!?]|$)/g, "$1<em>$2</em>").replace(/(^|[\s(])_([^_\s][^_]*)_(?=[\s).,:;!?]|$)/g, "$1<em>$2</em>");
    return s.replace(/\u0000(\d+)\u0000/g, (_, i) => `<code>${codes[i]}</code>`);
  }
  function md(src) {
    const lines = String(src || "").replace(/\r/g, "").split("\n");
    const out = []; let para = [];
    const flush = () => { if (para.length) { out.push(`<p>${inline(para.join(" "))}</p>`); para = []; } };
    for (let i = 0; i < lines.length; i++) {
      const line = lines[i];
      if (/^```/.test(line)) {
        flush(); const code = [];
        while (++i < lines.length && !/^```/.test(lines[i])) code.push(lines[i]);
        out.push(`<pre><code>${esc(code.join("\n"))}</code></pre>`); continue;
      }
      if (/^\s*\|/.test(line) && /^\s*\|?\s*:?-{2,}/.test(lines[i + 1] || "")) {
        flush();
        const cells = (l) => l.trim().replace(/^\||\|$/g, "").split("|").map((c) => c.trim());
        const head = cells(line); i++;
        const rows = [];
        while (i + 1 < lines.length && /^\s*\|/.test(lines[i + 1])) rows.push(cells(lines[++i]));
        const hasHead = head.some(Boolean);
        out.push(`<table>${hasHead ? `<thead><tr>${head.map((c) => `<th>${inline(c)}</th>`).join("")}</tr></thead>` : ""}<tbody>${rows.map((r) => `<tr>${r.map((c) => `<td>${inline(c)}</td>`).join("")}</tr>`).join("")}</tbody></table>`);
        continue;
      }
      let m;
      if ((m = line.match(/^(#{1,6})\s+(.*)/))) { flush(); const lv = m[1].length <= 2 ? 3 : m[1].length === 3 ? 4 : 5; out.push(`<h${lv}>${inline(m[2])}</h${lv}>`); continue; }
      if (/^\s*(-{3,}|\*{3,}|_{3,})\s*$/.test(line)) { flush(); out.push("<hr>"); continue; }
      if (/^\s*>/.test(line)) {
        flush(); const q = [line.replace(/^\s*>\s?/, "")];
        while (i + 1 < lines.length && /^\s*>/.test(lines[i + 1])) q.push(lines[++i].replace(/^\s*>\s?/, ""));
        out.push(`<blockquote>${md(q.join("\n"))}</blockquote>`); continue;
      }
      if ((m = line.match(/^\s*([-*+]|\d+[.)])\s+(.*)/))) {
        flush(); const ordered = /\d/.test(m[1]); const items = [m[2]];
        while (i + 1 < lines.length) {
          const n = lines[i + 1];
          const mm = n.match(/^\s*([-*+]|\d+[.)])\s+(.*)/);
          if (mm) { items.push(mm[2]); i++; } else if (/^\s{2,}\S/.test(n)) { items[items.length - 1] += " " + n.trim(); i++; } else break;
        }
        out.push(`<${ordered ? "ol" : "ul"}>${items.map((x) => `<li>${inline(x)}</li>`).join("")}</${ordered ? "ol" : "ul"}>`); continue;
      }
      if (!line.trim()) { flush(); continue; }
      para.push(line.trim());
    }
    flush();
    return out.join("");
  }

  // ---------- lightbox ----------
  let lbIndex = 0;
  function openLightbox(i) {
    const shots = state.shots || []; if (!shots.length) return;
    lbIndex = (i + shots.length) % shots.length;
    $("#lb-img").src = shots[lbIndex];
    $("#lb-count").textContent = `${lbIndex + 1} / ${shots.length}`;
    $$(".lb-nav").forEach((b) => (b.hidden = shots.length < 2));
    $("#lightbox").hidden = false; document.body.style.overflow = "hidden";
    $(".lb-x").focus();
  }
  function closeLightbox() { $("#lightbox").hidden = true; $("#lb-img").removeAttribute("src"); document.body.style.overflow = ""; }

  // ---------- site notice: forms take files now (22 Dec 2026) ----------
  function showNews() {
    const el = $("#news"); if (!el) return;
    el.hidden = localStorage.getItem(NEWS_STORE) === "off";
    $("[data-news-close]", el).onclick = () => { localStorage.setItem(NEWS_STORE, "off"); el.hidden = true; };
    $("[data-news-report]", el).onclick = () => openForm("report");
  }

  // ---------- message forms ----------
  const CONSOLES = { pick: ["PS5", "PS5 Pro"] };
  const CONSOLES_PS4 = { pick: ["PS4", "PS4 Pro", "PS5"] };
  const SYMPTOMS = { pick: ["Crashes", "Black screen or freeze", "Stuck on a menu", "No sound", "Other"] };
  const LOGS = { multi: ["Crash dump ZIP", "Hang capture ZIP", "Klog (Save & Zip logs)", "Screenshot or photo", "None: I can't capture logs"] };
  const SYMPTOMS_PS4 = { pick: ["Won't install", ...SYMPTOMS.pick] };
  const LOGS_PS4 = { multi: ["Photo or screenshot of the error", "Log file", "None"] };
  const HINTS = { fw: "e.g. 4.03", id: "e.g. PPSA01234", version: "e.g. 01.002.000", game: "" };
  const HINTS_PS4 = { fw: "e.g. 5.05", id: "e.g. CUSA01234", version: "e.g. 01.01" };
  const FORMS = {
    request: {
      title: "Request a backport", sub: "Tell me which game you want backported. Fill in what you know.",
      fields: [["game", "Game name", "text", true, "full"], ["id", "Title ID (PPSA…)", "text"], ["version", "Game version", "text"],
        ["fw", "Your firmware", "text"], ["console", "Your console", CONSOLES], ["notes", "Anything else", "area", false, "full"]],
      head: "BACKPORT REQUEST",
    },
    dlc: {
      title: "Request DLC", sub: "Tell me which game and which add-ons you'd like. Fill in what you know.",
      fields: [["game", "Game name", "text", true, "full"], ["id", "Title ID (PPSA…)", "text"], ["version", "Your game version", "text"],
        ["addons", "Which DLC (names of the add-ons, or \"all of them\")", "area", true, "full"],
        ["fw", "Your firmware", "text"], ["console", "Your console", CONSOLES], ["notes", "Anything else", "area", false, "full"]],
      head: "DLC REQUEST",
    },
    report: {
      title: "Report an issue", sub: "Something not working? Tell me what happened and on which console, and attach your logs.", github: true,
      guide: true, files: true,
      fields: [["game", "Game", "text", true, "full"], ["build", "Which build", "builds", false, "full"], ["fw", "Your firmware", "text", true],
        ["console", "Your console", CONSOLES, true], ["symptom", "What does it do", SYMPTOMS, true, "full"],
        ["what", "What happened (when it happens, what you did just before)", "area", true, "full"],
        ["logs", "What I'm attaching", LOGS, false, "full"]],
      head: "ISSUE REPORT",
    },
    result: {
      title: "Send a test result", sub: "Thanks for testing! Tell me how it went. If it failed, please attach your logs.",
      fields: [["game", "Game", "text", true, "full"], ["build", "Test build", "text", true, "full"],
        ["result", "Result", { pick: ["Works", "Partly works", "Does not work"] }, true, "full"], ["console", "Your console", CONSOLES],
        ["fw", "Your firmware", "text", true], ["notes", "Details (what you tried, where it failed)", "area", false, "full"],
        ["logs", "What I'm attaching (if it failed)", LOGS, false, "full"]],
      guide: true, files: true,
      head: "TEST RESULT",
    },
  };
  // Attached files go from the browser straight to my VikingFile account; the relay only hands out the addresses.
  const FILE_EXT = /\.(zip|7z|rar|gz|txt|log|json|prosperodmp|orbisdmp|png|jpe?g|webp|heic|mp4|mov|webm)$/i;
  const MAX_FILES = 5, FILE_MAX = 2 * 1024 ** 3;
  let attached = [], sending = false, saved = null; // saved: the relay's answer once the message itself has arrived
  function addFiles(list) {
    if (sending) return;
    if (saved) { toast("This message is already sent. Open the form again to send more files.", 5000); return; }
    for (const f of list) {
      if (!FILE_EXT.test(f.name)) { toast(`${f.name}: only ZIPs, logs, dumps, screenshots and videos can be attached.`, 5000); continue; }
      if (!f.size) { toast(`${f.name} is empty.`, 4000); continue; }
      if (f.size > FILE_MAX) { toast(`${f.name} is over 2 GB.`, 4000); continue; }
      if (attached.some((a) => a.file.name === f.name && a.file.size === f.size)) continue;
      if (attached.length >= MAX_FILES) { toast(`You can attach up to ${MAX_FILES} files.`, 4000); break; }
      attached.push({ file: f, state: "" });
    }
    drawFiles();
  }
  function drawFiles() {
    const ul = $("#f-filelist"); if (!ul) return;
    ul.innerHTML = attached.map((a, i) => `<li class="${a.cls || ""}"${a.why ? ` title="${esc(a.why)}"` : ""}><span class="fn">${esc(a.file.name)}</span><span class="fs">${esc(a.state || size(a.file.size))}</span>${
      sending || a.cls === "ok" ? "" : `<button type="button" class="icon-btn" data-unattach="${i}" aria-label="Remove ${esc(a.file.name)}">${icon("x")}</button>`}</li>`).join("");
  }
  async function relay(path, body) {
    const r = await fetch(INBOX + path, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
    const j = await r.json().catch(() => ({}));
    if (!r.ok || !j.ok) throw new Error(j.error || "Could not send it right now.");
    return j;
  }
  // Sends one part and gives back the ETag. An upload that stands still is ended, so the next way can be tried.
  const putPart = (method, url, blob, onProgress, etagOf) => new Promise((ok, no) => {
    const x = new XMLHttpRequest();
    let timer;
    const alive = (ms) => { clearTimeout(timer); timer = setTimeout(() => { no(new Error(`no answer for ${ms / 1000} seconds`)); x.abort(); }, ms); };
    x.open(method, url);
    x.upload.onprogress = (e) => { alive(60000); onProgress(e.loaded); };
    x.onload = () => { clearTimeout(timer); try { ok(etagOf(x)); } catch (err) { no(err); } };
    x.onerror = () => { clearTimeout(timer); no(new Error("no connection")); };
    x.send(blob);
    alive(25000);
  });
  const directTag = (x) => {
    const tag = x.getResponseHeader("ETag");
    if (x.status < 200 || x.status > 299 || !tag) throw new Error(`refused (${x.status})`);
    return tag;
  };
  const relayTag = (x) => {
    let j = {};
    try { j = JSON.parse(x.responseText); } catch { /* not the relay's own answer */ }
    if (!j.ok || !j.etag) throw new Error(j.error || `refused (${x.status})`);
    return j.etag;
  };
  // Straight to the file host first. Some networks and filters refuse that address: then the part goes through
  // my relay, which passes it on, and so does everything after it.
  let directFailed = "";
  async function sendPart(s, i, blob, onProgress) {
    const via = s.via && s.via[i], why = {};
    // A file that was changed, moved or deleted after it was chosen can't be read any more; the browser only calls that "no connection".
    try { await blob.slice(0, 1).arrayBuffer(); } catch { throw new Error("this device can't read the file any more because it was moved or changed after you chose it. Please send it in a new message"); }
    const ways = !via ? ["direct", "direct", "direct"] : directFailed ? ["relay", "relay", "direct", "relay"] : ["direct", "relay", "direct", "relay"];
    for (const [t, way] of ways.entries()) {
      if (t > 1) await new Promise((r) => setTimeout(r, 1500 * t));
      try {
        if (way === "direct") return await putPart("PUT", s.urls[i], blob, onProgress, directTag);
        const tag = await putPart("POST", `${INBOX}/part?t=${encodeURIComponent(via)}`, blob, onProgress, relayTag);
        directFailed = directFailed || why.direct || "";
        return tag;
      } catch (err) { why[way] = err.message; }
    }
    throw new Error(`direct: ${why.direct}` + (why.relay ? `, second route: ${why.relay}` : ""));
  }
  async function uploadFile(a, ticket) {
    const f = a.file, s = await relay("/slot", { ticket, id: a.id }), etags = [];
    let sent = 0, shown = -1;
    const show = (n) => { const p = Math.min(100, Math.floor((n / f.size) * 100)); if (p !== shown) { shown = p; a.state = `Uploading ${p}%`; drawFiles(); } };
    for (const i of s.urls.keys()) {
      const blob = f.slice(i * s.partSize, (i + 1) * s.partSize);
      etags.push(await sendPart(s, i, blob, (n) => show(sent + n)));
      sent += blob.size; show(sent);
    }
    return { id: a.id, slot: s.slot, etags, note: directFailed };
  }
  // Uploads what has not arrived yet; returns the files that did not make it. The relay writes the links, and the
  // reason for each file that failed, on the private message.
  async function uploadAll(j) {
    const list = attached.filter((a) => a.id && a.cls !== "ok"), done = [];
    for (const a of list) { a.cls = a.why = ""; a.state = "Waiting"; }
    for (const a of list) {
      try { a.state = "Uploading 0%"; drawFiles(); done.push(await uploadFile(a, j.ticket)); a.state = "Finishing"; }
      catch (err) { a.state = "Did not upload"; a.cls = "bad"; a.why = err.message; }
      drawFiles();
    }
    const problems = list.filter((a) => a.cls === "bad").map((a) => ({ id: a.id, why: a.why }));
    let failed = null, why = "the file host did not confirm it";
    try { failed = (await relay("/done", { v: 2, ticket: j.ticket, files: done, problems })).failedIds; } catch (err) { why = err.message; }
    for (const a of list) {
      if (a.cls === "bad") continue;
      if (failed && !failed.includes(a.id)) { a.state = "Sent"; a.cls = "ok"; }
      else { a.state = "Not confirmed"; a.cls = "bad"; a.why = why; }
    }
    return list.filter((a) => a.cls === "bad");
  }
  // One round of uploads for a message that has arrived, then what the box under the form says about it.
  async function sendFiles() {
    sending = true; $("#f-sent").hidden = true;
    let missed = [];
    try { if (attached.length) missed = await uploadAll(saved); } finally { sending = false; drawFiles(); }
    const box = $("#f-sent"), one = missed.length === 1, ref = `#${esc(String(saved.ref))}`;
    box.classList.toggle("part", missed.length > 0);
    box.innerHTML = `<b>${missed.length ? "Your message arrived, but not every file did." : "Sent. Thank you!"}</b> Your reference is <b>${ref}</b>.` + (missed.length
      ? `<ul>${missed.map((a) => `<li>${esc(a.file.name)}<small>${esc(a.why)}</small></li>`).join("")}</ul>
        <button type="button" class="btn" data-retry>Try ${one ? "this file" : "these files"} again</button>
        <p>You don't need to send the form again. If it keeps failing, please send ${one ? "the file" : "the files"} on <a class="text-link" href="${TELEGRAM}" target="_blank" rel="noopener noreferrer">Telegram</a> or Discord (${esc(DISCORD)}) and mention ${ref}.</p>`
      : attached.length ? ` ${plural(attached.length, "file")} attached.` : "");
    box.hidden = false; box.scrollIntoView({ block: "nearest" });
    toast(missed.length ? "Your message arrived, but a file did not." : "Sent. Thank you!", missed.length ? 5000 : undefined);
  }
  window.addEventListener("beforeunload", (e) => { if (sending) e.preventDefault(); });
  let formType = "request";
  let lastFocus = null;
  let formGame = null; // the game whose page or test card opened the form
  function openForm(type, preset = {}, game = null, ps4 = !!(game && game.ps4)) {
    formType = type; lastFocus = document.activeElement; formGame = game;
    // PS4 forms: PS4 consoles and hints, and no PS5 log guide.
    const swap = new Map([[CONSOLES, CONSOLES_PS4], [SYMPTOMS, SYMPTOMS_PS4], [LOGS, LOGS_PS4]]);
    const f = !ps4 ? FORMS[type] : { ...FORMS[type], guide: false, github: false, title: type === "request" ? "Request a PS4 backport" : FORMS[type].title,
      fields: FORMS[type].fields.map(([n, l, k, ...rest]) => [n, l.replace("PPSA", "CUSA"), swap.get(k) || k, ...rest]) };
    const hints = ps4 ? { ...HINTS, ...HINTS_PS4 } : HINTS;
    $("#msg-form").dataset.ps4 = ps4 ? "yes" : "";
    $("#f-title").textContent = f.title; $("#f-out").hidden = true; $("#f-sent").hidden = true; $("#f-send").disabled = false;
    $("#f-sub").innerHTML = esc(f.sub) + (f.guide ? ` <a class="text-link" href="#/report" data-fclose>How to get logs</a>` : "")
      + (f.github ? `<span class="f-alt">Prefer GitHub? Use the <a class="text-link" href="${GUI_ISSUE}" target="_blank" rel="noopener noreferrer">PS5 Backport GUI issue form</a>; it walks you through the logs.</span>` : "");
    $("#f-out-text").textContent = f.files ? "Your message is copied. Paste it to me on Telegram or Discord, then send your log ZIPs and screenshots in the same chat." : "Your message is copied. Paste it to me on Telegram or Discord:";
    const g = game || (preset.game ? state.games.find((x) => x.title === preset.game) : null);
    $("#f-fields").innerHTML = f.fields.map(([name, label, kind, req, cls]) => {
      const r = req ? "required" : "";
      let input;
      if (kind === "area") input = `<textarea name="${name}" ${r}></textarea>`;
      else if (kind && kind.multi) {
        input = `<span class="pick pick-multi">${kind.multi.map((o, i) =>
          `<input type="checkbox" name="${name}" id="f-${name}-${i}" value="${esc(o)}"><label for="f-${name}-${i}">${esc(o)}</label>`).join("")}</span>`;
        return `<div class="field ${cls || ""}"><span>${esc(label)}</span>${input}</div>`;
      } else if (kind && kind.pick) {
        input = `<span class="pick${kind.pick.length > 3 ? " pick-multi" : ""}" role="radiogroup">${kind.pick.map((o, i) =>
          `<input type="radio" name="${name}" id="f-${name}-${i}" value="${esc(o)}" ${r && !i ? "required" : ""}><label for="f-${name}-${i}">${esc(o)}</label>`).join("")}</span>`;
        return `<div class="field ${cls || ""}"><span>${esc(label)}${req ? " *" : ""}</span>${input}</div>`;
      } else if (kind === "builds") {
        const files = g ? [...g.originals.map((o) => originalName(g, o, "")), ...g._items.map((x) => buildName(g, x))] : [];
        input = files.length ? `<select name="${name}"><option value="">Not sure</option>${files.map((o) => `<option>${esc(o)}</option>`).join("")}</select>` : `<input name="${name}" type="text">`;
      } else input = `<input name="${name}" type="text" ${r} placeholder="${esc(hints[name] || "")}">`;
      return `<label class="${cls || ""}">${esc(label)}${req ? " *" : ""}${input}</label>`;
    }).join("") + (f.files ? `<div class="field full"><span>Attach files</span>
      <label class="f-drop" id="f-drop"><input type="file" id="f-file" multiple accept=".zip,.7z,.rar,.gz,.txt,.log,.json,.prosperodmp,.orbisdmp,.png,.jpg,.jpeg,.webp,.heic,.mp4,.mov,.webm">
        <span><b>Choose files</b> or drop them here</span><small>Log ZIPs, crash dumps, screenshots or a video. Up to ${MAX_FILES} files, 2 GB each.</small></label>
      <ul class="f-files" id="f-filelist"></ul></div>` : "");
    attached = []; saved = null;
    $("#f-privacy").textContent = f.files ? "Only I get the links to what you attach. Files are kept in my VikingFile account." : "Only I can read what you send.";
    for (const [k, v] of Object.entries(preset)) {
      const radio = v && $$(`#f-fields input[type=radio][name="${k}"]`).find((el) => el.value === v);
      if (radio) { radio.checked = true; continue; }
      const el = $(`#f-fields [name="${k}"]`); if (el && el.type !== "radio") el.value = v;
    }
    $("#form-modal").hidden = false; document.body.style.overflow = "hidden";
    renderHuman();
    const first = $$("#f-fields input:not([type=radio]):not([type=file]), #f-fields select, #f-fields textarea").find((el) => !el.value);
    (first || $("#f-fields input"))?.focus();
  }
  let tsWidget = null;
  function renderHuman() {
    if (!window.turnstile) { setTimeout(() => !$("#form-modal").hidden && renderHuman(), 400); return; }
    if (tsWidget !== null) { turnstile.reset(tsWidget); return; }
    tsWidget = turnstile.render("#f-ts", { sitekey: TURNSTILE_SITEKEY, theme: "dark", size: "flexible" });
  }
  // The title ID for a PS4 message: that of the chosen build (a card can hold two regions),
  // and only while the form still names the game it was opened for.
  const isPs4Form = () => !!$("#msg-form").dataset.ps4;
  const ps4For = () => (/^Original game, no backport:/.test($("#f-fields [name=build]")?.value || "") ? "PS4 original game" : "PS4 backport");
  function ps4Id(game) {
    const g = formGame && formGame.title === game ? formGame : state.ps4.find((x) => x.title === game);
    const build = $("#f-fields [name=build]")?.value || "";
    const x = g && build && (g._items.find((i) => build === buildName(g, i)) || g._items.find((i) => linked(i) && build.includes(i.file)));
    const v = g && !x && g.versions.find((i) => build.includes(i.id));
    return g ? (x && x.pid) || (v && v.id) || g.id : "";
  }
  function composeFields() {
    const f = FORMS[formType], out = [];
    for (const [name, label] of f.fields) {
      const checks = $$(`#f-fields input[type=checkbox][name="${name}"]:checked`);
      const el = $(`#f-fields [name="${name}"]:checked`) || $(`#f-fields [name="${name}"]:not([type=radio]):not([type=checkbox])`);
      const v = (checks.length ? checks.map((c) => c.value).join(", ") : el?.value || "").trim();
      if (v) out.push([label.replace(/ \(.*\)$/, ""), v]);
    }
    if (!out.some(([l]) => /^title id/i.test(l))) {
      const game = (out.find(([l]) => /^game/i.test(l)) || [])[1];
      const g = game && !isPs4Form() && state.games.find((x) => x.title === game);
      const id = isPs4Form() ? ps4Id(game) : g && g.id;
      if (id) out.splice(1, 0, ["Title ID", id]);
    }
    if (isPs4Form()) out.push(["For", ps4For()]);
    return out;
  }
  async function sendPrivately() {
    const f = FORMS[formType];
    const token = window.turnstile && tsWidget !== null ? turnstile.getResponse(tsWidget) : "";
    if (!token) { toast("Please tick the \"verify you're human\" box first."); return; }
    const btn = $("#f-send"); btn.disabled = true;
    try {
      const msg = { type: formType, fields: composeFields(), turnstile: token };
      if (attached.length) msg.files = attached.map((a) => ({ name: a.file.name, size: a.file.size }));
      sending = attached.length > 0; drawFiles();
      saved = await relay("/submit", msg);
      (saved.files || []).forEach((id, i) => { if (attached[i]) attached[i].id = id; });
      await sendFiles();
    } catch (err) {
      btn.disabled = !!saved; sending = false; drawFiles();
      toast((err && err.message ? err.message : "Could not send it.") + " You can copy it for Telegram or Discord instead.", 5000);
    } finally { if (tsWidget !== null) turnstile.reset(tsWidget); }
  }
  function closeForm() {
    if (sending) { toast("Your files are still uploading. Please wait for them to finish.", 4000); return; }
    $("#form-modal").hidden = true; document.body.style.overflow = ""; lastFocus?.focus?.();
  }
  function composeMessage() {
    const f = FORMS[formType];
    const lines = [`[${f.head}]`];
    for (const [name, label] of f.fields) {
      const checks = $$(`#f-fields input[type=checkbox][name="${name}"]:checked`);
      const el = $(`#f-fields [name="${name}"]:checked`) || $(`#f-fields [name="${name}"]:not([type=radio]):not([type=checkbox])`);
      const v = (checks.length ? checks.map((c) => c.value).join(", ") : el?.value || "").trim();
      if (v) lines.push(`${label.replace(/ \(.*\)$/, "")}: ${v}`);
    }
    if (isPs4Form()) {
      const id = !$("#f-fields [name=id]")?.value.trim() && ps4Id($("#f-fields [name=game]").value.trim());
      lines.push(`For: ${ps4For()}` + (id ? ` (${id})` : ""));
    }
    return lines.join("\n");
  }
  function testResultForm(g, t) {
    openForm("result", { game: g.title, build: g.ps4 ? buildName(g, t) : t.label && t.label !== "backport files" ? `${t.label} (${t.file})` : t.file, console: /pro/i.test(t.target) ? "PS5 Pro" : "" }, g);
  }

  // ---------- drawer (tablet / phone) ----------
  function openDrawer() { $("#sidebar").classList.add("open"); $("#scrim").hidden = false; $("#menu-btn").setAttribute("aria-expanded", "true"); }
  function closeDrawer() { $("#sidebar").classList.remove("open"); $("#scrim").hidden = true; $("#menu-btn").setAttribute("aria-expanded", "false"); }

  // ---------- events ----------
  let wired = false;
  function wire() {
    if (wired) return; wired = true;
    window.addEventListener("hashchange", () => {
      if (/^#(PPSA|CUSA)\d{5}$/i.test(location.hash)) { history.replaceState(null, "", "#/game/" + location.hash.slice(1).toUpperCase()); }
      route();
    });
    let st;
    window.addEventListener("scroll", () => { clearTimeout(st); st = setTimeout(() => scrollMem.set(location.hash, window.scrollY), 80); }, { passive: true });
    document.addEventListener("click", (e) => {
      const a = e.target.closest("a[href^='#/']");
      if (a && !e.ctrlKey && !e.metaKey && !e.shiftKey) { scrollMem.set(location.hash, window.scrollY); clickNav = true; if (a.getAttribute("href") === location.hash) route(); }
    }, true);

    // search: typing anywhere opens the library with the query
    const q = $("#q");
    q.addEventListener("input", () => {
      const v = q.value;
      if (["library", "recent", "top"].includes(current.name)) setParams((p) => p.set("q", v));
      else { clickNav = true; location.hash = "#/library" + (v ? "?q=" + encodeURIComponent(v) : ""); }
    });
    q.addEventListener("keydown", (e) => { if (e.key === "Escape") { q.value = ""; q.dispatchEvent(new Event("input")); q.blur(); } });

    // view interactions (delegated: views are re-rendered)
    const view = $("#view");
    view.addEventListener("click", (e) => {
      const t = e.target;
      const set = t.closest("[data-set]");
      if (set) { const [k, v] = set.dataset.set.split("="); setParams((p) => p.set(k, v)); return; }
      const vw = t.closest("[data-view]");
      if (vw) { localStorage.setItem(VIEW_STORE, vw.dataset.view); setParams((p) => p.set("view", vw.dataset.view)); return; }
      const clr = t.closest("[data-clear]");
      if (clr) { e.preventDefault(); const k = clr.dataset.clear; setParams((p) => { if (k === "all") ["q", "fw", "pssr", "genre", "type", "links"].forEach((x) => p.delete(x)); else p.delete(k); }); if (k === "q" || k === "all") $("#q").value = ""; return; }
      const sha = t.closest(".copy-sha");
      if (sha) { e.preventDefault(); copy(sha.dataset.sha).then(() => toast("SHA-256 copied")); return; }
      const jump = t.closest("[data-jump]");
      if (jump) { e.preventDefault(); const el = $("#" + jump.dataset.jump); if (el) window.scrollTo({ top: el.getBoundingClientRect().top + window.scrollY - 80, behavior: "smooth" }); return; }
      if (t.closest("[data-more]")) { $("#desc")?.classList.remove("clamp"); t.closest("[data-more]").remove(); return; }
      const of = t.closest("[data-open-form]");
      if (of) { e.preventDefault(); openForm(of.dataset.openForm, {}, null, "ps4" in of.dataset); return; }
      if (t.closest("[data-request-dlc]") && state.page) { const g = state.page; openForm("dlc", { game: g.title, id: g.id, version: g._version }); return; }
      if (t.closest("[data-report]") && state.page) { openForm("report", { game: state.page.title }, state.page); return; }
      if (t.closest("[data-copylink]") && state.page) { copy(location.href.split("#")[0] + "#/game/" + state.page.id).then(() => toast("Link copied")); return; }
      const shot = t.closest("[data-shot]");
      if (shot) { openLightbox(+shot.dataset.shot); return; }
      const res = t.closest("[data-result]");
      if (res && state.page) { testResultForm(state.page, state.page.tests[+res.dataset.result]); return; }
      const or = t.closest("[data-original-result]");
      if (or) { const [id, i, part] = or.dataset.originalResult.split(":"); const g = gameOf(id); if (g) openForm("result", { game: g.title, build: originalName(g, g.originals[+i], part) }, g); return; }
      const tr = t.closest("[data-test-result]");
      if (tr) { const [id, i] = tr.dataset.testResult.split(":"); const g = gameOf(id); if (g) testResultForm(g, g.tests[+i]); }
    });
    view.addEventListener("change", (e) => {
      const s = e.target.closest("[data-param]");
      if (s) setParams((p) => p.set(s.dataset.param, s.value));
    });

    // shell
    $("#menu-btn").addEventListener("click", () => ($("#sidebar").classList.contains("open") ? closeDrawer() : openDrawer()));
    $("#scrim").addEventListener("click", closeDrawer);
    $$("[data-form]").forEach((b) => b.addEventListener("click", () => { closeDrawer(); openForm(b.dataset.form); }));
    $$("[data-fclose]").forEach((el) => el.addEventListener("click", closeForm));
    $("#f-sub").addEventListener("click", (e) => { if (e.target.closest("[data-fclose]")) { closeForm(); clickNav = true; } });
    const fields = $("#f-fields");
    fields.addEventListener("change", (e) => { if (e.target.id === "f-file") { addFiles([...e.target.files]); e.target.value = ""; } });
    $("#f-sent").addEventListener("click", (e) => { if (e.target.closest("[data-retry]") && !sending && saved) sendFiles(); });
    fields.addEventListener("click", (e) => { const b = e.target.closest("[data-unattach]"); if (b && !sending) { attached.splice(+b.dataset.unattach, 1); drawFiles(); } });
    const card = $("#msg-form"), hasFiles = (e) => FORMS[formType].files && [...(e.dataTransfer?.types || [])].includes("Files");
    ["dragenter", "dragover"].forEach((t) => card.addEventListener(t, (e) => { if (hasFiles(e)) { e.preventDefault(); $("#f-drop").classList.add("over"); } }));
    ["dragleave", "drop"].forEach((t) => card.addEventListener(t, () => $("#f-drop")?.classList.remove("over")));
    card.addEventListener("drop", (e) => { if (hasFiles(e)) { e.preventDefault(); addFiles([...e.dataTransfer.files]); } });
    showNews();
    let sendVia = "inbox";
    $$("[data-send]").forEach((b) => b.addEventListener("click", () => (sendVia = b.dataset.send)));
    $("#msg-form").addEventListener("submit", async (e) => {
      e.preventDefault();
      if (sendVia === "inbox") { await sendPrivately(); return; }
      const text = composeMessage();
      $("#f-text").textContent = text; $("#f-out").hidden = false;
      await copy(text);
      if (sendVia === "tg") { window.open(TELEGRAM, "_blank", "noopener"); toast("Copied. Paste it in the Telegram chat."); }
      else toast(`Copied. Send it to ${DISCORD} on Discord.`, 4000);
    });
    $$("[data-discord]").forEach((b) => b.addEventListener("click", (e) => { e.preventDefault(); copy(DISCORD).then(() => toast(`Discord username copied: ${DISCORD}`)); }));
    $("#random-btn").addEventListener("click", () => {
      const list = state.games.filter((g) => g.builds.length);
      clickNav = true; location.hash = "#/game/" + list[Math.floor(Math.random() * list.length)].id;
    });
    $("#lock-btn").addEventListener("click", () => { localStorage.removeItem(KEY_STORE); location.hash = ""; location.reload(); });
    $("[data-lbclose]").addEventListener("click", closeLightbox);
    $("#lightbox").addEventListener("click", (e) => {
      const n = e.target.closest("[data-lb]"); if (n) { openLightbox(lbIndex + +n.dataset.lb); return; }
      if (e.target.id === "lightbox") closeLightbox();
    });
    document.addEventListener("keydown", (e) => {
      if (!$("#lightbox").hidden) {
        if (e.key === "Escape") closeLightbox();
        if (e.key === "ArrowRight") openLightbox(lbIndex + 1);
        if (e.key === "ArrowLeft") openLightbox(lbIndex - 1);
        return;
      }
      if (e.key === "Escape") { if (!$("#form-modal").hidden) closeForm(); else closeDrawer(); return; }
      if (!$("#form-modal").hidden) return;
      const typing = /INPUT|SELECT|TEXTAREA/.test(document.activeElement?.tagName);
      if ((e.key === "/" && !typing) || ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "f")) { e.preventDefault(); q.focus(); q.select(); }
    });
  }

  boot();
})();
