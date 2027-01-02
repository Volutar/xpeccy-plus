#pragma once

// Netplay's SD card: the host's card as the machine sees it, cut into parts of SDC_PART
// sectors (1 MB), each with a hash. The host keeps the hashes, a part read again once the
// machine wrote into it; a peer gets the parts it lacks before the STATE they belong to, and
// the guest puts the card together in memory (docs/netplay-protocol.md, "The SD card").
// No Qt here: tests/npcard runs it as it is.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../libxpeccy/sdcard.h"

struct npwPut;
struct npwGet;

#define NPC_PARTS_MAX	256			// non-empty parts of a card at most: 256 MB (gate 1)
#define NPC_IMAGE_MAX	(4ull << 30)		// a host's own image file at most
#define NPC_SECTORS_MAX	(64u << 20)		// the largest card: 32 GB
#define NPC_PART_BYTES	(SDC_PART * 512)
#define NPC_HELD_MAX	(NPC_PARTS_MAX + 64)	// a guest's parts at most, the machine's writes with them: 320 MB
#define NPC_WANT_MAX	3			// a guest's asks for parts in a row before it gives up
#define NPC_LIST_MAX	32			// ...and STATEs in a row that lacked parts and answered no ask
#define NPC_LIST_MIN	8			// parts worth a list first in the session, and a look in the guest's own System/Next
#define NPC_OWN_MISSES	8			// parts in a row not the host's that end that look

struct npcHash {
	uint8_t b[16];
	bool operator==(const npcHash& o) const;
	bool operator!=(const npcHash& o) const {return !(*this == o);}
};

// what a STATE says of the card: its size and every non-empty part's hash
struct npcManifest {
	uint32_t sectors = 0;
	uint32_t end = 0;		// sectors from here on read as FF (a short image file's end)
	uint8_t ro = 0;			// 1: takes no writes whatever its lock switch (which the SZX carries)
	std::vector<std::pair<uint32_t, npcHash>> parts;	// part index increasing
};

// a STATE's card field: none (the host's Next has none), the card, or one not sent and why
enum {NPC_NONE = 0, NPC_CARD, NPC_FOLDER, NPC_BIG};

// serial: NPW_CARD's that came before it with its parts; parts: NPC_BIG's non-empty parts
void npc_put(npwPut& o, int kind, const npcManifest& m, uint32_t serial, uint32_t parts);
// false: broken or out of bounds
bool npc_get(npwGet& g, int* kind, npcManifest* m, uint32_t* serial, uint32_t* parts);
// NPW_CARD's head and a part, for the host to send
void npc_head_put(npwPut& o, uint32_t serial, uint32_t parts, uint32_t bytes);
void npc_part_put(npwPut& o, uint32_t serial, uint32_t part, const std::vector<uint8_t>& deflated);

// a part deflated, shared by the host's cache and the messages made of it
typedef std::shared_ptr<const std::vector<uint8_t>> npcPart;

// the bytes' hash
npcHash npc_hash(const uint8_t* data, size_t n);
// a part's sectors on a card this big (the last may be short)
uint32_t npc_part_sectors(uint32_t sectors, uint32_t part);

// --- host ---

// The host keeps each part's hash and its deflated bytes, read again once the machine writes
// into it. Everything here is under the caller's lock on the machine: the worker below takes it
// for a part's read alone.

// a card a host can send: an image or a folder volume read, within NPC_SECTORS_MAX
bool npc_host_card(SDCard* sdc);
// the card now, parts not read yet or written read here; false: none, or over NPC_PARTS_MAX
// (*parts counted no further than past it)
bool npc_host_manifest(SDCard* sdc, npcManifest* m, uint32_t* parts);
// parts deflated, in order: from the cache, or read here and deflated on threads
bool npc_host_parts(SDCard* sdc, const std::vector<uint32_t>& parts, std::vector<npcPart>* out);
// the hashes and the parts forgotten: the card is read again whole next time
void npc_host_forget();

