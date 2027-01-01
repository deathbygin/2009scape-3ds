// node relay/local.mjs [port] - the relay on this computer, with a pretend GitHub that prints the issues. For tests of the
// app: a title with "refuse once" in it is turned away the first time, and only one with "too soon" has to wait.
import { generateKeyPairSync } from "node:crypto";
import { createServer } from "node:http";
import { DatabaseSync } from "node:sqlite";
import worker from "./worker.js";

const raw = new DatabaseSync(":memory:");
const prepare = (sql, args = []) => ({
	bind: (...more) => prepare(sql, more),
	first: async () => raw.prepare(sql).get(...args) ?? null,
	run: async () => raw.prepare(sql).run(...args),
});
const DB = { prepare, batch: async (all) => { for (const one of all) await one.run(); } };
const GITHUB_KEY = generateKeyPairSync("rsa", { modulusLength: 2048 }).privateKey.export({ type: "pkcs1", format: "pem" });

let number = 100;
const refused = new Set();
globalThis.fetch = async (url, options) => {
	if (url.endsWith("/installation")) return Response.json({ id: 1 });
	if (url.endsWith("/access_tokens")) return Response.json({ token: "pretend" });
	const issue = JSON.parse(options.body);
	if (issue.title.includes("refuse once") && !refused.has(issue.title)) {
		refused.add(issue.title);
		return new Response("refused", { status: 500 });
	}
	refused.delete(issue.title);
	console.log("\n" + url.split("/")[5] + " #" + ++number + " " + issue.title + " " + JSON.stringify(issue.labels) + "\n" + issue.body);
	return Response.json({ number }, { status: 201 });
};

const port = Number(process.argv[2] || 8099);
createServer(async (from, to) => {
	const parts = [];
	for await (const part of from) parts.push(part);
	const body = parts.length ? Buffer.concat(parts) : undefined;
	const request = new Request("http://local" + from.url, { method: from.method, headers: { ...from.headers, "cf-connecting-ip": from.socket.remoteAddress }, body });
	const reply = await worker.fetch(request, { DB, GITHUB_APP_ID: "1", GITHUB_KEY, PER_PLAYER: "1000", PER_DAY: "1000", WAIT_MINUTES: String(body).includes("too soon") ? "10" : "0" });
	to.writeHead(reply.status, Object.fromEntries(reply.headers));
	to.end(await reply.text());
}).listen(port, "127.0.0.1", () => console.log("http://127.0.0.1:" + port + "/"));
