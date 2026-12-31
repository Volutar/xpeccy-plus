#include "npwire.h"

void npwPut::var(uint32_t v) {
	while (v >= 0x80) {
		b.push_back((uint8_t)(v | 0x80));
		v >>= 7;
	}
	b.push_back((uint8_t)v);
}

uint32_t npwGet::u32() {
	if (!have(4)) return 0;
	uint32_t v = p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
	p += 4;
	n -= 4;
	return v;
}

uint64_t npwGet::u64() {
	uint64_t lo = u32();
	return lo | ((uint64_t)u32() << 32);
}

uint32_t npwGet::var() {
	uint32_t v = 0;
	for (int sh = 0; sh < 35; sh += 7) {
		unsigned c = u8();
		if (bad) return 0;
		v |= (uint32_t)(c & 0x7f) << sh;
		if (!(c & 0x80)) return v;
	}
	bad = true;
	return 0;
}

std::string npwGet::str() {
	uint32_t k = var();
	const uint8_t* s = bytes(k);
	return s ? std::string((const char*)s, k) : std::string();
}

void npw_extras_put(npwPut& o, const std::vector<npwExtra>& list) {
	o.var((uint32_t)list.size());
	for (const npwExtra& e : list) {
		o.str(e.name);
		o.u8(e.must ? 1 : 0);
		o.var((uint32_t)e.data.size());
		o.bytes(e.data.data(), e.data.size());
	}
}

bool npw_extras_get(npwGet& g, std::vector<npwExtra>* list) {
	list->clear();
	const uint32_t count = g.var();
	if (g.bad || (count > NPW_EXTRAS_MAX)) return false;
	for (uint32_t i = 0; i < count; i++) {
		npwExtra e;
		e.name = g.str();
		e.must = g.u8() != 0;
		const uint32_t len = g.var();
		const uint8_t* p = g.bytes(len);
		if (!p) return false;
		e.data.assign(p, p + len);
		list->push_back(std::move(e));
	}
	return true;
}

std::string npw_extras_lack(const std::vector<npwExtra>& list) {
	for (const npwExtra& e : list) {
		if (!e.must) continue;		// this build knows none that has it
		std::string name;
		for (char c : e.name.substr(0, 40)) name += ((c >= 0x20) && (c < 0x7f)) ? c : '?';
		return name.empty() ? "?" : name;
	}
	return std::string();
}

void npwOut::add(int slot, uint32_t frame, const uint8_t* rec, size_t len) {
	q[slot & 3].push_back({slot & 3, frame, std::vector<uint8_t>(rec, rec + len)});
}

void npwOut::ack(int slot, uint32_t knownTo) {
	std::deque<npwRecord>& d = q[slot & 3];
	while (!d.empty() && (d.front().frame <= knownTo))
		d.pop_front();
}

void npwOut::clear() {
	for (auto& d : q)
		d.clear();
}

std::vector<uint8_t> npwOut::datagram(const npwInput& head) const {
	npwPut o;
	o.u8(NPW_INPUT);
	o.u32(head.frame);
	o.u32(head.sumFrame);
	o.u64(head.sum);
	o.u16((uint16_t)head.lead);
	o.u8(head.afford);
	o.u8((unsigned)head.acks.size());
	for (auto& a : head.acks) {
		o.u8(a.first);
		o.u32(a.second);
	}
	size_t runsAt = o.b.size();
	o.u8(0);
	unsigned runs = 0;
	for (int s = 0; s < NPW_SLOTS; s++) {
		const std::deque<npwRecord>& d = q[s];
		if (d.empty()) continue;
		// [slot][first][count] and the records that fit; a run's frames follow on
		if (o.b.size() + 6 + 2 > NPW_DGRAM) break;
		size_t countAt = o.b.size() + 5;
		o.u8(s);
		o.u32(d.front().frame);
		o.u8(0);
		unsigned count = 0;
		uint32_t next = d.front().frame;
		for (const npwRecord& r : d) {
			if ((r.frame != next) || (count == 255)) break;
			npwPut one;
			one.var((uint32_t)r.rec.size());
			if (o.b.size() + one.b.size() + r.rec.size() > NPW_DGRAM) break;
			o.bytes(one.b.data(), one.b.size());
			o.bytes(r.rec.data(), r.rec.size());
			count++;
			next++;
		}
		if (!count) {		// not even one fits: the run is taken back
			o.b.resize(countAt - 5);
			break;
		}
		o.b[countAt] = (uint8_t)count;
		runs++;
	}
	o.b[runsAt] = (uint8_t)runs;
	return o.b;
}

bool npw_input_read(const uint8_t* data, size_t size, npwInput* out) {
	npwGet g(data, size);
	*out = npwInput();
	if (g.u8() != NPW_INPUT) return false;
	out->frame = g.u32();
	out->sumFrame = g.u32();
	out->sum = g.u64();
	out->lead = (int16_t)(uint16_t)g.u16();
	out->afford = (uint8_t)g.u8();
	unsigned na = g.u8();
	for (unsigned i = 0; (i < na) && !g.bad; i++) {
		int s = g.u8();
		uint32_t k = g.u32();
		if (s >= NPW_SLOTS) return false;
		out->acks.push_back({s, k});
	}
	unsigned nr = g.u8();
	for (unsigned i = 0; (i < nr) && !g.bad; i++) {
		int s = g.u8();
		uint32_t f = g.u32();
		unsigned c = g.u8();
		if (s >= NPW_SLOTS) return false;
		for (unsigned j = 0; (j < c) && !g.bad; j++) {
			uint32_t len = g.var();
			const uint8_t* r = g.bytes(len);
			if (!r) break;
			out->recs.push_back({s, f + j, std::vector<uint8_t>(r, r + len)});
		}
	}
	return !g.bad && !g.n;
}
