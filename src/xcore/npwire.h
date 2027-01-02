#pragma once

// Netplay's sync messages on the link (docs/netplay-protocol.md, "Sync"): the bytes
// only, no machine and no link. Every message starts with its type. INPUT goes as a
// datagram at every frame end: the records the peer has not acknowledged, oldest
// first, so a lost one costs nothing; the rest go on the stream.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#define NPW_CHAN	1		// the link's channel sync is on
#define NPW_SLOTS	4		// = NP_SLOTS (npinput.h)
#define NPW_DGRAM	1100		// = NP_FRAG: a datagram's most

// The messages' format, raised by hand with any change to it. Not for a new field of a
// machine's own or the checksum's rules (NP_SUM_VER, szx_ext.c): np_print() has builds refuse
// each other by those. Nor for a new message, or a named extra at a STATE's end (npwExtra)
#define NP_PROTO	7

enum {
	NPW_INPUT = 1,	// datagram: [frame 4][sum frame 4][sum 8][lead 2][afford][acks n]{[slot][known to 4]}
			// [runs n]{[slot][first 4][count]{[len varint][record]}}
	NPW_HELLO,	// guest: [tag][version][commit][machine][NPHF_*][np_print 8], strings as [len varint][bytes];
			// the tag "n<NP_PROTO>.<core>" (buildinfo.h)
	NPW_REFUSE,	// host: [why: NPR_*][words], NPR_MACHINE's [the host's machine][its ROMs' names]
	NPW_STATE,	// host: the machine at a frame end, before its records (npsync.cpp)
	NPW_PLAY,	// guest: caught up, its slot may play
	NPW_PLAYING,	// host: [frame 4] the guest's slot plays from it
	NPW_HOLD,	// host: [why: NPH_*][frame 4] the session holds; a STATE past that frame ends it
	NPW_PAUSE,	// guest: [on] the host is asked to pause or go on, as ROSTER's NPGP_* lets it
	NPW_ROSTER,	// host: [n][this guest's row][guests' Pause: NPGP_*]{[id][slot, 255 none][role: NPRO_*]
			// [colour][name][tag][version][commit]}, the host's first (id 0, a guest's its link id)
	NPW_POINT,	// a pointer and its pen: [owner id, 255 the sender][flags: NPP_*][n]{[x 2][y 2]}
			// in quarter dots of the whole frame; a guest's go to the host, which puts its
			// id in and passes them on to everyone else
	NPW_PAUSED,	// host: [NPPA_*][seconds] its answer to a guest's PAUSE
	NPW_PEN,	// guest: [on] a player draws for a while: its slot stays, its hands off it; the
			// host shows it in ROSTER as its slot with role NPRO_NAV (a host before it ignores
			// this, and the guest takes its hands back)
	NPW_WAIT,	// host: [seconds left]{[name][why]} the game waits for the guests lost; none: no
			// more (a guest before it ignores this and shows the hold)
	NPW_CARD,	// host: the Next's SD card, before the STATE it goes with (npcard.cpp): a head
			// [0][serial 4][parts varint][deflated bytes varint], then each part
			// [1][serial 4][part varint][deflated]
	NPW_CARDWANT,	// guest: [serial 4][n varint]{[part varint]} the parts a STATE of serial lacks
	NPW_AGAIN,	// host: a new game starts, behind its STATE: a guest's snow notice starts again
};

// a slot; none, its pointer shown (navigator); none. A navigator with a slot: a player drawing
enum {NPRO_PLAY = 0, NPRO_NAV, NPRO_OBSERVE};
// a guest's Pause (a player's or a navigator's): only the host's; everyone's; a request to the host
enum {NPGP_OFF = 0, NPGP_ALL, NPGP_ASK};
// PAUSED: the request shown; asked again too soon (seconds to wait); turned down; given, the guest
// may go on; the pause is the host's
enum {NPPA_ASKED = 1, NPPA_WAIT, NPPA_NO, NPPA_YOURS, NPPA_HOSTS};

#define NPP_ON		1		// POINT: over the picture
#define NPP_PEN		2		// ...the button down: the points are a stroke's
#define NPP_STROKE	4		// ...a new stroke from the first point
#define NPP_MAX		64		// points in one message

#define NPHF_OBSERVE	1		// HELLO: it joins to observe, with no slot
#define NPHF_NAV	2		// ...to navigate: no slot, its pointer shown
#define NPHF_LIST	4		// ...it takes a new card's list alone in the middle of a session too, and asks

