// Xpeccy+ netplay lobby: the list of sessions, the swap of the two sides'
// descriptions, the relay's credentials. The protocol is docs/netplay-protocol.md.
//
// One Durable Object holds everything, in memory: a lost object loses only the
// live list, and hosts announce themselves again. Storage keeps the daily count
// of relay credentials alone. One object is also what keeps a free Cloudflare
// account inside its daily duration whatever the load.
//
// Runs on Cloudflare (wrangler.toml) and under workerd (workerd.capnp).

import { DurableObject } from "cloudflare:workers";

const PROTOCOL = 1;
const MAX_PLAYERS = 9;		// everyone in a session, the host counted: a host holds 8 links

// limits and timings; each can be set by a variable of the same name
const DEFAULTS = {
	POLL_SECONDS: 25,		// how long a long poll is held
	SESSION_IDLE_SECONDS: 60,	// a host not heard from for this long is gone
	JOIN_TIMEOUT_SECONDS: 120,	// a host that does not answer a guest refuses it
	DESCRIBE_SECONDS: 30,		// a guest that sends no description in this time is dropped
	MAX_SESSIONS: 500,
	PENDING_JOINS: 8,		// described guests waiting for one host's answer
	SESSIONS_PER_IP_HOUR: 20,
	JOINS_PER_IP_HOUR: 60,
	LIST_PER_IP_MINUTE: 30,
	TURN_PER_DAY: 2000,		// relay credentials a day, all together
	TURN_PER_IP_DAY: 50,
	TURN_TTL_SECONDS: 43200,
};

const STUN_DEFAULT = "stun:stun.cloudflare.com:3478,stun:stun.l.google.com:19302";

export default {
	async fetch(request, env) {
		const path = new URL(request.url).pathname;
		if (path !== "/v1" && !path.startsWith("/v1/")) return reply(404, { error: "not-found" });
		const stub = env.LOBBY.get(env.LOBBY.idFromName("lobby"));
		return stub.fetch(request);
	},
};

function reply(status, body) {
	return new Response(JSON.stringify(body), {
		status,
		headers: { "content-type": "application/json", "cache-control": "no-store" },
	});
}

function fail(status, error, message) {
	return reply(status, message ? { error, message } : { error });
}

function now() {
	return Date.now();
}

function randomHex(bytes) {
	const b = new Uint8Array(bytes);
	crypto.getRandomValues(b);
	return Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
}

// session and join ids: 10 characters a person can read out
const ID_ABC = "abcdefghijkmnpqrstuvwxyz23456789";
function randomId() {
	const b = new Uint8Array(10);
	crypto.getRandomValues(b);
	return Array.from(b, (x) => ID_ABC[x & 31]).join("");
}

// a string field: control characters dropped, trimmed, cut to max
function text(v, max) {
	if (typeof v !== "string") return "";
	return v.replace(/[\u0000-\u001f\u007f]/g, "").trim().slice(0, max);
}

function bearer(request) {
	const h = request.headers.get("authorization") || "";
	return h.startsWith("Bearer ") ? h.slice(7).trim() : "";
}

function b64(bytes) {
	let s = "";
	for (const x of new Uint8Array(bytes)) s += String.fromCharCode(x);
	return btoa(s);
}

export class Lobby extends DurableObject {
	constructor(ctx, env) {
		super(ctx, env);
		this.sessions = new Map();	// id -> session
		this.joins = new Map();		// id -> join
		this.rates = new Map();		// key -> {n, until}
		this.lastSweep = 0;
		ctx.storage.sql.exec("CREATE TABLE IF NOT EXISTS counters (key TEXT PRIMARY KEY, n INTEGER NOT NULL)");
	}

	num(name) {
		const v = Number(this.env[name]);
		return Number.isFinite(v) && v > 0 ? v : DEFAULTS[name];
	}

	clientAddress(request) {
		const name = (this.env.IP_HEADER || "cf-connecting-ip").toLowerCase();
		const v = request.headers.get(name) || "";
		return v.split(",")[0].trim() || "unknown";
	}

	// true while key has had fewer than limit hits in its period
	hit(key, limit, periodMs) {
		const t = now();
		let r = this.rates.get(key);
		if (!r || r.until <= t) {
			r = { n: 0, until: t + periodMs };
			this.rates.set(key, r);
		}
		if (r.n >= limit) return false;
		r.n++;
		return true;
	}

