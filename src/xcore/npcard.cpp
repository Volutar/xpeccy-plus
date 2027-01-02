#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <direct.h>
#include <sys/utime.h>
#else
#include <dirent.h>
#include <utime.h>
#endif
#include <sys/stat.h>
#include <sys/types.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <mutex>
#include <random>
#include <system_error>
#include <tuple>
#include <zlib.h>

#include "npcard.h"
#include "npwire.h"
#include "xthread.h"
#include "monocypher.h"

// NPW_CARD's two kinds
enum {NPC_HEAD = 0, NPC_DATA};

bool npcHash::operator==(const npcHash& o) const {
	return !memcmp(b, o.b, sizeof(b));
}

npcHash npc_hash(const uint8_t* data, size_t n) {
	npcHash h;
	crypto_blake2b(h.b, sizeof(h.b), data, n);
	return h;
}

uint32_t npc_part_sectors(uint32_t sectors, uint32_t part) {
	uint64_t first = (uint64_t)part * SDC_PART;
	if (first >= sectors) return 0;
	return (uint32_t)std::min<uint64_t>(SDC_PART, sectors - first);
}

static uint32_t npc_parts_of(uint32_t sectors) {
	return (uint32_t)(((uint64_t)sectors + SDC_PART - 1) / SDC_PART);
}

// STATE's card: [kind] and for NPC_CARD [serial 4][sectors 4][end 4][read only][n varint]{[part: the gap
// after the last, varint][hash 16]}, for NPC_BIG [non-empty parts varint, counted no further than
// past NPC_PARTS_MAX; 0: an image file over the limit]
void npc_put(npwPut& o, int kind, const npcManifest& m, uint32_t serial, uint32_t parts) {
	o.u8(kind);
	if (kind == NPC_BIG) o.var(parts);
	if (kind != NPC_CARD) return;
	o.u32(serial);
	o.u32(m.sectors);
	o.u32(m.end);
	o.u8(m.ro);
	o.var((uint32_t)m.parts.size());
	int64_t last = -1;
	for (const auto& p : m.parts) {
		o.var((uint32_t)(p.first - last - 1));
		o.bytes(p.second.b, sizeof(p.second.b));
		last = p.first;
	}
}

bool npc_get(npwGet& g, int* kind, npcManifest* m, uint32_t* serial, uint32_t* parts) {
	*kind = g.u8();
	m->sectors = 0;
	m->end = 0;
	m->ro = 0;
	m->parts.clear();
	*serial = 0;
	*parts = 0;
	if (*kind == NPC_BIG) *parts = g.var();
	if (*kind != NPC_CARD) return !g.bad && (*kind <= NPC_BIG);
	*serial = g.u32();
	m->sectors = g.u32();
	m->end = g.u32();
	m->ro = g.u8();
	uint32_t n = g.var();
	if (g.bad || !m->sectors || (m->sectors > NPC_SECTORS_MAX) || (m->end > m->sectors) || (m->ro > 1) || (n > NPC_PARTS_MAX)) return false;
	const uint32_t of = npc_parts_of(m->sectors);
	int64_t last = -1;
	for (uint32_t i = 0; i < n; i++) {
		int64_t at = last + 1 + (int64_t)g.var();
		const uint8_t* h = g.bytes(16);
		if (g.bad || !h || (at >= of)) return false;
		npcHash hh;
		memcpy(hh.b, h, sizeof(hh.b));
		m->parts.push_back({(uint32_t)at, hh});
		last = at;
	}
	return true;
}

void npc_head_put(npwPut& o, uint32_t serial, uint32_t parts, uint32_t bytes) {
	o.u8(NPW_CARD);
	o.u8(NPC_HEAD);
	o.u32(serial);
	o.var(parts);
	o.var(bytes);
}

void npc_part_put(npwPut& o, uint32_t serial, uint32_t part, const std::vector<uint8_t>& deflated) {
	o.u8(NPW_CARD);
	o.u8(NPC_DATA);
	o.u32(serial);
	o.var(part);
	o.bytes(deflated.data(), deflated.size());
}

// a part as the machine reads it: a sector that does not read, FF (as sdcRdSector has it); one
// of a folder's file that does not, zeros, as the host has it too from here on (vFat.guestsHold)
static void npc_read_part(SDCard* sdc, uint32_t part, uint8_t* buf) {
	const uint32_t n = npc_part_sectors(sdc->maxlba, part);
	if (sdc->file && !sdc->vfat && !sdc->mem) {
		// an image file in one read: whole sectors only, as sdcRdSector takes them
		size_t k = 0;
		if (!x_fseek(sdc->file, (long long)part * SDC_PART * 512, SEEK_SET)) k = fread(buf, 512, n, sdc->file);
		if (k < n) memset(buf + k * 512, 0xff, (size_t)(n - k) * 512);
		return;
	}
	for (uint32_t i = 0; i < n; i++) {
		uint32_t lba = part * SDC_PART + i;
		if (!sdc_read_lba(sdc, lba, buf + i * 512) && !(sdc->vfat && (lba < sdc->vfat->volume))) memset(buf + i * 512, 0xff, 512);
	}
}

