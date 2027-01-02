// npcard-bench: netplay's SD card (src/xcore/npcard.cpp) from the host's card to a guest's
// in memory - the parts' manifest on the wire and back, the card made from the parts sent and
// the card in, every sector read alike on both sides; writes on both, a guest's own drift and
// its want, a short image's FF end and a write past it; then 2000 broken messages; the host's
// card read ahead; the guest's cache on disk; the parts a guest takes from a System/Next of its
// own. Takes a scratch folder for its files.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "../../../src/xcore/npcard.h"
#include "../../../src/xcore/npwire.h"
#include "xhash.h"

#include <zlib.h>

extern "C" {
#include "vfat_int.h"
int sdcWrSector(SDCard*);
}

static unsigned long long rng = 1;
static unsigned rnd() {
	rng = x_splitmix64(rng);
	return (unsigned)(rng >> 16);
}

// an image file of size bytes: a pattern in the sectors listed, zeros elsewhere
static bool make_image(const std::string& path, long long size, const std::vector<unsigned>& lbas) {
	FILE* f = fopen(path.c_str(), "wb");
	if (!f) return false;
	std::vector<unsigned char> zero(size, 0);
	for (unsigned lba : lbas)
		for (int i = 0; i < 512; i++)
			if ((long long)lba * 512 + i < size) zero[(size_t)lba * 512 + i] = (unsigned char)(lba * 7 + i * 13 + 1);
	fwrite(zero.data(), 1, zero.size(), f);
	fclose(f);
	return true;
}

static void put_sector(SDCard* sdc, unsigned lba, unsigned char v) {
	sdc->addr = lba;
	for (int i = 0; i < 512; i++) sdc->buf.data[1 + i] = (unsigned char)(v + i);
	sdcWrSector(sdc);
}

// the manifests name the same parts with the same hashes
static bool same_parts(const npcManifest& a, const npcManifest& b) {
	if (a.parts.size() != b.parts.size()) return false;
	for (size_t i = 0; i < a.parts.size(); i++)
		if ((a.parts[i].first != b.parts[i].first) || (a.parts[i].second != b.parts[i].second)) return false;
	return true;
}

// the deflated parts the host would send are the card's bytes now
static bool parts_true(SDCard* sdc, const npcManifest& m) {
	std::vector<uint32_t> want;
	for (const auto& p : m.parts) want.push_back(p.first);
	std::vector<npcPart> z;
	if (!npc_host_parts(sdc, want, &z)) return false;
	std::vector<uint8_t> raw(NPC_PART_BYTES);
	for (size_t i = 0; i < want.size(); i++) {
		uLongf len = NPC_PART_BYTES;
		if (!z[i] || (uncompress(raw.data(), &len, z[i]->data(), (uLong)z[i]->size()) != Z_OK)) return false;
		if (npc_hash(raw.data(), len) != m.parts[i].second) return false;
	}
	return true;
}

// every sector of both cards alike; the first that is not, -1 none
static long long first_diff(SDCard* a, SDCard* b) {
	if (a->maxlba != b->maxlba) return -2;
	unsigned char x[512], y[512];
	for (unsigned lba = 0; lba < a->maxlba; lba++) {
		if (!sdc_read_lba(a, lba, x)) memset(x, 0xff, 512);
		if (!sdc_read_lba(b, lba, y)) memset(y, 0xff, 512);
		if (memcmp(x, y, 512)) return lba;
	}
	return -1;
}

// the host's parts a peer holding `held` lacks, through the wire as NPW_CARD messages
static int send_parts(SDCard* host, const npcManifest& m, const npcManifest* held, uint32_t serial) {
	std::vector<uint32_t> send;
	for (const auto& p : m.parts) {
		bool have = false;
		if (held)
			for (const auto& q : held->parts)
				if ((q.first == p.first) && (q.second == p.second)) have = true;
		if (!have) send.push_back(p.first);
	}
	std::vector<npcPart> z;
	if (!npc_host_parts(host, send, &z)) std::printf("  parts not read\n");
	uint32_t total = 0;
	for (const auto& x : z) total += (uint32_t)x->size();
	npwPut h;
	npc_head_put(h, serial, (uint32_t)send.size(), total);
	npwGet g(h.b.data() + 1, h.b.size() - 1);
	if (npc_guest_in(g) != 1) std::printf("  head refused\n");
	for (size_t i = 0; i < send.size(); i++) {
		npwPut o;
		npc_part_put(o, serial, send[i], *z[i]);
		npwGet gp(o.b.data() + 1, o.b.size() - 1);
		if (npc_guest_in(gp) != 2) std::printf("  part %u refused\n", send[i]);
	}
	return (int)send.size();
}

