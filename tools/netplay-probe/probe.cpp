// netplay-probe: netplay's link without the rest of Xpeccy+, for tests.
// Built with cmake -DNETPLAY_PROBE=ON; not shipped.
//
//   netplay-probe selftest
//   netplay-probe turnserver --port P --user U --pass P
//   netplay-probe list --server URL
//   netplay-probe host --server URL [--name N] [--password P] [--relay-only] [--seconds S]
//   netplay-probe join --server URL (--session ID | --first) [--name N] [--password P]
//                      [--relay-only] [--transfer BYTES] [--loss PERCENT] [--seconds S]
//
// Output is "key: value" lines for test_link.py. The host accepts everyone and
// echoes channel 1 (the stream) and 2 (datagrams); a guest sends a transfer on
// channel 1, checks the echo, reports the path and the ping, and leaves.

#include "netplay.h"
#include "netplay_chan.h"
#include "netplay_crypt.h"
#include "npwire.h"
#include "download.h"
#include "../../src/libxpeccy/xlog.h"

#include <juice/juice.h>
#include "monocypher.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

static std::map<std::string, std::string> opts;

static std::string opt(const char* name, const char* def = "") {
	auto it = opts.find(name);
	return (it == opts.end()) ? std::string(def) : it->second;
}

static void say(const char* fmt, ...) {
	va_list va;
	va_start(va, fmt);
	vprintf(fmt, va);
	va_end(va);
	printf("\n");
	fflush(stdout);
}

