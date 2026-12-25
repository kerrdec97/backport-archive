// node --test test/worker.test.mjs   (no network: GitHub, Turnstile and VikingFile are stand-ins)
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
const src = readFileSync(new URL("../src/worker.js", import.meta.url), "utf8");
const { default: w, sign } = await import("data:text/javascript;base64," + Buffer.from(src).toString("base64"));
const O = "https://kerrdec97.github.io", B = "https://inbox.example";
const calls = []; let human = true, hostDown = 0, partStatus = 200;
globalThis.FixedLengthStream = class extends TransformStream { constructor(n) { super(); this.n = n; } };
globalThis.fetch = async (u, o = {}) => {
  u = String(u); calls.push([u, o]);
  if (u.includes("siteverify")) return Response.json({ success: human });
  if (u.endsWith("/comments")) return Response.json({}, { status: 201 });
  if (u.includes("api.github.com")) return Response.json({ number: 42 }, { status: 201 });
  if (u.startsWith("https://s3/")) {
    const bytes = o.body ? (await new Response(o.body).arrayBuffer()).byteLength : 0;
    calls.at(-1)[1] = { ...o, bytes };
    return new Response("", { status: partStatus, headers: partStatus === 200 ? { ETag: '"part"' } : {} });
  }
  if (u.endsWith("/get-upload-url") && hostDown-- > 0) return new Response("", { status: 503 });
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
  assert.deepEqual(d, { ok: true, saved: 1, failed: ["lost.zip"], failedIds: [r.files[1]] });
  assert.match(lastComment(), /\[klog \(1\)\.zip\]\(https:\/\/vikingfile\.com\/f\/abc\)[\s\S]*Did not arrive:\*\* lost\.zip/);
  const c = calls.filter(([u]) => u.endsWith("/complete-upload")).at(-1)[1].body;
  assert.equal(c.get("user"), "SECRETHASH"); assert.equal(c.get("name"), "Report 42 - klog (1).zip"); assert.equal(c.get("parts[1][ETag]"), '"e2"');
  const n = calls.length;
  const bad = await (await post(env, "/done", { ticket: r.ticket, files: [{ id: r.files[1], slot: s.slot, etags: ['"e1"', '"e2"'] }, { id: r.files[0], slot: s.slot, etags: ['"e1"'] }] })).json();
  assert.equal(bad.saved, 0); assert.ok(!calls.slice(n).some(([u]) => u.endsWith("/complete-upload")));
});
test("one address cannot keep the relay busy", async () => {
  const env = mk(), hit = (path) => w.fetch(new Request(B + path, { method: "POST", headers: { Origin: O, "CF-Connecting-IP": "9.9.9.9" }, body: "{}" }), env);
  for (let n = 0; n < 300; n++) assert.equal((await hit(n % 2 ? "/part?t=x" : "/slot")).status, 403);
  assert.equal((await hit("/part?t=x")).status, 429); assert.equal((await hit("/done")).status, 429);
  for (let n = 0; n < 5; n++) assert.equal((await hit("/submit")).status, 400);
  assert.equal((await hit("/submit")).status, 429);
});
test("other sites, failed human checks and unknown files are refused", async () => {
  assert.equal((await post(mk(), "/submit", {}, "https://evil.example")).status, 403);
  assert.equal((await post(mk(), "/slot", {}, "https://evil.example")).status, 403);
  human = false; assert.equal((await submit(mk(), [{ name: "a.zip", size: 5 }])).status, 403); human = true;
  assert.equal((await w.fetch(new Request(`${B}/`), mk())).status, 404);
});
test("a part can go through the relay: only to its own address, only with its own size", async () => {
  const env = mk(), r = await (await submit(env, [{ name: "a.zip", size: 15 }])).json();
  const s = await (await post(env, "/slot", { ticket: r.ticket, id: r.files[0] })).json();
  assert.equal(s.via.length, 2);
  const send = (t, body, origin = O, len = body.length) => w.fetch(new Request(`${B}/part?t=${encodeURIComponent(t)}`, { method: "POST", duplex: "half", headers: { Origin: origin, "Content-Length": String(len) }, body }), env);
  assert.deepEqual(await (await send(s.via[1], "12345")).json(), { ok: true, etag: '"part"' });
  const [to, o] = calls.at(-1); assert.deepEqual([to, o.method, o.bytes, o.redirect], ["https://s3/2", "PUT", 5, "manual"]);
  const n = calls.length;
  assert.equal((await send(s.via[1], "123456")).status, 400);
  assert.equal((await send(s.slot, "12345")).status, 403);
  assert.equal((await send(r.ticket, "12345")).status, 403);
  assert.equal((await send("junk", "12345")).status, 403);
  assert.equal((await send(s.via[1], "12345", "https://evil.example")).status, 403);
  assert.equal(calls.length, n);
  partStatus = 403; const bad = await send(s.via[1], "12345"); partStatus = 200;
  assert.equal(bad.status, 502); assert.match((await bad.json()).error, /refused the part \(403\)/);
});
test("a part over Cloudflare's limit gets no second route", async () => {
  const env = mk(), id = "a".repeat(24), old = globalThis.fetch;
  globalThis.fetch = async (u) => Response.json({ urls: ["https://s3/1", "https://s3/2"], partSize: 1e8, key: "K", uploadId: "U" });
  const t = await sign(env, { kind: "ticket", exp: Date.now() + 1e6, issue: 1, files: [{ id, name: "a.zip", size: 1.5e8 }] });
  const s = await (await post(env, "/slot", { ticket: t, id })).json(); globalThis.fetch = old;
  assert.equal(s.via[0], null); assert.equal(typeof s.via[1], "string");
});
test("a file host that is away for a moment is asked again, then named", async () => {
  const env = mk(), r = await (await submit(env, [{ name: "a.zip", size: 5 }])).json();
  hostDown = 2; assert.equal((await post(env, "/slot", { ticket: r.ticket, id: r.files[0] })).status, 200);
  hostDown = 3; const bad = await post(env, "/slot", { ticket: r.ticket, id: r.files[0] }); hostDown = 0;
  assert.equal(bad.status, 502); assert.match((await bad.json()).error, /VikingFile 503/);
});
test("the message says why a file did not arrive, and a second try speaks of its own files only", async () => {
  const env = mk(), r = await (await submit(env, [{ name: "one.zip", size: 5 }, { name: "two.zip", size: 2048 }])).json(), [a, b] = r.files;
  const slotOf = async (id) => (await (await post(env, "/slot", { ticket: r.ticket, id })).json()).slot, etags = ['"1"', '"2"'];
  const first = await (await post(env, "/done", { v: 2, ticket: r.ticket, files: [{ id: a, slot: await slotOf(a), etags, note: "no connection" }], problems: [{ id: b, why: "direct: no `connection` @you <b>[x](y)</b>" }] })).json();
  assert.deepEqual(first.failedIds, [b]); assert.equal(first.saved, 1);
  assert.match(lastComment(), /one\.zip\]\(https:\/\/vikingfile\.com\/f\/abc\) \(1 KB\) - sent by the second route, the direct one failed: no connection/);
  assert.match(lastComment(), /Did not arrive:\*\* two\.zip \(2 KB, direct: no connection @\u200Byou/); assert.ok(!/<b>|\[x\]/.test(lastComment()));
  const again = await (await post(env, "/done", { v: 2, ticket: r.ticket, files: [{ id: b, slot: await slotOf(b), etags }], problems: [] })).json();
  assert.deepEqual(again.failedIds, []); assert.ok(!lastComment().includes("one.zip")); assert.ok(!lastComment().includes("Did not arrive"));
  const none = await (await post(env, "/done", { v: 2, ticket: r.ticket, files: [], problems: [{ id: b, why: "no connection" }] })).json();
  assert.equal(none.saved, 0); assert.match(lastComment(), /^\*\*Did not arrive:\*\* two\.zip/);
  assert.equal((await post(env, "/done", { v: 2, ticket: r.ticket, files: [], problems: [{ id: "x", why: "y" }] })).status, 403);
});