	async fetch(request) {
		this.sweep();
		const url = new URL(request.url);
		const parts = url.pathname.split("/").filter((s) => s);	// ["v1", ...]
		const m = request.method;
		const ip = this.clientAddress(request);
		try {
			if (parts.length === 1 && m === "GET") return this.info();
			if (parts[1] === "sessions") {
				if (parts.length === 2 && m === "GET") return this.list(ip);
				if (parts.length === 2 && m === "POST") return await this.create(request, ip);
				const s = this.sessions.get(parts[2]);
				if (parts.length === 4 && parts[3] === "join" && m === "POST") return await this.join(request, s, ip);
				if (!s) return fail(404, "gone", "The session is gone");
				if (bearer(request) !== s.token) return fail(401, "unauthorized");
				s.seen = now();
				if (parts.length === 3 && m === "PATCH") return await this.update(request, s);
				if (parts.length === 3 && m === "DELETE") return this.remove(s, true);
				if (parts.length === 4 && parts[3] === "wait" && m === "GET") return await this.wait(s, url);
				if (parts.length === 4 && parts[3] === "answer" && m === "POST") return await this.answer(request, s);
			}
			if (parts[1] === "joins" && parts.length === 3) {
				const j = this.joins.get(parts[2]);
				if (!j) return fail(404, "gone", "The request is gone");
				if (bearer(request) !== j.token) return fail(401, "unauthorized");
				if (m === "GET") return await this.result(j);
				if (m === "POST") return await this.describe(request, j);
				if (m === "DELETE") return this.cancel(j);
			}
			if (parts[1] === "turn" && parts.length === 2 && m === "POST") return await this.turn(request, ip);
			return fail(404, "not-found");
		} catch (e) {
			if (e instanceof SyntaxError) return fail(400, "bad-request", "Not JSON");
			throw e;
		}
	}

	info() {
		return reply(200, {
			server: "xpeccy-netplay",
			protocol: PROTOCOL,
			poll: this.num("POLL_SECONDS"),
			relay: this.turnMode() !== "none",
		});
	}

	// ------------------------------------------------------------ sessions

	list(ip) {
		if (!this.hit("list:" + ip, this.num("LIST_PER_IP_MINUTE"), 60000))
			return fail(429, "limit", "Too many requests, try again in a minute");
		const open = [...this.sessions.values()].filter((s) => s.open).sort((a, b) => b.created - a.created);
		const out = open.slice(0, 200).map((s) => ({
			id: s.id, name: s.name, host: s.host, machine: s.machine, app: s.app,
			players: s.players, maxPlayers: s.maxPlayers, password: s.password,
		}));
		return reply(200, { sessions: out });
	}

	async create(request, ip) {
		const body = await request.json();
		if (this.sessions.size >= this.num("MAX_SESSIONS"))
			return fail(503, "full", "The server has no room for another session");
		if (!this.hit("create:" + ip, this.num("SESSIONS_PER_IP_HOUR"), 3600000))
			return fail(429, "limit", "Too many sessions from this address, try again later");
		const s = {
			id: randomId(),
			token: randomHex(16),
			name: text(body.name, 40) || "Session",
			host: text(body.host, 24) || "Host",
			machine: text(body.machine, 32),
			app: text(body.app, 40),
			players: Math.max(1, Math.min(MAX_PLAYERS, Number(body.players) | 0 || 1)),
			maxPlayers: Math.max(1, Math.min(MAX_PLAYERS, Number(body.maxPlayers) | 0 || 4)),
			password: body.password === true,
			open: body.open !== false,
			knock: "",		// the host's half of the password check, handed to each join
			created: now(),
			seen: now(),
			seq: 0,
			events: [],		// {seq, type: "join" | "cancel", ...}
			waiter: null,		// the host's long poll
			turnUsers: [],		// relay credentials to revoke when the session ends
		};
		this.sessions.set(s.id, s);
		const ice = await this.ice(s, ip);
		return reply(201, { id: s.id, token: s.token, ice, poll: this.num("POLL_SECONDS") });
	}

	async update(request, s) {
		const body = await request.json();
		if (typeof body.open === "boolean") s.open = body.open;
		if (typeof body.password === "boolean") s.password = body.password;
		if (body.players !== undefined) s.players = Math.max(1, Math.min(MAX_PLAYERS, Number(body.players) | 0 || 1));
		if (body.maxPlayers !== undefined) s.maxPlayers = Math.max(1, Math.min(MAX_PLAYERS, Number(body.maxPlayers) | 0 || 1));
		if (typeof body.name === "string" && text(body.name, 40)) s.name = text(body.name, 40);
		if (typeof body.knock === "string" && /^[0-9a-f]{70}$/.test(body.knock)) s.knock = body.knock;
		return reply(200, {});
	}

