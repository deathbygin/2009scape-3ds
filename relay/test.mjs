// node relay/test.mjs - the relay with a real SQLite behind it and a pretend GitHub in front.
import assert from "node:assert/strict";
import { createPublicKey, generateKeyPairSync, verify } from "node:crypto";
import { readFileSync } from "node:fs";
import { DatabaseSync } from "node:sqlite";
import { test } from "node:test";
import worker, { place, plain, readForm, issueOf } from "./worker.js";

const pair = generateKeyPairSync("rsa", { modulusLength: 2048 });
const PEM = pair.privateKey.export({ type: "pkcs1", format: "pem" });
const PEM8 = pair.privateKey.export({ type: "pkcs8", format: "pem" });
const PUBLIC = createPublicKey(pair.privateKey);

function database() {
	const db = new DatabaseSync(":memory:");
	const prepare = (sql) => {
		const with_ = (args) => ({
			bind: (...more) => with_(more),
			first: async () => db.prepare(sql).get(...args) ?? null,
			run: async () => db.prepare(sql).run(...args),
		});
		return with_([]);
	};
	return { prepare, batch: async (all) => { for (const one of all) await one.run(); }, raw: db };
}

let calls = [], next = 1, down = false, gate = null;
globalThis.fetch = async (url, options) => {
	calls.push({ url, ...options, body: options.body && JSON.parse(options.body) });
	if (gate) await gate;
	if (down) return new Response("no", { status: 500 });
	if (url.endsWith("/installation")) {
		const [head, body, sign] = options.headers.authorization.slice(7).split(".");
		assert.ok(verify("RSA-SHA256", Buffer.from(head + "." + body), PUBLIC, Buffer.from(sign, "base64url")), "signed right");
		assert.equal(JSON.parse(Buffer.from(body, "base64url")).iss, "123");
		return Response.json({ id: 77 });
	}
	if (url.endsWith("/77/access_tokens")) return Response.json({ token: "tok" });
	assert.equal(options.headers.authorization, "Bearer tok");
	return Response.json({ number: next++ }, { status: 201 });
};

let ids = 0;
const form = (more = {}) => ({ id: (++ids).toString(16).padStart(16, "0"), kind: "issue", title: "It broke", details: "The map is black.", version: "1.3-beta", type: "cia", console: "New 3DS XL", log: "0:01 start", ...more });
const env = (more = {}) => ({ DB: database(), GITHUB_APP_ID: "123", GITHUB_KEY: PEM, WAIT_MINUTES: "0", ...more });
async function send(e, what, ip = "1.2.3.4") {
	const body = typeof what === "string" ? what : JSON.stringify(what);
	const reply = await worker.fetch(new Request("https://x/", { method: "POST", body, headers: { "content-length": String(Buffer.byteLength(body)), "cf-connecting-ip": ip } }), e);
	return { status: reply.status, ...(await reply.json()) };
}
const issues = () => calls.filter((c) => c.url.endsWith("/issues"));

test("makes an issue with its label", async () => {
	const e = env();
	calls = [];
	const got = await send(e, form());
	assert.equal(got.ok, true);
	const [made] = issues();
	assert.equal(made.url, "https://api.github.com/repos/deathbygin/2009scape-3ds/issues");
	assert.equal(made.body.title, "[Issue] It broke");
	assert.deepEqual(made.body.labels, ["bug"]);
	assert.match(made.body.body, /Console: New 3DS XL/);
	assert.match(made.body.body, /```text\n0:01 start\n```/);
	assert.deepEqual(calls.find((c) => c.url.endsWith("access_tokens")).body, { repositories: ["2009scape-3ds"], permissions: { issues: "write" } });
	await send(e, form({ kind: "request" }));
	assert.deepEqual(issues()[1].body.labels, ["enhancement"]);
	assert.ok(!issues()[1].body.body.includes("App log"), "a request has no log");
});

test("the Old 3DS version has its own repository, and each its own pass", async () => {
	const e = env();
	calls = [];
	for (const version of ["1.0-beta-o3d", "1.6-beta", "1.0.1-beta-o3d", "1.6-beta", "1.0-o3d-beta"]) assert.equal((await send(e, form({ version }), "5.5.5." + version.length + ids)).ok, true);
	assert.deepEqual(issues().map((c) => c.url.split("/")[5]), ["2009scape-O3DS", "2009scape-3ds", "2009scape-O3DS", "2009scape-3ds", "2009scape-3ds"]);
	assert.deepEqual(calls.filter((c) => c.url.endsWith("access_tokens")).map((c) => c.body.repositories[0]).filter((name) => name === "2009scape-O3DS").length, 1);
	calls = [];
	await send(env({ GITHUB_REPO: "a/b", GITHUB_REPO_O3D: "a/c" }), form({ version: "1.0-beta-o3d" }));
	assert.equal(issues()[0].url, "https://api.github.com/repos/a/c/issues");
});

