// The feedback relay: takes the form of the 3DS app and posts it as an issue on GitHub. The app cannot do that itself,
// because whatever is inside the app can be read by anyone, and that would include the key.
//
// It runs as a Cloudflare Worker. README.md beside this file says how to set it up. What it needs:
//   DB              a D1 database, for the limits. The tables are made on first use
//   GITHUB_APP_ID   the App ID (or client ID) of the GitHub App that posts
//   GITHUB_KEY      the private key of that app, the whole .pem file, as a secret
// and, only if wanted:
//   GITHUB_REPO     where the issues go
//   GITHUB_REPO_O3D where those of the Old 3DS version go
//   CLOSED          "yes" stops taking feedback; the app then says so
//   WAIT_MINUTES    how long one connection has to wait before the next one
//   PER_PLAYER      how many a day from one connection
//   PER_DAY         how many a day from everyone

const REPO = "deathbygin/2009scape-3ds";
const REPO_O3D = "deathbygin/2009scape-O3DS"; // the Old 3DS version, whose own version numbers all end in -o3d
const AGENT = "2009scape-3ds-feedback";
const MOST_BYTES = 40000;
const WAIT_MINUTES = 10;
const PER_PLAYER = 5;
const PER_DAY = 40;
const RETRY_AFTER_MS = 60000; // when one that never got its answer may be tried again
const LABELS = { issue: "bug", request: "enhancement" };
const PREFIX = { issue: "[Issue] ", request: "[Request] " };
const GAP = "\u200b"; // takes no room, but GitHub no longer sees a name, a number or a link

export default {
	async fetch(request, env) {
		try {
			return await answer(request, env);
		} catch (error) {
			console.error(error && error.stack ? error.stack : String(error));
			return say(502, { ok: false, why: "broken" });
		}
	},
};

function say(status, what) {
	return new Response(JSON.stringify(what), { status, headers: { "content-type": "application/json", "cache-control": "no-store" } });
}

async function answer(request, env) {
	const closed = String(env.CLOSED || "").toLowerCase() === "yes";
	if (request.method === "GET") return say(200, { feedback: "2009scape 3DS", open: !closed });
	if (request.method !== "POST") return say(405, { ok: false, why: "bad" });
	if (closed) return say(503, { ok: false, why: "closed" });
	const length = Number(request.headers.get("content-length"));
	if (!(length > 0 && length <= MOST_BYTES)) return say(413, { ok: false, why: "bad" });
	const raw = await request.arrayBuffer();
	if (raw.byteLength > MOST_BYTES) return say(413, { ok: false, why: "bad" });
	const form = readForm(new TextDecoder().decode(raw));
	if (!form) return say(400, { ok: false, why: "bad" });

	const db = env.DB, now = Date.now(), day = Math.floor(now / 86400000);
	await tables(db);

	// The app sends the same number again when the answer got lost on the way, and must not make a second issue then.
	const mine = await db.prepare("INSERT INTO sent (id, number, day, at) VALUES (?1, 0, ?2, ?3) ON CONFLICT (id) DO UPDATE SET at = ?3 "
		+ "WHERE number = 0 AND at < ?4 RETURNING number").bind(form.id, day, now, now - RETRY_AFTER_MS).first();
	if (!mine) {
		const old = await db.prepare("SELECT number FROM sent WHERE id = ?1").bind(form.id).first();
		return old && old.number > 0 ? say(200, { ok: true, number: old.number }) : say(409, { ok: false, why: "busy" });
	}

	const player = "p" + day + ":" + (await disguise(request.headers.get("cf-connecting-ip") || "", env.GITHUB_KEY, day));
	const taken = [];
	const refuse = async (status, why, more) => {
		for (const key of taken) await db.prepare("UPDATE counts SET n = n - 1, at = 0 WHERE k = ?1").bind(key).run();
		await db.prepare("DELETE FROM sent WHERE id = ?1 AND number = 0").bind(form.id).run();
		return say(status, { ok: false, why, ...more });
	};
	const wait = limit(env.WAIT_MINUTES, WAIT_MINUTES, 0) * 60000;
	for (const [key, most, gap, why] of [[player, limit(env.PER_PLAYER, PER_PLAYER), wait, "limit"], ["all" + day, limit(env.PER_DAY, PER_DAY), 0, "full"]]) {
		const row = await db.prepare("INSERT INTO counts (k, n, day, at) VALUES (?1, 1, ?2, ?4) ON CONFLICT (k) DO UPDATE SET n = n + 1, at = ?4 WHERE n < ?3 AND at <= ?4 - ?5 RETURNING n")
			.bind(key, day, most, now, gap).first();
		if (!row) {
			const last = await db.prepare("SELECT n, at FROM counts WHERE k = ?1").bind(key).first();
			if (last && last.n < most) return refuse(429, "wait", { minutes: Math.max(1, Math.ceil((last.at + gap - now) / 60000)) });
			return refuse(429, why);
		}
		taken.push(key);
		if (row.n === 1 && key.startsWith("all")) await forget(db, day);
	}

	let number;
	try {
		number = await post(env, form);
	} catch (error) {
		console.error(String(error));
		return refuse(502, "github");
	}
	await db.prepare("UPDATE sent SET number = ?2 WHERE id = ?1").bind(form.id, number).run();
	return say(200, { ok: true, number });
}

