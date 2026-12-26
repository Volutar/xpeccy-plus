// Netplay's messages over one link (netplay_chan.h)

#include "netplay_chan.h"

#include <algorithm>
#include <bitset>
#include <cstdlib>
#include <cstring>

enum {FRAG_FIRST = 1, FRAG_LAST = 2};

static void put32(uint8_t* p, uint32_t v) {
	for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static void put64(uint8_t* p, uint64_t v) {
	for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t get32(const uint8_t* p) {
	uint32_t v = 0;
	for (int i = 0; i < 4; i++) v |= (uint32_t)p[i] << (8 * i);
	return v;
}

static uint64_t get64(const uint8_t* p) {
	uint64_t v = 0;
	for (int i = 0; i < 8; i++) v |= (uint64_t)p[i] << (8 * i);
	return v;
}

// a before b, sequence numbers wrapping
static bool seq_before(uint32_t a, uint32_t b) {
	return (int32_t)(a - b) < 0;
}

npChan::npChan() {
	for (int64_t& b : baseMin) b = -1;
	for (int64_t& r : recent) r = -1;
}

bool npChan::send(int chan, const uint8_t* data, size_t size) {
	if (size > NP_MAX_MESSAGE) return false;
	std::vector<uint8_t> msg(size + 1);
	msg[0] = (uint8_t)chan;
	if (size) memcpy(msg.data() + 1, data, size);
	pending.push_back(std::move(msg));
	return true;
}

bool npChan::datagram(int chan, const uint8_t* data, size_t size) {
	if (size > NP_FRAG + 5) return false;
	uint8_t pkt[NP_FRAG + 8];
	pkt[0] = NP_PT_DGRAM;
	pkt[1] = (uint8_t)chan;
	if (size) memcpy(pkt + 2, data, size);
	out(pkt, size + 2);
	return true;
}

void npChan::sendBye(const std::string& reason) {
	std::vector<uint8_t> pkt(1 + std::min<size_t>(reason.size(), 64));
	pkt[0] = NP_PT_BYE;
	memcpy(pkt.data() + 1, reason.data(), pkt.size() - 1);
	out(pkt.data(), pkt.size());
}

size_t npChan::queued() const {
	size_t n = 0;
	for (const auto& m : pending) n += m.size();
	n -= pendingAt;
	for (const auto& f : flight) if (!f.acked) n += f.data.size();
	return n;
}

int64_t npChan::rto() const {
	if (srtt < 0) return 300000;
	// the acks' round trips hardly spread: a margin of 50 ms at least, or the ticks and the pacing
	// alone would time fragments out that are on their way
	return std::min<int64_t>(2000000, srtt + std::max<int64_t>(50000, 4 * rttvar));
}

// ------------------------------------------------------------ the window

// the round trip's average and spread, for the timeouts: the pongs' and the acks'
void npChan::smooth(int64_t rtt) {
	if (srtt < 0) {
		srtt = rtt;
		rttvar = rtt / 2;
	} else {
		rttvar = (3 * rttvar + std::abs(srtt - rtt)) / 4;
		srtt = (7 * srtt + rtt) / 8;
	}
}

// a round trip measured (a pong, or a fragment's first send to its ack): the path's own delay
// is the least of the last NP_BASE_SPANS spans
void npChan::sample(int64_t rtt, int64_t nowUs) {
	if (baseAt < 0) baseAt = nowUs;
	const int64_t spans = (nowUs - baseAt) / NP_BASE_SPAN_US;
	if (spans > 0) {
		const int k = (int)std::min<int64_t>(spans, NP_BASE_SPANS);
		for (int i = NP_BASE_SPANS - 1; i >= 0; i--) baseMin[i] = (i >= k) ? baseMin[i - k] : -1;
		baseAt += spans * NP_BASE_SPAN_US;
	}
	if ((baseMin[0] < 0) || (rtt < baseMin[0])) baseMin[0] = rtt;
}

int64_t npChan::baseDelay() const {
	int64_t b = -1;
	for (int64_t x : baseMin)
		if ((x >= 0) && ((b < 0) || (x < b))) b = x;
	return b;
}

// the round trip now: the least of the last few acks', so one late ack is no queue
int64_t npChan::nowDelay() const {
	int64_t d = -1;
	for (int64_t x : recent)
		if ((x >= 0) && ((d < 0) || (x < d))) d = x;
	return d;
}

// for the pacing
int64_t npChan::roundTrip() const {
	int64_t d = nowDelay();
	if (d < 0) d = srtt;
	if (d < 0) d = 100000;
	return std::max<int64_t>(d, 1000);
}

// acked fragments taken off the window: it grows while the queue on the path is under the
// target, shrinks past it - at most by an eighth a round trip up, a half down
void npChan::grow(int acked) {
	const int64_t base = baseDelay();
	const int64_t now = nowDelay();
	if ((base < 0) || (now < 0) || (acked <= 0)) return;
	if (pending.empty()) return;		// nothing waits on the window: it is not what limits
	const int64_t queue = now - base;
	if (fastStart) {
		if (queue < NP_TARGET_US / 4) {
			cwnd += acked / 2.0;		// half again a round trip: what it says comes a round trip late
		} else {
			fastStart = false;
		}
	}
	if (!fastStart) {
		double off = (double)(NP_TARGET_US - queue) / NP_TARGET_US;
		off = std::max(-4.0, std::min(1.0, off));
		cwnd += off * acked / 8.0;
	}
	cwnd = std::max<double>(NP_CWND_MIN, std::min<double>(NP_RWIN, cwnd));
}

// a fragment lost: the window shrinks, once a round trip at most. A loss now and then with the
// queue on the path short is the line's own, not a queue spilling over: the window stays
void npChan::cut(int64_t nowUs, bool timeout) {
	const int64_t base = baseDelay();
	const int64_t now = nowDelay();
	const bool queue = (base >= 0) && (now >= 0) && (now - base >= NP_TARGET_US / 2);
	if (!timeout && !queue && (lossRate < NP_LOSS_LINE)) return;
	if (nowUs - cutAt < roundTrip()) return;
	cutAt = nowUs;
	fastStart = false;
	cwnd *= timeout ? 0.5 : (queue ? 0.6 : 0.7);
	cwnd = std::max<double>(NP_CWND_MIN, cwnd);
}

// ------------------------------------------------------------ sending

void npChan::sendFrag(frag& f, int64_t nowUs) {
	uint8_t pkt[NP_FRAG + 8];
	pkt[0] = NP_PT_DATA;
	put32(pkt + 1, f.seq);
	pkt[5] = f.flags;
	memcpy(pkt + 6, f.data.data(), f.data.size());
	out(pkt, f.data.size() + 6);
	f.sent = nowUs;
	sentFrags++;
}

void npChan::sendAck() {
	uint8_t pkt[5 + NP_RWIN / 8];
	pkt[0] = NP_PT_ACK;
	put32(pkt + 1, expect);
	memset(pkt + 5, 0, NP_RWIN / 8);
	size_t bytes = 0;
	for (const auto& e : early) {
		uint32_t d = e.first - expect - 1;
		if (d >= NP_RWIN) continue;
		pkt[5 + d / 8] |= (uint8_t)(1 << (d % 8));
		bytes = std::max<size_t>(bytes, d / 8 + 1);
	}
	// 8 at least: a build of protocol 3 reads 64 bits, so it still hears why it is refused
	out(pkt, 5 + std::max<size_t>(bytes, 8));
	ackDue = false;
}

int npChan::lossPct() const {
	// the pings of the last round trip and a ping more may still be on their way; the rest of
	// the 64 kept, NP_LOSS_PINGS at most
	const int skip = std::max<int>(NP_LOSS_SKIP, (srtt < 0) ? 0 : (int)(srtt / NP_PING_US) + 1);
	const int span = std::min(NP_LOSS_PINGS, 64 - skip);
	if ((span < 8) || (pingId < (uint32_t)(span + skip))) return -1;
	const uint64_t mask = ((1ULL << span) - 1) << skip;
	const int lost = span - (int)std::bitset<64>(pongs & mask).count();
	return (lost * 100 + span / 2) / span;
}

void npChan::tick(int64_t nowUs) {
	if (nowUs - pingAt >= NP_PING_US) {
		uint8_t pkt[13];
		pkt[0] = NP_PT_PING;
		put32(pkt + 1, ++pingId);
		pongs <<= 1;
		put64(pkt + 5, (uint64_t)nowUs);
		out(pkt, sizeof(pkt));
		pingAt = nowUs;
	}
	// the pacing: the window over a round trip, a little more, a few ticks' worth saved at most
	const int64_t rt = roundTrip();
	if (paceAt < 0) paceAt = nowUs;
	credit += cwnd * 1.25 * (double)(nowUs - paceAt) / (double)rt;
	credit = std::min(credit, std::max(4.0, cwnd * 8000.0 / (double)rt));
	paceAt = nowUs;
	// what timed out goes again oldest first, as the pacing lets it (the first always): a
	// stalled link's whole window does not leave in one burst
	const int64_t limit = std::min<int64_t>(2000000, rto() << backoff);
	bool late = false, twice = false;
	for (auto& f : flight) {
		if (!f.acked && (nowUs - f.sent >= limit)) {
			if (late && (credit < 1)) break;
			twice |= f.again;
			sendFrag(f, nowUs);
			f.again = true;
			resent++;
			credit -= 1;
			lossRate += (1 - lossRate) / 256;
			late = true;
		}
	}
	if (late) {
		cut(nowUs, true);
		// the timer doubles as a fragment sent again times out again, once a timeout: the ticks
		// a stalled window's resends are spread over do not each double it
		if (twice && (nowUs - backoffAt >= limit)) {
			backoff = std::min(backoff + 1, 4);
			backoffAt = nowUs;
		}
	}
	// the window counts what is on the way: the fragments past a gap the other side holds do not,
	// though they stay in the flight until the gap is filled - its span is the other's window
	while ((outstanding < (size_t)cwnd) && (flight.size() < NP_RWIN) && !pending.empty() && (credit >= 1)) {
		const std::vector<uint8_t>& msg = pending.front();
		const size_t len = std::min<size_t>(NP_FRAG, msg.size() - pendingAt);
		frag f;
		f.seq = nextSeq++;
		f.flags = (pendingAt == 0) ? FRAG_FIRST : 0;
		f.data.assign(msg.begin() + pendingAt, msg.begin() + pendingAt + len);
		pendingAt += len;
		if (pendingAt == msg.size()) {
			f.flags |= FRAG_LAST;
			pending.pop_front();
			pendingAt = 0;
		}
		flight.push_back(std::move(f));
		sendFrag(flight.back(), nowUs);
		outstanding++;
		credit -= 1;
	}
	if (ackDue) sendAck();
}

// ------------------------------------------------------------ receiving

bool npChan::gotData(const uint8_t* p, size_t n) {
	if (n < 5) return false;
	const uint32_t seq = get32(p);
	const int32_t d = (int32_t)(seq - expect);
	ackDue = true;
	if (d < 0 || d > NP_RWIN) return true;	// had it already, or past the window: the ack says where we are
	if (early.count(seq)) return true;
	frag f;
	f.seq = seq;
	f.flags = p[4];
	// a message's first fragment carries its channel at least
	if ((f.flags & FRAG_FIRST) && (n == 5)) return false;
	f.data.assign(p + 5, p + n);
	early[seq] = std::move(f);
	for (auto it = early.find(expect); it != early.end(); it = early.find(expect)) {
		frag& g = it->second;
		if (((g.flags & FRAG_FIRST) != 0) != assembling.empty()) return false;
		assembling.insert(assembling.end(), g.data.begin(), g.data.end());
		if (assembling.size() > NP_MAX_MESSAGE + 1) return false;
		const bool last = (g.flags & FRAG_LAST) != 0;
		early.erase(it);
		expect++;
		if (last) {
			if (deliver) deliver(assembling[0], assembling.data() + 1, assembling.size() - 1);
			assembling.clear();
		}
	}
	return true;
}

void npChan::gotAck(const uint8_t* p, size_t n, int64_t nowUs) {
	if (n < 4) return;
	const uint32_t next = get32(p);
	const uint8_t* bits = p + 4;
	const size_t bytes = std::min<size_t>(n - 4, NP_RWIN / 8);
	int acked = 0;
	int64_t least = -1;		// the least round trip of what this ack is the first to say
	auto took = [&](frag& f) {
		if (f.acked) return;
		f.acked = true;
		acked++;
		outstanding--;
		lossRate -= lossRate / 256;
		if (!f.again && ((least < 0) || (nowUs - f.sent < least))) least = nowUs - f.sent;
	};
	while (!flight.empty() && seq_before(flight.front().seq, next)) {
		took(flight.front());
		flight.pop_front();
	}
	size_t top = 0;		// past the newest fragment the other side holds
	if (!flight.empty()) {
		const uint32_t base = flight.front().seq;
		for (size_t j = 0; j < bytes; j++) {
			if (!bits[j]) continue;
			for (int b = 0; b < 8; b++) {
				if (!(bits[j] & (1 << b))) continue;
				const uint32_t at = next + 1 + (uint32_t)(j * 8 + b) - base;
				if (at < flight.size()) {
					took(flight[at]);
					top = std::max<size_t>(top, at + 1);
				}
			}
		}
	}
	if (least >= 0) {
		backoff = 0;		// the line moves again
		smooth(least);
		sample(least, nowUs);
		recent[recentAt] = least;
		recentAt = (recentAt + 1) % 4;
	}
	grow(acked);
	// a gap behind fragments that did arrive: lost, most likely - again now, not at the timeout
	const int64_t quick = (srtt < 0) ? 100000 : srtt + 2 * rttvar + 10000;
	bool lost = false;
	for (size_t i = 0; i < top; i++) {
		frag& f = flight[i];
		if (!f.acked && (nowUs - f.sent >= quick)) {
			sendFrag(f, nowUs);
			f.again = true;
			resent++;
			credit -= 1;
			lossRate += (1 - lossRate) / 256;
			lost = true;
		}
	}
	if (lost) cut(nowUs, false);
	while (!flight.empty() && flight.front().acked) flight.pop_front();
}

bool npChan::input(const uint8_t* pkt, size_t size, int64_t nowUs) {
	if (size < 1) return false;
	heard = nowUs;
	const uint8_t* p = pkt + 1;
	const size_t n = size - 1;
	switch (pkt[0]) {
		case NP_PT_PING:
			if (n == 12) {
				uint8_t back[13];
				memcpy(back, pkt, 13);
				back[0] = NP_PT_PONG;
				out(back, sizeof(back));
			}
			return true;
		case NP_PT_PONG:
			if (n == 12) {
				// the time is our own, sealed: any pong is a fair sample
				const int64_t sample = nowUs - (int64_t)get64(p + 4);
				if (sample < 0) return true;
				const uint32_t back = pingId - get32(p);
				if (back < 64) pongs |= 1ULL << back;
				smooth(sample);
				this->sample(sample, nowUs);
			}
			return true;
		case NP_PT_DGRAM:
			if (n >= 1 && deliver) deliver(p[0], p + 1, n - 1);
			return true;
		case NP_PT_DATA:
			return gotData(p, n);
		case NP_PT_ACK:
			gotAck(p, n, nowUs);
			return true;
		case NP_PT_BYE:
			if (bye) bye(std::string((const char*)p, n));
			return true;
		default:
			return true;		// READY, and kinds a later version may add
	}
}

bool np_peer_gone(long long silentNs, int quietMs) {
	if (silentNs < NP_SILENT_NS) return false;
	return (silentNs >= NP_BUSY_NS) || (quietMs < 0) || (quietMs >= NP_LINK_QUIET_MS);
}
