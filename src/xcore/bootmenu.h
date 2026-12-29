#pragma once

#include <cstdint>
#include <vector>

#include "../libxpeccy/spectrum.h"

// The file menu of a TR-DOS disk with no boot (libxpeccy/trdosboot.h, TDB_MENU), drawn into the
// machine's picture while the machine is held. Emulation thread, under the lock, but bootmenu_on() and
// bootmenu_point(): any thread, no lock held.

#define BOOTMENU_COLOR	"#4074ff"	// the cursor's; the panel and its line are made of it

// The machine is held (tdb_held): the menu stands in for it from here. Not at once while an
// autostart still types or a rewind is asked for; the machine asks again
void bootmenu_open(Computer*);
int bootmenu_on();
// The cells of the screen it is over in bufimg, for Crisp Text to leave alone; null: none
const std::vector<uint8_t>* bootmenu_cells();
// Paused: the picture made again, as with new colors; false: the machine is not held any more
bool bootmenu_redraw(Computer*, void (*prep)(Computer*, void*));	// prep as emu_draw_ahead's
// The window's pointer at a dot of the frame (vid->full), or a click there, or its wheel, steps
// down: true if it is on the menu
enum {BMP_MOVE, BMP_CLICK, BMP_WHEEL};
bool bootmenu_point(Computer*, int x, int y, int act, int steps = 0);
// As rewind_play(): 0 it is closed and the machine goes on, 1 a sound sample, 2 a new picture too.
// each: a picture a call and no sound (the bench)
int bootmenu_play(Computer*, bool each);