test("the newer key form works too", async () => {
	assert.equal((await send(env({ GITHUB_KEY: PEM8 }), form())).ok, true);
	assert.equal((await send(env({ GITHUB_KEY: PEM.replace(/\n/g, " "), GITHUB_REPO: "a/b" }), form())).ok, true);
});

test("the same one twice is one issue", async () => {
	const e = env(), one = form();
	calls = [];
	const first = await send(e, one), again = await send(e, one);
	assert.equal(first.number, again.number);
	assert.equal(issues().length, 1);
	let open;
	const two = form();
	gate = new Promise((done) => (open = done));
	const slow = send(e, two);
	await new Promise((r) => setTimeout(r, 50));
	assert.equal((await send(e, two)).why, "busy");
	open();
	gate = null;
	assert.equal((await slow).ok, true);
});

test("limits, also when all come at once", async () => {
	const e = env({ PER_DAY: "12" });
	const many = await Promise.all(Array.from({ length: 20 }, () => send(e, form())));
	assert.equal(many.filter((m) => m.ok).length, 5);
	assert.ok(many.filter((m) => !m.ok).every((m) => m.status === 429 && m.why === "limit"));
	const others = [];
	for (let i = 0; i < 10; i++) others.push(await send(e, form(), "9.9.9." + i));
	assert.equal(others.filter((m) => m.ok).length, 7);
	assert.equal(others[9].why, "full");
	assert.ok(!JSON.stringify(e.DB.raw.prepare("SELECT * FROM counts").all()).includes("1.2.3.4"), "no address is kept");
});

test("one has to wait before the next", async () => {
	const e = env({ WAIT_MINUTES: undefined }), real = Date.now;
	try {
		let now = 20000 * 86400000 + 3600000;
		Date.now = () => now;
		down = true;
		assert.equal((await send(e, form())).why, "github");
		down = false;
		assert.equal((await send(e, form())).ok, true, "one that failed does not count");
		now += 3.5 * 60000;
		assert.deepEqual(await send(e, form()), { status: 429, ok: false, why: "wait", minutes: 7 });
		assert.equal((await send(e, form(), "5.5.5.5")).ok, true, "others do not wait");
		now += 6.5 * 60000;
		assert.equal((await send(e, form())).ok, true);
		const both = await Promise.all([send(e, form(), "7.7.7.7"), send(e, form(), "7.7.7.7")]);
		assert.deepEqual(both.map((b) => b.ok).sort(), [false, true]);
	} finally {
		Date.now = real;
		down = false;
	}
});

test("GitHub being down costs nobody their turn", async () => {
	const e = env(), one = form();
	down = true;
	for (let i = 0; i < 8; i++) assert.equal((await send(e, one)).why, "github");
	down = false;
	assert.equal((await send(e, one)).ok, true);
});

test("turned off, and the wrong things", async () => {
	assert.equal((await send(env({ CLOSED: "yes" }), form())).why, "closed");
	for (const bad of ["{", "null", "[]", form({ kind: "constructor" }), form({ kind: "x" }), form({ id: "z" }), form({ title: " " }), form({ details: 5 }), "x".repeat(50000)]) assert.equal((await send(env(), bad)).why, "bad");
	const seen = await worker.fetch(new Request("https://x/"), env());
	assert.deepEqual(await seen.json(), { feedback: "2009scape 3DS", open: true });
});

test("a player's words stay words", () => {
	const text = plain("@someone #12 GH-3 https://bad.example www.bad.example ![x](y) <img src=x> `a` # b a/b#5");
	assert.ok(!/@\w|#\d|GH-\d|:\/\/|www\.b|[^\\][[\]<>`]/.test(text), text);
	assert.equal(plain("- a\n1. b\n=== $x$ *c*"), "\\- a\n1\\. b\n\\=== \\$x\\$ \\*c\\*");
	assert.equal(plain("It's fine, really."), "It's fine, really.");
	const made = issueOf(readForm(JSON.stringify(form({ title: "hi\n@you", details: "a\n\n\n\n# b\u202ec", log: "```\n@x\u00e9" }))));
	assert.equal(made.title, "[Issue] hi @\u200byou");
	assert.match(made.body, /^a\n\n\\# b c\n/);
	assert.match(made.body, /```text\n'''\n@x\?\n```/);
});

test("one home is one place", () => {
	assert.equal(place("2001:db8:1:2:3:4:5:6"), place("2001:0db8:0001:0002::9"));
	assert.notEqual(place("2001:db8:1:2::1"), place("2001:db8:1:3::1"));
	assert.equal(place("::1"), "0:0:0:0");
	assert.equal(place("1.2.3.4"), "1.2.3.4");
});

// What the app really sent, if a run in the emulator left it here: node relay/test.mjs <file>
if (process.argv[2]) test("the app's own form", async () => {
	calls = [];
	assert.equal((await send(env(), readFileSync(process.argv[2], "utf8"))).ok, true);
	console.log(issues()[0].body.title + "\n" + issues()[0].body.body);
});