// what a blank card of that end reads in the part: zeros before it, FF from it on
static bool npc_blank(const uint8_t* buf, uint32_t part, uint32_t n, uint32_t end) {
	for (uint32_t i = 0; i < n; i++) {
		const uint8_t want = (part * SDC_PART + i < end) ? 0x00 : 0xff;
		const uint8_t* s = buf + i * 512;
		if (s[0] != want) return false;
		if (memcmp(s, s + 1, 511)) return false;
	}
	return true;
}

// where the card stops reading: past a short image file's end sectors read as FF
static uint32_t npc_end(SDCard* sdc) {
	if (sdc->mem) return std::min(sdc->mem->end, sdc->maxlba);
	if (!sdc->file) return sdc->maxlba;
	x_fseek(sdc->file, 0, SEEK_END);
	long long size = x_ftell(sdc->file);
	if (size < 0) return 0;
	return (uint32_t)std::min<long long>(size >> 9, sdc->maxlba);
}

// --- host ---

// a host's part: read and current, to read (again), being read by the worker
enum {NPC_FRESH = 0, NPC_STALE, NPC_READING};

static struct {
	SDCard* sdc = nullptr;
	unsigned gen = 0;
	uint32_t sectors = 0;
	uint32_t end = 0;
	bool whole = false;		// every part read since the card came in
	uint32_t full = 0;		// fresh parts not blank: past NPC_PARTS_MAX the card goes as none
	std::vector<uint8_t> state;	// NPC_*
	std::vector<uint8_t> blank;	// reads as a blank card's
	std::vector<npcHash> hash;
	std::vector<npcPart> z;		// a fresh part deflated, once it was
} npcH;

// the guest's own card in memory, hashed as it reads
static struct {
	SDCard* sdc = nullptr;
	unsigned gen = 0;
	uint32_t end = 0;
	std::vector<uint8_t> stale;
	std::vector<npcHash> hash;
} npcG;

static void npc_host_stale(uint32_t part) {
	if ((npcH.state[part] == NPC_FRESH) && !npcH.blank[part]) npcH.full--;
	npcH.state[part] = NPC_STALE;
	npcH.z[part].reset();
}

// a part read: once the card holds more than a guest is sent, nothing deflated is kept
static void npc_host_fresh(uint32_t part, bool blank) {
	npcH.blank[part] = blank ? 1 : 0;
	npcH.state[part] = NPC_FRESH;
	if (blank) return;
	if (++npcH.full == NPC_PARTS_MAX + 1)
		for (auto& z : npcH.z) z.reset();
}

static void npc_written(SDCard* sdc, unsigned int lba) {
	const uint32_t n = lba / SDC_PART;
	if ((sdc == npcH.sdc) && (n < npcH.state.size())) npc_host_stale(n);
	if ((sdc == npcG.sdc) && (n < npcG.stale.size())) npcG.stale[n] = 1;
}

void npc_install() {
	sdc_written = npc_written;
}

void npc_host_forget() {
	npcH.sdc = nullptr;
	npcH.whole = false;
	npcH.full = 0;
	npcH.state.clear();
	npcH.blank.clear();
	npcH.hash.clear();
	npcH.z.clear();
}

// the cache made this card's: anew for another; the parts a moved end crossed read otherwise
static void npc_host_prepare(SDCard* sdc) {
	const uint32_t of = npc_parts_of(sdc->maxlba);
	if ((sdc != npcH.sdc) || (sdc->gen != npcH.gen) || (sdc->maxlba != npcH.sectors)) {
		npcH.sdc = sdc;
		npcH.gen = sdc->gen;
		npcH.sectors = sdc->maxlba;
		npcH.end = npc_end(sdc);
		npcH.whole = false;
		npcH.full = 0;
		npcH.state.assign(of, NPC_STALE);
		npcH.blank.assign(of, 1);
		npcH.hash.assign(of, npcHash{});
		npcH.z.assign(of, nullptr);
	}
	const uint32_t end = npc_end(sdc);
	if (end != npcH.end) {
		uint32_t a = std::min(end, npcH.end) / SDC_PART;
		uint32_t b = std::min<uint32_t>(of - 1, std::max(end, npcH.end) / SDC_PART);
		for (uint32_t i = a; i <= b; i++) npc_host_stale(i);
		npcH.end = end;
	}
}

bool npc_host_card(SDCard* sdc) {
	return sdc && sdc->image && (sdc->vfat || sdc->file || sdc->mem) && sdc->maxlba && (sdc->maxlba <= NPC_SECTORS_MAX);
}

bool npc_host_manifest(SDCard* sdc, npcManifest* m, uint32_t* parts) {
	m->sectors = 0;
	m->end = 0;
	m->ro = 0;
	m->parts.clear();
	*parts = 0;
	if (!npc_host_card(sdc)) return false;
	const uint32_t of = npc_parts_of(sdc->maxlba);
	npc_host_prepare(sdc);
	const uint32_t end = npcH.end;
	// over the limit already (the read ahead found it): none of the rest is read under the lock
	if (npcH.full > NPC_PARTS_MAX) {
		*parts = npcH.full;
		return false;
	}
	std::vector<uint8_t> buf(NPC_PART_BYTES);
	uint32_t count = 0;
	for (uint32_t i = 0; i < of; i++) {
		// one the worker is reading is read here too: its put finds it fresh and goes
		if (npcH.state[i] != NPC_FRESH) {
			const uint32_t n = npc_part_sectors(sdc->maxlba, i);
			npc_read_part(sdc, i, buf.data());
			const bool blank = npc_blank(buf.data(), i, n, end);
			if (!blank) npcH.hash[i] = npc_hash(buf.data(), (size_t)n * 512);
			npcH.z[i].reset();
			npc_host_fresh(i, blank);
		}
		if (npcH.blank[i]) continue;
		// past the limit the rest is not read: the count stops at the first over it
		if (++count > NPC_PARTS_MAX) {
			*parts = count;
			m->parts.clear();
			return false;
		}
		m->parts.push_back({i, npcH.hash[i]});
	}
	*parts = count;
	npcH.whole = true;
	if (sdc->vfat) sdc->vfat->guestsHold = 1;
	m->sectors = sdc->maxlba;
	m->end = end;
	m->ro = ((sdc->vfat && !sdc->vfat->writable) || (sdc->mem && sdc->mem->ro)) ? 1 : 0;
	return true;
}

