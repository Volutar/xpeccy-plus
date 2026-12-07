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
	return std::min<int64_t>(2000000, std::max<int64_t>(30000, srtt + 4 * rttvar));
}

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
	uint8_t pkt[13];
	pkt[0] = NP_PT_ACK;
	put32(pkt + 1, expect);
	uint64_t bits = 0;
	for (const auto& e : early) {
		uint32_t d = e.first - expect - 1;
		if (d < 64) bits |= 1ULL << d;
	}
	put64(pkt + 5, bits);
	out(pkt, sizeof(pkt));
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
	const int64_t limit = rto();
	for (auto& f : flight) {
		if (!f.acked && (nowUs - f.sent >= limit)) {
			sendFrag(f, nowUs);
			resent++;
		}
	}
	while ((flight.size() < NP_WINDOW) && !pending.empty()) {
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
	}
	if (ackDue) sendAck();
}

bool npChan::gotData(const uint8_t* p, size_t n) {
	if (n < 5) return false;
	const uint32_t seq = get32(p);
	const int32_t d = (int32_t)(seq - expect);
	ackDue = true;
	if (d < 0 || d >= NP_WINDOW) return true;	// had it already, or past the window: the ack says where we are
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
	if (n < 12) return;
	const uint32_t next = get32(p);
	const uint64_t bits = get64(p + 4);
	while (!flight.empty() && seq_before(flight.front().seq, next)) flight.pop_front();
	if (flight.empty()) return;
	const uint32_t base = flight.front().seq;
	size_t top = 0;		// past the newest fragment the other side holds
	for (int i = 0; i < 64; i++) {
		if (!(bits & (1ULL << i))) continue;
		const uint32_t at = next + 1 + i - base;
		if (at < flight.size()) {
			flight[at].acked = true;
			top = std::max<size_t>(top, at + 1);
		}
	}
	// a gap behind fragments that did arrive: lost, most likely - again now, not at the timeout
	const int64_t quick = (srtt < 0) ? 100000 : srtt + 2 * rttvar + 10000;
	for (size_t i = 0; i < top; i++) {
		frag& f = flight[i];
		if (!f.acked && (nowUs - f.sent >= quick)) {
			sendFrag(f, nowUs);
			resent++;
		}
	}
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
				if (srtt < 0) {
					srtt = sample;
					rttvar = sample / 2;
				} else {
					rttvar = (3 * rttvar + std::abs(srtt - sample)) / 4;
					srtt = (7 * srtt + sample) / 8;
				}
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