static int64_t ms_now() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void sleep_ms(int ms) {
	std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

static std::string hash_hex(const std::vector<uint8_t>& d) {
	uint8_t h[16];
	crypto_blake2b(h, sizeof(h), d.data(), d.size());
	char s[33];
	for (int i = 0; i < 16; i++) snprintf(s + 2 * i, 3, "%02x", h[i]);
	return s;
}

// ------------------------------------------------------------ selftest

static int failures = 0;

static void check(bool ok, const char* what) {
	say("  %s %s", ok ? "ok  " : "FAIL", what);
	if (!ok) failures++;
}

static void test_crypt() {
	say("crypt");
	uint8_t psk[32], wrong[32], none[32];
	const int64_t t0 = ms_now();
	np_password_key("secret", "abcdefghij", psk);
	say("  the password's key: %lld ms", (long long)(ms_now() - t0));
	np_password_key("Secret", "abcdefghij", wrong);
	np_password_key("", "abcdefghij", none);
	check(memcmp(psk, wrong, 32) != 0, "the password's key depends on the password");
	npCrypt h, g, h2, g2;
	h.start(true, psk);
	g.start(false, psk);
	h2.start(true, psk);
	g2.start(false, wrong);
	uint8_t hh[NP_HELLO_SIZE], gh[NP_HELLO_SIZE], h2h[NP_HELLO_SIZE], g2h[NP_HELLO_SIZE];
	h.hello(hh);
	g.hello(gh);
	h2.hello(h2h);
	g2.hello(g2h);
	check(!h.agree(hh, sizeof(hh)), "a host's hello refused by a host");
	check(h.agree(gh, sizeof(gh)) && g.agree(hh, sizeof(hh)), "hellos swapped");
	// the guest with another password: the hellos still swap, nothing opens
	check(h2.agree(g2h, sizeof(g2h)) && g2.agree(h2h, sizeof(h2h)), "hellos swapped, the passwords differ");
	const char* text = "the quick brown fox";
	uint8_t pkt[64], plain[64];
	size_t n = h.seal((const uint8_t*)text, strlen(text), pkt);
	check(g.open(pkt, n, plain) == (int)strlen(text) && memcmp(plain, text, strlen(text)) == 0, "host to guest opens");
	check(g.open(pkt, n, plain) == -2, "the same packet again: a replay");
	n = h2.seal((const uint8_t*)text, strlen(text), pkt);
	check(g2.open(pkt, n, plain) == -1, "another password: it does not open");
	n = g2.seal((const uint8_t*)text, strlen(text), pkt);
	check(h2.open(pkt, n, plain) == -1, "nor the other way");
	n = g.seal((const uint8_t*)text, strlen(text), pkt);
	check(h.open(pkt, n, plain) == (int)strlen(text), "guest to host opens");
	n = g.seal((const uint8_t*)text, strlen(text), pkt);
	pkt[30] ^= 0x40;
	check(h.open(pkt, n, plain) == -1, "a changed byte: dropped");
	// no password: zeros, both sides alike
	npCrypt hn, gn;
	hn.start(true, none);
	gn.start(false, none);
	uint8_t hnh[NP_HELLO_SIZE], gnh[NP_HELLO_SIZE];
	hn.hello(hnh);
	gn.hello(gnh);
	hn.agree(gnh, sizeof(gnh));
	gn.agree(hnh, sizeof(hnh));
	n = hn.seal((const uint8_t*)text, strlen(text), pkt);
	check(gn.open(pkt, n, plain) == (int)strlen(text), "no password on either side: opens");
	// offline guessing: an attacker sends one hello made with a guess and gets the host's
	// sealed packet back. Keeping its secret, it can redo its side for any other password -
	// the right one too - and none of those keys opens the packet: the host's key follows
	// the hello it got, so each guess takes a hello, a connection, of its own
	uint8_t attacker[32];
	for (int i = 0; i < 32; i++) attacker[i] = (uint8_t)(i * 7 + 1);
	npCrypt victim, guess;
	victim.start(true, psk);
	guess.start(false, wrong, attacker);
	uint8_t vh[NP_HELLO_SIZE], ah[NP_HELLO_SIZE];
	victim.hello(vh);
	guess.hello(ah);
	victim.agree(ah, sizeof(ah));
	uint8_t caught[64];
	const size_t cn = victim.seal((const uint8_t*)text, strlen(text), caught);
	const char* tries[] = {"Secret", "secret", "password", ""};
	bool any = false;
	for (const char* t : tries) {
		uint8_t k[32];
		np_password_key(t, "abcdefghij", k);
		npCrypt again;
		again.start(false, k, attacker);
		again.agree(vh, sizeof(vh));
		any |= (again.open(caught, cn, plain) >= 0);
	}
	check(!any, "a caught exchange opens for no password tried offline, the right one included");
	// the same attacker whose hello carried the right guess does get in: one guess, online
	npCrypt victim2, right;
	victim2.start(true, psk);
	right.start(false, psk, attacker);
	victim2.hello(vh);
	right.hello(ah);
	victim2.agree(ah, sizeof(ah));
	right.agree(vh, sizeof(vh));
	const size_t rn = victim2.seal((const uint8_t*)text, strlen(text), caught);
	check(right.open(caught, rn, plain) == (int)strlen(text), "a hello with the right guess opens: the test above is no accident");
	// out of order within the window, and far behind it
	std::vector<std::vector<uint8_t>> many;
	for (int i = 0; i < 1100; i++) {
		std::vector<uint8_t> p(NP_SEAL_OVERHEAD + 1);
		const uint8_t b = (uint8_t)i;
		h.seal(&b, 1, p.data());
		many.push_back(p);
	}
	check(g.open(many[1099].data(), many[1099].size(), plain) == 1, "the newest");
	check(g.open(many[500].data(), many[500].size(), plain) == 1, "an older one inside the window");
	check(g.open(many[10].data(), many[10].size(), plain) == -2, "one more than 1024 behind: dropped");
}

// two channels over a network that loses, repeats and reorders
static void test_chan() {
	say("stream over a bad network (5%% lost, 1%% doubled, 0-40 ms late)");
	struct inflight {int64_t at; int to; std::vector<uint8_t> d;};
	std::vector<inflight> net;
	std::mt19937 rnd(12345);
	npChan a, b;
	int64_t t = 0;
	auto wire = [&](int to) {
		return [&, to](const uint8_t* d, size_t n) {
			if (rnd() % 100 < 5) return;
			const int copies = (rnd() % 100 == 0) ? 2 : 1;
			for (int c = 0; c < copies; c++) net.push_back({t + 5000 + (int64_t)(rnd() % 40000), to, std::vector<uint8_t>(d, d + n)});
		};
	};
	a.out = wire(1);
	b.out = wire(0);
	std::vector<std::vector<uint8_t>> got;
	std::vector<int> gotChan;
	b.deliver = [&](int chan, const uint8_t* d, size_t n) {
		got.push_back(std::vector<uint8_t>(d, d + n));
		gotChan.push_back(chan);
	};
	a.deliver = [](int, const uint8_t*, size_t) {};
	std::vector<std::vector<uint8_t>> sent;
	std::vector<uint8_t> big(NP_MAX_MESSAGE);
	for (auto& x : big) x = (uint8_t)rnd();
	a.send(3, big.data(), big.size());
	sent.push_back(big);
	for (int i = 0; i < 50; i++) {
		std::vector<uint8_t> m(rnd() % 3000);
		for (auto& x : m) x = (uint8_t)rnd();
		a.send(1, m.data(), m.size());
		sent.push_back(m);
	}
	bool broke = false;
	for (t = 0; t < 120000000 && got.size() < sent.size(); t += 1000) {
		a.tick(t);
		b.tick(t);
		for (size_t i = 0; i < net.size();) {
			if (net[i].at <= t) {
				std::vector<uint8_t> d = std::move(net[i].d);
				const int to = net[i].to;
				net.erase(net.begin() + i);
				if (!(to ? b : a).input(d.data(), d.size(), t)) broke = true;
			} else {
				i++;
			}
		}
	}
	bool equal = got.size() == sent.size();
	for (size_t i = 0; equal && i < got.size(); i++) equal = (got[i] == sent[i]) && (gotChan[i] == (i ? 1 : 3));
	check(!broke, "no packet broke the rules");
	check(equal, "4 MB and 50 messages arrived whole and in order");
	say("  time: %.1f s simulated, %llu fragments sent, %llu again", t / 1e6,
		(unsigned long long)a.sentFrags, (unsigned long long)a.resent);
	check(a.pingMs() >= 10 && a.pingMs() < 150, "the ping measured");
	// a whole message (first and last) with no bytes, not even its channel: refused
	npChan c;
	int delivered = 0;
	c.out = [](const uint8_t*, size_t) {};
	c.deliver = [&](int, const uint8_t*, size_t) {delivered++;};
	const uint8_t empty[6] = {NP_PT_DATA, 1, 0, 0, 0, 3};	// seq 1, the first one expected
	check(!c.input(empty, sizeof(empty), 0) && !delivered, "an empty message breaks the rules");
}

// sync's records as datagrams: each frame end the ones not acknowledged, both ways lossy
static void test_wire() {
	say("sync records over a bad network (5%% lost, 1%% doubled, 0-3 frames late, 100 frames deaf)");
	std::mt19937 rnd(4242);
	struct inflight {int at; bool toB; std::vector<uint8_t> d;};
	std::vector<inflight> net;
	npwOut out;
	std::vector<std::vector<uint8_t>> made(1), got(1);	// frame 0 unused
	uint32_t knownTo = 0, ackSeen = 0;
	bool broke = false, inOrder = true, fits = true;
	const int frames = 3000;
	for (int f = 1; f < frames + 400; f++) {
		if (f <= frames) {
			std::vector<uint8_t> r((rnd() % 4) ? rnd() % 6 : (rnd() % 10 ? rnd() % 40 : 300));
			for (auto& x : r) x = (uint8_t)rnd();
			made.push_back(r);
			out.add(1, f, r.data(), r.size());
		}
		npwInput head;
		head.frame = f;
		head.acks.push_back({0, (uint32_t)f});
		std::vector<uint8_t> d = out.datagram(head);
		if (d.size() > NPW_DGRAM) fits = false;
		const bool deaf = (f >= 1000) && (f < 1100);	// the other side hears nothing a while
		auto send = [&](bool toB, const std::vector<uint8_t>& p) {
			if (deaf || (rnd() % 100 < 5)) return;
			const int copies = (rnd() % 100 == 0) ? 2 : 1;
			for (int c = 0; c < copies; c++) net.push_back({f + (int)(rnd() % 4), toB, p});
		};
		send(true, d);
		// B acknowledges what it knows
		npwInput ack;
		ack.frame = f;
		ack.acks.push_back({1, knownTo});
		npwOut none;
		send(false, none.datagram(ack));
		for (size_t i = 0; i < net.size();) {
			if (net[i].at > f) {
				i++;
				continue;
			}
			npwInput in;
			if (!npw_input_read(net[i].d.data(), net[i].d.size(), &in)) {
				broke = true;
			} else if (net[i].toB) {
				for (const npwRecord& r : in.recs) {
					if (r.slot != 1) broke = true;
					if (r.frame != knownTo + 1) continue;	// had it, or past a gap
					got.push_back(r.rec);
					knownTo = r.frame;
				}
			} else {
				for (auto& a : in.acks)
					if ((a.first == 1) && (a.second > ackSeen)) ackSeen = a.second;
				out.ack(1, ackSeen);
			}
			net.erase(net.begin() + i);
		}
	}
	for (size_t i = 1; inOrder && (i < got.size()); i++) inOrder = (got[i] == made[i]);
	check(!broke, "every datagram reads");
	check(fits, "no datagram past 1,100 bytes");
	check((got.size() == made.size()) && inOrder, "3,000 records arrived once, in order, whole");
	check(!out.pending(1), "the sender holds none once all are acknowledged");
	// broken bytes are refused, not half read
	npwOut o;
	const uint8_t rec[3] = {1, 2, 3};
	o.add(2, 7, rec, 3);
	npwInput h;
	h.frame = 9;
	std::vector<uint8_t> d = o.datagram(h);
	npwInput in;
	bool cut = false;
	for (size_t n = 0; n < d.size(); n++) cut |= npw_input_read(d.data(), n, &in);
	check(!cut, "a datagram cut short is refused");
	d.push_back(0);
	check(!npw_input_read(d.data(), d.size(), &in), "a byte too many is refused");
	d.pop_back();
	d[0] = 99;
	check(!npw_input_read(d.data(), d.size(), &in), "another type is refused");
}

static int selftest() {
	test_crypt();
	test_chan();
	test_wire();
	say(failures ? "selftest: %d failed" : "selftest: all passed", failures);
	return failures ? 1 : 0;
}

// ------------------------------------------------------------ the TURN server

static int turnserver() {
	juice_server_credentials_t cred;
	const std::string user = opt("user"), pass = opt("pass");
	cred.username = user.c_str();
	cred.password = pass.c_str();
	cred.allocations_quota = 16;
	juice_server_config_t cfg;
	memset(&cfg, 0, sizeof(cfg));
	cfg.credentials = &cred;
	cfg.credentials_count = 1;
	cfg.max_allocations = 16;
	cfg.port = (uint16_t)atoi(opt("port", "3479").c_str());
	cfg.bind_address = "127.0.0.1";
	cfg.external_address = "127.0.0.1";
	cfg.realm = "netplay-probe";
	juice_server_t* srv = juice_server_create(&cfg);
	if (!srv) {
		say("error: the TURN server does not start");
		return 1;
	}
	say("turn: 127.0.0.1:%d", juice_server_get_port(srv));
	const int seconds = atoi(opt("seconds", "600").c_str());
	for (int i = 0; i < seconds * 10; i++) sleep_ms(100);
	juice_server_destroy(srv);
	return 0;
}

// ------------------------------------------------------------ the link

static const char* path_name(int p) {
	return p == NP_PATH_RELAY ? "relay" : p == NP_PATH_DIRECT ? "direct" : "none";
}

static std::mutex lk;
static std::condition_variable cv;
static unsigned seenNotes = 0;

// prints what changed: notes, and the session's state
static void watch() {
	np_on_change([]() {
		npStatus st = np_status();
		std::lock_guard<std::mutex> g(lk);
		for (size_t i = 0; i < st.notes.size(); i++) {
			const unsigned seq = st.noteSeq - (unsigned)(st.notes.size() - 1 - i);
			if (seq > seenNotes) say("note: %s", st.notes[i].c_str());
		}
		seenNotes = st.noteSeq;
		cv.notify_all();
	});
}

static int host() {
	npHostConf c;
	c.server = opt("server");
	c.session = opt("session-name", "probe");
	c.name = opt("name", "host");
	c.machine = "ZX Spectrum 128K";
	c.app = "netplay-probe";
	c.password = opt("password");
	c.relayOnly = opts.count("relay-only") > 0;
	watch();
	// echo what comes, back to whom it came from
	np_on_receive([](int peer, int chan, const uint8_t* d, size_t n) {
		np_send(peer, chan, d, n, chan == 1);
	});
	np_host(c);
	const int64_t end = ms_now() + 1000 * atoi(opt("seconds", "60").c_str());
	std::string sid;
	size_t lastPeers = 0;
	while (ms_now() < end) {
		sleep_ms(50);
		npStatus st = np_status();
		if (!st.sessionId.empty() && st.sessionId != sid) {
			sid = st.sessionId;
			say("session: %s", sid.c_str());
		}
		if (st.state == NP_ENDED) {
			say("ended: %s", st.why.c_str());
			np_close();
			return 1;
		}
		for (auto& q : st.requests) np_answer(q.join, true);
		size_t up = 0;
		for (auto& p : st.peers) if (p.state == NP_PEER_UP) up++;
		if (up != lastPeers) {
			lastPeers = up;
			std::string names;
			for (auto& p : st.peers) {
				if (p.state != NP_PEER_UP) continue;
				names += " " + p.name + "/" + path_name(p.path);
			}
			say("peers: %d%s", (int)up, names.c_str());
		}
	}
	np_leave();
	np_close();
	say("left");
	return 0;
}

static int list() {
	bool done = false, ok = false;
	std::vector<npSessionInfo> got;
	std::string why;
	np_list(opt("server"), [&](bool k, const std::vector<npSessionInfo>& l, const std::string& w) {
		std::lock_guard<std::mutex> g(lk);
		ok = k;
		got = l;
		why = w;
		done = true;
		cv.notify_all();
	});
	std::unique_lock<std::mutex> g(lk);
	cv.wait(g, [&] {return done;});
	g.unlock();
	np_close();
	if (!ok) {
		say("error: %s", why.c_str());
		return 1;
	}
	for (auto& s : got) say("session: %s %s by %s, %d/%d%s", s.id.c_str(), s.name.c_str(), s.host.c_str(), s.players, s.maxPlayers, s.password ? ", password" : "");
	return 0;
}

static int join() {
	npJoinConf c;
	c.server = opt("server");
	c.name = opt("name", "guest");
	c.app = "netplay-probe";
	c.password = opt("password");
	c.relayOnly = opts.count("relay-only") > 0;
	c.session = opt("session");
	if (opts.count("first")) {
		bool done = false;
		np_list(c.server, [&](bool, const std::vector<npSessionInfo>& l, const std::string&) {
			std::lock_guard<std::mutex> g(lk);
			if (!l.empty()) c.session = l[0].id;
			done = true;
			cv.notify_all();
		});
		std::unique_lock<std::mutex> g(lk);
		cv.wait(g, [&] {return done;});
	}
	if (c.session.empty()) {
		say("error: no session");
		np_close();
		return 1;
	}
	np_test_loss(atoi(opt("loss", "0").c_str()));
	std::vector<uint8_t> payload((size_t)atoi(opt("transfer", "1048576").c_str()));
	np_random(payload.data(), payload.size());
	std::vector<uint8_t> echo;
	bool echoed = false;
	np_on_receive([&](int, int chan, const uint8_t* d, size_t n) {
		if (chan != 1) return;
		std::lock_guard<std::mutex> g(lk);
		echo.assign(d, d + n);
		echoed = true;
		cv.notify_all();
	});
	watch();
	const int64_t t0 = ms_now();
	np_join(c);
	const int64_t end = t0 + 1000 * atoi(opt("seconds", "60").c_str());
	int rc = 1;
	bool sent = false;
	int64_t sentAt = 0, upAt = 0;
	while (ms_now() < end) {
		sleep_ms(20);
		npStatus st = np_status();
		if (st.state == NP_ENDED) {
			say("ended: %s", st.why.c_str());
			break;
		}
		if (st.state != NP_UP) continue;
		if (!sent) {
			upAt = ms_now();
			say("up: %lld ms", (long long)(upAt - t0));
			for (auto& p : st.peers) if (p.id == NP_HOST_ID) say("path: %s", path_name(p.path));
			sentAt = ms_now();
			np_send(NP_HOST_ID, 1, payload.data(), payload.size(), true);
			sent = true;
		}
		bool have;
		{
			std::lock_guard<std::mutex> g(lk);
			have = echoed;
		}
		if (have) {
			say("transfer: %d bytes there and back in %lld ms, %s (%s)", (int)payload.size(), (long long)(ms_now() - sentAt),
				echo == payload ? "equal" : "DIFFERENT", hash_hex(echo).c_str());
			// a few seconds more, for the ping and the others
			const int hold = atoi(opt("hold", "3").c_str());
			for (int i = 0; i < hold * 10; i++) {
				sleep_ms(100);
				st = np_status();
				if (i == hold * 5) {
					for (auto& p : st.peers) say("mid-peer: %d %s ping %d", p.id, p.name.c_str(), p.ping);
				}
				if (st.state == NP_ENDED) {
					say("ended: %s", st.why.c_str());
					break;
				}
			}
			for (auto& p : st.peers) say("peer: %d %s ping %d", p.id, p.name.c_str(), p.ping);
			rc = (echo == payload) ? 0 : 1;
			break;
		}
	}
	np_leave();
	np_close();
	say("left");
	return rc;
}

int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "netplay-probe selftest | turnserver | list | host | join, see probe.cpp\n");
		return 2;
	}
	for (int i = 2; i < argc; i++) {
		std::string a = argv[i];
		if (a.compare(0, 2, "--") != 0) continue;
		a = a.substr(2);
		if (i + 1 < argc && strncmp(argv[i + 1], "--", 2) != 0) {
			opts[a] = argv[++i];
		} else {
			opts[a] = "1";
		}
	}
	xlog_init();
	xlog_set_console(opts.count("verbose") ? 1 : 0);
	for (int g = 0; g < XLG_COUNT; g++) xlog_set_level(g, XLL_OFF, XLL_OFF);
	if (opts.count("verbose")) xlog_set_level(XLG_NET, XLL_TRACE, XLL_OFF);
	const std::string cmd = argv[1];
	if (cmd == "selftest") return selftest();
	QString why;
	if (cmd != "turnserver" && !dl_available(&why)) {
		say("error: %s", why.toUtf8().constData());
		return 1;
	}
	if (cmd == "turnserver") return turnserver();
	if (cmd == "list") return list();
	if (cmd == "host") return host();
	if (cmd == "join") return join();
	fprintf(stderr, "unknown command %s\n", cmd.c_str());
	return 2;
}
