#pragma once

#include <QList>
#include <QString>
#include <vector>

#include "../libxpeccy/spectrum.h"

// The Watcher's watches: a list and a place over the picture for each image, kept in
// <config>/watches.json. The GUI thread's, but for watches_take().

enum {WSZ_BYTE = 0, WSZ_WORD, WSZ_DUMP, WSZ_COUNT};
#define WATCH_DUMP 8		// bytes in a dump
enum {WFM_HEX = 0, WFM_DEC, WFM_SIGNED, WFM_COUNT};
enum {WCR_LEFT_TOP = 0, WCR_RIGHT_TOP, WCR_LEFT_BOTTOM, WCR_RIGHT_BOTTOM, WCR_COUNT};

struct xWatch {
	int type = 0;		// 0: CPU addresses, MEM_RAM/MEM_ROM: physical memory
	QString exp;
	QString name;		// over the picture; empty: the expression
	int size = WSZ_BYTE;
	int format = WFM_HEX;	// not a dump's: its bytes are always hex
	bool shown = false;	// over the picture
};

// the block: the picture's corner it goes by and how far from it, in the machine's pixels
struct xWatchPlace {
	bool set = false;	// not moved yet: where it goes at first
	int corner = WCR_LEFT_TOP;
	double x = 0;
	double y = 0;
};

// what the shown watches read at a frame's end
struct xWatchVal {
	bool ok = false;		// the expression could be worked out
	unsigned char byte[WATCH_DUMP] = {};
};
struct xWatchVals {
	unsigned gen = 0;		// the list they are of (watches_gen)
	std::vector<xWatchVal> val;	// a shown watch each
};

struct xWatchLine {
	QString name;
	QString value;
};

void watches_init();			// the list for no image, at the start
void watches_follow();			// once a tick: the list of the game that runs now (game_now)
const QList<xWatch>& watches_list();
void watches_add(const xWatch&);
void watches_set(int idx, const xWatch&);
void watches_del(int idx);
// A session's, in place of the list. hash, name: the game they are for (watches_game), images: the
// session's. When another game runs, they are shown over it till one is opened, and its own list
// stays saved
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
