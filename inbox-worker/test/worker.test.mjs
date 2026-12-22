// node --test test/worker.test.mjs   (no network: GitHub, Turnstile and VikingFile are stand-ins)
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
const src = readFileSync(new URL("../src/worker.js", import.meta.url), "utf8");
const { default: w, sign } = await import("data:text/javascript;base64," + Buffer.from(src).toString("base64"));
const O = "https://kerrdec97.github.io", B = "https://inbox.example";
const calls = []; let human = true;
globalThis.fetch = async (u, o = {}) => {
  u = String(u); calls.push([u, o]);
  if (u.includes("siteverify")) return Response.json({ success: human });
  if (u.endsWith("/comments")) return Response.json({}, { status: 201 });
  if (u.includes("api.github.com")) return Response.json({ number: 42 }, { status: 201 });
  if (u.endsWith("/get-upload-url")) return Response.json({ urls: ["https://s3/1", "https://s3/2"], partSize: 10, key: "K", uploadId: "U" });
  if (u.endsWith("/complete-upload")) return Response.json({ url: "https://vikingfile.com/f/abc" });
  throw new Error("unexpected " + u);
};
const mk = () => ({ GITHUB_TOKEN: "g", TURNSTILE_SECRET: "t", UPLOAD_KEY: "k".repeat(40), VIKING_USER: "SECRETHASH" });
let ip = 0;
const post = (env, path, body, origin = O) => w.fetch(new Request(B + path, { method: "POST", headers: { Origin: origin, "CF-Connecting-IP": "1.1.1." + ip++ }, body: JSON.stringify(body) }), env);
const submit = (env, files) => post(env, "/submit", { type: "result", turnstile: "x", fields: [["Game", "ASTRO BOT"]], ...(files ? { files } : {}) });
const lastComment = () => JSON.parse(calls.filter(([u]) => u.endsWith("/comments")).at(-1)[1].body).body;

test("message without files works as before", async () => {
  const r = await (await submit(mk())).json(); assert.deepEqual(r, { ok: true, ref: 42 });
});
test("bad files are refused before anything is saved", async () => {
  for (const f of [[{ name: "a.exe", size: 5 }], [{ name: "a.zip.js", size: 5 }], [{ name: "a.zip", size: 0 }], [{ name: "a.zip", size: 3e9 }], [{ name: "a.zip", size: "5" }], Array(6).fill({ name: "a.zip", size: 5 }), "x"]) {
    const n = calls.length; assert.equal((await submit(mk(), f)).status, 400); assert.equal(calls.length, n);
  }
});
test("upload addresses need a valid, unexpired ticket for that file", async () => {
  const env = mk(), id = "a".repeat(24);
  const good = { kind: "ticket", exp: Date.now() + 1e6, issue: 1, files: [{ id, name: "a.zip", size: 10 }] };
  const ask = async (t, i = id) => (await post(env, "/slot", { ticket: t, id: i })).status;
  assert.equal(await ask(await sign(env, good)), 200);
  assert.equal(await ask(await sign(env, good), "b".repeat(24)), 403);
  assert.equal(await ask(await sign(env, { ...good, exp: 1 })), 403);
  assert.equal(await ask(await sign({ UPLOAD_KEY: "other" }, good)), 403);
  assert.equal(await ask(await sign(env, { ...good, kind: "slot" })), 403);
  assert.equal(await ask("junk"), 403);
  assert.equal((await post(env, "/done", { ticket: "junk", files: [{ id }] })).status, 403);
});
test("files end up as links on the message, missing ones are named, the account hash stays hidden", async () => {
  const env = mk(), r = await (await submit(env, [{ name: "C:\\x\\klog (1).zip", size: 10 }, { name: "lost.zip", size: 10 }])).json();
  const text = await (await post(env, "/slot", { ticket: r.ticket, id: r.files[0] })).text(), s = JSON.parse(text);
  const open = (t) => atob(t.split(".")[0].replace(/-/g, "+").replace(/_/g, "/"));
  assert.ok(![text, JSON.stringify(r), open(s.slot), open(r.ticket)].some((x) => x.includes("SECRETHASH")));
  const d = await (await post(env, "/done", { ticket: r.ticket, files: [{ id: r.files[0], slot: s.slot, etags: ['"e1"', '"e2"'] }] })).json();
  assert.deepEqual(d, { ok: true, saved: 1, failed: ["lost.zip"] });
  assert.match(lastComment(), /\[klog \(1\)\.zip\]\(https:\/\/vikingfile\.com\/f\/abc\)[\s\S]*Did not arrive:\*\* lost\.zip/);
  const c = calls.filter(([u]) => u.endsWith("/complete-upload")).at(-1)[1].body;
  assert.equal(c.get("user"), "SECRETHASH"); assert.equal(c.get("name"), "Report 42 - klog (1).zip"); assert.equal(c.get("parts[1][ETag]"), '"e2"');
  const n = calls.length;
  const bad = await (await post(env, "/done", { ticket: r.ticket, files: [{ id: r.files[1], slot: s.slot, etags: ['"e1"', '"e2"'] }, { id: r.files[0], slot: s.slot, etags: ['"e1"'] }] })).json();
  assert.equal(bad.saved, 0); assert.ok(!calls.slice(n).some(([u]) => u.endsWith("/complete-upload")));
});
test("other sites, failed human checks and unknown files are refused", async () => {
  assert.equal((await post(mk(), "/submit", {}, "https://evil.example")).status, 403);
  assert.equal((await post(mk(), "/slot", {}, "https://evil.example")).status, 403);
  human = false; assert.equal((await submit(mk(), [{ name: "a.zip", size: 5 }])).status, 403); human = true;
  assert.equal((await w.fetch(new Request(`${B}/`), mk())).status, 404);
});