static bool npc_deflate(const std::vector<uint8_t>& raw, std::vector<uint8_t>* out) {
	uLongf zlen = compressBound((uLong)raw.size());
	out->resize(zlen);
	if (compress2(out->data(), &zlen, raw.data(), (uLong)raw.size(), 1) != Z_OK) return false;
	out->resize(zlen);
	return true;
}

bool npc_host_parts(SDCard* sdc, const std::vector<uint32_t>& parts, std::vector<npcPart>* out) {
	out->assign(parts.size(), nullptr);
	// a fresh part's deflated bytes are those of the card now: read since it was last written
	const bool mine = (sdc == npcH.sdc) && (sdc->gen == npcH.gen) && (sdc->maxlba == npcH.sectors);
	std::vector<size_t> make;
	for (size_t k = 0; k < parts.size(); k++) {
		const uint32_t p = parts[k];
		if (mine && (p < npcH.z.size()) && (npcH.state[p] == NPC_FRESH) && npcH.z[p]) {
			(*out)[k] = npcH.z[p];
		} else {
			make.push_back(k);
		}
	}
	const size_t lanes = std::max(1u, std::min(8u, xStdThread::hardware_concurrency()));
	std::vector<std::vector<uint8_t>> raw(lanes), z(lanes);
	for (size_t at = 0; at < make.size(); at += lanes) {
		const size_t n = std::min(lanes, make.size() - at);
		for (size_t i = 0; i < n; i++) {
			const uint32_t s = npc_part_sectors(sdc->maxlba, parts[make[at + i]]);
			if (!s) return false;
			raw[i].resize((size_t)s * 512);
			npc_read_part(sdc, parts[make[at + i]], raw[i].data());
		}
		std::vector<xStdThread> th;
		std::vector<char> ok(n, 0);
		for (size_t i = 0; i < n; i++)
			th.emplace_back([&, i]() {ok[i] = npc_deflate(raw[i], &z[i]) ? 1 : 0;});
		for (auto& x : th) x.join();
		for (size_t i = 0; i < n; i++) {
			if (!ok[i]) return false;
			const uint32_t p = parts[make[at + i]];
			npcPart d = std::make_shared<const std::vector<uint8_t>>(std::move(z[i]));
			(*out)[make[at + i]] = d;
			if (mine && (p < npcH.z.size()) && (npcH.state[p] == NPC_FRESH)) npcH.z[p] = d;
		}
	}
	return true;
}

bool npc_warm_take(SDCard* sdc, npcWarm* w) {
	if (!npc_host_card(sdc)) return false;
	npc_host_prepare(sdc);
	if (npcH.full > NPC_PARTS_MAX) return false;		// more than a guest is sent: read no further
	bool reading = false;
	for (uint32_t i = 0; i < npcH.state.size(); i++) {
		if (npcH.state[i] == NPC_READING) reading = true;
		if (npcH.state[i] != NPC_STALE) continue;
		npcH.state[i] = NPC_READING;
		w->sdc = sdc;
		w->gen = sdc->gen;
		w->part = i;
		w->sectors = npc_part_sectors(sdc->maxlba, i);
		w->end = npcH.end;
		w->raw.resize((size_t)w->sectors * 512);
		npc_read_part(sdc, i, w->raw.data());
		w->z.reset();
		return true;
	}
	if (!reading) npcH.whole = true;
	return false;
}

void npc_warm_make(npcWarm* w) {
	w->blank = npc_blank(w->raw.data(), w->part, w->sectors, w->end);
	if (w->blank) return;
	w->hash = npc_hash(w->raw.data(), w->raw.size());
	std::vector<uint8_t> z;
	if (npc_deflate(w->raw, &z)) w->z = std::make_shared<const std::vector<uint8_t>>(std::move(z));
}

void npc_warm_put(npcWarm* w) {
	// another card by now: the cache was made anew for it and holds nothing of this
	if ((w->sdc != npcH.sdc) || (w->gen != npcH.gen) || (w->part >= npcH.state.size())) return;
	// written meanwhile (stale), or read at a STATE (fresh): what was made is not the card's
	if (npcH.state[w->part] != NPC_READING) return;
	if (w->end != npcH.end) {		// the end moved: it reads otherwise now
		npc_host_stale(w->part);
		return;
	}
	npcH.hash[w->part] = w->hash;
	npc_host_fresh(w->part, w->blank);
	if (npcH.full <= NPC_PARTS_MAX) npcH.z[w->part] = w->z;
}

