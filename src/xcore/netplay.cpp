// Netplay's link (netplay.h)
//
// Three threads: the loop (every link, the timers, all state), a worker for the
// lobby's long polls and one for its short calls, so a slow HTTPS call never
// holds a link up. The workers post their results back to the loop as jobs, with
// the session's generation: a result for a session already over is dropped.
// libjuice's own thread posts what it hears the same way.

#include "netplay.h"
#include "netplay_chan.h"

#include "netplay_crypt.h"
#include "download.h"
#include "log.h"

#include <juice/juice.h>

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace {

int64_t now_us() {
	return std::chrono::duration_cast<std::chrono::microseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

// jobs in order on a thread of its own
class npWorker {
	public:
		~npWorker() {stop();}
		void post(std::function<void()> fn) {
			std::lock_guard<std::mutex> grd(lock);
			if (!th.joinable()) {
				quit = false;
				th = std::thread(&npWorker::run, this);
			}
			jobs.push_back(std::move(fn));
			cv.notify_one();
		}
		// waits up to ms for what is queued to be done; true if it was
		bool drain(int ms) {
			std::unique_lock<std::mutex> lk(lock);
			return idleCv.wait_for(lk, std::chrono::milliseconds(ms), [this] {return jobs.empty() && !busy;});
		}
		void stop() {
			{
				std::lock_guard<std::mutex> grd(lock);
				quit = true;
				jobs.clear();
			}
			cv.notify_all();
			if (th.joinable()) th.join();
		}
	private:
		std::thread th;
		std::mutex lock;
		std::condition_variable cv, idleCv;
		std::deque<std::function<void()>> jobs;
		bool quit = false;
		bool busy = false;
		void run() {
			std::unique_lock<std::mutex> lk(lock);
			for (;;) {
				cv.wait(lk, [this] {return quit || !jobs.empty();});
				if (quit) return;
				std::function<void()> job = std::move(jobs.front());
				jobs.pop_front();
				busy = true;
				lk.unlock();
				job();
				lk.lock();
				busy = false;
				if (jobs.empty()) idleCv.notify_all();
			}
		}
};

struct npTurn {
	std::string host;
	int port;
	std::string user;
	std::string pass;
};

struct npIce {
	std::string stunHost;
	int stunPort = 0;
	std::vector<npTurn> turn;
	std::string relayWhy;		// empty when there is a relay
};

typedef std::array<uint8_t, 32> npKey;

struct npPeer {
	int id;
	uint32_t serial;		// its libjuice callbacks' tag: never reused, unlike the id
	std::string join;		// host: the guest's request
	std::string name;
	std::string app;
	juice_agent_t* agent = nullptr;
	npCrypt crypt;
	npChan chan;
	bool connected = false;		// the ICE path is there
	bool confirmed = false;		// a sealed packet from the other side opened
	bool up = false;
	int path = NP_PATH_NONE;
	int bad = 0;			// sealed packets that did not open
	int pingShown = -1;
	size_t queuedShown = 0;		// its stream's unacknowledged bytes as last published
	int64_t queuedAt = 0;		// ...when
	int64_t created = 0;
	int64_t connectedAt = 0;
	int64_t helloAt = 0;
	std::string localDesc;
	bool answered = false;		// guest: the host's description is in
	bool gathered = false;		// its description is sent
	int64_t gatherAt = 0;
};

// host: a guest waiting for an answer, with its description
struct npRequest {
	npRequestInfo info;
	std::string desc;
};

// what only the loop thread touches
struct npSession {
	int role = NP_ROLE_OFF;
	int state = NP_OFF;
	unsigned gen = 0;
	unsigned attempt = 0;
	npHostConf hc;
	std::string server;
	std::string sid;		// the session
	std::string token;		// host: the session's; guest: the join's
	std::string joinId;		// guest
	npIce ice;
	npKey psk = {};
	bool relayOnly = false;
	int lastId = 0;			// host: the last id given
	std::string why;
	std::vector<std::unique_ptr<npPeer>> peers;
	uint32_t serials = 0;
	bool unlisted = false;		// host: the lobby lost the session and did not take it again
	std::vector<npRequest> requests;
	std::vector<std::pair<int, std::string>> others;	// guest: the host's list of the rest
	std::shared_ptr<std::atomic<bool>> cancel;	// ends this session's lobby calls
	bool othersKnown = false;	// guest: a PEERS came; the next ones tell who joined or left
	npKey knockSecret = {};		// host: its half of the knocks (see knock_check)...
	bool knockSet = false;		// ...made for this announce
	std::string knockLine;		// guest: what its description starts with
	unsigned noteSeq = 0;
	std::vector<std::string> notes;
	unsigned screenSeq = 0;
	std::vector<std::string> screen;
	int endKind = NP_GONE_LEFT;	// guest: how its link to the host ended (NP_GONE_*)
	unsigned goneSeq = 0;		// host: guests whose links ended
	std::vector<npGoneInfo> gone;
	bool dirty = false;
};

struct npModule {
	std::mutex lock;		// jobs, the published status, the callbacks
	std::condition_variable cv;
	std::deque<std::function<void()>> jobs;
	std::thread loop;
	bool quit = false;
	npStatus status;
	std::function<void()> onChange;
	std::function<void(int, int, const uint8_t*, size_t)> onReceive;
	npWorker poller;
	npWorker caller;
	std::atomic<bool> exiting{false};
	npSession s;			// the loop thread's
	std::vector<std::pair<int, int64_t>> heard;	// each link up: when it last heard its peer (np_link_quiet_ms)
};

npModule& M() {
	static npModule m;
	return m;
}

// ------------------------------------------------------------ the loop

void tick();
void publish();

void loop_run() {
	npModule& m = M();
	std::unique_lock<std::mutex> lk(m.lock);
	auto due = [&m] {return m.quit || !m.jobs.empty();};
	for (;;) {
		// links have timers; with none, only a job wakes it
		if (m.s.peers.empty()) {
			m.cv.wait(lk, due);
		} else {
			m.cv.wait_for(lk, std::chrono::milliseconds(4), due);
		}
		// the jobs first, before quit is looked at: np_close's end_session is one of them
		while (!m.jobs.empty()) {
			std::function<void()> job = std::move(m.jobs.front());
			m.jobs.pop_front();
			lk.unlock();
			job();
			lk.lock();
		}
		if (m.quit) break;
		lk.unlock();
		tick();
		if (m.s.dirty) publish();
		lk.lock();
	}
}

void post(std::function<void()> fn) {
	npModule& m = M();
	std::lock_guard<std::mutex> grd(m.lock);
	if (m.quit) return;
	if (!m.loop.joinable()) m.loop = std::thread(loop_run);
	m.jobs.push_back(std::move(fn));
	m.cv.notify_one();
}

// a job for the loop from a worker: dropped if the session it was for is over
void post_for(unsigned gen, std::function<void()> fn) {
	post([gen, fn]() {
		if (M().s.gen == gen) fn();
	});
}

// screen: a short line for over the picture (a player in or out), else the status bar has it
void note(const std::string& text, const std::string& screen = std::string()) {
	npSession& s = M().s;
	xlog(XLG_NET, XLL_INFO, "netplay: %s", text.c_str());
	std::vector<std::string>& to = screen.empty() ? s.notes : s.screen;
	to.push_back(screen.empty() ? text : screen);
	if (to.size() > 8) to.erase(to.begin());
	(screen.empty() ? s.noteSeq : s.screenSeq)++;
	s.dirty = true;
}

void publish() {
	npModule& m = M();
	npSession& s = m.s;
	npStatus st;
	st.role = s.role;
	st.state = s.state;
	st.attempt = s.attempt;
	st.sessionId = s.sid;
	st.sessionName = (s.role == NP_ROLE_HOST) ? s.hc.session : std::string();
	st.server = s.server;
	st.open = s.hc.open;
	st.why = s.why;
	st.endKind = s.endKind;
	st.goneSeq = s.goneSeq;
	st.gone = s.gone;
	const int64_t now = now_us();
	for (auto& p : s.peers) {
		npPeerInfo pi;
		pi.id = p->id;
		pi.name = p->name;
		pi.app = p->app;
		pi.state = p->up ? NP_PEER_UP : NP_PEER_CONNECTING;
		pi.path = p->path;
		pi.ping = p->up ? p->chan.pingMs() : -1;
		pi.loss = p->up ? p->chan.lossPct() : -1;
		pi.resent = p->chan.resent;
		pi.queued = p->chan.queued();
		pi.quiet = p->up ? (int)std::max<int64_t>(0, (now - p->chan.lastHeard()) / 1000) : 0;
		st.peers.push_back(pi);
	}
	for (auto& o : s.others) {
		npPeerInfo pi;
		pi.id = o.first;
		pi.name = o.second;
		pi.state = NP_PEER_UP;
		pi.path = NP_PATH_NONE;
		pi.ping = -1;
		pi.loss = -1;
		st.peers.push_back(pi);
	}
	for (auto& q : s.requests) st.requests.push_back(q.info);
	st.noteSeq = s.noteSeq;
	st.notes = s.notes;
	st.screenSeq = s.screenSeq;
	st.screen = s.screen;
	std::function<void()> fn;
	{
		std::lock_guard<std::mutex> grd(m.lock);
		m.status = st;
		fn = m.onChange;
	}
	s.dirty = false;
	if (fn) fn();
}

// ------------------------------------------------------------ the lobby

std::string json_text(const QJsonObject& o) {
	return QJsonDocument(o).toJson(QJsonDocument::Compact).toStdString();
}

QJsonObject json_parse(const std::string& text) {
	return QJsonDocument::fromJson(QByteArray(text.data(), (int)text.size())).object();
}

std::string str(const QJsonObject& o, const char* key) {
	return o.value(key).toString().toStdString();
}

// a lobby call; the reply's JSON in out. Returns the status, 0 with why when no answer
int lobby_call(const std::string& method, const std::string& url, const QJsonObject* body,
		const std::string& token, int timeout, const std::atomic<bool>* stop, QJsonObject* out, std::string* why) {
	std::string reply;
	std::string err;
	const int code = dl_request(method, url, body ? json_text(*body) : std::string(), token, timeout, stop, &reply, &err);
	*out = json_parse(reply);
	if (code == 0) {
		*why = err.empty() ? std::string("No answer from the server") : err;
	} else if (code >= 400) {
		const std::string msg = str(*out, "message");
		*why = msg.empty() ? ("The server answered with error " + std::to_string(code)) : msg;
	}
	return code;
}

void end_peer(int id, const std::string& why, const char* told, int kind = NP_GONE_DROPPED);
npPeer* find_peer_serial(uint32_t serial);

typedef std::function<void(int code, const QJsonObject& reply, const std::string& why)> npReply;

// a call for this session on the caller's thread, with its token and body (empty: none);
// done runs there too (it may do slow work), so a job for the loop goes through on_loop()
void lobby_async(const std::string& method, const std::string& path, const QJsonObject& body, npReply done) {
	npSession& s = M().s;
	const std::string url = s.server + path;
	const std::string token = s.token;
	auto cancel = s.cancel;
	M().caller.post([method, url, token, cancel, body, done]() {
		QJsonObject r;
		std::string why;
		const int code = lobby_call(method, url, body.isEmpty() ? nullptr : &body, token, 20, cancel.get(), &r, &why);
		if (done) done(code, r, why);
	});
}

// done on the loop, unless the session is over by then
npReply on_loop(npReply fn) {
	const unsigned gen = M().s.gen;
	return [gen, fn](int code, const QJsonObject& r, const std::string& why) {
		post_for(gen, [fn, code, r, why]() {fn(code, r, why);});
	};
}

// host: the answer to a guest's request - a refusal with its reason, or this side's
// description; an answer that does not go through ends the guest's link (by its serial:
// an id is used again once free)
void send_answer(const std::string& join, bool accept, const std::string& text, uint32_t serial) {
	QJsonObject b{{"join", QString::fromStdString(join)}, {"accept", accept}};
	b.insert(accept ? "desc" : "reason", QString::fromStdString(text));
	const std::string path = "/v1/sessions/" + M().s.sid + "/answer";
	if (!accept) {
		lobby_async("POST", path, b, nullptr);
		return;
	}
	lobby_async("POST", path, b, on_loop([serial](int code, const QJsonObject&, const std::string& why) {
		npPeer* p = find_peer_serial(serial);
		if (p && (code != 200)) end_peer(p->id, why, nullptr);
	}));
}

// the password's key for a session (Argon2: not on the loop)
npKey password_key(const std::string& password, const std::string& sid) {
	npKey k;
	np_password_key(password, sid, k.data());
	return k;
}

// the knock: the password checked before the host is asked (docs/netplay-protocol.md, Security)
static const char* NP_KNOCK_TEXT = "xpn2-knock ";

static std::string to_hex(const uint8_t* data, size_t size) {
	return QByteArray((const char*)data, (int)size).toHex().toStdString();
}

// host: its half, hex
std::string knock_hello(const npKey& psk, const uint8_t secret[32]) {
	npCrypt c;
	if (!c.start(true, psk.data(), secret)) return std::string();
	uint8_t h[NP_HELLO_SIZE];
	c.hello(h);
	return to_hex(h, sizeof(h));
}

// guest: the line its description starts with; empty when the host's half is not one
std::string knock_line(const npKey& psk, const std::string& hostHello, const std::string& join) {
	const QByteArray h = QByteArray::fromHex(QByteArray::fromStdString(hostHello));
	npCrypt c;
	if (!c.start(false, psk.data()) || !c.agree((const uint8_t*)h.constData(), (size_t)h.size())) return std::string();
	uint8_t mine[NP_HELLO_SIZE];
	c.hello(mine);
	const std::string text = NP_KNOCK_TEXT + join;
	std::vector<uint8_t> pkt(text.size() + NP_SEAL_OVERHEAD);
	c.seal((const uint8_t*)text.data(), text.size(), pkt.data());
	return "knock " + to_hex(mine, sizeof(mine)) + " " + to_hex(pkt.data(), pkt.size()) + "\n";
}

// host: the knock taken off a description; 1 right, 0 wrong, -1 none or no secret (ask as before)
int knock_check(std::string& desc, const npKey& psk, const uint8_t* secret, const std::string& join) {
	if (desc.compare(0, 6, "knock ") != 0) return -1;
	const size_t eol = desc.find('\n');
	if (eol == std::string::npos) return secret ? 0 : -1;
	const std::string line = desc.substr(6, eol - 6);
	desc.erase(0, eol + 1);
	if (!secret) return -1;
	const size_t sp = line.find(' ');
	if (sp == std::string::npos) return 0;
	const QByteArray g = QByteArray::fromHex(QByteArray::fromStdString(line.substr(0, sp)));
	const QByteArray pkt = QByteArray::fromHex(QByteArray::fromStdString(line.substr(sp + 1)));
	if ((size_t)pkt.size() < NP_SEAL_OVERHEAD) return 0;
	npCrypt c;
	if (!c.start(true, psk.data(), secret) || !c.agree((const uint8_t*)g.constData(), (size_t)g.size())) return 0;
	std::vector<uint8_t> plain(pkt.size() - NP_SEAL_OVERHEAD + 1);
	const int n = c.open((const uint8_t*)pkt.constData(), (size_t)pkt.size(), plain.data());
	const std::string want = NP_KNOCK_TEXT + join;
	return ((n == (int)want.size()) && !memcmp(plain.data(), want.data(), want.size())) ? 1 : 0;
}

// "stun:host:port", "turn:host:port?transport=udp"; false for what libjuice cannot use
bool parse_url(const std::string& url, const char* scheme, std::string* host, int* port) {
	const std::string pre = std::string(scheme) + ":";
	if (url.compare(0, pre.size(), pre) != 0) return false;
	std::string rest = url.substr(pre.size());
	const size_t q = rest.find('?');
	if (q != std::string::npos) {
		const std::string query = rest.substr(q + 1);
		if (query.find("transport=") != std::string::npos && query.find("transport=udp") == std::string::npos) return false;
		rest = rest.substr(0, q);
	}
	if (rest.empty() || rest[0] == '[') return false;	// an IPv6 literal: not handed out
	const size_t c = rest.rfind(':');
	*host = rest.substr(0, c);
	*port = (c == std::string::npos) ? 3478 : std::atoi(rest.c_str() + c + 1);
	return !host->empty() && *port > 0 && *port < 65536;
}

npIce parse_ice(const QJsonObject& o) {
	npIce ice;
	for (const QJsonValue& v : o.value("stun").toArray()) {
		if (parse_url(v.toString().toStdString(), "stun", &ice.stunHost, &ice.stunPort)) break;
	}
	for (const QJsonValue& v : o.value("turn").toArray()) {
		const QJsonObject t = v.toObject();
		for (const QJsonValue& u : t.value("urls").toArray()) {
			npTurn e;
			if (!parse_url(u.toString().toStdString(), "turn", &e.host, &e.port)) continue;
			e.user = str(t, "username");
			e.pass = str(t, "credential");
			bool dup = false;
			for (auto& x : ice.turn) dup |= (x.host == e.host) && (x.port == e.port);
			if (!dup && ice.turn.size() < 4) ice.turn.push_back(e);
		}
	}
	if (ice.turn.empty()) {
		const std::string why = str(o, "relay");
		if (why == "limit") ice.relayWhy = "The server's relay hit its daily limit";
		else if (why == "error") ice.relayWhy = "The server's relay did not answer";
		else ice.relayWhy = "The server has no relay";
	}
	return ice;
}

// ------------------------------------------------------------ the links

npPeer* find_peer(int id) {
	for (auto& p : M().s.peers) if (p->id == id) return p.get();
	return nullptr;
}

// by the serial, for what may come after its link ended and the id went to another
npPeer* find_peer_serial(uint32_t serial) {
	for (auto& p : M().s.peers) if (p->serial == serial) return p.get();
	return nullptr;
}

// relay only: the candidate lines that are not relayed go
std::string relay_only(const std::string& desc, bool* any) {
	std::string out;
	*any = false;
	size_t at = 0;
	while (at < desc.size()) {
		size_t end = desc.find('\n', at);
		if (end == std::string::npos) end = desc.size();
		const std::string line = desc.substr(at, end - at + 1);
		at = end + 1;
		if (line.compare(0, 12, "a=candidate:") == 0) {
			if (line.find(" typ relay") == std::string::npos) continue;
			*any = true;
		}
		out += line;
	}
	return out;
}

bool has_candidate(const std::string& desc, const char* type) {
	return desc.find(std::string(" typ ") + type) != std::string::npos;
}

std::atomic<int> testLoss{0};
std::atomic<int> testDelayMs{0}, testJitterMs{0};
static std::string testBind;		// the links' sockets on this address alone (an interface's: a VPN's)
std::atomic<int> testRateKB{0}, testQueueMs{100};	// a line this side's packets share: KB a second, its queue
int64_t testRateBusy = 0;		// ...busy until
std::atomic<int> testCutS{0};		// --np-cut: seconds...
int64_t testCutAt = 0;			// ...the time the cut starts, set as the first link comes up...
uint32_t testCutSerial = 0;		// ...on that link only (0 none, or ended): a join again is not cut
static bool test_cut(const npPeer* p) {
	return testCutSerial && (p->serial == testCutSerial) && (now_us() >= testCutAt);
}

// tests: packets held back before they go, in the order they were sealed
struct npHeld {
	int64_t due;
	int peer;
	std::vector<uint8_t> pkt;
};
std::deque<npHeld> testHeld;
bool sendNow = false;		// a bye: past the test delay

// what a test delay holds for a link about to end goes at once
static void test_flush(npPeer* p) {
	if (!p->agent) return;
	for (auto it = testHeld.begin(); it != testHeld.end();) {
		if (it->peer != p->id) {
			++it;
			continue;
		}
		juice_send(p->agent, (const char*)it->pkt.data(), it->pkt.size());
		it = testHeld.erase(it);
	}
}

static uint32_t test_rand() {
	static uint32_t x = 2463534242u;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return x;
}

void send_sealed(npPeer* p, const uint8_t* plain, size_t size) {
	if (!p->agent || !p->crypt.ready()) return;
	if (testLoss && ((int)(test_rand() % 100) < testLoss)) return;
	if (test_cut(p)) return;
	uint8_t pkt[NP_FRAG + 64];
	if (size + NP_SEAL_OVERHEAD > sizeof(pkt)) return;
	const size_t n = p->crypt.seal(plain, size, pkt);
	if ((testDelayMs || testJitterMs || testRateKB) && !sendNow) {
		int64_t due = now_us();
		if (testRateKB) {
			// the line's queue spills past its length: the packet is lost
			const int64_t start = std::max(due, testRateBusy);
			if (start - due > 1000LL * testQueueMs) return;
			testRateBusy = start + (int64_t)(n + 52) * 1000 / testRateKB;
			due = testRateBusy;
		}
		due += 1000LL * testDelayMs;
		if (testJitterMs) due += 1000LL * (int64_t)(test_rand() % (unsigned)(testJitterMs + 1));
		if (!testHeld.empty() && (due < testHeld.back().due)) due = testHeld.back().due;
		testHeld.push_back({due, p->id, std::vector<uint8_t>(pkt, pkt + n)});
		return;
	}
	juice_send(p->agent, (const char*)pkt, n);
}

// the held packets whose time has come (the loop, every few ms)
void send_held() {
	const int64_t t = now_us();
	while (!testHeld.empty() && (testHeld.front().due <= t)) {
		npHeld& h = testHeld.front();
		for (auto& p : M().s.peers)
			if ((p->id == h.peer) && p->agent) juice_send(p->agent, (const char*)h.pkt.data(), h.pkt.size());
		testHeld.pop_front();
	}
}

void on_juice_state(juice_agent_t*, juice_state_t state, void* user);
void on_juice_gathered(juice_agent_t*, void* user);
void desc_ready(npPeer* p, const std::string& desc);
void on_juice_recv(juice_agent_t*, const char* data, size_t size, void* user);
void on_message(npPeer* p, int chan, const uint8_t* data, size_t size);
void on_bye(int id, const std::string& reason);

// a link's agent, with the session's STUN and TURN; user: the peer's id. Null if
// libjuice cannot make one (no socket)
npPeer* make_peer(int id, const std::string& name) {
	npSession& s = M().s;
	std::unique_ptr<npPeer> p(new npPeer);
	p->id = id;
	p->name = name;
	p->created = now_us();
	p->gatherAt = p->created;
	// the password's point is fixed here: a later re-announce (another id, another key)
	// leaves this link as it is. No random key pair: no link (a zero secret is known to all)
	if (!p->crypt.start(s.role == NP_ROLE_HOST, s.psk.data())) {
		xlog(XLG_NET, XLL_ERROR, "netplay: no random numbers for a key pair");
		return nullptr;
	}
	p->serial = ++s.serials;
	juice_config_t cfg;
	memset(&cfg, 0, sizeof(cfg));
	cfg.concurrency_mode = JUICE_CONCURRENCY_MODE_POLL;
	if (s.ice.stunPort) {
		cfg.stun_server_host = s.ice.stunHost.c_str();
		cfg.stun_server_port = (uint16_t)s.ice.stunPort;
	}
	std::vector<juice_turn_server_t> turn;
	for (auto& t : s.ice.turn) {
		juice_turn_server_t j;
		j.host = t.host.c_str();
		j.port = (uint16_t)t.port;
		j.username = t.user.c_str();
		j.password = t.pass.c_str();
		turn.push_back(j);
	}
	cfg.turn_servers = turn.empty() ? nullptr : turn.data();
	cfg.turn_servers_count = (int)turn.size();
	if (!testBind.empty()) cfg.bind_address = testBind.c_str();
	cfg.cb_state_changed = on_juice_state;
	cfg.cb_gathering_done = on_juice_gathered;
	cfg.cb_recv = on_juice_recv;
	// a callback from an agent already gone finds no link with its serial
	cfg.user_ptr = (void*)(uintptr_t)p->serial;
	p->agent = juice_create(&cfg);
	if (!p->agent) {
		xlog(XLG_NET, XLL_ERROR, "netplay: libjuice made no agent");
		return nullptr;
	}
	npPeer* raw = p.get();
	raw->chan.out = [raw](const uint8_t* d, size_t n) {send_sealed(raw, d, n);};
	raw->chan.deliver = [raw](int chan, const uint8_t* d, size_t n) {on_message(raw, chan, d, n);};
	const uint32_t serial = raw->serial;
	raw->chan.bye = [serial](const std::string& why) {
		// after this packet is done with
		post([serial, why]() {
			if (npPeer* p = find_peer_serial(serial)) on_bye(p->id, why);
		});
	};
	s.peers.push_back(std::move(p));
	return raw;
}

void end_session(const std::string& why, int kind = NP_GONE_LEFT);
void send_peers();
void patch_players();

// the other side is told why the link ends: twice, as a lone datagram may be lost
void say_bye(npPeer* p, const char* why) {
	xlog(XLG_NET, XLL_DEBUG, "netplay: bye (%s) to link %i%s", why, p->id, p->confirmed ? "" : ", not confirmed: none");
	if (!p->confirmed) return;
	test_flush(p);		// the link goes right after: the bye past a test delay
	sendNow = true;
	p->chan.sendBye(why);
	p->chan.sendBye(why);
	sendNow = false;
}

static const char* gone_word(int kind) {
	return (kind == NP_GONE_LEFT) ? "left" : (kind == NP_GONE_DROPPED) ? "dropped" : "lost";
}

// a link ends; told: the other side is told why; kind: how (NP_GONE_*), for a link that was up
void end_peer(int id, const std::string& why, const char* told, int kind) {
	npSession& s = M().s;
	for (size_t i = 0; i < s.peers.size(); i++) {
		npPeer* p = s.peers[i].get();
		if (p->id != id) continue;
		if (told) say_bye(p, told);
		const bool wasUp = p->up;
		const std::string name = p->name;
		const uint32_t serial = p->serial;
		if (p->agent) juice_destroy(p->agent);
		s.peers.erase(s.peers.begin() + i);
		s.dirty = true;
		if (testCutSerial == serial) testCutSerial = 0;
		if (s.role == NP_ROLE_HOST) {
			if (wasUp) {
				xlog(XLG_NET, XLL_WARN, "netplay: peer %d (%s) %s: %s", id, name.c_str(), gone_word(kind), why.empty() ? "-" : why.c_str());
				s.gone.push_back({id, name, why, kind});
				if (s.gone.size() > 8) s.gone.erase(s.gone.begin());
				s.goneSeq++;
			}
			const char* went = (kind == NP_GONE_LOST) ? " lost connection" : " left";
			note(name + (wasUp ? went : " did not connect") + (why.empty() ? "" : ": " + why),
				wasUp ? "Player " + name + went : (why == NP_WHY_PASSWORD) ? "Player " + name + ": wrong password" : std::string());
			if (wasUp) {
				send_peers();
				patch_players();
			}
			// off the server's list (announcing it again failed): with no guest left, it is over
			if (s.unlisted && s.peers.empty()) end_session("The session is no longer listed");
		} else {
			if (wasUp) xlog(XLG_NET, XLL_WARN, "netplay: the link to the host ended (%s): %s", gone_word(kind), why.c_str());
			end_session(why, kind);
		}
		return;
	}
}

// a libjuice callback (its thread) to the loop, with its link; dropped if that is gone
void post_peer(void* user, std::function<void(npPeer*)> fn) {
	const uint32_t serial = (uint32_t)(uintptr_t)user;
	post([serial, fn]() {
		if (npPeer* p = find_peer_serial(serial)) fn(p);
	});
}

void on_juice_state(juice_agent_t*, juice_state_t state, void* user) {
	post_peer(user, [state](npPeer* p) {
		npSession& s = M().s;
		const int id = p->id;
		xlog(XLG_NET, XLL_DEBUG, "netplay: link %d %s", id, juice_state_to_string(state));
		if ((state == JUICE_STATE_CONNECTED || state == JUICE_STATE_COMPLETED) && !p->connected) {
			p->connected = true;
			p->connectedAt = now_us();
			p->helloAt = 0;		// a hello at once
		} else if (state == JUICE_STATE_FAILED) {
			std::string why;
			const bool relay = !s.ice.turn.empty();
			if (!p->connected && !has_candidate(p->localDesc, "srflx") && !has_candidate(p->localDesc, "relay")) {
				why = "This network blocks UDP";
			} else if (p->connected) {
				xlog(XLG_NET, XLL_WARN, "netplay: link %i: the network path broke", p->id);
				why = NP_WHY_LOST;
			} else if (!relay) {
				std::string rw = s.ice.relayWhy.empty() ? std::string("no relay") : s.ice.relayWhy;
				rw[0] = (char)tolower((unsigned char)rw[0]);
				why = "Could not connect directly, and " + rw;
			} else {
				why = "Could not connect directly or through the relay";
			}
			end_peer(id, why, nullptr, NP_GONE_LOST);
		}
	});
}

void on_juice_gathered(juice_agent_t* agent, void* user) {
	char sdp[JUICE_MAX_SDP_STRING_LEN];
	if (juice_get_local_description(agent, sdp, sizeof(sdp)) < 0) sdp[0] = 0;
	const std::string desc(sdp);
	post_peer(user, [desc](npPeer* p) {
		if (!p->gathered) desc_ready(p, desc);
	});
}

// the local description goes to the other side, once: when libjuice is done gathering,
// or earlier from tick() when what is needed is there
void desc_ready(npPeer* p, const std::string& gathered) {
	npSession& s = M().s;
	const int id = p->id;
	p->gathered = true;
	std::string desc = gathered;
	// nothing more follows it: the other side need not wait for more
	if (desc.find("a=end-of-candidates") == std::string::npos) desc += "a=end-of-candidates\r\n";
	p->localDesc = desc;
	std::string out = desc;
	if (s.relayOnly) {
		bool any;
		out = relay_only(desc, &any);
		if (!any) {
			const std::string why = "Relay only, but " + (s.ice.relayWhy.empty() ? std::string("the relay gave no address") : s.ice.relayWhy);
			// host: the guest refused, as this side cannot hide behind a relay now
			if (s.role == NP_ROLE_HOST) send_answer(p->join, false, "no relay", p->serial);
			end_peer(id, why, nullptr);
			return;
		}
	}
	// the addresses, the outside one too: only at the most detailed level
	xlog(XLG_NET, XLL_TRACE, "netplay: link %d description:\n%s", id, out.c_str());
	if (s.role == NP_ROLE_HOST) {
		send_answer(p->join, true, out, p->serial);
	} else {
		const QJsonObject b{{"desc", QString::fromStdString(s.knockLine + out)}};
		lobby_async("POST", "/v1/joins/" + s.joinId, b, on_loop([](int code, const QJsonObject&, const std::string& why) {
			npSession& s = M().s;
			if (code != 200) {
				end_session(why);
				return;
			}
			// not back from further on: the host may have answered already
			if (s.state == NP_STARTING) s.state = NP_ASKING;
			s.dirty = true;
		}));
	}
}

void on_juice_recv(juice_agent_t*, const char* data, size_t size, void* user) {
	if (!size) return;
	std::vector<uint8_t> pkt((const uint8_t*)data, (const uint8_t*)data + size);
	post_peer(user, [pkt = std::move(pkt)](npPeer* p) {
		npSession& s = M().s;
		const int id = p->id;
		if (pkt[0] == NP_PKT_HELLO) {
			const bool before = p->crypt.ready();
			if (!p->crypt.agree(pkt.data(), pkt.size())) return;
			// libjuice cannot send before this side's ICE is connected; tick()'s hellos carry ours then
			if (!before && p->connected) {
				// ours again, in case the first was lost, and the first sealed packet
				uint8_t h[NP_HELLO_SIZE];
				p->crypt.hello(h);
				juice_send(p->agent, (const char*)h, sizeof(h));
				const uint8_t ready = NP_PT_READY;
				send_sealed(p, &ready, 1);
			}
			return;
		}
		uint8_t plain[NP_FRAG + 64];
		if (pkt.size() > sizeof(plain) + NP_SEAL_OVERHEAD) return;
		if (test_cut(p)) return;
		const int n = p->crypt.open(pkt.data(), pkt.size(), plain);
		if (n == -1) {
			if (p->crypt.ready()) p->bad++;		// one before the hello is only early
			return;
		}
		if (n < 0) return;
		const int64_t t = now_us();
		if (!p->confirmed) {
			p->confirmed = true;
			const uint8_t ready = NP_PT_READY;
			send_sealed(p, &ready, 1);
		}
		if (!p->up) {
			p->up = true;
			char local[JUICE_MAX_CANDIDATE_SDP_STRING_LEN] = {0};
			char remote[JUICE_MAX_CANDIDATE_SDP_STRING_LEN] = {0};
			juice_get_selected_candidates(p->agent, local, sizeof(local), remote, sizeof(remote));
			p->path = (strstr(local, "typ relay") || strstr(remote, "typ relay")) ? NP_PATH_RELAY : NP_PATH_DIRECT;
			p->chan.tick(t);	// the first ping now
			s.dirty = true;
			if (testCutS > 0) {
				xlog(XLG_NET, XLL_INFO, "netplay test: link %d cut in %d s", id, testCutS.load());
				testCutSerial = p->serial;
				testCutAt = t + 1000000LL * testCutS.exchange(0);
			}
			if (s.role == NP_ROLE_HOST) {
				note(p->name + " joined" + (p->path == NP_PATH_RELAY ? " (relay)" : ""), "Player " + p->name + " joined");
				send_peers();
				patch_players();
			} else {
				s.state = NP_UP;
				note(std::string("Linked to the host") + (p->path == NP_PATH_RELAY ? " through the relay" : ", direct"),
					"Joined the session");
			}
		}
		if (!p->chan.input(plain, (size_t)n, t)) end_peer(id, "Protocol error", "protocol");
	});
}

// ------------------------------------------------------------ netplay's own messages

enum {NP_CTL_PEERS = 1};

// host: who is in, to every guest - [PEERS][the guest's own id][count]{[id][length][name]}
void send_peers() {
	npSession& s = M().s;
	std::vector<uint8_t> msg;
	msg.push_back(NP_CTL_PEERS);
	msg.push_back(0);
	std::vector<std::pair<int, std::string>> all;
	all.push_back({NP_HOST_ID, s.hc.name});
	for (auto& p : s.peers) if (p->up) all.push_back({p->id, p->name});
	msg.push_back((uint8_t)all.size());
	for (auto& a : all) {
		msg.push_back((uint8_t)a.first);
		const size_t n = std::min<size_t>(a.second.size(), 64);
		msg.push_back((uint8_t)n);
		msg.insert(msg.end(), a.second.begin(), a.second.begin() + n);
	}
	for (auto& p : s.peers) {
		if (!p->up) continue;
		msg[1] = (uint8_t)p->id;
		p->chan.send(0, msg.data(), msg.size());
	}
}

void on_message(npPeer* p, int chan, const uint8_t* data, size_t size) {
	npModule& m = M();
	npSession& s = m.s;
	if (chan != 0) {
		std::function<void(int, int, const uint8_t*, size_t)> fn;
		{
			std::lock_guard<std::mutex> grd(m.lock);
			fn = m.onReceive;
		}
		if (fn) fn(p->id, chan, data, size);
		return;
	}
	if (size < 3 || data[0] != NP_CTL_PEERS || s.role != NP_ROLE_GUEST) return;
	// the guest's view of the rest: all but the host (its own link) and itself
	const int self = data[1];
	std::vector<std::pair<int, std::string>> others;
	size_t at = 3;
	for (int i = 0; i < data[2] && at + 2 <= size; i++) {
		const int id = data[at];
		const size_t n = data[at + 1];
		at += 2;
		if (at + n > size) break;
		const std::string name((const char*)data + at, n);
		at += n;
		if (id == NP_HOST_ID) {
			p->name = name;
		} else if (id != self) {
			others.push_back({id, name});
		}
	}
	// the rest who came and went since the last list; the first is who was there already
	if (s.othersKnown) {
		auto has = [](const std::vector<std::pair<int, std::string>>& v, int id) {
			for (auto& o : v) if (o.first == id) return true;
			return false;
		};
		for (auto& o : others)
			if (!has(s.others, o.first)) note(o.second + " joined", "Player " + o.second + " joined");
		for (auto& o : s.others)
			if (!has(others, o.first)) note(o.second + " left", "Player " + o.second + " left");
	}
	s.othersKnown = true;
	s.others = others;
	s.dirty = true;
}

void on_bye(int id, const std::string& reason) {
	npSession& s = M().s;
	npPeer* p = find_peer(id);
	if (!p) return;
	std::string why;
	int kind = NP_GONE_LEFT;
	if (reason == "lost") {
		// it heard nothing from here for a while (one way of the link broken) and let go
		xlog(XLG_NET, XLL_INFO, "netplay: link %i: %s", id, (s.role == NP_ROLE_HOST) ? "it stopped hearing the host" : "the host stopped hearing this side");
		why = NP_WHY_LOST;
		kind = NP_GONE_LOST;
	} else if (s.role == NP_ROLE_HOST) {
		why = "";
	} else if ((reason == "dropped") || (reason == "protocol")) {
		why = "Dropped by the host";
		kind = NP_GONE_DROPPED;
	} else {
		why = "The host left the game";
	}
	end_peer(id, why, nullptr, kind);
}

// ------------------------------------------------------------ the session

void lobby_delete();

// over: links ended, lobby calls stopped; kind: a guest's, how its link to the host ended
// (NP_GONE_LOST with a why: this side found it gone, and says so)
void end_session(const std::string& why, int kind) {
	npSession& s = M().s;
	if (s.role == NP_ROLE_OFF) return;
	for (auto& p : s.peers) {
		say_bye(p.get(), ((kind == NP_GONE_LOST) && !why.empty()) ? "lost" : "left");
		if (p->agent) juice_destroy(p->agent);
	}
	s.peers.clear();
	lobby_delete();			// by the role and state it had
	if (s.cancel) *s.cancel = true;
	// a guest that was in sees why it is out on a bar of the window's: the status bar has it too
	s.role = NP_ROLE_OFF;
	s.state = why.empty() ? NP_OFF : NP_ENDED;
	s.why = why;
	s.endKind = kind;
	testCutSerial = 0;
	if (!why.empty()) note(why);
	s.requests.clear();
	s.others.clear();
	s.othersKnown = false;
	s.gen++;			// what is still on its way for this session is dropped
	s.dirty = true;
}

// host: the session off the list; guest: the request withdrawn
void lobby_delete() {
	npSession& s = M().s;
	if (s.sid.empty() || s.token.empty()) return;
	std::string url;
	if (s.role == NP_ROLE_HOST) {
		url = s.server + "/v1/sessions/" + s.sid;
	} else if (s.role == NP_ROLE_GUEST && s.state != NP_UP && s.state != NP_CONNECTING && !s.joinId.empty()) {
		url = s.server + "/v1/joins/" + s.joinId;
	} else {
		return;
	}
	// not lobby_async: the session's cancel is set next, and this one goes out anyway
	const std::string token = s.token;
	M().caller.post([url, token]() {
		QJsonObject r;
		std::string why;
		lobby_call("DELETE", url, nullptr, token, 3, &M().exiting, &r, &why);
	});
}

void patch(const QJsonObject& body) {
	npSession& s = M().s;
	if (s.role != NP_ROLE_HOST || s.sid.empty()) return;
	lobby_async("PATCH", "/v1/sessions/" + s.sid, body, nullptr);
}

void patch_players() {
	int up = 1;
	for (auto& p : M().s.peers) if (p->up) up++;
	patch(QJsonObject{{"players", up}});
}

void host_poll(unsigned gen, std::string server, std::string sid, std::string token, std::shared_ptr<std::atomic<bool>> cancel);

void begin(int role) {
	npSession& s = M().s;
	if (s.role != NP_ROLE_OFF) end_session(std::string());
	s.gen++;
	s.attempt++;
	s.lastId = 0;
	s.role = role;
	s.state = NP_STARTING;
	s.why.clear();
	s.sid.clear();
	s.token.clear();
	s.joinId.clear();
	s.knockSet = false;
	s.knockLine.clear();
	s.unlisted = false;
	s.ice = npIce();
	s.cancel = std::make_shared<std::atomic<bool>>(false);
	s.dirty = true;
}

// host: the session on the lobby's list; again: the lobby lost it, guests may be linked
void host_announce(bool again) {
	npSession& s = M().s;
	const unsigned gen = s.gen;
	const std::string password = s.hc.password;
	int players = 1;
	for (auto& p : s.peers) if (p->up) players++;
	const npHostConf& c = s.hc;
	const QJsonObject b{
		{"name", QString::fromStdString(c.session)}, {"host", QString::fromStdString(c.name)},
		{"machine", QString::fromStdString(c.machine)}, {"app", QString::fromStdString(c.app)},
		{"players", players}, {"maxPlayers", c.maxPlayers}, {"password", !c.password.empty()}, {"open", c.open},
	};
	lobby_async("POST", "/v1/sessions", b, [gen, password, again](int code, const QJsonObject& r, const std::string& why) {
		if (code != 201) {
			post_for(gen, [why, again]() {
				npSession& s = M().s;
				// the first lobby did not take it: the second, once, before any guest
				if (!again && !s.hc.fallback.empty() && (s.server != s.hc.fallback)) {
					note("The server did not take the session (" + why + "). Trying the second one");
					s.server = s.hc.fallback;
					host_announce(false);
					return;
				}
				bool linked = false;
				for (auto& p : M().s.peers) linked |= p->up;
				// the guests in keep their links; only new ones cannot find the session
				if (again && linked) {
					M().s.unlisted = true;
					note("The session is no longer listed (" + why + "). It ends when the last guest leaves");
				} else {
					end_session(why);
				}
			});
			return;
		}
		const std::string sid = str(r, "id");
		const std::string token = str(r, "token");
		const npIce ice = parse_ice(r.value("ice").toObject());
		const npKey key = password_key(password, sid);
		post_for(gen, [sid, token, ice, key]() {
			npSession& s = M().s;
			s.sid = sid;
			s.token = token;
			s.ice = ice;
			s.psk = key;
			s.state = NP_LISTED;
			s.dirty = true;
			// the host's half of the knocks; a lobby that does not keep it leaves them unchecked
			s.knockSet = np_random(s.knockSecret.data(), s.knockSecret.size());
			if (s.knockSet) patch(QJsonObject{{"knock", QString::fromStdString(knock_hello(key, s.knockSecret.data()))}});
			xlog(XLG_NET, XLL_INFO, "netplay: hosting %s, STUN %s:%d, %d relay address(es)%s%s", sid.c_str(),
				ice.stunHost.c_str(), ice.stunPort, (int)s.ice.turn.size(), s.ice.relayWhy.empty() ? "" : ": ", s.ice.relayWhy.c_str());
			M().poller.post([g = s.gen, server = s.server, sid, token, cancel = s.cancel]() {
				host_poll(g, server, sid, token, cancel);
			});
		});
	});
}

// a pause a cancel cuts short
void nap(const std::atomic<bool>* stop, int ms) {
	for (int t = 0; t < ms && !*stop && !M().exiting; t += 100) std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

// the poller's thread: the host's long poll, for as long as the session lives
void host_poll(unsigned gen, std::string server, std::string sid, std::string token, std::shared_ptr<std::atomic<bool>> cancel) {
	int after = 0;
	bool unreachable = false;
	while (!*cancel && !M().exiting) {
		QJsonObject r;
		std::string why;
		const int code = lobby_call("GET", server + "/v1/sessions/" + sid + "/wait?after=" + std::to_string(after), nullptr, token, 60, cancel.get(), &r, &why);
		if (*cancel) return;
		if (code == 200) {
			if (unreachable) {
				unreachable = false;
				post_for(gen, []() {note("The server is back");});
			}
			for (const QJsonValue& v : r.value("events").toArray()) {
				const QJsonObject e = v.toObject();
				after = std::max(after, e.value("seq").toInt());
				const std::string type = str(e, "type");
				const std::string join = str(e, "join");
				const std::string name = str(e, "name");
				const std::string app = str(e, "app");
				const std::string desc = str(e, "desc");
				post_for(gen, [type, join, name, app, desc]() {
					npSession& s = M().s;
					if (type == "join") {
						for (auto& q : s.requests) if (q.info.join == join) return;
						// a wrong password is turned away here, the host never asked
						std::string d = desc;
						if (knock_check(d, s.psk, s.knockSet ? s.knockSecret.data() : nullptr, join) == 0) {
							send_answer(join, false, "password", 0);
							note(name + " was turned away: " NP_WHY_PASSWORD, "Player " + name + ": wrong password");
							return;
						}
						npRequest q;
						q.info.join = join;
						q.info.name = name;
						q.info.app = app;
						q.desc = d;
						s.requests.push_back(q);
						note(name + " asks to join");
					} else if (type == "cancel") {
						for (size_t i = 0; i < s.requests.size(); i++) {
							if (s.requests[i].info.join == join) {
								note(s.requests[i].info.name + " gave up waiting");
								s.requests.erase(s.requests.begin() + i);
								break;
							}
						}
					}
					s.dirty = true;
				});
			}
		} else if (code == 404) {
			// the server lost the list (a restart): announced again, under a new id
			post_for(gen, []() {
				npSession& s = M().s;
				note("The server lost the session. Announcing it again");
				// the requests were for the old id: those guests have to ask again
				if (!s.requests.empty()) note("Waiting guests have to ask again");
				s.requests.clear();
				s.sid.clear();
				s.token.clear();
				host_announce(true);
			});
			return;
		} else {
			if (!unreachable) {
				unreachable = true;
				post_for(gen, [why]() {note("The server does not answer: " + why);});
			}
			nap(cancel.get(), 3000);
		}
	}
}

// the poller's thread: the guest's long poll for the host's answer
void guest_poll(unsigned gen, std::string server, std::string join, std::string token, std::shared_ptr<std::atomic<bool>> cancel) {
	int fails = 0;
	while (!*cancel && !M().exiting) {
		QJsonObject r;
		std::string why;
		const int code = lobby_call("GET", server + "/v1/joins/" + join, nullptr, token, 60, cancel.get(), &r, &why);
		if (*cancel) return;
		if (code == 200) {
			fails = 0;
			const std::string state = str(r, "state");
			if (state == "waiting") continue;
			const std::string desc = str(r, "desc");
			const std::string reason = str(r, "reason");
			post_for(gen, [state, desc, reason]() {
				npSession& s = M().s;
				if (state != "accepted") {
					std::string why = "The host refused";
					if (reason == "timeout") why = "The host did not answer";
					else if (reason == "gone") why = "The session is gone";
					else if (reason == "full") why = "The session is full";
					else if (reason == "password") why = NP_WHY_PASSWORD;
					else if (reason == "no relay") why = "The host could not use the relay";
					else if (reason == "late") why = "The request timed out";
					else if (reason == "busy") why = "The host has too many guests waiting";
					end_session(why);
					return;
				}
				npPeer* p = find_peer(NP_HOST_ID);
				if (!p) return;
				std::string d = desc;
				if (s.relayOnly) {
					bool any;
					d = relay_only(desc, &any);
					if (!any) {
						end_session("Relay only, but the host has no relay address");
						return;
					}
				}
				p->answered = true;
				p->created = now_us();		// the time to connect counts from here
				juice_set_remote_description(p->agent, d.c_str());
				s.state = NP_CONNECTING;
				s.dirty = true;
			});
			return;
		}
		if (code == 404) {
			post_for(gen, []() {end_session("The session is gone");});
			return;
		}
		if (++fails >= 5) {
			post_for(gen, [why]() {end_session(why);});
			return;
		}
		nap(cancel.get(), 2000);
	}
}

// when each link up last heard its peer, for np_link_quiet_ms on other threads
static void publish_heard() {
	npModule& m = M();
	std::vector<std::pair<int, int64_t>> h;
	for (auto& p : m.s.peers)
		if (p->up) h.push_back({p->id, p->chan.lastHeard()});
	std::lock_guard<std::mutex> grd(m.lock);
	m.heard.swap(h);
}

// every few milliseconds on the loop
void tick() {
	npModule& m = M();
	npSession& s = m.s;
	if (s.role == NP_ROLE_OFF) {
		if (!m.heard.empty()) {		// only this thread writes it
			std::lock_guard<std::mutex> grd(m.lock);
			m.heard.clear();
		}
		return;
	}
	if (!testHeld.empty()) send_held();
	const int64_t t = now_us();
	std::vector<std::pair<int, std::string>> ends;
	std::vector<std::pair<int, std::string>> ready;		// descriptions to send
	for (auto& p : s.peers) {
		// before libjuice's gathering done, which waits out every server (24 s for one out of reach)
		if (!p->gathered && p->agent) {
			const int64_t since = t - p->gatherAt;
			if (since >= 500000) {
				char sdp[JUICE_MAX_SDP_STRING_LEN];
				if (juice_get_local_description(p->agent, sdp, sizeof(sdp)) == 0) {
					const std::string d(sdp);
					const bool relay = has_candidate(d, "relay");
					const bool enough = relay || (s.ice.turn.empty() && has_candidate(d, "srflx"));
					const bool late = (since >= 5000000) && !s.relayOnly && has_candidate(d, "host");
					if (enough || late) {
						xlog(XLG_NET, XLL_DEBUG, "netplay: link %d sends its description after %d ms, gathering goes on",
							p->id, (int)(since / 1000));
						ready.push_back({p->id, d});
					}
				}
			}
		}
		if (p->connected && !p->confirmed) {
			// hellos until a sealed packet comes back
			if (t - p->helloAt >= 200000) {
				p->helloAt = t;
				uint8_t h[NP_HELLO_SIZE];
				p->crypt.hello(h);
				juice_send(p->agent, (const char*)h, sizeof(h));
				if (p->crypt.ready()) {
					const uint8_t ready = NP_PT_READY;
					send_sealed(p.get(), &ready, 1);
				}
			}
			// its packets come and do not open: the keys differ, and only the password can
			if (p->bad >= 5) {
				ends.push_back({p->id, NP_WHY_PASSWORD});
			} else if (t - p->connectedAt > 10000000) {
				// a few that did not open, then quiet: the other side saw it first and left
				ends.push_back({p->id, p->bad ? NP_WHY_PASSWORD : "The other side does not answer"});
			}
		} else if (!p->connected && p->gathered && (s.role == NP_ROLE_HOST || p->answered)) {
			if (t - p->created > 45000000) ends.push_back({p->id, "Connection timed out"});
		}
		if (p->up) {
			p->chan.tick(t);
			if (t - p->chan.lastHeard() > NP_LINK_TIMEOUT_MS * 1000LL) {
				xlog(XLG_NET, XLL_WARN, "netplay: link %i not heard from for %i s", p->id, NP_LINK_TIMEOUT_MS / 1000);
				ends.push_back({p->id, NP_WHY_SILENT});
			}
			if (p->chan.pingMs() != p->pingShown) {
				p->pingShown = p->chan.pingMs();
				s.dirty = true;
			}
			// a big message's progress: republished 4/s while over NP_BACKLOG, once as it drops below
			const size_t q = p->chan.queued();
			const int64_t at = now_us();
			if ((q != p->queuedShown) && ((q >= NP_BACKLOG) || (p->queuedShown >= NP_BACKLOG)) && (at - p->queuedAt >= 250000)) {
				p->queuedShown = q;
				p->queuedAt = at;
				s.dirty = true;
			}
		}
	}
	// out of the loop over the links: either may end one
	for (auto& r : ready) {
		npPeer* p = find_peer(r.first);
		if (p && !p->gathered) desc_ready(p, r.second);
	}
	for (auto& e : ends) end_peer(e.first, e.second, nullptr, (e.second == NP_WHY_SILENT) ? NP_GONE_LOST : NP_GONE_DROPPED);
	publish_heard();
}

void juice_log(juice_log_level_t level, const char* message) {
	// INFO at most: one comes for every packet not sent, which would fill the console over the picture
	const int lev = (level >= JUICE_LOG_LEVEL_WARN) ? XLL_INFO : (level == JUICE_LOG_LEVEL_INFO) ? XLL_DEBUG : XLL_TRACE;
	const char* kind = (level >= JUICE_LOG_LEVEL_ERROR) ? " error" : (level == JUICE_LOG_LEVEL_WARN) ? " warning" : "";
	// libjuice's own text: a relay's 403 for one peer address (a guest's local one) drops only that pair
	const bool perm403 = (level == JUICE_LOG_LEVEL_WARN) && strstr(message, "CreatePermission error response, code=403");
	xlog(XLG_NET, perm403 ? XLL_DEBUG : lev, "libjuice%s: %s", kind, message);
}

void setup_once() {
	static std::once_flag once;
	std::call_once(once, []() {
		juice_set_log_handler(juice_log);
		juice_set_log_level(JUICE_LOG_LEVEL_INFO);
	});
}

}	// namespace

// ------------------------------------------------------------ the calls

void np_host(const npHostConf& conf) {
	setup_once();
	post([conf]() {
		npSession& s = M().s;
		begin(NP_ROLE_HOST);
		s.hc = conf;
		s.server = conf.server;
		s.relayOnly = conf.relayOnly;
		host_announce(false);
	});
}

static std::mutex lastJoinMx;
static npJoinConf lastJoin;		// the password too: memory only
static bool lastJoinSet = false;

bool np_join_last(npJoinConf* conf) {
	std::lock_guard<std::mutex> grd(lastJoinMx);
	if (lastJoinSet && conf) *conf = lastJoin;
	return lastJoinSet;
}

void np_join(const npJoinConf& conf) {
	setup_once();
	{
		std::lock_guard<std::mutex> grd(lastJoinMx);
		lastJoin = conf;
		lastJoinSet = true;
	}
	post([conf]() {
		npSession& s = M().s;
		begin(NP_ROLE_GUEST);
		s.hc = npHostConf();
		s.server = conf.server;
		s.relayOnly = conf.relayOnly;
		s.sid = conf.session;
		const unsigned gen = s.gen;
		const QJsonObject b{{"name", QString::fromStdString(conf.name)}, {"app", QString::fromStdString(conf.app)}};
		lobby_async("POST", "/v1/sessions/" + conf.session + "/join", b, [gen, conf](int code, const QJsonObject& r, const std::string& why) {
			if (code != 201) {
				post_for(gen, [why]() {end_session(why);});
				return;
			}
			const std::string join = str(r, "join");
			const std::string token = str(r, "token");
			const npIce ice = parse_ice(r.value("ice").toObject());
			const npKey key = password_key(conf.password, conf.session);
			// the host's half of the knock, when the lobby carries one
			const std::string knock = knock_line(key, str(r, "knock"), join);
			post_for(gen, [join, token, ice, key, knock]() {
				npSession& s = M().s;
				s.joinId = join;
				s.token = token;
				s.knockLine = knock;
				s.ice = ice;
				s.psk = key;
				npPeer* p = make_peer(NP_HOST_ID, "Host");
				if (!p || juice_gather_candidates(p->agent) < 0) {
					end_session("Could not start a connection");
					return;
				}
				M().poller.post([g = s.gen, server = s.server, join, token, cancel = s.cancel]() {
					guest_poll(g, server, join, token, cancel);
				});
				s.dirty = true;
			});
		});
	});
}

void np_answer(const std::string& join, bool accept) {
	post([join, accept]() {
		npSession& s = M().s;
		if (s.role != NP_ROLE_HOST) return;
		npRequest q;
		bool found = false;
		for (size_t i = 0; i < s.requests.size(); i++) {
			if (s.requests[i].info.join == join) {
				q = s.requests[i];
				s.requests.erase(s.requests.begin() + i);
				found = true;
				break;
			}
		}
		if (!found) return;
		s.dirty = true;
		// every link counts, the ones still connecting too, and the host itself
		const bool full = (s.peers.size() + 1 >= (size_t)s.hc.maxPlayers) || (s.peers.size() >= NP_MAX_PEERS);
		if (!accept || full) {
			send_answer(join, false, accept ? "full" : "refused", 0);
			if (accept) note(q.info.name + " was turned away. The session is full");
			return;
		}
		std::string d = q.desc;
		if (s.relayOnly) {
			// only the guest's relay addresses: a check from here to its own would show
			// it this side's address
			bool any;
			d = relay_only(q.desc, &any);
		}
		// the next id free after the last given, never one just gone (its leave may not be
		// seen yet): PEERS carries an id in a byte, and 0 is the host
		int id = s.lastId;
		do id = id % 254 + 1; while (find_peer(id));
		s.lastId = id;
		npPeer* p = make_peer(id, q.info.name);
		if (!p) {
			send_answer(join, false, "refused", 0);
			note("Could not start a connection");
			return;
		}
		p->join = join;
		p->app = q.info.app;
		if (juice_set_remote_description(p->agent, d.c_str()) < 0 || juice_gather_candidates(p->agent) < 0) {
			send_answer(join, false, "refused", 0);
			end_peer(id, "their request was broken", nullptr);
		}
	});
}

void np_set_open(bool open) {
	post([open]() {
		npSession& s = M().s;
		if (s.role != NP_ROLE_HOST) return;
		s.hc.open = open;
		s.dirty = true;
		patch(QJsonObject{{"open", open}});
	});
}

void np_drop(int peer, const std::string& why, bool lost) {
	post([peer, why, lost]() {
		if (M().s.role == NP_ROLE_HOST) end_peer(peer, why, lost ? "lost" : "dropped", lost ? NP_GONE_LOST : NP_GONE_DROPPED);
	});
}

void np_leave(const std::string& why) {
	post([why]() {end_session(why, why.empty() ? NP_GONE_LEFT : NP_GONE_LOST);});
}

void np_close() {
	npModule& m = M();
	bool running;
	{
		std::lock_guard<std::mutex> grd(m.lock);
		running = m.loop.joinable();
	}
	if (running) {
		post([]() {end_session(std::string());});
		{
			std::lock_guard<std::mutex> grd(m.lock);
			m.quit = true;
			m.cv.notify_one();
		}
		m.loop.join();
		// the session's DELETE gets a moment to go out, no more
		m.caller.drain(2000);
	}
	m.exiting = true;
	m.poller.stop();
	m.caller.stop();
}

npStatus np_status() {
	npModule& m = M();
	std::lock_guard<std::mutex> grd(m.lock);
	return m.status;
}

int np_link_quiet_ms(int peer) {
	npModule& m = M();
	std::lock_guard<std::mutex> grd(m.lock);
	for (auto& h : m.heard)
		if (h.first == peer) return (int)std::max<int64_t>(0, (now_us() - h.second) / 1000);
	return -1;
}

void np_on_change(std::function<void()> fn) {
	npModule& m = M();
	std::lock_guard<std::mutex> grd(m.lock);
	m.onChange = fn;
}

void np_list(const std::string& server,
		std::function<void(bool, const std::vector<npSessionInfo>&, const std::string&)> reply) {
	M().caller.post([server, reply]() {
		QJsonObject r;
		std::string why;
		std::vector<npSessionInfo> list;
		const int code = lobby_call("GET", server + "/v1/sessions", nullptr, "", 20, &M().exiting, &r, &why);
		if (code != 200) {
			reply(false, list, why);
			return;
		}
		for (const QJsonValue& v : r.value("sessions").toArray()) {
			const QJsonObject o = v.toObject();
			npSessionInfo i;
			i.id = str(o, "id");
			i.name = str(o, "name");
			i.host = str(o, "host");
			i.machine = str(o, "machine");
			i.app = str(o, "app");
			i.players = o.value("players").toInt();
			i.maxPlayers = o.value("maxPlayers").toInt();
			i.password = o.value("password").toBool();
			list.push_back(i);
		}
		reply(true, list, std::string());
	});
}

bool np_send(int peer, int chan, const void* data, size_t size, bool reliable) {
	if (chan <= 0 || chan > 255) return false;
	if (reliable ? (size > NP_MAX_MESSAGE) : (size > NP_FRAG)) return false;
	std::vector<uint8_t> msg((const uint8_t*)data, (const uint8_t*)data + size);
	post([peer, chan, msg = std::move(msg), reliable]() {
		for (auto& p : M().s.peers) {
			if (!p->up || (peer >= 0 && p->id != peer)) continue;
			if (reliable) {
				p->chan.send(chan, msg.data(), msg.size());
			} else {
				p->chan.datagram(chan, msg.data(), msg.size());
			}
		}
	});
	return true;
}

void np_on_receive(std::function<void(int, int, const uint8_t*, size_t)> fn) {
	npModule& m = M();
	std::lock_guard<std::mutex> grd(m.lock);
	m.onReceive = fn;
}

void np_test_loss(int percent) {
	testLoss = percent;
}

void np_test_delay(int ms, int jitter) {
	testDelayMs = ms;
	testJitterMs = jitter;
}

void np_test_bind(const char* addr) {
	testBind = addr ? addr : "";
}

void np_test_rate(int kb, int queueMs) {
	testRateKB = std::max(0, kb);
	testQueueMs = (queueMs > 0) ? queueMs : 100;
}

int np_test_delay_ms() {
	return testDelayMs;
}

void np_test_cut(int s) {
	testCutS = s;
}
