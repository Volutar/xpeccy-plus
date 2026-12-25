#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <vector>

#include "../libxpeccy/spectrum.h"

// The Watcher's watches: a list and a place over the picture for each image, kept in
// <config>/watches.json. The GUI thread's, but for watches_take().

enum {WUT_CPU = 0, WUT_RAM = MEM_RAM, WUT_ROM = MEM_ROM, WUT_COUNT};	// CPU addresses or physical memory
enum {WSZ_BYTE = 0, WSZ_WORD, WSZ_DUMP, WSZ_COUNT};
#define WATCH_DUMP 8		// bytes in a dump
enum {WFM_HEX = 0, WFM_DEC, WFM_SIGNED, WFM_COUNT};
enum {WCR_RIGHT = 1, WCR_BOTTOM = 2, WCR_COUNT = 4};	// a corner is these bits, 0: left top

// the words of watches.json and of a session, by the ids
static const char* const watchTypes[WUT_COUNT] = {"cpu", "ram", "rom"};
static const char* const watchSizes[WSZ_COUNT] = {"byte", "word", "dump"};
static const char* const watchFormats[WFM_COUNT] = {"hex", "decimal", "signed"};
template <int N> int watch_word_id(const char* const (&words)[N], const QString& word) {	// -1: none of them
	for (int i = 0; i < N; i++)
		if (word == QLatin1String(words[i])) return i;
	return -1;
}

// a list from a file is held to these
#define WATCH_MAX 64		// watches in a list
#define WATCH_NAME_MAX 24	// as in the Watcher's editor (wch_new.ui), and the next
#define WATCH_EXP_MAX 256
#define WATCH_HASH_MAX 64

struct xWatch {
	int type = WUT_CPU;
	QString exp;
	QString name;		// over the picture; empty: the expression
	int size = WSZ_BYTE;
	int format = WFM_HEX;	// not a dump's: its bytes are always hex
	bool shown = false;	// over the picture
};

// the block: the picture's corner it goes by and how far from it, in the machine's pixels
struct xWatchPlace {
	bool set = false;	// not moved yet: where it goes at first
	int corner = 0;		// WCR_*
	double x = 0;
	double y = 0;
};

// what the shown watches read at a frame's end
struct xWatchVal {
	bool ok = false;		// the expression could be worked out
	unsigned char byte[WATCH_DUMP] = {};
	bool operator==(const xWatchVal& v) const {return (ok == v.ok) && std::equal(byte, byte + WATCH_DUMP, v.byte);}
};
struct xWatchVals {
	unsigned gen = 0;		// the list they are of (watches_gen)
	std::vector<xWatchVal> val;	// a shown watch each
	bool operator==(const xWatchVals& v) const {return (gen == v.gen) && (val == v.val);}
};

struct xWatchLine {
	QString name;
	QString value;
};

// what a Debugger session (.xdbg) says besides its labels, marks and breakpoints
struct xSession {
	QString machine;
	QStringList media;		// DRIVE, a tab, PATH; -1 the deck or the slot
	QList<xWatch> watches;
	QString hash;			// the game they are for, and its file name
	QString name;
};

// a file's: the name cut to its length; false: an expression too long, or none
inline bool watch_fit(xWatch* w) {
	w->name.truncate(WATCH_NAME_MAX);
	if (!w->name.isEmpty() && w->name.at(w->name.size() - 1).isHighSurrogate()) w->name.chop(1);
	return !w->exp.isEmpty() && (w->exp.size() <= WATCH_EXP_MAX);
}

void watches_init();			// the list for no image, at the start
void watches_follow();			// once a tick: the list of the game that runs now (game_now)
const QList<xWatch>& watches_list();
void watches_add(const xWatch&);
void watches_set(int idx, const xWatch&);
void watches_del(int idx);
// a session's in place of the list; over another game, till one is opened
void watches_put(const QList<xWatch>&, const QString& hash, const QString& name, const QStringList& images);
QString watches_game(QString* name);	// the game the list is for: its image's hash and file name
bool watches_of(const QString& image);	// it was opened from here
void watches_back(const QString& hash);	// the list as it was before a quick load; empty: no image's
void watches_close();			// at the exit: what the file does not have yet
xWatchPlace watches_place();
void watches_place_set(const xWatchPlace&);
unsigned watches_gen();			// another after each change of the list
unsigned watches_loads();		// ...and after each list from the file
int watches_shown();			// how many go over the picture; any thread

int watch_byte(Computer*, int type, int adr);	// read as the watch's type says, nothing disturbed

// under emu_lock, any thread
void watches_take(Computer*, xWatchVals*);
// the lines to draw: nothing when the values are of another list
QList<xWatchLine> watches_lines(const xWatchVals&);
xWatchVals frame_shown_watches();	// ethread.cpp: of the picture shown