bool npc_host_big(SDCard* sdc) {
	return sdc && (sdc == npcH.sdc) && (sdc->gen == npcH.gen) && (sdc->maxlba == npcH.sectors) && (npcH.full > NPC_PARTS_MAX);
}

bool npc_host_warm(SDCard* sdc) {
	return sdc && (sdc == npcH.sdc) && (sdc->gen == npcH.gen) && (sdc->maxlba == npcH.sectors) && (npcH.whole || (npcH.full > NPC_PARTS_MAX));
}

// --- guest ---

static struct {
	bool on = false;
	uint32_t serial = 0;
	int of = 0;			// parts the head said
	uint64_t total = 0;		// their deflated bytes, as the head said
	uint64_t got = 0;
	std::map<uint32_t, std::pair<uint8_t*, uint32_t>> parts;	// part: its bytes (NPC_PART_BYTES), inflated length
	std::map<uint32_t, std::vector<uint8_t>> partZ;		// ...as they came, for the cache on disk
	// parts of a try that lacked others, their hashes checked: the next one takes them
	std::map<uint32_t, std::pair<npcHash, uint8_t*>> kept;
} npcIn;

static void npc_guest_drop_parts() {
	for (auto& p : npcIn.parts) free(p.second.first);
	npcIn.parts.clear();
	npcIn.partZ.clear();
}

static void npc_cache_put(const npcHash& h, std::vector<uint8_t>&& z);

static void npc_guest_drop_kept() {
	for (auto& p : npcIn.kept) free(p.second.second);
	npcIn.kept.clear();
}

// a transfer that cannot go on: what came of it goes
static bool npc_guest_fail() {
	npc_guest_drop_parts();
	npcIn.on = false;
	return false;
}

// a part checked, for the next npc_guest_make: buf is npcIn's from here on
static void npc_keep(uint32_t part, const npcHash& h, uint8_t* buf) {
	auto k = npcIn.kept.find(part);
	if (k != npcIn.kept.end()) free(k->second.second);
	npcIn.kept[part] = {h, buf};
}

size_t npc_guest_kept() {
	return npcIn.kept.size();
}

void npc_guest_drop() {
	npc_guest_drop_parts();
	npc_guest_drop_kept();
	npcIn.on = false;
	npcIn.of = 0;
	npcIn.total = 0;
	npcIn.got = 0;
}

// [NPC_HEAD][serial 4][parts varint][deflated bytes varint]
static bool npc_guest_head(npwGet& g) {
	if (g.u8() != NPC_HEAD) return false;
	const uint32_t serial = g.u32();
	const uint32_t of = g.var();
	const uint32_t total = g.var();
	npc_guest_drop_parts();
	npcIn.on = false;
	npcIn.got = 0;
	if (g.bad || g.n || (of > NPC_PARTS_MAX)) return false;
	npcIn.on = true;
	npcIn.serial = serial;
	npcIn.of = (int)of;
	npcIn.total = total;
	return true;
}

// [NPC_DATA][serial 4][part varint][deflated]
static bool npc_guest_part(npwGet& g) {
	if (g.u8() != NPC_DATA) return false;
	const uint32_t serial = g.u32();
	const uint32_t part = g.var();
	if (g.bad || !npcIn.on || (serial != npcIn.serial)) return false;
	if ((part >= npc_parts_of(NPC_SECTORS_MAX)) || npcIn.parts.count(part) || ((int)npcIn.parts.size() >= npcIn.of))
		return npc_guest_fail();
	uint8_t* buf = (uint8_t*)calloc(1, NPC_PART_BYTES);
	if (!buf) return npc_guest_fail();
	uLongf len = NPC_PART_BYTES;
	if ((uncompress(buf, &len, g.p, (uLong)g.n) != Z_OK) || !len || (len % 512)) {
		free(buf);
		return npc_guest_fail();
	}
	npcIn.got += g.n;
	npcIn.parts[part] = {buf, (uint32_t)len};
	npcIn.partZ[part].assign(g.p, g.p + g.n);
	return true;
}

int npc_guest_in(npwGet& g) {
	if (!g.n) return 0;
	if (g.p[0] == NPC_HEAD) return npc_guest_head(g) ? 1 : 0;
	if (g.p[0] == NPC_DATA) return npc_guest_part(g) ? 2 : 0;
	return 0;
}

void npc_guest_progress(uint32_t* serial, uint64_t* got, uint64_t* total, int* parts, int* of) {
	*serial = npcIn.serial;
	*got = npcIn.got;
	*total = std::max(npcIn.total, npcIn.got);
	*parts = (int)npcIn.parts.size();
	*of = npcIn.on ? npcIn.of : 0;
}