function limit(text, usual, least = 1) {
	const n = Number(text);
	return text !== undefined && text !== "" && Number.isInteger(n) && n >= least ? n : usual;
}

// ---- what came in ----

function clean(text, most, lines) {
	if (typeof text !== "string") return "";
	// Control letters, those that turn the writing around, halves of letters, and the 3DS's own button pictures.
	text = text.normalize("NFC").replace(/\r\n?/g, "\n").replace(/[\u0000-\u0009\u000b-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ue000-\uf8ff\ufeff\ufff0-\uffff]/g, " ");
	text = text.replace(/[\ud800-\udbff](?![\udc00-\udfff])|(?<![\ud800-\udbff])[\udc00-\udfff]/g, "");
	text = lines ? text.replace(/[ ]+\n/g, "\n").replace(/\n{3,}/g, "\n\n") : text.replace(/\s+/g, " ");
	return Array.from(text.trim()).slice(0, most).join("");
}

export function readForm(text) {
	let from;
	try {
		from = JSON.parse(text);
	} catch {
		return null;
	}
	if (!from || typeof from !== "object" || !Object.hasOwn(LABELS, from.kind) || !/^[0-9a-f]{16,32}$/.test(from.id)) return null;
	const form = {
		id: from.id,
		kind: from.kind,
		title: clean(from.title, 80, false),
		details: clean(from.details, 1500, true),
		version: clean(from.version, 24, false).replace(/[^\w.-]/g, ""),
		type: from.type === "cia" ? ".cia" : from.type === "3dsx" ? ".3dsx" : "",
		console: clean(from.console, 40, false),
		log: from.kind === "issue" ? clean(from.log, 9000, true).replace(/[^\n\x20-\x7e]/g, "?").replace(/`/g, "'") : "",
	};
	return form.title.length >= 3 && form.details.length >= 3 ? form : null;
}

// ---- what goes out ----

// A player's words as plain words: no names called, no links, no pictures, no headings.
export function plain(text) {
	return text
		.replace(/@/g, "@" + GAP)
		.replace(/#(?=\d)/g, "#" + GAP)
		.replace(/\b(GH)-(?=\d)/gi, "$1" + GAP + "-")
		.replace(/:\/\//g, ":" + GAP + "//")
		.replace(/\b(www)\./gi, "$1" + GAP + ".")
		.replace(/[\\`*_{}[\]<>#|~&$]/g, "\\$&")
		.replace(/^(\s*)([-+=])/gm, "$1\\$2")
		.replace(/^(\s*\d+)([.)])/gm, "$1\\$2");
}

export function issueOf(form) {
	const parts = [form.details.split("\n").map(plain).join("\n"), ""];
	const about = [["App", (form.version + " " + form.type).trim()], ["Console", form.console]];
	for (const [what, value] of about) if (value) parts.push("- " + what + ": " + plain(value));
	if (form.log) parts.push("", "<details><summary>App log</summary>", "", "```text", form.log, "```", "", "</details>");
	parts.push("", "<sub>Sent with the feedback form in the 3DS app.</sub>");
	return { title: PREFIX[form.kind] + form.title.replace(/@/g, "@" + GAP), body: parts.join("\n"), labels: [LABELS[form.kind]] };
}

// ---- GitHub ----

const passes = new Map(); // by repository

export function repoOf(env, version) {
	return /-o3d$/i.test(version) ? env.GITHUB_REPO_O3D || REPO_O3D : env.GITHUB_REPO || REPO;
}

async function post(env, form) {
	const repo = repoOf(env, form.version);
	const made = await github("POST", "/repos/" + repo + "/issues", await token(env, repo), issueOf(form));
	if (!Number.isInteger(made.number)) throw new Error("GitHub gave no number");
	return made.number;
}

// Good for an hour, for this one repository and nothing but its issues.
async function token(env, repo) {
	const pass = passes.get(repo);
	if (pass && pass.until > Date.now()) return pass.token;
	const proof = await signed(String(env.GITHUB_APP_ID).trim(), env.GITHUB_KEY);
	const place = await github("GET", "/repos/" + repo + "/installation", proof);
	const got = await github("POST", "/app/installations/" + place.id + "/access_tokens", proof, { repositories: [repo.split("/")[1]], permissions: { issues: "write" } });
	passes.set(repo, { token: got.token, until: Date.now() + 50 * 60000 });
	return got.token;
}

async function github(method, path, bearer, body) {
	const reply = await fetch("https://api.github.com" + path, {
		method,
		headers: { authorization: "Bearer " + bearer, accept: "application/vnd.github+json", "x-github-api-version": "2022-11-28", "user-agent": AGENT },
		body: body && JSON.stringify(body),
	});
	if (!reply.ok) {
		if (reply.status === 401) passes.clear();
		throw new Error("GitHub " + method + " " + path + ": " + reply.status + " " + (await reply.text()).slice(0, 300));
	}
	return reply.json();
}

export async function signed(app, pem) {
	const now = Math.floor(Date.now() / 1000);
	const part = (what) => base64url(new TextEncoder().encode(JSON.stringify(what)));
	const text = part({ alg: "RS256", typ: "JWT" }) + "." + part({ iat: now - 60, exp: now + 540, iss: app });
	const key = await crypto.subtle.importKey("pkcs8", keyBytes(pem), { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" }, false, ["sign"]);
	return text + "." + base64url(new Uint8Array(await crypto.subtle.sign("RSASSA-PKCS1-v1_5", key, new TextEncoder().encode(text))));
}

// GitHub hands the key out in an older wrapping than the one that can be read here, so it gets the newer one around it.
// The line breaks may have been lost while pasting.
function keyBytes(pem) {
	const found = /-----BEGIN (RSA )?PRIVATE KEY-----([\s\S]+?)-----END/.exec(String(pem).replace(/\\n/g, "\n"));
	if (!found) throw new Error("GITHUB_KEY is not a private key");
	const inside = Uint8Array.from(atob(found[2].replace(/\s+/g, "")), (c) => c.charCodeAt(0));
	if (!found[1]) return inside;
	const long = (n) => [0x82, n >> 8, n & 255];
	const head = [0x02, 0x01, 0x00, 0x30, 0x0d, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01, 0x05, 0x00, 0x04, ...long(inside.length)];
	return Uint8Array.from([0x30, ...long(head.length + inside.length), ...head, ...inside]);
}

function base64url(bytes) {
	return btoa(String.fromCharCode(...bytes)).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
}

// ---- the limits ----

// Nobody's address is kept: only this, which is different every day and cannot be turned back without the key.
async function disguise(address, secret, day) {
	const text = new TextEncoder().encode([day, place(address), secret].join("|"));
	return base64url(new Uint8Array(await crypto.subtle.digest("SHA-256", text))).slice(0, 22);
}

// With the newer kind of address one home has a great many, which all begin the same.
export function place(address) {
	if (!address.includes(":")) return address;
	const [front, back] = address.toLowerCase().split("::");
	const left = front ? front.split(":") : [], right = back ? back.split(":") : [];
	while (back !== undefined && left.length + right.length < 8) left.push("0");
	return [...left, ...right].slice(0, 4).map((part) => part.replace(/^0+(?=.)/, "")).join(":");
}

let made = null;

async function tables(db) {
	if (made === db) return;
	await db.batch([
		db.prepare("CREATE TABLE IF NOT EXISTS counts (k TEXT PRIMARY KEY, n INTEGER NOT NULL, day INTEGER NOT NULL, at INTEGER NOT NULL)"),
		db.prepare("CREATE TABLE IF NOT EXISTS sent (id TEXT PRIMARY KEY, number INTEGER NOT NULL, day INTEGER NOT NULL, at INTEGER NOT NULL)"),
	]);
	made = db;
}

async function forget(db, day) {
	await db.batch([db.prepare("DELETE FROM counts WHERE day < ?1").bind(day - 1), db.prepare("DELETE FROM sent WHERE day < ?1").bind(day - 1)]);
}