// The card read ahead, while the machine runs: a worker of the caller's takes the next part not
// read (under the lock), makes it - hashed, deflated - outside it, and puts it under the lock
// again, kept unless the machine wrote into it meanwhile
struct npcWarm {
	SDCard* sdc = nullptr;		// compared, never read: the card may be gone by the put
	unsigned gen = 0;
	uint32_t part = 0;
	uint32_t sectors = 0;		// the part's
	uint32_t end = 0;
	std::vector<uint8_t> raw;
	bool blank = false;
	npcHash hash;
	npcPart z;
};
// false: every part is read (or is being read), or the card holds more than NPC_PARTS_MAX
bool npc_warm_take(SDCard* sdc, npcWarm* w);
void npc_warm_make(npcWarm* w);		// outside the lock
void npc_warm_put(npcWarm* w);
// every part of this card read since it came in (the machine's writes since are read at a STATE),
// or as many as tell it is over NPC_PARTS_MAX
bool npc_host_warm(SDCard* sdc);
bool npc_host_big(SDCard* sdc);		// read past NPC_PARTS_MAX: no guest gets it

// the write hook (sdc_written): installed once
void npc_install();

// --- guest ---

// an NPW_CARD (g past its type): 1 a head, 2 a part, 0 broken (what came of it dropped)
int npc_guest_in(npwGet& g);
// *got/*total: deflated bytes so far and in all
void npc_guest_progress(uint32_t* serial, uint64_t* got, uint64_t* total, int* parts, int* of);
void npc_guest_drop();		// ...and the parts kept from an earlier try
size_t npc_guest_kept();		// those parts, counted

// a STATE's card from parts that came, kept and held: *out (the caller's), or *want; neither: no memory
bool npc_guest_make(uint32_t serial, const npcManifest& m, SDCard* sdc, sdcMem** out, std::vector<uint32_t>* want);

// The parts a guest has in a System/Next of its own: the volume a program's card is made as, with
// no program on it, holds System/Next's parts just as the host's does (vFat.baseFirst). Nothing
// of the host's names or places goes into it: a part is taken by its hash alone
struct npcOwn {
	struct part {
		uint32_t part;
		npcHash h;
		uint8_t* buf;		// NPC_PART_BYTES
	};
	std::vector<part> got;
	npcOwn() {}
	~npcOwn();
	npcOwn(const npcOwn&) = delete;
	npcOwn& operator=(const npcOwn&) = delete;
};
// the parts of m in want that vf reads as, out of want once found; on any thread, vf the caller's
// alone. stop: asked as it reads, true ends it. Nothing is read when m is of another size, and no more
// than the first part (the partition table) when m's is another: a card made elsewhere. The look ends
// after NPC_OWN_MISSES parts in a row that are not m's: another release, an older layout, or the
// program's own files
void npc_own_find(const npcManifest& m, std::vector<uint32_t>* want, vFat* vf, const std::function<bool()>& stop, npcOwn* own);
// a file read through and thrown away, to have it in the system's cache; stop: asked as it reads
void npc_file_ahead(const vfHost& host, const char* path, const std::function<bool()>& stop);
// Beside the find, while it lives: vf's files read through by threads of its own, so that the find has them
// from the system's cache - the first open of thousands of files, each scanned for viruses, takes seconds
struct npcAhead {
	npcAhead(vFat* vf, const std::function<bool()>& stop);		// stop: asked on those threads too
	~npcAhead();
	npcAhead(const npcAhead&) = delete;
	npcAhead& operator=(const npcAhead&) = delete;
private:
	struct work;
	std::unique_ptr<work> w;
};
// ...kept for the next npc_guest_make, on its thread: those in want, out of it then, that are
// still m's (the newest STATE's). How many; the rest go
int npc_own_put(const npcManifest& m, std::vector<uint32_t>* want, npcOwn* own);

// The guest's parts on disk, between links and sessions: <dir>/<32 hex>.z holds a part's deflated
// bytes as they came, named by the hash of what they inflate to, written by a thread of its own
// once the part checked out against a STATE; the least recently used go past the cap
#define NPC_CACHE_MAX	(1ull << 30)	// gate 1
void npc_cache_open(const std::string& dir, uint64_t cap);	// UTF-8
void npc_cache_close();		// what is queued is written first
void npc_cache_flush();		// tests: until the queue is written
// the parts of m in want looked up there, outside the lock (disk reads): each that inflates to
// its hash is kept for the next npc_guest_make, one that does not is deleted. How many found
int npc_cache_fill(const npcManifest& m, const std::vector<uint32_t>& want);