// a part of the card in memory, as it reads, hashed (kept until the machine writes to it)
static bool npc_guest_hash(SDCard* sdc, uint32_t part, npcHash* h) {
	if (!sdc->mem) return false;
	const uint32_t of = npc_parts_of(sdc->maxlba);
	if (part >= of) return false;
	if ((sdc != npcG.sdc) || (sdc->gen != npcG.gen) || (npcG.stale.size() != of)) {
		npcG.sdc = sdc;
		npcG.gen = sdc->gen;
		npcG.end = npc_end(sdc);
		npcG.stale.assign(of, 1);
		npcG.hash.assign(of, npcHash{});
	}
	// a write past the end moved it: the parts it crossed read zeros where they read FF
	const uint32_t end = npc_end(sdc);
	if (end != npcG.end) {
		uint32_t a = std::min(end, npcG.end) / SDC_PART;
		uint32_t b = std::min<uint32_t>(of - 1, std::max(end, npcG.end) / SDC_PART);
		for (uint32_t i = a; i <= b; i++) npcG.stale[i] = 1;
		npcG.end = end;
	}
	if (npcG.stale[part]) {
		const uint32_t n = npc_part_sectors(sdc->maxlba, part);
		std::vector<uint8_t> buf((size_t)n * 512);
		npc_read_part(sdc, part, buf.data());
		npcG.hash[part] = npc_hash(buf.data(), buf.size());
		npcG.stale[part] = 0;
	}
	*h = npcG.hash[part];
	return true;
}

// a part that came and checked out, to the cache on disk: as it came, unless the card's end cuts
// it (its bytes were read as FF past it: the hash is not of what it inflates to)
static void npc_guest_cache(const npcManifest& m, size_t i) {
	const uint32_t part = m.parts[i].first;
	auto z = npcIn.partZ.find(part);
	if (z == npcIn.partZ.end()) return;
	if ((uint64_t)part * SDC_PART + npc_part_sectors(m.sectors, part) <= m.end) npc_cache_put(m.parts[i].second, std::move(z->second));
	npcIn.partZ.erase(z);
}

bool npc_guest_make(uint32_t serial, const npcManifest& m, SDCard* sdc, sdcMem** out, std::vector<uint32_t>* want) {
	*out = nullptr;
	want->clear();
	const bool mine = npcIn.on && (npcIn.serial == serial);
	// where each part comes from
	enum {WANT = 0, CAME, HELD, KEPT};	// asked for; came, its hash checked; the card in; kept from a try before
	std::vector<int> from(m.parts.size(), WANT);
	for (size_t i = 0; i < m.parts.size(); i++) {
		const uint32_t part = m.parts[i].first;
		const uint32_t len = npc_part_sectors(m.sectors, part) * 512;
		auto it = mine ? npcIn.parts.find(part) : npcIn.parts.end();
		npcHash h;
		if ((it != npcIn.parts.end()) && (it->second.second == len)) {
			// what reads past the end is FF whatever the bytes are
			for (uint32_t s = 0; s < len / 512; s++)
				if (part * SDC_PART + s >= m.end) memset(it->second.first + s * 512, 0xff, 512);
			if (npc_hash(it->second.first, len) == m.parts[i].second) {
				from[i] = CAME;
				continue;
			}
		}
		auto k = npcIn.kept.find(part);
		if ((k != npcIn.kept.end()) && (k->second.first == m.parts[i].second)) {
			from[i] = KEPT;
			continue;
		}
		if (sdc && sdc->mem && (sdc->maxlba == m.sectors) && (sdc->mem->end == m.end) && npc_guest_hash(sdc, part, &h) && (h == m.parts[i].second)) {
			from[i] = HELD;
			continue;
		}
		want->push_back(part);
	}
	if (!want->empty()) {
		// kept: this card's parts alone, as they are in it - a host's parts of no card it has go
		std::map<uint32_t, npcHash> in(m.parts.begin(), m.parts.end());
		for (auto k = npcIn.kept.begin(); k != npcIn.kept.end();) {
			auto f = in.find(k->first);
			if ((f != in.end()) && (f->second == k->second.first)) {
				++k;
				continue;
			}
			free(k->second.second);
			k = npcIn.kept.erase(k);
		}
		// what came and checked out waits for the next try, which brings only the rest
		for (size_t i = 0; i < m.parts.size(); i++) {
			if (from[i] != CAME) continue;
			npc_guest_cache(m, i);
			auto it = npcIn.parts.find(m.parts[i].first);
			npc_keep(m.parts[i].first, m.parts[i].second, it->second.first);
			npcIn.parts.erase(it);
		}
		return false;
	}
	sdcMem* card = sdc_mem_create(m.sectors);
	if (!card) return false;
	card->end = m.end;
	card->held = (unsigned int)m.parts.size();
	card->cap = std::min<unsigned int>(card->parts, NPC_HELD_MAX);
	for (size_t i = 0; i < m.parts.size(); i++) {
		const uint32_t part = m.parts[i].first;
		if (from[i] == CAME) {
			npc_guest_cache(m, i);
			auto it = npcIn.parts.find(part);
			card->part[part] = it->second.first;
			npcIn.parts.erase(it);
		} else if (from[i] == KEPT) {
			auto k = npcIn.kept.find(part);
			card->part[part] = k->second.second;
			npcIn.kept.erase(k);
		} else {
			uint8_t* buf = (uint8_t*)malloc(NPC_PART_BYTES);
			if (!buf) {
				sdc_mem_free(card);
				return false;
			}
			if (sdc->mem->part[part]) memcpy(buf, sdc->mem->part[part], NPC_PART_BYTES);
			else memset(buf, 0x00, NPC_PART_BYTES);
			card->part[part] = buf;
		}
		// past the end: zeros, as a write moving the end finds them (sdc_mem_grow)
		const uint32_t n = npc_part_sectors(m.sectors, part);
		for (uint32_t s = 0; s < SDC_PART; s++)
			if ((s >= n) || (part * SDC_PART + s >= m.end)) memset(card->part[part] + s * 512, 0x00, 512);
	}
	npc_guest_drop();
	*out = card;
	return true;
}