	// the host leaves (revoke: every relay credential of the session ends), or goes silent
	// (dropped by sweep: revoke unless guests were let in - a host that lost the lobby may
	// still be linked to them through the relay; those credentials run out at their ttl)
	remove(s, revoke) {
		this.sessions.delete(s.id);
		if (s.waiter) s.waiter.done({ events: [] });
		let accepted = false;
		for (const j of this.joins.values()) {
			if (j.sid !== s.id) continue;
			accepted ||= (j.state === "accepted");
			// a waiting guest's credentials end with the refusal
			if (j.state === "waiting") this.decide(j, "refused", "", "gone");
			this.joins.delete(j.id);
		}
		if (revoke || !accepted) this.revoke(s);
		return reply(200, {});
	}

	// still in the lobby: a credential got for an owner removed meanwhile is revoked at once
	live(owner) {
		return this.sessions.get(owner.id) === owner || this.joins.get(owner.id) === owner;
	}

	// the relay credentials handed to a session or a join end now, not at their ttl
	// (only Cloudflare's can be revoked; coturn's are good until they expire)
	revoke(owner) {
		if (!owner.turnUsers.length || this.turnMode() !== "cloudflare") return;
		const users = owner.turnUsers.splice(0);
		this.ctx.waitUntil(Promise.all(users.map((u) => this.cfRevoke(u).catch(() => {}))));
	}

	push(s, ev) {
		ev.seq = ++s.seq;
		s.events.push(ev);
		if (s.events.length > 64) s.events.splice(0, s.events.length - 64);
		if (s.waiter) s.waiter.done({ events: [ev] });
	}

	// the host's long poll: the events after the one it saw last
	wait(s, url) {
		const after = Number(url.searchParams.get("after")) || 0;
		const ready = s.events.filter((e) => e.seq > after);
		if (ready.length) return reply(200, { events: ready });
		if (s.waiter) s.waiter.done({ events: [] });	// a poll left behind by a lost connection
		return this.hold(this.num("POLL_SECONDS"), (w) => { s.waiter = w; }, () => {
			s.waiter = null;
			s.seen = now();
		}, { events: [] });
	}

	async answer(request, s) {
		const body = await request.json();
		const j = this.joins.get(text(body.join, 16));
		if (!j || j.sid !== s.id) return fail(404, "gone", "The request is gone");
		// timed out or given up already: the guest is not waiting for this answer
		if (j.state !== "waiting") return fail(409, "done", "The request is settled");
		if (body.accept === true) {
			if (typeof body.desc !== "string" || body.desc.length > 8192)
				return fail(400, "bad-request", "No description");
			this.decide(j, "accepted", body.desc, "");
		} else {
			this.decide(j, "refused", "", text(body.reason, 24) || "refused");
		}
		return reply(200, {});
	}

	// ------------------------------------------------------------ joins

	async join(request, s, ip) {
		const body = await request.json();
		if (!s) return fail(404, "gone", "The session is gone");
		if (!s.open) return fail(403, "closed", "The host does not take new guests");
		if (s.players >= s.maxPlayers) return fail(403, "full", "The session is full");
		if (!this.hit("join:" + ip, this.num("JOINS_PER_IP_HOUR"), 3600000))
			return fail(429, "limit", "Too many requests from this address, try again later");
		if (this.pending(s) >= this.num("PENDING_JOINS")) return fail(429, "busy", "The host has too many guests waiting");
		const j = {
			id: randomId(),
			token: randomHex(16),
			sid: s.id,
			name: text(body.name, 24) || "Guest",
			app: text(body.app, 40),
			desc: "",
			state: "waiting",
			answer: "",
			reason: "",
			created: now(),
			decided: 0,
			waiter: null,
			turnUsers: [],		// its relay credentials: revoked unless it is accepted
		};
		this.joins.set(j.id, j);
		const ice = await this.ice(j, ip);
		const out = { join: j.id, token: j.token, ice, poll: this.num("POLL_SECONDS") };
		if (s.knock) out.knock = s.knock;
		return reply(201, out);
	}

	// guests the host has heard of (with a description) still waiting for its answer
	pending(s) {
		let n = 0;
		for (const j of this.joins.values()) if (j.sid === s.id && j.state === "waiting" && j.desc) n++;
		return n;
	}

