// Backport Archive inbox relay (Cloudflare Worker).
// The site's forms POST here; each message becomes an issue in the PRIVATE repo
// kerrdec97/backport-inbox, which only the owner can see.
//
// Files: nothing is stored on Cloudflare. /submit returns a signed ticket for the files named in the
// message, POST /slot gives the browser upload addresses for one of them, and the browser sends the file
// straight to VikingFile. Some networks refuse the file host's upload address, so a part that cannot go
// straight there may be sent to /part instead, which passes it on as it comes in (still nothing stored).
// POST /done finishes the uploads in the owner's account and adds the links to the private issue as a
// comment, with the reason for every file that did not arrive.
//
// Secrets (set with `wrangler secret put`, never in this file):
//   GITHUB_TOKEN      fine-grained token: Issues read/write on kerrdec97/backport-inbox only
//   TURNSTILE_SECRET  Cloudflare Turnstile secret key (the "verify you're human" check)
//   UPLOAD_KEY        random key that signs the upload tickets
//   VIKING_USER       VikingFile user hash, so files land in the owner's account (never sent to the browser)

const REPO = "kerrdec97/backport-inbox";
const ALLOWED_ORIGINS = ["https://kerrdec97.github.io", "http://localhost:8765", "http://localhost:8766"];
const TYPES = {
  request: { label: "request", name: "Backport request" },
  dlc: { label: "dlc-request", name: "DLC request" },
  report: { label: "report", name: "Issue report" },
  result: { label: "test-result", name: "Test result" },
};
const MAX_FIELDS = 20;
const MAX_VALUE = 4000;
const MAX_TOTAL = 12000;
const MAX_FILES = 5;
const FILE_MAX = 2 * 1024 * 1024 * 1024;
const TICKET_MS = 6 * 3600 * 1000;
const EXT = /\.(zip|7z|rar|gz|txt|log|json|prosperodmp|orbisdmp|png|jpe?g|webp|heic|mp4|mov|webm)$/i;
const VIKING = "https://vikingfile.com/api";
const UPLOADS_PER_WINDOW = 300; // five files of ten parts, every part tried a few times
const PART_MAX = 95 * 1024 * 1024; // Cloudflare takes at most 100 MB in one request
// A light per-instance limit on top of Turnstile: a few sends per address per 10 minutes.
const WINDOW_MS = 10 * 60 * 1000;
const PER_WINDOW = 5;
const recent = new Map();

function cors(origin) {
  const ok = ALLOWED_ORIGINS.includes(origin);
  return {
    "Access-Control-Allow-Origin": ok ? origin : ALLOWED_ORIGINS[0],
    "Access-Control-Allow-Methods": "POST, OPTIONS",
    "Access-Control-Allow-Headers": "Content-Type",
    "Access-Control-Max-Age": "86400",
    Vary: "Origin",
  };
}
function reply(origin, status, body) {
  return new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json", ...cors(origin) } });
}
// Plain text only: no @mentions (they would notify people), no HTML, no markdown tricks.
function clean(s, max) {
  return String(s ?? "")
    .replace(/[\u0000-\u0008\u000B\u000C\u000E-\u001F\u007F]/g, "")
    .replace(/@/g, "@\u200B")
    .replace(/</g, "&lt;").replace(/>/g, "&gt;")
    .trim()
    .slice(0, max);
}
function limited(key, max = PER_WINDOW) {
  const now = Date.now();
  const hits = (recent.get(key) || []).filter((t) => now - t < WINDOW_MS);
  if (hits.length >= max) return true;
  hits.push(now);
  if (recent.size > 5000) recent.clear();
  recent.set(key, hits);
  return false;
}

