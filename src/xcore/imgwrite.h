#pragma once

// A disk or a tape into its image file from a copy, on a thread: built, read back, compared, put
// in the old one's place. No Qt: the bench runs it. When and for which media: mediasave.cpp

#include <string>
#include <vector>

#include "../libxpeccy/spectrum.h"
#include "../libxpeccy/fileout.h"
#include "../libxpeccy/filetypes/filetypes.h"

enum {
	IW_NONE = 0,		// a format that keeps less than the disk or tape has, or has no saver
	IW_TRD,
	IW_UDI,
	IW_DSK,
	IW_HFE,
	IW_TAP
};

// a disk's format
struct iwFormat {
	int id;
	const char* ext;
	diskReader read;
	unsigned char* (*build)(Floppy*, size_t*);
};
const iwFormat* iw_format(int id);	// nullptr: not a disk's

enum {
	IW_OK = 0,
	IW_FAIL,		// the host did not take it; the old file is whole
	IW_LOSS,		// the format cannot hold what is there
	IW_OTHER,		// another program has written the file since
	IW_GONE,		// no file there now
	IW_RDONLY,
	IW_OVER			// only writing it over would do, which could lose both the old and the new
};

struct iwJob {
	int format = IW_NONE;
	std::string path;
	Floppy* disk = nullptr;			// the copy, freed by iw_run()
	std::vector<unsigned char> tape;	// the TAP itself
	xFileStamp was = {};			// the file has to be this one still, and is `now` after
	xFileStamp now = {};
	int res = IW_OK;
};

void iw_run(iwJob*);

// Blocks from the given one on into a TAP's bytes, about max bytes of them; the next block to go on
// from, -1: one a TAP does not hold
int iw_tape_take(Tape*, int from, size_t max, std::vector<unsigned char>*);

// When: a second after the last write, or five after the first when it writes on and on. After a save
// that came to nothing: with the next write, or later
#define IW_QUIET_MS	1000
#define IW_MOST_MS	5000
#define IW_AGAIN_MS	30000	// after a write the host did not take, or a refusal

struct iwClock {
	bool on = false;
	unsigned seen = 0;
	long long first = 0;
	long long last = 0;
	bool bad = false;		// the last save came to nothing...
	unsigned tried = 0;		// ...of this count
	long long again = 0;		// ...and that count waits till then
	void step(unsigned count, long long now);	// count moves with every write
	void clear() {on = false;}
	void failed(unsigned count, int res, bool over, long long now);	// over: nothing was being written
	bool quiet(long long now) const {return on && (now - last >= IW_QUIET_MS);}
	bool due(long long now) const {
		return on && ((now - last >= IW_QUIET_MS) || (now - first >= IW_MOST_MS)) && !(bad && (seen == tried) && (now < again));
	}
};
