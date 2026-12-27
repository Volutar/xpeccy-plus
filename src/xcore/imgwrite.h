#pragma once

// A disk or a tape into its image file while the machine runs on: a copy taken under the lock,
// then the file built, read back and compared on a thread, and only then put in the old one's
// place. No Qt here, so the bench runs it as it is. When and for which media: mediasave.cpp

#include <string>
#include <vector>

#include "../libxpeccy/spectrum.h"

enum {
	IW_NONE = 0,		// a format that keeps less than the disk or tape has, or has no saver
	IW_TRD,
	IW_UDI,
	IW_DSK,
	IW_HFE,
	IW_TAP
};

enum {
	IW_OK = 0,
	IW_FAIL,		// the host did not take it; the old file is whole
	IW_LOSS,		// the format cannot hold what is there
	IW_OTHER		// the file is not the one it was: another program wrote it, or it is gone
};

// a file as it was last seen; size -1: none
struct iwStamp {
	long long size = -1;
	long long time = 0;
	bool operator==(const iwStamp& s) const {return (size == s.size) && (time == s.time);}
	bool operator!=(const iwStamp& s) const {return !(*this == s);}
};
iwStamp iw_stamp(const char* path);

struct iwJob {
	int format = IW_NONE;
	std::string path;
	Floppy* disk = nullptr;			// the copy, freed by iw_run()
	std::vector<unsigned char> tape;	// the TAP itself
	iwStamp was;				// the file has to be this one still, and is `now` after
	iwStamp now;
	int res = IW_OK;
};

void iw_run(iwJob*);

// Blocks from the given one on into a TAP's bytes, about max bytes of them; the next block to go on
// from, -1: one a TAP does not hold
int iw_tape_take(Tape*, int from, size_t max, std::vector<unsigned char>*);

// When: a second after the last write, or five after the first when it writes on and on
#define IW_QUIET_MS	1000
#define IW_MOST_MS	5000

struct iwClock {
	bool on = false;
	unsigned seen = 0;
	long long first = 0;
	long long last = 0;
	void step(unsigned count, long long now);	// count moves with every write
	void clear() {on = false;}
	bool quiet(long long now) const {return on && (now - last >= IW_QUIET_MS);}
	bool due(long long now) const {return quiet(now) || (on && (now - first >= IW_MOST_MS));}
};