// the manifest through a STATE's field and back
static npcManifest wire(const npcManifest& m, uint32_t serial) {
	npwPut o;
	npc_put(o, NPC_CARD, m, serial, 0);
	npwGet g(o.b.data(), o.b.size());
	int kind;
	npcManifest back;
	uint32_t s, parts;
	if (!npc_get(g, &kind, &back, &s, &parts) || (kind != NPC_CARD) || (s != serial) || g.n || (back.ro != m.ro))
		std::printf("  manifest broken on the wire\n");
	return back;
}

// the guest's card made from what came and the card in; false: lacking (said)
static bool make(SDCard* guest, const npcManifest& m, uint32_t serial) {
	sdcMem* mem = nullptr;
	std::vector<uint32_t> want;
	if (!npc_guest_make(serial, m, guest, &mem, &want)) {
		std::printf("  wants %i parts:", (int)want.size());
		for (uint32_t w : want) std::printf(" %u", w);
		std::printf("\n");
		return false;
	}
	sdcSetMemory(guest, "host", mem, m.sectors);
	return true;
}

static void say(const char* what, SDCard* host, SDCard* guest) {
	long long d = first_diff(host, guest);
	if (d == -1) std::printf("  %s: every sector alike (%u)\n", what, host->maxlba);
	else std::printf("  %s: sector %lld differs\n", what, d);
}

// == a guest's own System/Next

static void put_random(const std::string& path, unsigned size, unsigned seed) {
	std::vector<unsigned> v(size / 4 + 1);
	rng = seed;
	for (unsigned& x : v) x = rnd();
	FILE* f = fopen(path.c_str(), "wb");
	if (!f) return;
	fwrite(v.data(), 1, size, f);
	fclose(f);
}

// a program's card (prog: its folder, empty: none) over the System/Next in base, as vfat_scan.cpp
// makes it
static vFat* own_volume(const std::string& base, const std::string& prog, unsigned mtime, unsigned sectors) {
	vFat* vf = vfat_create();
	vf->baseFirst = 1;
	vfat_set_root(vf, base.c_str(), nullptr);
	vfat_add(vf, -1, "", 0, mtime, 1);
	if (!prog.empty()) {
		const int pin = vfat_add(vf, 0, "prog", 0, mtime, 1);
		vfat_pin(vf, pin, prog.c_str());
		vfat_home(vf, pin);
		vfat_add(vf, pin, "game.nex", (unsigned)std::filesystem::file_size(prog + "/game.nex"), mtime, 0);
	}
	for (const char* name : {"a.bin", "b.bin", "c.bin"})
		vfat_add(vf, 0, name, (unsigned)std::filesystem::file_size(base + "/" + name), mtime, 0);
	vfat_build(vf, sectors);
	vf->writable = 1;
	vf->own = 1;
	return vf;
}