// a hold's reason; a guest takes one past its own as NPH_OTHER
enum {NPH_PAUSE = 1, NPH_LOADING, NPH_OTHER, NPH_FAST, NPH_LOST};

// STATE: the session's tape settings
#define NPT_AUTO	1		// auto play / stop
#define NPT_REWIND	2		// rewind at end
#define NPT_NEXT	4		// ...or the next tape of a set

// NPR_BUILD: a build before the tag, which compared commits; NPR_ROMS: unused; NPR_PROTO: another NP_PROTO;
// NPR_CARD: the host's Next card is a folder it did not send; NPR_FIELDS: the two builds hold that
// machine in other fields (np_print)
enum {NPR_BUILD = 1, NPR_MACHINE, NPR_ROMS, NPR_FULL, NPR_BROKEN, NPR_PROTO, NPR_CARD, NPR_FIELDS};

// little-endian bytes in and out
struct npwPut {
	std::vector<uint8_t> b;
	void u8(unsigned v) {b.push_back((uint8_t)v);}
	void u16(unsigned v) {u8(v & 0xff); u8((v >> 8) & 0xff);}
	void u32(uint32_t v) {for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (8 * i)));}
	void u64(uint64_t v) {for (int i = 0; i < 8; i++) b.push_back((uint8_t)(v >> (8 * i)));}
	void var(uint32_t v);
	void bytes(const uint8_t* p, size_t n) {b.insert(b.end(), p, p + n);}
	void str(const std::string& s) {var((uint32_t)s.size()); bytes((const uint8_t*)s.data(), s.size());}
};

struct npwGet {
	const uint8_t* p;
	size_t n;
	bool bad = false;		// read past the end or a broken varint: stays set
	npwGet(const uint8_t* data, size_t size) : p(data), n(size) {}
	bool have(size_t k) {if (bad || (n < k)) {bad = true; return false;} return true;}
	unsigned u8() {if (!have(1)) return 0; n--; return *p++;}
	unsigned u16() {unsigned lo = u8(); return lo | (u8() << 8);}
	uint32_t u32();
	uint64_t u64();
	uint32_t var();
	const uint8_t* bytes(size_t k) {if (!have(k)) return nullptr; const uint8_t* r = p; p += k; n -= k; return r;}
	std::string str();
};

// A STATE's end: [n varint]{[name][must][bytes]}, what is added to it with no raise: "cyls", and
// what later builds send. A side passes over one it does not know, but with must set it cannot run
// the machine without it
struct npwExtra {
	std::string name;
	bool must = false;
	std::vector<uint8_t> data;
};
#define NPW_EXTRAS_MAX	64
void npw_extras_put(npwPut& o, const std::vector<npwExtra>& list);
bool npw_extras_get(npwGet& g, std::vector<npwExtra>* list);	// false: broken
// the first with must (this build sends and knows none such), its name for the log; empty: none
std::string npw_extras_lack(const std::vector<npwExtra>& list);

struct npwRecord {
	int slot;
	uint32_t frame;
	std::vector<uint8_t> rec;
};

struct npwInput {
	uint32_t frame = 0;		// the frame end the sender stands at
	uint32_t sumFrame = 0;		// a final frame end's checksum, 0: none
	uint64_t sum = 0;
	int16_t lead = 0;		// how far ahead of the peer the sender finds itself, 1/16 frames
	uint8_t afford = 0;		// the frames the sender can run again within its frame's time
	std::vector<std::pair<int, uint32_t>> acks;	// slot, every record to this frame known
	std::vector<npwRecord> recs;	// in frame order within a slot
};

// The records one side sends one peer, from the first the peer has not acknowledged
class npwOut {
	public:
		// the next record of a slot (frames in order, from first)
		void add(int slot, uint32_t frame, const uint8_t* rec, size_t len);
		// the peer knows the slot to this frame
		void ack(int slot, uint32_t knownTo);
		void clear();
		size_t pending(int slot) const {return q[slot & 3].size();}
		// one datagram: as many records as fit, oldest first, slot by slot
		std::vector<uint8_t> datagram(const npwInput& head) const;
	private:
		std::deque<npwRecord> q[NPW_SLOTS];
};

// false when the bytes are broken (then nothing of it is to be used)
bool npw_input_read(const uint8_t* data, size_t size, npwInput* out);