const b64url = (bytes) => btoa(String.fromCharCode(...new Uint8Array(bytes))).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
const unb64url = (s) => Uint8Array.from(atob(s.replace(/-/g, "+").replace(/_/g, "/")), (c) => c.charCodeAt(0));
const hmacKey = (env) => crypto.subtle.importKey("raw", new TextEncoder().encode(env.UPLOAD_KEY), { name: "HMAC", hash: "SHA-256" }, false, ["sign", "verify"]);
export async function sign(env, data) {
  const body = new TextEncoder().encode(JSON.stringify(data));
  return b64url(body) + "." + b64url(await crypto.subtle.sign("HMAC", await hmacKey(env), body));
}
async function unsign(env, token, kind) {
  try {
    const [b, sig] = String(token || "").split(".");
    const body = unb64url(b);
    if (!(await crypto.subtle.verify("HMAC", await hmacKey(env), unb64url(sig), body))) return null;
    const data = JSON.parse(new TextDecoder().decode(body));
    return data.kind === kind && data.exp > Date.now() ? data : null;
  } catch { return null; }
}
const safeName = (s) => String(s || "").split(/[\\/]/).pop().replace(/[^A-Za-z0-9 ._()-]/g, "_").replace(/^\.+/, "").slice(-120);
const human = (n) => (n < 1024 * 1024 ? Math.max(1, Math.round(n / 1024)) + " KB" : (n / 1024 / 1024).toFixed(1) + " MB");
function readFiles(list) {
  if (list === undefined) return [];
  if (!Array.isArray(list) || list.length > MAX_FILES) return null;
  const out = [];
  for (const f of list) {
    const name = safeName(f?.name), size = f?.size;
    if (!EXT.test(name) || !Number.isInteger(size) || size < 1 || size > FILE_MAX) return null;
    out.push({ id: b64url(crypto.getRandomValues(new Uint8Array(18))), name, size });
  }
  return out;
}
function github(env, path, body) {
  return fetch(`https://api.github.com/repos/${REPO}${path}`, {
    method: "POST",
    headers: {
      Authorization: `Bearer ${env.GITHUB_TOKEN}`,
      Accept: "application/vnd.github+json",
      "X-GitHub-Api-Version": "2022-11-28",
      "User-Agent": "backport-archive-inbox",
      "Content-Type": "application/json",
    },
    body: JSON.stringify(body),
  });
}
async function viking(path, fields) {
  const r = await fetch(VIKING + path, { method: "POST", headers: { "User-Agent": "backport-archive/1.0" }, body: new URLSearchParams(fields) });
  if (!r.ok) throw new Error("VikingFile " + r.status);
  return r.json();
}
// A reason sent by the browser, as plain words in the issue.
const reason = (s) => clean(s, 200).replace(/[`*_[\]()#|\\\r\n]/g, " ").replace(/\s+/g, " ").trim();

// Upload addresses for one file. The account hash stays here.
async function slot(data, env, origin) {
  const t = await unsign(env, data?.ticket, "ticket");
  const f = t?.files.find((x) => x.id === data.id);
  if (!f) return reply(origin, 403, { ok: false, error: "This upload is not allowed or has expired." });
  let why = "";
  for (let n = 0; n < 3; n++) {
    if (n) await new Promise((ok) => setTimeout(ok, 800 * n));
    try {
      const v = await viking("/get-upload-url", { size: f.size });
      const via = await Promise.all(v.urls.map((url, i) => {
        const len = Math.min(v.partSize, f.size - i * v.partSize);
        return len > 0 && len <= PART_MAX ? sign(env, { kind: "part", exp: t.exp, url, len }) : null;
      }));
      return reply(origin, 200, {
        ok: true, urls: v.urls, partSize: v.partSize, via,
        slot: await sign(env, { kind: "slot", exp: t.exp, id: f.id, key: v.key, uploadId: v.uploadId, n: v.urls.length }),
      });
    } catch (err) { why = /^VikingFile \d+$/.test(err?.message) ? ` (${err.message})` : ""; }
  }
  return reply(origin, 502, { ok: false, error: `The file host is not answering${why}.` });
}
// The second route for one part: only to the address in the signed token, and only with exactly its size.
async function part(request, env, origin, token) {
  const p = await unsign(env, token, "part");
  if (!p) return reply(origin, 403, { ok: false, error: "This upload is not allowed or has expired." });
  if (!request.body || Number(request.headers.get("Content-Length")) !== p.len) return reply(origin, 400, { ok: false, error: "The part has the wrong size." });
  try {
    const { readable, writable } = new FixedLengthStream(p.len);
    request.body.pipeTo(writable).catch(() => {});
    const r = await fetch(p.url, { method: "PUT", body: readable, redirect: "manual" });
    const etag = r.headers.get("ETag");
    if (!r.ok || !etag) return reply(origin, 502, { ok: false, error: `The file host refused the part (${r.status}).` });
    return reply(origin, 200, { ok: true, etag });
  } catch {
    return reply(origin, 502, { ok: false, error: "The part did not reach the file host." });
  }
}
async function done(data, env, origin) {
  const t = await unsign(env, data?.ticket, "ticket");
  const sent = Array.isArray(data?.files) ? data.files.slice(0, MAX_FILES) : [];
  const problems = Array.isArray(data?.problems) ? data.problems.slice(0, MAX_FILES) : [];
  // v 2 (the site since 25 Dec 2026) names every file of this round, so a second try speaks of its own files only.
  const named = (f) => [...sent, ...problems].some((x) => x?.id === f.id);
  const round = (t?.files || []).filter((f) => data?.v !== 2 || named(f));
  if (!t || !round.length || (data?.v !== 2 && !sent.length)) return reply(origin, 403, { ok: false, error: "This upload is not allowed or has expired." });
  const lines = [], failed = [], failedIds = [];
  for (const f of round) {
    const s = sent.find((x) => x?.id === f.id);
    try {
      if (!s) throw new Error("not sent");
      const v = await unsign(env, s.slot, "slot");
      if (v?.id !== f.id || !Array.isArray(s.etags) || s.etags.length !== v.n) throw new Error("bad slot");
      const fields = [["key", v.key], ["uploadId", v.uploadId], ["name", `Report ${t.issue} - ${f.name}`], ["user", env.VIKING_USER], ["path", "Backport reports"]];
      s.etags.forEach((e, i) => fields.push([`parts[${i}][PartNumber]`, String(i + 1)], [`parts[${i}][ETag]`, String(e).slice(0, 100)]));
      const r = await viking("/complete-upload", fields);
      if (!/^https:\/\/(www\.)?vikingfile\.com\//.test(r.url || "")) throw new Error("no link");
      const note = reason(s.note);
      lines.push(`- [${f.name}](${r.url}) (${human(f.size)})${note ? ` - sent by the second route, the direct one failed: ${note}` : ""}`);
    } catch (err) {
      const why = reason(problems.find((x) => x?.id === f.id)?.why) || (s ? reason(err?.message) : "");
      failed.push(f.name + (why ? ` (${human(f.size)}, ${why})` : "")); failedIds.push(f.id);
    }
  }
  const body = [
    lines.length ? `**Attached files**\n${lines.join("\n")}` : "",
    failed.length ? `**Did not arrive:** ${failed.join(", ")}` : "",
    lines.length ? "_From an unknown sender: scan before opening._" : "",
  ].filter(Boolean).join("\n\n");
  const gh = await github(env, `/issues/${t.issue}/comments`, { body });
  if (!gh.ok) return reply(origin, 502, { ok: false, error: "The files arrived but could not be added to your message." });
  return reply(origin, 200, { ok: true, saved: lines.length, failed, failedIds });
}
export default {
  async fetch(request, env) {
    const origin = request.headers.get("Origin") || "";
    if (request.method === "OPTIONS") return new Response(null, { status: 204, headers: cors(origin) });
    const url = new URL(request.url);
    const post = request.method === "POST" && ["/submit", "/slot", "/part", "/done"].includes(url.pathname);
    if (!post) return reply(origin, 404, { ok: false, error: "Not found" });
    if (!ALLOWED_ORIGINS.includes(origin)) return reply(origin, 403, { ok: false, error: "Not allowed" });
    const ip = request.headers.get("CF-Connecting-IP") || "unknown";
    if (url.pathname !== "/submit" && limited("upload " + ip, UPLOADS_PER_WINDOW)) return reply(origin, 429, { ok: false, error: "Too many uploads. Please wait a few minutes." });
    if (url.pathname === "/part") return part(request, env, origin, url.searchParams.get("t"));
    if (url.pathname !== "/submit") {
      const data = await request.json().catch(() => null);
      return url.pathname === "/slot" ? slot(data, env, origin) : done(data, env, origin);
    }
    if (limited(ip)) return reply(origin, 429, { ok: false, error: "Too many messages. Please wait a few minutes." });

    let data;
    try {
      if ((request.headers.get("Content-Length") || 0) > 40000) throw new Error("too big");
      data = await request.json();
    } catch {
      return reply(origin, 400, { ok: false, error: "Bad request" });
    }
    const type = TYPES[data?.type];
    const fields = Array.isArray(data?.fields) ? data.fields.slice(0, MAX_FIELDS) : [];
    if (!type || !fields.length) return reply(origin, 400, { ok: false, error: "Bad request" });

    const files = readFiles(data.files);
    if (!files) return reply(origin, 400, { ok: false, error: "One of the files can't be accepted." });

    // Turnstile: proves a person pressed Send.
    const form = new FormData();
    form.append("secret", env.TURNSTILE_SECRET);
    form.append("response", String(data.turnstile || ""));
    form.append("remoteip", ip);
    const ts = await fetch("https://challenges.cloudflare.com/turnstile/v0/siteverify", { method: "POST", body: form }).then((r) => r.json()).catch(() => ({}));
    if (!ts.success) return reply(origin, 403, { ok: false, error: "The human check failed. Please try again." });

    let total = 0;
    const rows = [];
    for (const f of fields) {
      if (!Array.isArray(f) || f.length !== 2) continue;
      const label = clean(f[0], 80), value = clean(f[1], MAX_VALUE);
      if (!label || !value) continue;
      total += value.length;
      if (total > MAX_TOTAL) break;
      rows.push([label, value]);
    }
    if (!rows.length) return reply(origin, 400, { ok: false, error: "The form is empty." });

    const get = (re) => (rows.find(([l]) => re.test(l)) || [])[1] || "";
    const game = get(/^game/i).split("\n")[0].slice(0, 80);
    const id = (get(/title id/i).match(/(?:PPSA|CUSA)\d{5}/i) || [""])[0].toUpperCase();
    const title = `[${type.name}] ${game || "No game given"}${id ? " (" + id + ")" : ""}`;
    const body = [
      `**${type.name}** sent from the Backport Archive site.`,
      "",
      ...rows.map(([l, v]) => `**${l}**\n${v.split("\n").map((line) => "> " + line).join("\n")}\n`),
      "---",
      files.length
        ? `_Sent through the site's form with ${files.length} file(s): ${files.map((f) => f.name).join(", ")}. The links follow in a comment; no comment means the page was closed before the upload ended._`
        : "_Sent through the site's form, with no files attached._",
    ].join("\n");

    const gh = await github(env, "/issues", { title, body, labels: [type.label] });
    if (!gh.ok) return reply(origin, 502, { ok: false, error: "Could not save the message. Please use Telegram or Discord instead." });
    const issue = await gh.json();
    if (!files.length) return reply(origin, 200, { ok: true, ref: issue.number });
    return reply(origin, 200, {
      ok: true, ref: issue.number, files: files.map((f) => f.id),
      ticket: await sign(env, { kind: "ticket", exp: Date.now() + TICKET_MS, issue: issue.number, files }),
    });
  },
};