npcOwn::~npcOwn() {
	for (part& p : got) free(p.buf);
}

// false: a file of it does not read, or stop said so (*on false then)
static bool npc_own_read(vFat* vf, uint32_t part, uint32_t n, uint8_t* buf, const std::function<bool()>& stop, bool* on) {
	memset(buf, 0x00, NPC_PART_BYTES);
	for (uint32_t i = 0; i < n; i++) {
		if (!(i & 63) && stop()) *on = false;
		if (!*on || !vfat_peek(vf, part * SDC_PART + i, buf + i * 512)) return false;
	}
	return true;
}

void npc_own_find(const npcManifest& m, std::vector<uint32_t>* want, vFat* vf, const std::function<bool()>& stop, npcOwn* own) {
	if (!vf || (vf->volume != m.sectors) || m.parts.empty() || m.parts[0].first) return;
	const std::map<uint32_t, npcHash> in(m.parts.begin(), m.parts.end());
	std::vector<uint32_t> left;
	uint8_t* buf = (uint8_t*)malloc(NPC_PART_BYTES);
	bool on = true;
	int missed = 0;
	const uint32_t first = npc_part_sectors(m.sectors, 0);
	if (!buf || !npc_own_read(vf, 0, first, buf, stop, &on) || (npc_hash(buf, (size_t)first * 512) != m.parts[0].second)) {
		free(buf);
		return;
	}
	for (uint32_t part : *want) {
		const auto f = in.find(part);
		const uint32_t n = npc_part_sectors(m.sectors, part);
		bool got = false;
		if (missed >= NPC_OWN_MISSES) on = false;
		if (on && !buf) on = (buf = (uint8_t*)malloc(NPC_PART_BYTES)) != nullptr;
		if (on && n && (f != in.end()))
			got = npc_own_read(vf, part, n, buf, stop, &on) && (npc_hash(buf, (size_t)n * 512) == f->second);
		if (got) {
			own->got.push_back({part, f->second, buf});
			buf = nullptr;
			missed = 0;
		} else {
			left.push_back(part);
			missed++;
		}
	}
	free(buf);
	want->swap(left);
}

void npc_file_ahead(const vfHost& host, const char* path, const std::function<bool()>& stop) {
	FILE* file = host.open ? host.open(host.ctx, path, "rb") : fopen(path, "rb");
	if (!file) return;
	std::vector<char> buf(1 << 18);
	while (!stop() && (fread(buf.data(), 1, buf.size(), file) == buf.size())) {}
	fclose(file);
}

struct npcAhead::work {
	vfHost host{};
	std::function<bool()> stop;
	std::vector<std::string> files;
	std::atomic<size_t> next{0};
	std::atomic<bool> end{false};
	std::vector<xStdThread> th;
	void run();
};

void npcAhead::work::run() {
	const auto over = [this]() {return end || stop();};
	for (size_t i = next++; (i < files.size()) && !over(); i = next++) npc_file_ahead(host, files[i].c_str(), over);
}

#define NPC_AHEAD_THREADS	4

npcAhead::npcAhead(vFat* vf, const std::function<bool()>& stop) : w(new work) {
	if (!vf) return;
	w->host = vf->host;
	w->stop = stop;
	vfat_files(vf, [](void* ctx, const char* path, unsigned int) {((std::vector<std::string>*)ctx)->push_back(path);}, &w->files);
	work* p = w.get();
	w->th.reserve(NPC_AHEAD_THREADS);
	try {
		for (int i = 0; i < NPC_AHEAD_THREADS; i++) w->th.push_back(xStdThread([p]() {p->run();}));
	} catch (const std::system_error&) {}		// no thread to be had: the find reads them itself
}

npcAhead::~npcAhead() {
	w->end = true;
	for (xStdThread& t : w->th) t.join();
}

int npc_own_put(const npcManifest& m, std::vector<uint32_t>* want, npcOwn* own) {
	const std::map<uint32_t, npcHash> in(m.parts.begin(), m.parts.end());
	int n = 0;
	for (npcOwn::part& p : own->got) {
		const auto f = in.find(p.part);
		const auto w = std::find(want->begin(), want->end(), p.part);
		if ((w == want->end()) || (f == in.end()) || (f->second != p.h)) continue;
		want->erase(w);
		npc_keep(p.part, p.h, p.buf);
		p.buf = nullptr;
		n++;
	}
	for (npcOwn::part& p : own->got) free(p.buf);
	own->got.clear();
	return n;
}

// --- the guest's cache on disk ---