	// the guest's description, made with the ICE list the join handed it: only now
	// does the host hear of the guest
	async describe(request, j) {
		const body = await request.json();
		if (typeof body.desc !== "string" || !body.desc || body.desc.length > 8192)
			return fail(400, "bad-request", "No description");
		if (j.state === "refused" && j.reason === "late") return fail(409, "late", "The request ran out of time");
		if (j.desc || j.state !== "waiting") return fail(409, "done", "The description was sent already");
		const s = this.sessions.get(j.sid);
		if (!s) return fail(404, "gone", "The session is gone");
		// the cap holds here, where the host hears of the guest: joins taken while it had room
		// may all come to describe
		if (this.pending(s) >= this.num("PENDING_JOINS")) {
			this.decide(j, "refused", "", "busy");
			return fail(429, "busy", "The host has too many guests waiting");
		}
		j.desc = body.desc;
		this.push(s, { type: "join", join: j.id, name: j.name, app: j.app, desc: j.desc });
		return reply(200, {});
	}

	decide(j, state, answer, reason) {
		j.state = state;
		j.answer = answer;
		j.reason = reason;
		j.decided = now();
		// an accepted guest's credentials go to the session's, to end with it
		const s = this.sessions.get(j.sid);
		if (state === "accepted" && s) s.turnUsers.push(...j.turnUsers.splice(0));
		else this.revoke(j);
		if (j.waiter) j.waiter.done(this.joinState(j));
	}

	joinState(j) {
		const out = { state: j.state };
		if (j.state === "accepted") out.desc = j.answer;
		if (j.state === "refused") out.reason = j.reason;
		return out;
	}

	// the guest's long poll for the host's answer
	result(j) {
		if (j.state !== "waiting") return reply(200, this.joinState(j));
		if (j.waiter) j.waiter.done({ state: "waiting" });
		return this.hold(this.num("POLL_SECONDS"), (w) => { j.waiter = w; }, () => { j.waiter = null; }, { state: "waiting" });
	}

	// the guest gives up before the host answers
	cancel(j) {
		const s = this.sessions.get(j.sid);
		if (j.state === "waiting" && j.desc && s) this.push(s, { type: "cancel", join: j.id });
		if (j.waiter) j.waiter.done({ state: "refused", reason: "cancelled" });
		if (j.state !== "accepted") this.revoke(j);
		this.joins.delete(j.id);
		return reply(200, {});
	}

	// a response held until done() or the timeout
	hold(seconds, set, clear, idle) {
		return new Promise((resolve) => {
			const w = {
				done: (body) => {
					if (w.finished) return;
					w.finished = true;
					clearTimeout(w.timer);
					clear();
					resolve(reply(200, body));
				},
			};
			w.timer = setTimeout(() => w.done(idle), seconds * 1000);
			set(w);
		});
	}

	// drops hosts gone silent, guests left unanswered, answers long since read
	sweep() {
		const t = now();
		if (t - this.lastSweep < 1000) return;
		this.lastSweep = t;
		const idle = this.num("SESSION_IDLE_SECONDS") * 1000;
		for (const s of this.sessions.values())
			if (!s.waiter && t - s.seen > idle) this.remove(s, false);
		const timeout = this.num("JOIN_TIMEOUT_SECONDS") * 1000;
		const describe = this.num("DESCRIBE_SECONDS") * 1000;
		for (const j of this.joins.values()) {
			if (j.state === "waiting" && !j.desc && t - j.created > describe) {
				this.decide(j, "refused", "", "late");
			} else if (j.state === "waiting" && t - j.created > timeout) {
				const s = this.sessions.get(j.sid);
				this.decide(j, "refused", "", "timeout");
				if (s && j.desc) this.push(s, { type: "cancel", join: j.id });
			}
			// refused: kept a minute for the guest to read; accepted: while the session
			// lives, for the guest's relay credentials
			if (j.state === "refused" && t - j.decided > 60000) this.joins.delete(j.id);
		}
		for (const [k, r] of this.rates) if (r.until <= t) this.rates.delete(k);
	}

	// ------------------------------------------------------------ the relay

	turnMode() {
		return (this.env.TURN_MODE || "none").toLowerCase();
	}

	stunList() {
		return (this.env.STUN_URLS || STUN_DEFAULT).split(",").map((u) => u.trim()).filter((u) => u);
	}