static void own_parts(const std::string& dir) {
	namespace fs = std::filesystem;
	const std::string host = dir + "/own-host", same = dir + "/own-same", prog = dir + "/own-prog";
	const std::string changed = dir + "/own-changed", other = dir + "/own-other";
	for (const std::string& d : {host, same, prog, changed, other}) fs::create_directories(d);
	for (const std::string& d : {host, same, changed, other}) {
		put_random(d + "/a.bin", 3000000, 1);
		put_random(d + "/b.bin", 2500000, 2);
		put_random(d + "/c.bin", 1500000, 3);
	}
	put_random(prog + "/game.nex", 1200000, 4);
	put_random(other + "/a.bin", 3100000, 1);		// one cluster run longer: all after it lies elsewhere
	{
		std::fstream f(changed + "/b.bin", std::ios::in | std::ios::out | std::ios::binary);
		f.seekp(1200000);
		f.put('!');
	}
	SDCard* h = sdcCreate();
	sdcSetFolder(h, host.c_str(), own_volume(host, prog, 1700000000, 0));
	npcManifest m;
	uint32_t parts = 0;
	npc_host_manifest(h, &m, &parts);
	const uint32_t big = m.sectors * 2;
	uint32_t serial = 80;
	// stops: how many looks at it before it says so, 0 never
	auto join = [&](const char* what, const std::string& base, uint32_t sectors, int stops, bool later) {
		SDCard* g = sdcCreate();
		sdcMem* mem = nullptr;
		std::vector<uint32_t> want;
		npcManifest now = wire(m, serial);
		npc_guest_make(serial, now, g, &mem, &want);
		const int lacked = (int)want.size();
		vFat* vf = own_volume(base, "", 1500000000, sectors);	// written another day
		npcOwn own;
		int looks = 0;
		{
			npcAhead ahead(vf, []() {return false;});
			npc_own_find(now, &want, vf, [&]() {return stops && (++looks >= stops);}, &own);
		}
		vfat_free(vf);
		const int found = (int)own.got.size();
		if (later) {		// the host's machine wrote into a part meanwhile: another STATE
			put_sector(h, own.got.empty() ? 0 : own.got.back().part * SDC_PART + 5, (unsigned char)serial);
			npc_host_manifest(h, &m, &parts);
			now = wire(m, ++serial);
		}
		want.clear();
		for (const auto& p : now.parts) want.push_back(p.first);
		const int put = npc_own_put(now, &want, &own);
		const std::vector<uint32_t> ask = want;
		npc_guest_make(serial, now, g, &mem, &want);
		if (ask != want) std::printf("  what is still wanted, put: DIFFERS\n");
		const int asked = (int)want.size();
		npcManifest held;		// what is not asked for, as the host sends it
		for (const auto& p : now.parts)
			if (std::find(want.begin(), want.end(), p.first) == want.end()) held.parts.push_back(p);
		const int sent = send_parts(h, now, &held, serial);
		bool ok = make(g, now, serial);
		if (ok) {
			npcManifest gm;
			npc_host_forget();
			npc_host_manifest(g, &gm, &parts);
			npc_host_forget();
			ok = same_parts(gm, now) && parts_true(g, now);
		}
		std::printf("  %s: %i lacked, %i found, %i taken, %i asked for, %i sent, the card %s\n", what, lacked, found, put, asked, sent,
			ok ? "alike" : "DIFFERS");
		npc_guest_drop();
		sdcDestroy(g);
		serial++;
	};
	join("the same release", same, m.sectors, 0, false);
	join("a file changed", changed, m.sectors, 0, false);
	join("another release", other, m.sectors, 0, false);
	join("a volume of another size", same, big, 0, false);
	join("stopped midway", same, m.sectors, 100, false);
	join("stopped at once", same, m.sectors, 1, false);
	join("a STATE after it", same, m.sectors, 0, true);
	// an image made elsewhere: told by its first part, the rest is not read; a card of an older
	// layout, its first part alone alike: eight parts more
	for (int old = 0; old < 2; old++) {
		npcManifest im = m;
		for (size_t i = old; i < (old ? im.parts.size() : 1); i++) im.parts[i].second.b[3] ^= 1;
		std::vector<uint32_t> want;
		for (const auto& p : im.parts) want.push_back(p.first);
		vFat* vf = own_volume(same, "", 1500000000, m.sectors);
		npcOwn own;
		int looks = 0;
		npc_own_find(im, &want, vf, [&]() {looks++; return false;}, &own);
		std::printf("  %s: %i found, %i left, %i MB read\n", old ? "an older layout" : "a card made elsewhere", (int)own.got.size(), (int)want.size(), looks * 64 / (int)SDC_PART);
		vfat_free(vf);
	}
	// its files read through ahead: each opened once; told to stop, none
	for (int stop = 0; stop < 2; stop++) {
		vFat* vf = own_volume(same, "", 1500000000, m.sectors);
		static std::atomic<int> opens;
		opens = 0;
		vf->host.open = [](void*, const char* path, const char* mode) {opens++; return fopen(path, mode);};
		int files = 0;
		vfat_files(vf, [](void* ctx, const char*, unsigned int) {++*(int*)ctx;}, &files);
		{
			npcAhead ahead(vf, [stop]() {return stop != 0;});
			for (int i = 0; (i < 500) && !stop && (opens < files); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		std::printf("  read ahead%s: %i of %i files opened\n", stop ? ", stopped" : "", (int)opens, files);
		vfat_free(vf);
	}
	// a file of it gone since it was listed: no part with it
	{
		vFat* vf = own_volume(same, "", 1500000000, m.sectors);
		fs::remove(same + "/b.bin");
		std::vector<uint32_t> want;
		for (const auto& p : m.parts) want.push_back(p.first);
		npcOwn own;
		npc_own_find(m, &want, vf, []() {return false;}, &own);
		std::printf("  a file gone: %i found, %i left\n", (int)own.got.size(), (int)want.size());
		vfat_free(vf);
	}
	sdcDestroy(h);
	npc_host_forget();
}

int main(int argc, char** argv) {
	if (argc != 2) return 2;
	const std::string dir = argv[1];
	npc_install();

	std::printf("== image\n");
	// 5 MB and 7 sectors: rounded up to 8 MB, the rest past the file's end reads FF
	const long long size = (5ll << 20) + 7 * 512;
	const std::string img = dir + "/card.img";
	make_image(img, size, {0, 1, 100, 4100, 10247, 10246});
	SDCard* host = sdcCreate();
	sdcSetImage(host, img.c_str());
	npcManifest m;
	uint32_t parts = 0;
	bool ok = npc_host_manifest(host, &m, &parts);
	std::printf("  manifest %s: %u sectors, end %u, %u parts:", ok ? "made" : "refused", m.sectors, m.end, parts);
	for (const auto& p : m.parts) std::printf(" %u", p.first);
	std::printf("\n");
	SDCard* guest = sdcCreate();
	uint32_t serial = 1;
	std::printf("  sent %i parts\n", send_parts(host, m, nullptr, serial));
	if (make(guest, wire(m, serial), serial)) say("made", host, guest);
	npcManifest ro = m;
	ro.ro = 1;
	std::printf("  read only on the wire: %i\n", wire(ro, serial).ro);

	std::printf("== writes\n");
	// the same writes on both: the next STATE sends what changed, the guest's own card has it
	npcManifest old = m;
	put_sector(host, 2048 * 2 + 5, 0x40);
	put_sector(guest, 2048 * 2 + 5, 0x40);
	put_sector(host, 33, 0x41);
	put_sector(guest, 33, 0x41);
	npc_host_manifest(host, &m, &parts);
	int changed = 0;
	for (size_t i = 0; i < m.parts.size(); i++) {
		bool same = false;
		for (const auto& q : old.parts)
			if ((q.first == m.parts[i].first) && (q.second == m.parts[i].second)) same = true;
		changed += !same;
	}
	std::printf("  %u parts, %i changed\n", parts, changed);
	serial++;
	if (make(guest, wire(m, serial), serial)) say("made from the guest's own, nothing sent", host, guest);

	std::printf("== drift\n");
	// a guest whose card went its own way in part 0: it wants that part, then has it
	put_sector(guest, 3, 0x77);
	serial++;
	npcManifest w = wire(m, serial);
	if (!make(guest, w, serial)) {
		serial++;
		std::printf("  sent %i parts\n", send_parts(host, m, &m, serial) + send_parts(host, npcManifest{m.sectors, m.end, m.ro, {m.parts[0]}}, nullptr, serial));
		if (make(guest, wire(m, serial), serial)) say("made again", host, guest);
	}

	std::printf("== end\n");
	// a write past the image file's end: the file grows, its gap reads zeros on both
	put_sector(host, 12000, 0x55);
	put_sector(guest, 12000, 0x55);
	say("past the end", host, guest);
	npc_host_manifest(host, &m, &parts);
	std::printf("  end now %u, %u parts\n", m.end, parts);
	serial++;
	if (make(guest, wire(m, serial), serial)) say("made", host, guest);
	// farther: the parts the end crosses read zeros where they read FF, written or not, on both
	put_sector(host, 16000, 0x66);
	put_sector(guest, 16000, 0x66);
	npc_host_manifest(host, &m, &parts);
	std::printf("  end now %u, %u parts\n", m.end, parts);
	serial++;
	if (make(guest, wire(m, serial), serial)) say("made", host, guest);

	std::printf("== hostile\n");
	// a STATE's card field, a head and a part, broken at random: refused, or read within bounds
	npwPut good;
	npc_put(good, NPC_CARD, m, 9, 0);
	npwPut head;
	npc_head_put(head, 9, 3, 1000);
	std::vector<npcPart> z;
	npc_host_parts(host, {m.parts[0].first}, &z);
	npwPut part;
	npc_part_put(part, 9, m.parts[0].first, *z[0]);
	int refused = 0, read = 0, bad = 0, made = 0;
	for (int n = 0; n < 2000; n++) {
		const std::vector<uint8_t>& src = (n % 3 == 0) ? good.b : (n % 3 == 1) ? head.b : part.b;
		std::vector<uint8_t> b = src;
		switch (rnd() % 4) {
			case 0: for (int k = rnd() % 4 + 1; k > 0; k--) b[rnd() % b.size()] = (uint8_t)rnd(); break;
			case 1: b.resize(rnd() % b.size()); break;
			case 2: {
				size_t at = rnd() % b.size();
				uint32_t v = rnd();
				for (int k = 0; (k < 4) && (at + k < b.size()); k++) b[at + k] = (uint8_t)(v >> (8 * k));
				break;
			}
			default: for (int k = rnd() % 16 + 1; k > 0; k--) b.push_back((uint8_t)rnd()); break;
		}
		if (n % 3 == 0) {
			npwGet g(b.data(), b.size());
			int kind;
			npcManifest mm;
			uint32_t s, p;
			if (!npc_get(g, &kind, &mm, &s, &p)) {
				refused++;
				continue;
			}
			read++;
			uint32_t last = 0;
			for (size_t i = 0; i < mm.parts.size(); i++) {
				if ((uint64_t)mm.parts[i].first * SDC_PART >= mm.sectors) bad++;
				if (i && (mm.parts[i].first <= last)) bad++;
				last = mm.parts[i].first;
			}
			if ((mm.sectors > NPC_SECTORS_MAX) || (mm.end > mm.sectors) || (mm.parts.size() > NPC_PARTS_MAX)) bad++;
			if (kind == NPC_CARD) {
				sdcMem* mem = nullptr;
				std::vector<uint32_t> want;
				if (npc_guest_make(s, mm, guest, &mem, &want)) {
					made++;
					sdc_mem_free(mem);
				}
			}
		} else {
			npwGet g(b.data() + 1, b.size() ? b.size() - 1 : 0);
			if (b.empty() || !npc_guest_in(g)) refused++;
			else read++;
		}
	}
	npc_guest_drop();
	std::printf("  2000 broken: %i refused, %i read, %i out of bounds, %i made\n", refused, read, bad, made);
	// a try that lacked a part keeps what came; a try of a card without it lets it go
	{
		SDCard* fresh = sdcCreate();
		const uint32_t of = (m.sectors + SDC_PART - 1) / SDC_PART;
		npcHash none{};
		none.b[0] = 1;
		npcManifest one{m.sectors, m.end, 0, {m.parts[0], {(m.parts[0].first + 1) % of, none}}};
		send_parts(host, one, nullptr, 31);
		make(fresh, one, 31);
		const size_t a = npc_guest_kept();
		npcManifest other{m.sectors, m.end, 0, {{(m.parts[0].first + 2) % of, none}}};
		make(fresh, other, 32);
		std::printf("  kept from a try: %i, after another card's: %i\n", (int)a, (int)npc_guest_kept());
		npc_guest_drop();
		sdcDestroy(fresh);
	}
	// a card of the largest size, its machine writing a sector a MB: it holds NPC_HELD_MAX parts
	{
		SDCard* big = sdcCreate();
		npcManifest huge{NPC_SECTORS_MAX, NPC_SECTORS_MAX, 0, {m.parts[0]}};
		send_parts(host, huge, nullptr, 41);
		if (make(big, huge, 41)) {
			int took = 0;
			for (unsigned i = 0; i < NPC_HELD_MAX + 80; i++) {
				big->addr = i * SDC_PART;
				memset(big->buf.data + 1, 0x5a, 512);
				took += sdcWrSector(big);
			}
			std::printf("  a sector a MB, %u MB: %i took, %u parts held, full %i\n", NPC_HELD_MAX + 80, took, big->mem->held, big->mem->full);
		}
		sdcDestroy(big);
	}

	std::printf("== warm\n");
	// the card read ahead part by part, the machine writing into a part between its take and its
	// put, and a STATE in the middle: what is kept and sent then is the card as a whole read has it
	{
		const std::string wimg = dir + "/warm.img";
		make_image(wimg, 6ll << 20, {0, 5, 2048 + 9, 2048 * 3 + 1, 2048 * 5 + 100});
		SDCard* c = sdcCreate();
		sdcSetImage(c, wimg.c_str());
		npcWarm w;
		int taken = 0, written = 0, mid = 0;
		bool wrote[8] = {};
		bool whole0 = npc_host_warm(c);
		while (npc_warm_take(c, &w)) {
			taken++;
			npc_warm_make(&w);
			if (((w.part == 1) || (w.part == 3)) && !wrote[w.part]) {
				put_sector(c, w.part * SDC_PART + 7, (unsigned char)(0x30 + w.part));
				wrote[w.part] = true;
				written++;
			}
			if ((w.part == 4) && !mid) {		// a STATE's frame end while it is made
				npcManifest x;
				uint32_t px;
				npc_host_manifest(c, &x, &px);
				mid = 1;
			}
			npc_warm_put(&w);
		}
		npcManifest a, b;
		uint32_t pa, pb;
		const bool whole = npc_host_warm(c);
		npc_host_manifest(c, &a, &pa);
		const bool sent = parts_true(c, a);
		put_sector(c, 2 * SDC_PART + 3, 0x22);		// a write after: that part read and deflated anew
		npc_host_manifest(c, &a, &pa);
		const bool sent2 = parts_true(c, a);
		npc_host_forget();
		npc_host_manifest(c, &b, &pb);
		std::printf("  %i taken, %i written meanwhile, whole %i -> %i\n", taken, written, whole0, whole);
		std::printf("  kept against a whole read: %s; parts as the card: %s, after a write: %s\n", same_parts(a, b) ? "same" : "DIFFER",
			sent ? "yes" : "NO", sent2 ? "yes" : "NO");
		// another card in the slot while a part is made, written, the same part taken for it: the
		// part made of the card before is not kept for it
		put_sector(c, 5, 0x11);
		const bool took = npc_warm_take(c, &w) && (w.part == 0);
		sdcCloseFile(c);
		sdcSetImage(c, wimg.c_str());
		put_sector(c, 6, 0x12);
		npcWarm w2;
		const bool took2 = npc_warm_take(c, &w2) && (w2.part == 0);
		npc_warm_make(&w);
		npc_warm_put(&w);
		npc_warm_make(&w2);
		npc_warm_put(&w2);
		npc_host_manifest(c, &a, &pa);
		npc_host_forget();
		npc_host_manifest(c, &b, &pb);
		std::printf("  a part made of the card before: %s\n", !(took && took2) ? "NOT TAKEN" : same_parts(a, b) ? "not kept" : "KEPT");
		sdcDestroy(c);
	}
	// a card of more than a guest is sent: the read ahead stops at the first part over the limit,
	// and a STATE finds it so at once
	{
		const unsigned n = NPC_PARTS_MAX + 44;
		SDCard* c = sdcCreate();
		sdcSetMemory(c, "big", sdc_mem_create(n * SDC_PART), n * SDC_PART);
		for (unsigned i = 0; i < n; i++) put_sector(c, i * SDC_PART + 1, (unsigned char)i);
		npcWarm w;
		unsigned taken = 0;
		while (npc_warm_take(c, &w)) {
			taken++;
			npc_warm_make(&w);
			npc_warm_put(&w);
		}
		npcManifest x;
		uint32_t px = 0;
		const bool sent = npc_host_manifest(c, &x, &px);
		std::printf("  a card of %u MB: %u taken, big %i, warm %i, sent %i, %u counted\n", n, taken,
			(int)npc_host_big(c), (int)npc_host_warm(c), (int)sent, px);
		npc_host_forget();
		sdcDestroy(c);
	}


	std::printf("== cache\n");
	// a guest's parts on disk: written once they check out, taken from there by the next guest
	// that lacks them; a file that is not what its name says goes, the oldest go past the cap
	{
		namespace fs = std::filesystem;
		const fs::path cdir = fs::path(dir) / "cards";
		std::error_code ec;
		fs::remove_all(cdir, ec);
		fs::create_directories(cdir, ec);
		{
			std::ofstream(cdir / "readme.txt") << "not the cache's";
		}
		auto files = [&]() {
			std::vector<fs::path> v;
			for (const auto& e : fs::directory_iterator(cdir))
				if (e.path().extension() == ".z") v.push_back(e.path());
			std::sort(v.begin(), v.end());
			return v;
		};
		npc_cache_open(cdir.u8string(), NPC_CACHE_MAX);
		const std::string cimg = dir + "/cache.img";
		make_image(cimg, 6ll << 20, {0, 2048 * 2 + 1, 2048 * 4 + 3, 2048 * 5 + 9});
		SDCard* h = sdcCreate();
		sdcSetImage(h, cimg.c_str());
		npcManifest cm;
		uint32_t cp;
		npc_host_forget();
		npc_host_manifest(h, &cm, &cp);
		// a first guest: every part sent, the card made, the parts on disk
		SDCard* g1 = sdcCreate();
		send_parts(h, cm, nullptr, 51);
		if (make(g1, cm, 51)) say("first guest", h, g1);
		npc_cache_flush();
		std::printf("  on disk: %i of %i parts\n", (int)files().size(), (int)cm.parts.size());
		// another guest, nothing sent: it lacks every part, the cache has them
		SDCard* g2 = sdcCreate();
		sdcMem* mem = nullptr;
		std::vector<uint32_t> want;
		bool in = npc_guest_make(52, cm, g2, &mem, &want);
		const int lacked = (int)want.size();
		const int found = npc_cache_fill(cm, want);
		in = npc_guest_make(52, cm, g2, &mem, &want);
		std::printf("  a guest with nothing: lacked %i, %i from the cache, made %i\n", lacked, found, in ? 1 : 0);
		if (in) {
			sdcSetMemory(g2, "host", mem, cm.sectors);
			say("from the cache", h, g2);
		}
		// spoilt files: junk under a part's name, another part's bytes under it, one too big
		std::vector<fs::path> f = files();
		{
			std::ofstream(f[0], std::ios::binary | std::ios::trunc) << "junk, not deflated";
		}
		{
			std::ifstream i(f[2], std::ios::binary);
			std::vector<char> other((std::istreambuf_iterator<char>(i)), std::istreambuf_iterator<char>());
			std::ofstream(f[1], std::ios::binary | std::ios::trunc).write(other.data(), other.size());
		}
		{
			std::ofstream o(f[3], std::ios::binary | std::ios::trunc);
			std::vector<char> big(NPC_PART_BYTES + 70000, 1);
			o.write(big.data(), big.size());
		}
		npc_guest_drop();
		SDCard* g3 = sdcCreate();
		in = npc_guest_make(53, cm, g3, &mem, &want);
		const int found3 = npc_cache_fill(cm, want);
		in = npc_guest_make(53, cm, g3, &mem, &want);
		std::printf("  three spoilt: %i from the cache, %i still lacked, %i files left\n", found3, (int)want.size(), (int)files().size());
		npc_guest_drop();
		// the cap: the least recently used go first, the cache's own files alone
		for (int i = 0; i < 3; i++) put_sector(h, 2048 * i + 100, (unsigned char)(0x60 + i));
		npc_host_manifest(h, &cm, &cp);
		send_parts(h, cm, nullptr, 54);
		SDCard* g4 = sdcCreate();
		make(g4, cm, 54);
		npc_cache_flush();
		f = files();
		const auto now = fs::file_time_type::clock::now();
		uint64_t newest2 = 0;
		for (size_t i = 0; i < f.size(); i++) {
			fs::last_write_time(f[i], now - std::chrono::minutes(f.size() - i), ec);
			if (i + 2 >= f.size()) newest2 += fs::file_size(f[i]);
		}
		const fs::path stale = cdir / (f[0].stem().string() + ".123.tmp");
		const fs::path young = cdir / (f[0].stem().string() + ".456.tmp");
		{
			std::ofstream(stale) << "cut short";
			std::ofstream(young) << "being written";
		}
		fs::last_write_time(stale, now - std::chrono::minutes(5), ec);
		const int before = (int)f.size();
		npc_cache_close();
		npc_cache_open(cdir.u8string(), newest2);
		npc_cache_flush();
		std::vector<fs::path> left = files();
		const bool kept = (left.size() == 2) && (left[0].filename() == f[f.size() - 2].filename()) && (left[1].filename() == f[f.size() - 1].filename());
		std::printf("  a cap of the two newest: %i -> %i, the newest kept %s; tmp: cut short %s, being written %s; readme %s\n", before, (int)left.size(),
			kept ? "yes" : "NO", fs::exists(stale) ? "KEPT" : "gone", fs::exists(young) ? "kept" : "GONE", fs::exists(cdir / "readme.txt") ? "kept" : "GONE");
		npc_cache_close();
		npc_guest_drop();
		sdcDestroy(g1);
		sdcDestroy(g2);
		sdcDestroy(g3);
		sdcDestroy(g4);
		sdcDestroy(h);
		npc_host_forget();
	}

	// closed, as at the emulator's exit: the card goes with its label, which names no file
	sdcSetMemory(guest, "host", sdc_mem_create(SDC_PART), SDC_PART);
	sdcCloseFile(guest);
	std::printf("  closed in memory: %s\n", guest->image ? guest->image : "no card");
	sdcDestroy(guest);
	sdcDestroy(host);

	std::printf("== folder\n");
	// a folder's file that is gone: zeros at the guests', so no error at the host's either
	{
		const std::string file = dir + "/gone.bin";
		make_image(file, 5000, {0, 1, 2, 3});
		vFat* vf = vfat_create();
		vfat_set_root(vf, dir.c_str(), nullptr);
		vfat_add(vf, -1, "", 0, 0, 1);
		vfat_add(vf, 0, "gone.bin", 5000, 0, 0);
		vfat_build(vf, 0);
		SDCard* h = sdcCreate();
		sdcSetFolder(h, dir.c_str(), vf);
		unsigned char want[512], buf[512];
		FILE* f = fopen(file.c_str(), "rb");
		if (!f || !fread(want, 512, 1, f)) std::printf("  no file\n");
		if (f) fclose(f);
		unsigned lba = 0;
		while ((lba < h->maxlba) && (!vfat_read(vf, lba, buf) || memcmp(buf, want, 512))) lba++;
		vf_close_cached(vf);
		std::filesystem::remove(file);
		const int before = vfat_read(vf, lba, buf);
		npcManifest fm;
		uint32_t fp = 0;
		npc_host_manifest(h, &fm, &fp);
		SDCard* g = sdcCreate();
		send_parts(h, fm, nullptr, 70);
		make(g, wire(fm, 70), 70);
		unsigned char gb[512];
		memset(buf, 1, 512);
		memset(gb, 2, 512);
		const int after = vfat_read(vf, lba, buf) && sdc_read_lba(h, lba, buf);
		sdc_read_lba(g, lba, gb);
		std::printf("  the file is on the card: %s; read before a session %i, in it %i, the guest's %s\n",
			(lba < h->maxlba) ? "yes" : "NO", before, after, memcmp(buf, gb, 512) ? "DIFFERS" : "alike");
		npc_guest_drop();
		npc_host_forget();
		sdcDestroy(g);
		sdcDestroy(h);
	}

	std::printf("== own\n");
	own_parts(dir);

	std::printf("== extras\n");
	{
		npwPut o;
		npw_extras_put(o, {});
		std::printf("  none: %i byte\n", (int)o.b.size());
		std::vector<npwExtra> list = {{"later", false, {1, 2, 3}}, {"empty", false, {}}}, back;
		o.b.clear();
		npw_extras_put(o, list);
		npwGet g(o.b.data(), o.b.size());
		bool ok = npw_extras_get(g, &back) && !g.n && (back.size() == 2) && (back[0].name == "later") && (back[0].data == list[0].data);
		std::printf("  two not known: %s, lacking '%s'\n", ok ? "read" : "BROKEN", npw_extras_lack(back).c_str());
		list.push_back({"needed\n", true, {9}});
		o.b.clear();
		npw_extras_put(o, list);
		npwGet h(o.b.data(), o.b.size());
		ok = npw_extras_get(h, &back) && !h.n;
		std::printf("  one it cannot do without: %s, lacking '%s'\n", ok ? "read" : "BROKEN", npw_extras_lack(back).c_str());
		int taken = 0;
		for (size_t n = 0; n < o.b.size(); n++) {
			npwGet c(o.b.data(), n);
			taken += npw_extras_get(c, &back);
		}
		std::printf("  cut short: %i of %i taken\n", taken, (int)o.b.size());
	}
	return 0;
}
