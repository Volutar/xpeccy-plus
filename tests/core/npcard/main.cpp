// npcard-bench: netplay's SD card (src/xcore/npcard.cpp) from the host's card to a guest's
// in memory - the parts' manifest on the wire and back, the card made from the parts sent and
// the card in, every sector read alike on both sides; writes on both, a guest's own drift and
// its want, a short image's FF end and a write past it; then 2000 broken messages. Takes a
// scratch folder for its image files.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../../../src/xcore/npcard.h"
#include "../../../src/xcore/npwire.h"
#include "xhash.h"

extern "C" int sdcWrSector(SDCard*);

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
	std::vector<std::vector<uint8_t>> z;
	if (!npc_host_parts(host, send, &z)) std::printf("  parts not read\n");
	uint32_t total = 0;
	for (const auto& x : z) total += (uint32_t)x.size();
	npwPut h;
	npc_head_put(h, serial, (uint32_t)send.size(), total);
	npwGet g(h.b.data() + 1, h.b.size() - 1);
	if (npc_guest_in(g) != 1) std::printf("  head refused\n");
	for (size_t i = 0; i < send.size(); i++) {
		npwPut o;
		npc_part_put(o, serial, send[i], z[i]);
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
	std::vector<std::vector<uint8_t>> z;
	npc_host_parts(host, {m.parts[0].first}, &z);
	npwPut part;
	npc_part_put(part, 9, m.parts[0].first, z[0]);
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
	// closed, as at the emulator's exit: the card goes with its label, which names no file
	sdcSetMemory(guest, "host", sdc_mem_create(SDC_PART), SDC_PART);
	sdcCloseFile(guest);
	std::printf("  closed in memory: %s\n", guest->image ? guest->image : "no card");
	sdcDestroy(guest);
	sdcDestroy(host);
	return 0;
}