// files by UTF-8 path, on the platform's own calls: the core builds as C++14, no std::filesystem
#ifdef _WIN32
static std::wstring npc_w(const std::string& s) {
	const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
	std::wstring w(n > 0 ? n : 1, L'\0');
	if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
	w.resize(wcslen(w.c_str()));
	return w;
}
static FILE* npc_fopen(const std::string& path, const char* mode) {
	return _wfopen(npc_w(path).c_str(), npc_w(mode).c_str());
}
static bool npc_stat(const std::string& path, uint64_t* size, int64_t* mtime) {
	struct _stat64 st;
	if (_wstat64(npc_w(path).c_str(), &st)) return false;
	*size = (uint64_t)st.st_size;
	*mtime = (int64_t)st.st_mtime;
	return true;
}
static void npc_touch(const std::string& path) {
	_wutime64(npc_w(path).c_str(), nullptr);
}
static bool npc_remove(const std::string& path) {
	return !_wremove(npc_w(path).c_str());
}
static bool npc_replace(const std::string& from, const std::string& to) {
	return MoveFileExW(npc_w(from).c_str(), npc_w(to).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}
static void npc_mkdir(const std::string& path) {
	_wmkdir(npc_w(path).c_str());
}
static std::vector<std::string> npc_list(const std::string& dir) {
	std::vector<std::string> out;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(npc_w(dir + "/*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return out;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		char name[MAX_PATH * 3];
		if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof(name), nullptr, nullptr) > 0) out.push_back(name);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return out;
}
#else
static FILE* npc_fopen(const std::string& path, const char* mode) {
	return fopen(path.c_str(), mode);
}
static bool npc_stat(const std::string& path, uint64_t* size, int64_t* mtime) {
	struct stat st;
	if (stat(path.c_str(), &st) || !S_ISREG(st.st_mode)) return false;
	*size = (uint64_t)st.st_size;
	*mtime = (int64_t)st.st_mtime;
	return true;
}
static void npc_touch(const std::string& path) {
	utime(path.c_str(), nullptr);
}
static bool npc_remove(const std::string& path) {
	return !remove(path.c_str());
}
static bool npc_replace(const std::string& from, const std::string& to) {
	return !rename(from.c_str(), to.c_str());
}
static void npc_mkdir(const std::string& path) {
	mkdir(path.c_str(), 0777);
}
static std::vector<std::string> npc_list(const std::string& dir) {
	std::vector<std::string> out;
	DIR* d = opendir(dir.c_str());
	if (!d) return out;
	while (struct dirent* e = readdir(d)) out.push_back(e->d_name);
	closedir(d);
	return out;
}
#endif

// its writer starts at the first part put (or a flush): a run with no session has none; one
// still going at the process's end is joined by the destructor, whatever way main() leaves
static struct npcCache {
	~npcCache();
	std::string dir;		// UTF-8; empty: none
	uint64_t cap = 0;
	xStdThread th;
	std::mutex mx;
	std::condition_variable cv, idle;
	std::deque<std::pair<npcHash, std::vector<uint8_t>>> queue;
	bool stop = false;
	bool busy = false;
} npcC;

#define NPC_CACHE_FILE_MAX	(NPC_PART_BYTES + (NPC_PART_BYTES >> 8) + 64)	// a part deflated at most (compressBound)

static std::string npc_hex(const npcHash& h) {
	static const char d[] = "0123456789abcdef";
	std::string s;
	for (uint8_t b : h.b) {
		s += d[b >> 4];
		s += d[b & 15];
	}
	return s;
}

static std::string npc_cache_path(const npcHash& h) {
	return npcC.dir + "/" + npc_hex(h) + ".z";
}

static bool npc_hexchar(char c) {
	return ((c >= '0') && (c <= '9')) || ((c >= 'a') && (c <= 'f'));
}

// one of the cache's own names: 32 hex, then ".z" or ".<number>.tmp"
static bool npc_cache_name(const std::string& n, bool tmp) {
	if (n.size() < 34) return false;
	for (int i = 0; i < 32; i++)
		if (!npc_hexchar(n[i])) return false;
	const std::string rest = n.substr(32);
	if (!tmp) return rest == ".z";
	if ((rest.size() < 6) || (rest[0] != '.') || (rest.substr(rest.size() - 4) != ".tmp")) return false;
	for (size_t i = 1; i < rest.size() - 4; i++)
		if ((rest[i] < '0') || (rest[i] > '9')) return false;
	return true;
}

// the least recently used out past the cap; a temporary file of a write cut short (older than
// a minute: another copy of the program may be writing it) too
static void npc_cache_trim() {
	std::vector<std::tuple<int64_t, uint64_t, std::string>> files;
	uint64_t total = 0;
	const int64_t now = (int64_t)time(nullptr);
	for (const std::string& name : npc_list(npcC.dir)) {
		const bool tmp = npc_cache_name(name, true);
		if (!tmp && !npc_cache_name(name, false)) continue;
		const std::string path = npcC.dir + "/" + name;
		uint64_t size;
		int64_t t;
		if (!npc_stat(path, &size, &t)) continue;
		if (tmp) {
			if (now - t > 60) npc_remove(path);
			continue;
		}
		files.emplace_back(t, size, path);
		total += size;
	}
	if (total <= npcC.cap) return;
	std::sort(files.begin(), files.end());
	for (const auto& f : files) {
		if (total <= npcC.cap) break;
		if (npc_remove(std::get<2>(f))) total -= std::get<1>(f);
	}
}

static void npc_cache_write(const npcHash& h, const std::vector<uint8_t>& z) {
	const std::string to = npc_cache_path(h);
	uint64_t size;
	int64_t t;
	if (npc_stat(to, &size, &t)) {
		npc_touch(to);
		return;
	}
	npc_mkdir(npcC.dir);
	static std::mt19937 gen{std::random_device{}()};
	const std::string tmp = npcC.dir + "/" + npc_hex(h) + "." + std::to_string(gen() % 1000000000u) + ".tmp";
	FILE* f = npc_fopen(tmp, "wb");
	if (!f) return;
	const bool ok = (fwrite(z.data(), 1, z.size(), f) == z.size());
	if ((fclose(f) != 0) || !ok || !npc_replace(tmp, to)) npc_remove(tmp);
}

static void npc_cache_run() {
	npc_cache_trim();
	for (;;) {
		std::pair<npcHash, std::vector<uint8_t>> item;
		{
			std::unique_lock<std::mutex> lk(npcC.mx);
			if (npcC.queue.empty()) {
				npcC.busy = false;
				npcC.idle.notify_all();
				npcC.cv.wait(lk, [] {return npcC.stop || !npcC.queue.empty();});
				if (npcC.queue.empty()) return;
			}
			item = std::move(npcC.queue.front());
			npcC.queue.pop_front();
			npcC.busy = true;
		}
		npc_cache_write(item.first, item.second);
		bool last;
		{
			std::lock_guard<std::mutex> lk(npcC.mx);
			last = npcC.queue.empty();
		}
		if (last) npc_cache_trim();
	}
}

void npc_cache_open(const std::string& dir, uint64_t cap) {
	npc_cache_close();
	npcC.dir = dir;
	npcC.cap = cap;
}

static void npc_cache_start() {
	if (npcC.th.joinable() || npcC.dir.empty()) return;
	npcC.stop = false;
	npcC.busy = true;		// its trim first: a flush waits for that too
	npcC.th = xStdThread(npc_cache_run);
}

void npc_cache_close() {
	if (npcC.th.joinable()) {
		{
			std::lock_guard<std::mutex> lk(npcC.mx);
			npcC.stop = true;
		}
		npcC.cv.notify_all();
		npcC.th.join();
	}
	npcC.queue.clear();
	npcC.busy = false;
	npcC.dir.clear();
}

npcCache::~npcCache() {
	npc_cache_close();
}

void npc_cache_flush() {
	npc_cache_start();
	std::unique_lock<std::mutex> lk(npcC.mx);
	if (!npcC.th.joinable()) return;
	npcC.idle.wait(lk, [] {return npcC.queue.empty() && !npcC.busy;});
}

static void npc_cache_put(const npcHash& h, std::vector<uint8_t>&& z) {
	if (npcC.dir.empty() || z.empty() || (z.size() > NPC_CACHE_FILE_MAX)) return;
	npc_cache_start();
	{
		std::lock_guard<std::mutex> lk(npcC.mx);
		npcC.queue.emplace_back(h, std::move(z));
	}
	npcC.cv.notify_one();
}

// a part's file read and inflated, if it is what its name says (len: the part's bytes); *bad:
// it is not, and goes
static uint8_t* npc_cache_read(const std::string& path, const npcHash& h, uint32_t len, bool* bad) {
	*bad = false;
	uint64_t size;
	int64_t t;
	if (!npc_stat(path, &size, &t)) return nullptr;		// not there
	if (!size || (size > NPC_CACHE_FILE_MAX)) {
		*bad = true;
		return nullptr;
	}
	std::vector<uint8_t> z((size_t)size);
	FILE* f = npc_fopen(path, "rb");
	if (!f) return nullptr;		// not now: left as it is
	const size_t got = fread(z.data(), 1, z.size(), f);
	fclose(f);
	if (got != z.size()) return nullptr;
	uint8_t* buf = (uint8_t*)calloc(1, NPC_PART_BYTES);
	if (!buf) return nullptr;
	uLongf n = NPC_PART_BYTES;
	if ((uncompress(buf, &n, z.data(), (uLong)z.size()) != Z_OK) || (n != len) || (npc_hash(buf, len) != h)) {
		free(buf);
		*bad = true;
		return nullptr;
	}
	return buf;
}

int npc_cache_fill(const npcManifest& m, const std::vector<uint32_t>& want) {
	if (npcC.dir.empty()) return 0;
	std::map<uint32_t, npcHash> in(m.parts.begin(), m.parts.end());
	struct job {
		uint32_t part;
		npcHash h;
		std::string path;
		uint8_t* buf;
		bool bad;
	};
	std::vector<job> jobs;
	for (uint32_t part : want) {
		auto f = in.find(part);
		if (f == in.end()) continue;
		auto k = npcIn.kept.find(part);
		if ((k != npcIn.kept.end()) && (k->second.first == f->second)) continue;
		jobs.push_back({part, f->second, npc_cache_path(f->second), nullptr, false});
	}
	// read and inflated on threads, a lane each
	const size_t lanes = std::max(1u, std::min(8u, xStdThread::hardware_concurrency()));
	std::vector<xStdThread> th;
	for (size_t l = 0; l < std::min(lanes, jobs.size()); l++)
		th.emplace_back([&, l]() {
			for (size_t i = l; i < jobs.size(); i += lanes)
				jobs[i].buf = npc_cache_read(jobs[i].path, jobs[i].h, npc_part_sectors(m.sectors, jobs[i].part) * 512, &jobs[i].bad);
		});
	for (auto& x : th) x.join();
	int found = 0;
	for (job& j : jobs) {
		if (j.bad) npc_remove(j.path);
		if (!j.buf) continue;
		npc_keep(j.part, j.h, j.buf);
		npc_touch(j.path);		// used: the last to go
		found++;
	}
	return found;
}
