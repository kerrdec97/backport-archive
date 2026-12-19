"use strict";
(() => {
  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => [...el.querySelectorAll(s)];
  const KEY_STORE = "bpa.key.v1";
  const TELEGRAM = "https://t.me/deckerr977";
  const DISCORD = "scottish_deckerr";

  const state = { games: [], built: "", tab: "backports", fw: "", q: "", sort: "az", links: "" };

  // ---------- helpers ----------
  const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  const b64 = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));
  const toB64 = (buf) => btoa(String.fromCharCode(...new Uint8Array(buf)));
  const safeUrl = (u) => (/^https:\/\//i.test(u || "") ? u : "");
  function size(n) {
    if (!n) return "—";
    const u = ["B", "KB", "MB", "GB", "TB"]; let i = 0;
    while (n >= 1000 && i < u.length - 1) { n /= 1024; i++; }
    return (i < 2 ? n.toFixed(0) : n.toFixed(1)) + " " + u[i];
  }
  const fwClass = (t) => (/pro/i.test(t) ? "pro" : /5/.test(t) ? "fw5" : "fw4");
  // Every build works on its firmware AND above, so every label carries "+".
  const fwShort = (t) => (/pro/i.test(t) ? "PRO 9+" : /5/.test(t) ? "FW5+" : /standalone/i.test(t) ? "FW4+ SA" : /4/.test(t) ? "FW4+" : "ANY");
  const statusClass = (s) => (/work|confirm|pass|ok/i.test(s) && !/not|n't/i.test(s) ? "ok" : /fail|not|broken|n't/i.test(s) ? "bad" : /need|test|wait|pending/i.test(s) ? "need" : "info");
  function hue(str) { let h = 0; for (const c of str) h = (h * 31 + c.charCodeAt(0)) % 360; return h; }
  function placeholder(g) {
    const initials = g.title.replace(/[^\p{L}\p{N} ]/gu, "").split(/\s+/).filter(Boolean).slice(0, 2).map((w) => [...w][0]).join("").toUpperCase() || "?";
    const h = hue(g.id);
    return `<div class="placeholder" style="background:linear-gradient(135deg,hsl(${h} 55% 32%),hsl(${(h + 60) % 360} 60% 18%))">${esc(initials)}</div>`;
  }
  const coverHTML = (g) => (g.cover ? `<img src="covers/${esc(g.id)}.webp" alt="" loading="lazy" decoding="async">` : placeholder(g));
  function toast(msg, ms = 2200) {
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

  // Search ignores case, accents and ™/®/punctuation: "yotei" finds "Ghost of Yōtei".
  const fold = (s) => String(s || "").normalize("NFKD").replace(/[\u0300-\u036f]/g, "").replace(/[’'`™®©]/g, "").replace(/[:;,.!?-]/g, " ").replace(/\s+/g, " ").toLowerCase();
  function open(data) {
    state.games = data.games.map((g) => {
      g.tests = g.tests || []; g.dlc = g.dlc || []; g.details = g.details || {};
      g.versions = g.versions && g.versions.length ? g.versions : [{ id: g.id, region: g.region, title: "" }];
      const items = [...g.builds, ...g.dlc, ...g.tests];
      return {
        ...g,
        _search: fold([g.title, g.native, g.publisher, ...g.versions.map((v) => v.id + " " + v.title), (g.details.genres || []).join(" "), g.tests.map((t) => t.label).join(" ")].join(" ")),
        _size: items.reduce((a, b) => a + (b.size || 0), 0),
        _version: items.map((b) => b.version).filter(Boolean).sort().pop() || "",
      };
    });
    state.built = data.built;
    $("#lock").hidden = true; $("#app").hidden = false;
    $("#pw").value = "";
    wire(); render(); routeFromHash();
  }

  // ---------- filtering ----------
  const itemsOf = (g, tab = state.tab) => (tab === "dlc" ? g.dlc : tab === "tests" ? g.tests : g.builds);
  const linked = (x) => !!x.vault;
  const when = (x) => x.added_at || x.added || "";
  const newest = (items) => items.reduce((a, b) => (when(b) > when(a) ? b : a), items[0]);
  const kindOf = (x) => (x.tier ? fwShort(x.tier) : x.target || "DLC");

  function visible() {
    const q = fold(state.q).trim();
    let list = state.games.filter((g) => itemsOf(g).length);
    if (state.tab === "backports" && state.fw) {
      list = list.filter((g) => g.builds.some((b) => (state.fw === "FW 4.xx" ? b.tier.startsWith("FW 4") : b.tier === state.fw)));
    }
    if (state.links === "ok") list = list.filter((g) => itemsOf(g).some(linked));
    if (state.links === "missing") list = list.filter((g) => itemsOf(g).some((x) => !linked(x)));
    if (q) list = list.filter((g) => q.split(/\s+/).every((w) => g._search.includes(w)));
    const by = {
      az: (a, b) => a.title.localeCompare(b.title),
      za: (a, b) => b.title.localeCompare(a.title),
      new: (a, b) => newest(itemsOf(b)).localeCompare(newest(itemsOf(a))) || a.title.localeCompare(b.title),
      rating: (a, b) => (b.details.rating || 0) - (a.details.rating || 0) || a.title.localeCompare(b.title),
      size: (a, b) => b._size - a._size,
      id: (a, b) => a.id.localeCompare(b.id),
    }[state.sort];
    return list.sort(by);
  }

  // ---------- render ----------
  function statusDot(items) {
    const n = items.filter(linked).length;
    if (n === items.length) return "";  // the normal case: nothing to flag
    const cls = n === 0 ? "none" : n === items.length ? "ok" : "part";
    const title = n === 0 ? "No download link yet" : n === items.length ? "Download links ready" : `${n} of ${items.length} files have download links`;
    return `<span class="dot ${cls}" title="${title}"></span>`;
  }
  function badges(g) {
    if (state.tab === "dlc") return `<span class="badge dlc">DLC</span>`;
    if (state.tab === "tests") return [...new Set(g.tests.map((t) => t.target))].map((t) => `<span class="badge ${/pro/i.test(t) ? "pro" : "test"}">${esc(/pro/i.test(t) ? "PRO TEST" : "TEST")}</span>`).join("");
    const hasPro = g.builds.some((b) => /pro/i.test(b.tier)) || (g.tests || []).some((t) => /pro/i.test(t.target));
    const tip = (t) => (/pro/i.test(t) ? "PS5 Pro, firmware 9.xx and above"
      : `Firmware ${/5/.test(t) ? "5" : "4"}.xx and above, ${hasPro ? "base PS5 (Pro owners: use the PRO 9+ build, or the Pro test build)" : "PS5 and PS5 Pro"}`);
    return [...new Set(g.builds.map((b) => fwShort(b.tier)))].map((t) => `<span class="badge ${fwClass(t)}" title="${esc(tip(t))}">${t}</span>`).join("");
  }
  function cardHTML(g) {
    const items = itemsOf(g);
    const sz = items.reduce((a, b) => a + (b.size || 0), 0);
    const sub = state.tab === "tests"
      ? `<div class="card-label">${esc(items.map((t) => t.label).join(" · "))}</div><div class="card-meta"><span class="status ${statusClass(items[0].status)}">${esc(items[0].status || "Needs testers")}</span><span>${size(sz)}</span></div>`
      : `<div class="card-meta"><span>${esc(g.id)}${g.versions.length > 1 ? ` <span class="more-ids" title="${esc(g.versions.map((v) => v.id).join(", "))}">+${g.versions.length - 1}</span>` : ""}</span><span>${g.details.rating ? "★ " + g.details.rating.toFixed(1) : size(sz)}</span></div>`;
    return `<article class="card" tabindex="0" data-id="${esc(g.id)}">
      <div class="cover">${coverHTML(g)}${statusDot(items)}<div class="fw-badges">${badges(g)}</div></div>
      <div class="card-body"><div class="card-title" title="${esc(g.title)}">${esc(g.title)}</div>${sub}</div></article>`;
  }

  function render() {
    const all = state.games;
    const count = (k) => all.filter((g) => itemsOf(g, k).length).length;
    $("#n-backports").textContent = count("backports"); $("#n-dlc").textContent = count("dlc"); $("#n-tests").textContent = count("tests");
    $$(".tab").forEach((t) => t.classList.toggle("on", t.dataset.tab === state.tab));
    $("#fw-chips").style.visibility = state.tab === "backports" ? "" : "hidden";
    $("#test-intro").hidden = state.tab !== "tests";
    $("#grid-title").textContent = { backports: "Backport library", dlc: "DLC library", tests: "Test builds" }[state.tab];

    const files = all.flatMap((g) => itemsOf(g));
    const up = files.filter(linked).length;
    const total = size(files.reduce((a, b) => a + b.size, 0));
    const stat = (n, label, cls = "") => `<span class="stat ${cls}"><b>${n}</b>${label}</span>`;
    const links = up === files.length ? stat("All", "downloads ready", "good") : stat(`${up}/${files.length}`, "with download links");
    $("#stats").innerHTML = state.tab === "dlc"
      ? stat(files.length, "DLC packs") + stat(total, "in total") + links
      : state.tab === "tests"
        ? stat(files.length, "test builds") + stat(files.filter((t) => statusClass(t.status) === "need").length, "need testers")
        : stat(count("backports"), "games") + stat(files.length, "builds") + stat(total, "archived") + links;

    // The "download links" filter only helps while some files still have no link.
    const allLinked = up === files.length;
    if (allLinked && state.links) { state.links = ""; $("#links-filter").value = ""; }
    $("#links-filter").hidden = allLinked;
    // A tab with nothing in it yet: no counters, filters or headings, just a friendly note.
    const tabEmpty = files.length === 0;
    $(".toolbar").hidden = tabEmpty; $("#stats").hidden = tabEmpty; $("#fw-legend").hidden = state.tab !== "backports"; $(".grid-head").hidden = tabEmpty;

    const list = visible();
    $("#grid").innerHTML = list.map(cardHTML).join("");
    $("#empty").hidden = list.length > 0;
    $("#empty").innerHTML = tabEmpty && state.tab === "tests"
      ? `<b>No test builds right now.</b><br>New fixes that need testing, like PS5 Pro builds, show up here. Follow on <a href="https://t.me/deckerr977" target="_blank" rel="noopener noreferrer">Telegram</a> to hear when one goes up.`
      : tabEmpty ? "<b>Nothing here yet.</b>" : state.q ? `No games match “${esc(state.q)}”.` : "No games match these filters.";
    $("#count").textContent = `${list.length} ${list.length === 1 ? "game" : "games"}`;

    const showRecent = !state.q && !state.fw && !state.links && state.tab !== "tests";
    $("#recent-wrap").hidden = !showRecent;
    if (showRecent) {
      const recent = all.filter((g) => itemsOf(g).length).map((g) => ({ g, x: newest(itemsOf(g)) }))
        .sort((a, b) => when(b.x).localeCompare(when(a.x))).slice(0, 12);
      $("#recent").innerHTML = recent.map(({ g, x }) => `<div class="wide" tabindex="0" data-id="${esc(g.id)}">
        ${g.bg ? `<img src="covers/${esc(g.id)}_bg.webp" alt="" loading="lazy">` : g.cover ? `<img src="covers/${esc(g.id)}.webp" alt="" loading="lazy">` : placeholder(g)}
        <div class="wide-info"><span class="wide-title">${esc(g.title)}</span><span class="wide-date">${esc(kindOf(x))} · ${esc(when(x).slice(0, 10))}</span></div></div>`).join("");
    }
    $("#foot").textContent = `Private archive · list built ${state.built}`;
  }

  // ---------- details panel ----------
  function linkButtons(x) {
    const links = [];
    if (safeUrl(x.vault)) links.push(`<a class="btn btn-primary btn-sm" href="${esc(x.vault)}" target="_blank" rel="noopener noreferrer" title="Opens the LinkVault page: pick VikingFile or another host there">LinkVault</a>`);
    return links.join("") || `<span class="not-up">Link coming soon</span>`;
  }
  const shaLink = (x) => (x.sha256 ? ` · <a href="#" class="copy-sha" data-sha="${esc(x.sha256)}" title="Copy SHA-256">sha ${esc(x.sha256.slice(0, 10))}…</a>` : "");
  function fileRow(x, kind) {
    const tag = kind === "dlc" ? `<span class="badge dlc">DLC</span>` : `<span class="badge ${fwClass(x.tier)}">${esc(fwShort(x.tier))}</span>`;
    const meta = [x.version && "v" + x.version, size(x.size), x.added && "added " + x.added, kind === "dlc" && x.contents].filter(Boolean).map(esc).join(" · ");
    return `<div class="build">${tag}
      <div class="build-info"><div class="build-file" title="${esc(x.file)}">${esc(x.file)}</div><div class="build-meta">${meta}${shaLink(x)}</div></div>
      <div class="build-links">${linkButtons(x)}</div></div>`;
  }
  function testRow(x, i) {
    const meta = [x.target, x.version && "v" + x.version, size(x.size), x.added && "added " + x.added].filter(Boolean).map(esc).join(" · ");
    return `<div class="build test-row"><span class="status ${statusClass(x.status)}">${esc(x.status || "Needs testers")}</span>
      <div class="build-info"><div class="build-file" title="${esc(x.file)}">${esc(x.label || x.file)}</div><div class="build-meta">${meta}${shaLink(x)}</div>
      ${x.notes ? `<div class="test-notes">${esc(x.notes)}</div>` : ""}</div>
      <div class="build-links">${linkButtons(x)}<button class="btn btn-sm btn-accent" data-result="${i}">Send test result</button></div></div>`;
  }

  // Rows of a game with several title IDs (regions, companion apps) get a heading per ID.
  function byVersion(g, rows, row) {
    if (g.versions.length < 2) return rows.map(row).join("");
    return g.versions.map((v) => {
      const mine = rows.map((x, i) => [x, i]).filter(([x]) => x.pid === v.id);
      if (!mine.length) return "";
      return `<div class="ver-head"><b>${esc(v.id)}</b>${v.region ? `<span>${esc(v.region)}</span>` : ""}${v.title ? `<span class="ver-title">${esc(v.title)}</span>` : ""}</div>` + mine.map(([x, i]) => row(x, i)).join("");
    }).join("");
  }
  const gameOf = (id) => state.games.find((x) => x.id === id) || state.games.find((x) => x.versions.some((v) => v.id === id));

  let current = null;
  function showGame(id) {
    const g = gameOf(id);
    if (!g) return;
    id = g.id;
    current = g;
    $$("#modal .more").forEach((b) => b.remove());
    const d = g.details;
    $("#m-hero").innerHTML = g.bg ? `<img src="covers/${esc(g.id)}_bg.webp" alt="">` : "";
    $("#m-cover").innerHTML = coverHTML(g).replace('loading="lazy"', 'loading="eager"');
    $("#m-title").textContent = g.title;
    $("#m-native").textContent = g.native || "";
    $("#m-native").hidden = !g.native;
    const tags = [["ID", g.id], ["Region", g.region], ["Versions", g.versions.length > 1 ? String(g.versions.length) : ""], ["Publisher", d.publisher || g.publisher], ["Version", g._version], ["Total", size(g._size)]];
    $("#m-tags").innerHTML = tags.filter(([, v]) => v).map(([k, v]) => `<span class="tag">${k} <b>${esc(v)}</b></span>`).join("");

    const facts = [];
    if (d.rating) facts.push(`<span class="stars" title="PlayStation Store rating">★ ${d.rating.toFixed(2)}</span><span>${Number(d.rating_count || 0).toLocaleString()} ratings</span>`);
    if (d.age_rating) facts.push(`<span class="age">${safeUrl(d.age_rating_img) ? `<img src="${esc(d.age_rating_img)}" alt="" loading="lazy">` : ""}${esc(d.age_rating)}${d.age_descriptors ? ` · ${esc(d.age_descriptors.join(", "))}` : ""}</span>`);
    if (d.release) facts.push(`<span>Released ${esc(d.release)}</span>`);
    (d.genres || []).forEach((x) => facts.push(`<span class="genre">${esc(x)}</span>`));
    $("#m-facts").innerHTML = facts.join("");

    const h = [["Main story", d.hltb_main], ["Main + extras", d.hltb_plus], ["Completionist", d.hltb_100]];
    $("#m-hltb").innerHTML = h.some(([, v]) => v)
      ? h.map(([k, v]) => `<div class="hltb-cell"><b>${v ? v + " h" : "—"}</b><span>${k}</span></div>`).join("") : "";

    $("#m-trailer-wrap").innerHTML = safeUrl(d.trailer)
      ? `<video controls preload="none" playsinline ${g.bg ? `poster="covers/${esc(g.id)}_bg.webp"` : ""}><source src="${esc(d.trailer)}" type="video/mp4"></video>` : "";

    const desc = $("#m-desc");
    desc.textContent = d.description || "";
    desc.classList.add("clamp");
    if (d.description && d.description.length > 320) {
      const more = document.createElement("button"); more.className = "more"; more.textContent = "Read more";
      more.onclick = () => { desc.classList.remove("clamp"); more.remove(); };
      desc.after(more);
    }
    $("#m-shots").innerHTML = (d.screenshots || []).filter(safeUrl).map((u) => `<a href="${esc(u)}" target="_blank" rel="noopener noreferrer"><img src="${esc(u)}?w=480" alt="" loading="lazy"></a>`).join("");
    $("#m-notes").textContent = g.notes || "";

    $("#m-tests-wrap").hidden = !g.tests.length;
    $("#m-tests").innerHTML = byVersion(g, g.tests, testRow);
    $("#m-builds-wrap").hidden = !g.builds.length;
    $("#m-builds").innerHTML = byVersion(g, g.builds, (b) => fileRow(b, "build"));
    $("#m-dlc-wrap").hidden = !g.dlc.length;
    $("#m-dlc").innerHTML = byVersion(g, g.dlc, (x) => fileRow(x, "dlc"));

    const src = [];
    if (safeUrl(d.store_url)) src.push(`<a href="${esc(d.store_url)}" target="_blank" rel="noopener noreferrer">PlayStation Store</a>`);
    if (d.hltb_id) src.push(`<a href="https://howlongtobeat.com/game/${encodeURIComponent(d.hltb_id)}" target="_blank" rel="noopener noreferrer">HowLongToBeat</a>`);
    $("#m-sources").innerHTML = src.length ? "Details: " + src.join(" · ") : "";

    $("#modal").hidden = false;
    $(".modal-card").scrollTop = 0;
    document.body.style.overflow = "hidden";
    $(".modal-x").focus();
    if (state.tab === "tests" && g.tests.length) setTimeout(() => $("#m-tests-wrap").scrollIntoView({ block: "start" }), 50);
    if (location.hash !== "#" + id) history.replaceState(null, "", "#" + id);
  }
  function closeModal() {
    $("#modal").hidden = true; document.body.style.overflow = "";
    $$("#modal video").forEach((v) => v.pause());
    $$("#modal .more").forEach((b) => b.remove());
    current = null;
    if (location.hash) history.replaceState(null, "", location.pathname + location.search);
  }
  function routeFromHash() {
    const id = decodeURIComponent(location.hash.slice(1));
    if (/^PPSA\d{5}$/i.test(id)) showGame(id.toUpperCase());
  }

  // ---------- message forms ----------
  const CONSOLES = { pick: ["PS5", "PS5 Pro"] };
  const HINTS = { fw: "e.g. 4.03", id: "e.g. PPSA01234", version: "e.g. 01.002.000", game: "" };
  const FORMS = {
    request: {
      title: "Request a backport",
      sub: "Tell me which game you want backported. Fill in what you know.",
      fields: [["game", "Game name", "text", true, "full"], ["id", "Title ID (PPSA…)", "text"], ["version", "Game version", "text"],
        ["fw", "Your firmware", "text"], ["console", "Your console", CONSOLES], ["notes", "Anything else", "area", false, "full"]],
      head: "BACKPORT REQUEST",
    },
    report: {
      title: "Report an issue",
      sub: "Something not working? Tell me what happened and on which console.",
      fields: [["game", "Game", "text", true, "full"], ["build", "Which build", "builds", false, "full"], ["fw", "Your firmware", "text"],
        ["console", "Your console", CONSOLES], ["what", "What happened", "area", true, "full"]],
      head: "ISSUE REPORT",
    },
    result: {
      title: "Send a test result",
      sub: "Thanks for testing! Tell me how it went.",
      fields: [["game", "Game", "text", true, "full"], ["build", "Test build", "text", true, "full"],
        ["result", "Result", { pick: ["Works", "Partly works", "Does not work"] }, true, "full"], ["console", "Your console", CONSOLES],
        ["fw", "Your firmware", "text", true], ["notes", "Details (what you tried, where it failed)", "area", false, "full"]],
      head: "TEST RESULT",
    },
  };
  let formType = "request";
  function openForm(type, preset = {}) {
    formType = type;
    const f = FORMS[type];
    $("#f-title").textContent = f.title; $("#f-sub").textContent = f.sub; $("#f-out").hidden = true;
    const g = preset.game ? state.games.find((x) => x.title === preset.game) : null;
    $("#f-fields").innerHTML = f.fields.map(([name, label, kind, req, cls]) => {
      const r = req ? "required" : "";
      let input;
      if (kind === "area") input = `<textarea name="${name}" ${r}></textarea>`;
      else if (kind && kind.pick) {
        // A row of buttons: one tap, nothing to open.
        input = `<span class="pick" role="radiogroup">${kind.pick.map((o, i) =>
          `<input type="radio" name="${name}" id="f-${name}-${i}" value="${esc(o)}" ${r && !i ? "required" : ""}><label for="f-${name}-${i}">${esc(o)}</label>`).join("")}</span>`;
        return `<div class="field ${cls || ""}"><span class="f-label">${esc(label)}${req ? " *" : ""}</span>${input}</div>`;
      }
      else if (Array.isArray(kind)) input = `<select name="${name}" ${r}><option value="">Choose…</option>${kind.map((o) => `<option>${esc(o)}</option>`).join("")}</select>`;
      else if (kind === "builds") {
        const files = g ? [...g.builds, ...g.dlc, ...g.tests].map((x) => x.file) : [];
        input = files.length ? `<select name="${name}"><option value="">Not sure</option>${files.map((o) => `<option>${esc(o)}</option>`).join("")}</select>` : `<input name="${name}" type="text">`;
      } else input = `<input name="${name}" type="text" ${r} placeholder="${esc(HINTS[name] || "")}">`;
      return `<label class="${cls || ""}">${esc(label)}${req ? " *" : ""}${input}</label>`;
    }).join("");
    for (const [k, v] of Object.entries(preset)) {
      const radio = v && $$(`#f-fields input[type=radio][name="${k}"]`).find((el) => el.value === v);
      if (radio) { radio.checked = true; continue; }
      const el = $(`#f-fields [name="${k}"]`); if (el && el.type !== "radio") el.value = v;
    }
    $("#form-modal").hidden = false;
    document.body.style.overflow = "hidden";
    const first = $$("#f-fields input:not([type=radio]), #f-fields select, #f-fields textarea").find((el) => !el.value);
    (first || $("#f-fields input"))?.focus();
  }
  function closeForm() { $("#form-modal").hidden = true; if ($("#modal").hidden) document.body.style.overflow = ""; }
  function composeMessage() {
    const f = FORMS[formType];
    const lines = [`[${f.head}]`];
    for (const [name, label] of f.fields) {
      const el = $(`#f-fields [name="${name}"]:checked`) || $(`#f-fields [name="${name}"]:not([type=radio])`);
      const v = (el?.value || "").trim();
      if (v) lines.push(`${label.replace(/ \(.*\)$/, "")}: ${v}`);
    }
    return lines.join("\n");
  }

  // ---------- events ----------
  let wired = false;
  function wire() {
    if (wired) return; wired = true;
    $("#q").addEventListener("input", (e) => { state.q = e.target.value; render(); });
    $("#sort").addEventListener("change", (e) => { state.sort = e.target.value; render(); });
    $("#links-filter").addEventListener("change", (e) => { state.links = e.target.value; render(); });
    $$("#fw-chips .chip").forEach((c) => c.addEventListener("click", () => {
      state.fw = c.dataset.fw; $$("#fw-chips .chip").forEach((x) => x.classList.toggle("on", x === c)); render();
    }));
    $$(".tab").forEach((t) => t.addEventListener("click", () => { state.tab = t.dataset.tab; render(); }));
    const openFrom = (e) => { const el = e.target.closest("[data-id]"); if (el) showGame(el.dataset.id); };
    $("#grid").addEventListener("click", openFrom);
    $("#recent").addEventListener("click", openFrom);
    document.addEventListener("keydown", (e) => {
      if (e.key === "Enter" && e.target.matches?.(".card,.wide")) showGame(e.target.dataset.id);
      if (e.key === "Escape") { if (!$("#form-modal").hidden) closeForm(); else if (!$("#modal").hidden) closeModal(); }
      const typing = /INPUT|SELECT|TEXTAREA/.test(document.activeElement?.tagName);
      if (!$("#form-modal").hidden) return;
      if ((e.key === "/" && !typing) || ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "f")) {
        e.preventDefault(); if (!$("#modal").hidden) closeModal(); $("#q").focus(); $("#q").select();
      }
    });
    $$("[data-close]").forEach((el) => el.addEventListener("click", closeModal));
    $$("[data-fclose]").forEach((el) => el.addEventListener("click", closeForm));
    $("#modal").addEventListener("click", (e) => {
      const a = e.target.closest(".copy-sha");
      if (a) { e.preventDefault(); copy(a.dataset.sha).then(() => toast("SHA-256 copied")); return; }
      const r = e.target.closest("[data-result]");
      if (r && current) {
        const t = current.tests[+r.dataset.result];
        openForm("result", { game: current.title, build: t.label || t.file, console: /pro/i.test(t.target) ? "PS5 Pro" : "" });
      }
    });
    $("#m-report").addEventListener("click", () => current && openForm("report", { game: current.title }));
    $$("[data-form]").forEach((b) => b.addEventListener("click", () => openForm(b.dataset.form)));
    let sendVia = "tg";
    $$("[data-send]").forEach((b) => b.addEventListener("click", () => (sendVia = b.dataset.send)));
    $("#msg-form").addEventListener("submit", async (e) => {
      e.preventDefault();
      const text = composeMessage();
      $("#f-text").textContent = text; $("#f-out").hidden = false;
      await copy(text);
      if (sendVia === "tg") { window.open(TELEGRAM, "_blank", "noopener"); toast("Copied. Paste it in the Telegram chat."); }
      else toast(`Copied. Send it to ${DISCORD} on Discord.`, 4000);
    });
    const discord = (e) => { e.preventDefault(); copy(DISCORD).then(() => toast(`Discord username copied: ${DISCORD}`)); };
    $("#discord-btn").addEventListener("click", discord);
    $("#discord-foot").addEventListener("click", discord);
    $("#random-btn").addEventListener("click", () => {
      const list = visible(); if (list.length) showGame(list[Math.floor(Math.random() * list.length)].id);
    });
    $("#lock-btn").addEventListener("click", () => { localStorage.removeItem(KEY_STORE); location.hash = ""; location.reload(); });
    window.addEventListener("hashchange", () => { if (location.hash) routeFromHash(); else if (!$("#modal").hidden) closeModal(); });
  }

  boot();
})();
