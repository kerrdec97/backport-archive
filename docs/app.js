"use strict";
(() => {
  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => [...el.querySelectorAll(s)];
  const KEY_STORE = "bpa.key.v1";

  const state = { games: [], built: "", tab: "backports", fw: "", q: "", sort: "az", links: "" };

  // ---------- helpers ----------
  const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  const b64 = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));
  const toB64 = (buf) => btoa(String.fromCharCode(...new Uint8Array(buf)));
  function size(n) {
    if (!n) return "—";
    const u = ["B", "KB", "MB", "GB", "TB"]; let i = 0;
    while (n >= 1024 && i < u.length - 1) { n /= 1024; i++; }
    return (i < 2 ? n.toFixed(0) : n.toFixed(1)) + " " + u[i];
  }
  const fwClass = (t) => (/pro/i.test(t) ? "pro" : /5/.test(t) ? "fw5" : "fw4");
  const fwShort = (t) => (/pro/i.test(t) ? "PRO" : /5/.test(t) ? "FW5+" : /standalone/i.test(t) ? "FW4 SA" : "FW4");
  function hue(str) { let h = 0; for (const c of str) h = (h * 31 + c.charCodeAt(0)) % 360; return h; }
  function placeholder(g) {
    const initials = g.title.replace(/[^\p{L}\p{N} ]/gu, "").split(/\s+/).filter(Boolean).slice(0, 2).map((w) => [...w][0]).join("").toUpperCase() || "?";
    const h = hue(g.id);
    return `<div class="placeholder" style="background:linear-gradient(135deg,hsl(${h} 55% 32%),hsl(${(h + 60) % 360} 60% 18%))">${esc(initials)}</div>`;
  }
  function coverHTML(g) {
    return g.cover ? `<img src="covers/${esc(g.id)}.webp" alt="" loading="lazy" decoding="async">` : placeholder(g);
  }
  function toast(msg) {
    const t = $("#toast"); t.textContent = msg; t.hidden = false;
    clearTimeout(toast.t); toast.t = setTimeout(() => (t.hidden = true), 1800);
  }

  // ---------- unlock ----------
  async function loadBlob() {
    const r = await fetch("data.enc.json", { cache: "no-store" });
    if (!r.ok) throw new Error("data.enc.json not found (run tools/build_site.py)");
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

  function open(data) {
    state.games = data.games.map((g) => {
      const items = [...g.builds, ...g.dlc];
      return {
        ...g,
        _search: (g.title + " " + g.id + " " + (g.publisher || "")).toLowerCase(),
        _size: items.reduce((a, b) => a + (b.size || 0), 0),
        _added: items.reduce((a, b) => (b.added > a ? b.added : a), ""),
        _version: g.builds.concat(g.dlc).map((b) => b.version).filter(Boolean).sort().pop() || "",
      };
    });
    state.built = data.built;
    $("#lock").hidden = true; $("#app").hidden = false;
    $("#pw").value = "";
    wire(); render(); routeFromHash();
  }

  // ---------- filtering ----------
  const itemsOf = (g, tab = state.tab) => (tab === "dlc" ? g.dlc : g.builds);
  const linked = (x) => !!(x.vault || x.viking);

  function visible() {
    const q = state.q.trim().toLowerCase();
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
      new: (a, b) => b._added.localeCompare(a._added) || a.title.localeCompare(b.title),
      size: (a, b) => b._size - a._size,
      id: (a, b) => a.id.localeCompare(b.id),
    }[state.sort];
    return list.sort(by);
  }

  // ---------- render ----------
  function statusDot(items) {
    const n = items.filter(linked).length;
    const cls = n === 0 ? "none" : n === items.length ? "ok" : "part";
    const title = n === 0 ? "Not uploaded yet" : n === items.length ? "All files uploaded" : `${n} of ${items.length} uploaded`;
    return `<span class="dot ${cls}" title="${title}"></span>`;
  }
  function badges(g) {
    if (state.tab === "dlc") return `<span class="badge dlc">DLC</span>`;
    const tiers = [...new Set(g.builds.map((b) => fwShort(b.tier)))];
    return tiers.map((t) => `<span class="badge ${fwClass(t)}">${t}</span>`).join("");
  }
  function cardHTML(g) {
    const items = itemsOf(g);
    const sz = items.reduce((a, b) => a + (b.size || 0), 0);
    return `<article class="card" tabindex="0" data-id="${esc(g.id)}">
      <div class="cover">${coverHTML(g)}${statusDot(items)}<div class="fw-badges">${badges(g)}</div></div>
      <div class="card-body"><div class="card-title">${esc(g.title)}</div>
      <div class="card-meta"><span>${esc(g.id)}</span><span>${size(sz)}</span></div></div></article>`;
  }

  function render() {
    const all = state.games;
    const nB = all.filter((g) => g.builds.length).length, nD = all.filter((g) => g.dlc.length).length;
    $("#n-backports").textContent = nB; $("#n-dlc").textContent = nD;
    $$(".tab").forEach((t) => t.classList.toggle("on", t.dataset.tab === state.tab));
    $("#fw-chips").style.visibility = state.tab === "dlc" ? "hidden" : "";
    $("#grid-title").textContent = state.tab === "dlc" ? "DLC library" : "Backport library";

    const files = all.flatMap((g) => itemsOf(g));
    const up = files.filter(linked).length;
    $("#stats").innerHTML = state.tab === "dlc"
      ? `<b>${files.length}</b> DLC packs · <b>${size(files.reduce((a, b) => a + b.size, 0))}</b> · <b>${up}</b> uploaded`
      : `<b>${nB}</b> games · <b>${files.length}</b> builds · <b>${size(files.reduce((a, b) => a + b.size, 0))}</b> · <b>${up}</b> of ${files.length} uploaded`;

    const list = visible();
    $("#grid").innerHTML = list.map(cardHTML).join("");
    $("#empty").hidden = list.length > 0;
    $("#count").textContent = `${list.length} ${list.length === 1 ? "game" : "games"}`;

    const showRecent = !state.q && !state.fw && !state.links;
    $("#recent-wrap").hidden = !showRecent;
    if (showRecent) {
      const recent = all.filter((g) => itemsOf(g).length)
        .map((g) => ({ g, d: itemsOf(g).reduce((a, b) => (b.added > a ? b.added : a), "") }))
        .sort((a, b) => b.d.localeCompare(a.d)).slice(0, 12);
      $("#recent").innerHTML = recent.map(({ g, d }) => `<div class="wide" tabindex="0" data-id="${esc(g.id)}">
        ${g.bg ? `<img src="covers/${esc(g.id)}_bg.webp" alt="" loading="lazy">` : g.cover ? `<img src="covers/${esc(g.id)}.webp" alt="" loading="lazy">` : placeholder(g)}
        <div class="wide-info"><span class="wide-title">${esc(g.title)}</span><span class="wide-date">${esc(d)}</span></div></div>`).join("");
    }
    $("#foot").textContent = `Private archive · list built ${state.built}`;
  }

  // ---------- details ----------
  function fileRow(x, isDlc) {
    const tag = isDlc ? `<span class="badge dlc">DLC</span>` : `<span class="badge ${fwClass(x.tier)}">${esc(fwShort(x.tier))}</span>`;
    const links = [];
    if (x.vault) links.push(`<a class="btn btn-primary btn-sm" href="${esc(x.vault)}" target="_blank" rel="noopener noreferrer">Mirrors</a>`);
    if (x.viking) links.push(`<a class="btn btn-sm" href="${esc(x.viking)}" target="_blank" rel="noopener noreferrer">VikingFile</a>`);
    const meta = [x.version && "v" + x.version, size(x.size), x.added && "added " + x.added, isDlc && x.contents].filter(Boolean).map(esc).join(" · ");
    return `<div class="build">${tag}
      <div class="build-info"><div class="build-file" title="${esc(x.file)}">${esc(x.file)}</div>
        <div class="build-meta">${meta}${x.sha256 ? ` · <a href="#" class="copy-sha" data-sha="${esc(x.sha256)}" title="Copy SHA-256">sha ${esc(x.sha256.slice(0, 10))}…</a>` : ""}</div></div>
      <div class="build-links">${links.join("") || `<span class="not-up">Not uploaded yet</span>`}</div></div>`;
  }

  function showGame(id) {
    const g = state.games.find((x) => x.id === id);
    if (!g) return;
    $("#m-hero").innerHTML = g.bg ? `<img src="covers/${esc(g.id)}_bg.webp" alt="">` : "";
    $("#m-cover").innerHTML = coverHTML(g);
    $("#m-title").textContent = g.title;
    const tags = [["ID", g.id], ["Region", g.region], ["Publisher", g.publisher], ["Version", g._version], ["Total", size(g._size)]];
    $("#m-tags").innerHTML = tags.filter(([, v]) => v).map(([k, v]) => `<span class="tag">${k} <b>${esc(v)}</b></span>`).join("");
    $("#m-notes").textContent = g.notes || "";
    $("#m-builds-wrap").hidden = !g.builds.length;
    $("#m-builds").innerHTML = g.builds.map((b) => fileRow(b, false)).join("");
    $("#m-dlc-wrap").hidden = !g.dlc.length;
    $("#m-dlc").innerHTML = g.dlc.map((d) => fileRow(d, true)).join("");
    $("#modal").hidden = false;
    document.body.style.overflow = "hidden";
    $(".modal-x").focus();
    if (location.hash !== "#" + id) history.replaceState(null, "", "#" + id);
  }
  function closeModal() {
    $("#modal").hidden = true; document.body.style.overflow = "";
    if (location.hash) history.replaceState(null, "", location.pathname + location.search);
  }
  function routeFromHash() {
    const id = decodeURIComponent(location.hash.slice(1));
    if (/^PPSA\d{5}$/i.test(id)) showGame(id.toUpperCase());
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
      if (e.key === "Escape" && !$("#modal").hidden) closeModal();
      const typing = /INPUT|SELECT|TEXTAREA/.test(document.activeElement?.tagName);
      if ((e.key === "/" && !typing) || ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "f")) {
        e.preventDefault(); if (!$("#modal").hidden) closeModal(); $("#q").focus(); $("#q").select();
      }
    });
    $$("[data-close]").forEach((el) => el.addEventListener("click", closeModal));
    $("#modal").addEventListener("click", (e) => {
      const a = e.target.closest(".copy-sha"); if (!a) return;
      e.preventDefault(); navigator.clipboard.writeText(a.dataset.sha).then(() => toast("SHA-256 copied"));
    });
    $("#random-btn").addEventListener("click", () => {
      const list = visible(); if (list.length) showGame(list[Math.floor(Math.random() * list.length)].id);
    });
    $("#lock-btn").addEventListener("click", () => { localStorage.removeItem(KEY_STORE); location.hash = ""; location.reload(); });
    window.addEventListener("hashchange", () => { if (location.hash) routeFromHash(); else if (!$("#modal").hidden) closeModal(); });
  }

  boot();
})();
