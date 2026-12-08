#pragma once

// Netplay's SD card: the host's card as the machine sees it, cut into parts of SDC_PART
// sectors (1 MB), each with a hash. The host keeps the hashes, a part read again once the
// machine wrote into it; a peer gets the parts it lacks before the STATE they belong to, and
// the guest puts the card together in memory (docs/netplay-protocol.md, "The SD card").
// No Qt here: tests/npcard runs it as it is.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../libxpeccy/sdcard.h"

struct npwPut;
struct npwGet;

#define NPC_PARTS_MAX	256			// non-empty parts of a card at most: 256 MB (gate 1)
#define NPC_IMAGE_MAX	(4ull << 30)		// a host's own image file at most
#define NPC_SECTORS_MAX	(64u << 20)		// the largest card: 32 GB
#define NPC_PART_BYTES	(SDC_PART * 512)
#define NPC_WANT_MAX	3			// a guest's asks for parts in a row before it gives up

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

// the bytes' hash
npcHash npc_hash(const uint8_t* data, size_t n);
// a part's sectors on a card this big (the last may be short)
uint32_t npc_part_sectors(uint32_t sectors, uint32_t part);

// --- host ---

// the card as the machine sees it now; *parts: its non-empty parts. Parts not read since the
// machine wrote to them (or since the card changed) are read again. False: no card, or more
// than NPC_PARTS_MAX non-empty parts (*parts says how many, counted to NPC_PARTS_MAX + 1)
bool npc_host_manifest(SDCard* sdc, npcManifest* m, uint32_t* parts);
// parts as they read now, deflated (out: one each, in order); read here, deflated on threads
bool npc_host_parts(SDCard* sdc, const std::vector<uint32_t>& parts, std::vector<std::vector<uint8_t>>* out);
// the hashes forgotten: the card is read again whole next time
void npc_host_forget();

// the write hook (sdc_written): installed once
void npc_install();

// --- guest ---

// an NPW_CARD as it comes (g past its type): 1 a head, 2 a part, 0 broken or out of bounds
// (dropped, with what came of that serial)
int npc_guest_in(npwGet& g);
// *got/*total: deflated bytes so far and in all
void npc_guest_progress(uint32_t* serial, uint64_t* got, uint64_t* total, int* parts, int* of);
void npc_guest_drop();		// ...and the parts kept from an earlier try

// The card a STATE of serial says, from the parts that came (those of an earlier try too) and
// the card in (sdc, a card in memory): *out the card made (the caller's), or the parts lacking
// in *want. False with *want empty: no memory
bool npc_guest_make(uint32_t serial, const npcManifest& m, SDCard* sdc, sdcMem** out, std::vector<uint32_t>* want);
