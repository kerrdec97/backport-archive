// Backport Archive inbox relay (Cloudflare Worker).
// The site's forms POST here; each message becomes an issue in the PRIVATE repo
// kerrdec97/backport-inbox, which only the owner can see. Text only: no files are accepted.
//
// Secrets (set with `wrangler secret put`, never in this file):
//   GITHUB_TOKEN      fine-grained token: Issues read/write on kerrdec97/backport-inbox only
//   TURNSTILE_SECRET  Cloudflare Turnstile secret key (the "verify you're human" check)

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
function limited(ip) {
  const now = Date.now();
  const hits = (recent.get(ip) || []).filter((t) => now - t < WINDOW_MS);
  hits.push(now);
  recent.set(ip, hits);
  if (recent.size > 5000) recent.clear();
  return hits.length > PER_WINDOW;
}

export default {
  async fetch(request, env) {
    const origin = request.headers.get("Origin") || "";
    if (request.method === "OPTIONS") return new Response(null, { status: 204, headers: cors(origin) });
    const url = new URL(request.url);
    if (request.method !== "POST" || url.pathname !== "/submit") return reply(origin, 404, { ok: false, error: "Not found" });
    if (!ALLOWED_ORIGINS.includes(origin)) return reply(origin, 403, { ok: false, error: "Not allowed" });
    const ip = request.headers.get("CF-Connecting-IP") || "unknown";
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
    const id = (get(/title id/i).match(/PPSA\d{5}/i) || [""])[0].toUpperCase();
    const title = `[${type.name}] ${game || "No game given"}${id ? " (" + id + ")" : ""}`;
    const body = [
      `**${type.name}** sent from the Backport Archive site.`,
      "",
      ...rows.map(([l, v]) => `**${l}**\n${v.split("\n").map((line) => "> " + line).join("\n")}\n`),
      "---",
      "_Sent through the site's form. Any log files come separately on Telegram or Discord, quoting this issue number._",
    ].join("\n");

    const gh = await fetch(`https://api.github.com/repos/${REPO}/issues`, {
      method: "POST",
      headers: {
        Authorization: `Bearer ${env.GITHUB_TOKEN}`,
        Accept: "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
        "User-Agent": "backport-archive-inbox",
        "Content-Type": "application/json",
      },
      body: JSON.stringify({ title, body, labels: [type.label] }),
    });
    if (!gh.ok) return reply(origin, 502, { ok: false, error: "Could not save the message. Please use Telegram or Discord instead." });
    const issue = await gh.json();
    return reply(origin, 200, { ok: true, ref: issue.number });
  },
};