	// fresh relay credentials for a member of a live session
	async turn(request, ip) {
		const token = bearer(request);
		let s = null;
		for (const x of this.sessions.values()) if (x.token === token) s = x;
		if (!s) {
			for (const j of this.joins.values())
				if (j.token === token && j.state === "accepted") s = this.sessions.get(j.sid);
		}
		if (!s) return fail(401, "unauthorized");
		return reply(200, { ice: await this.ice(s, ip) });
	}

	// the STUN list and, when the relay is on and inside its limits, a credential for
	// owner (a session or a join: what ends it)
	async ice(owner, ip) {
		const out = { stun: this.stunList(), turn: [], ttl: 0 };
		const mode = this.turnMode();
		if (mode === "none") return out;
		if (!this.hit("turn:" + ip, this.num("TURN_PER_IP_DAY"), 86400000)) {
			out.relay = "limit";
			return out;
		}
		const day = new Date().toISOString().slice(0, 10);
		const key = "turn:" + day;
		const row = this.ctx.storage.sql.exec(
			"INSERT INTO counters (key, n) VALUES (?, 1) ON CONFLICT(key) DO UPDATE SET n = n + 1 RETURNING n", key).one();
		this.ctx.storage.sql.exec("DELETE FROM counters WHERE key LIKE 'turn:%' AND key < ?", key);
		if (row.n > this.num("TURN_PER_DAY")) {
			out.relay = "limit";
			return out;
		}
		const ttl = this.num("TURN_TTL_SECONDS");
		try {
			if (mode === "cloudflare") {
				const got = await this.cfIssue(ttl);
				out.turn = got.turn;
				for (const u of got.stun) if (!out.stun.includes(u)) out.stun.push(u);
				if (got.username) owner.turnUsers.push(got.username);
				// removed while the credential was on its way: nothing would end it
				if (!this.live(owner)) this.revoke(owner);
			} else if (mode === "coturn") {
				out.turn = [await this.coturnIssue(ttl, owner.id)];
			} else if (mode === "static") {
				// tests only: one fixed user for a relay run on the same machine
				out.turn = [{ urls: this.turnUrls(), username: this.env.TURN_USER || "", credential: this.env.TURN_PASS || "" }];
			}
			out.ttl = ttl;
		} catch (e) {
			// the operator's clue: under workerd it goes to the lobby's log
			console.error("relay credential (" + mode + "): " + (e && e.message ? e.message : e));
			out.relay = "error";
		}
		return out;
	}

	async cfIssue(ttl) {
		const r = await fetch(
			"https://rtc.live.cloudflare.com/v1/turn/keys/" + this.env.TURN_KEY_ID + "/credentials/generate-ice-servers",
			{
				method: "POST",
				headers: { authorization: "Bearer " + this.env.TURN_KEY_TOKEN, "content-type": "application/json" },
				body: JSON.stringify({ ttl }),
			});
		if (!r.ok) throw new Error("Cloudflare TURN answered " + r.status + ": " + (await r.text()).slice(0, 200));
		const body = await r.json();
		const out = { stun: [], turn: [], username: "" };
		for (const e of body.iceServers || []) {
			const urls = Array.isArray(e.urls) ? e.urls : [e.urls];
			const turn = urls.filter((u) => /^turns?:/.test(u));
			for (const u of urls) if (u.startsWith("stun:")) out.stun.push(u);
			if (turn.length && e.username) {
				out.turn.push({ urls: turn, username: e.username, credential: e.credential });
				out.username = e.username;
			}
		}
		return out;
	}

	async cfRevoke(username) {
		await fetch(
			"https://rtc.live.cloudflare.com/v1/turn/keys/" + this.env.TURN_KEY_ID + "/credentials/" +
				encodeURIComponent(username) + "/revoke",
			{ method: "POST", headers: { authorization: "Bearer " + this.env.TURN_KEY_TOKEN } });
	}

	// coturn's "TURN REST API": user "expiry:tag", password base64(HMAC-SHA1(secret, user))
	async coturnIssue(ttl, tag) {
		const user = Math.floor(now() / 1000 + ttl) + ":" + tag;
		const key = await crypto.subtle.importKey(
			"raw", new TextEncoder().encode(this.env.TURN_SECRET || ""), { name: "HMAC", hash: "SHA-1" }, false, ["sign"]);
		const mac = await crypto.subtle.sign("HMAC", key, new TextEncoder().encode(user));
		return { urls: this.turnUrls(), username: user, credential: b64(mac) };
	}

	turnUrls() {
		return (this.env.TURN_URLS || "").split(",").map((u) => u.trim()).filter((u) => u);
	}
}
