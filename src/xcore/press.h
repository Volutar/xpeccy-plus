// Keys, joysticks and buttons pressed by name: --bench-keys, --np-keys, and the commands
// press, joy, joyb and release

#pragma once

#include <string>
#include <QString>

#include "../libxpeccy/spectrum.h"

enum {PRS_KEYS = 0, PRS_JOY, PRS_JOYB, PRS_NMI, PRS_PC, PRS_POWER, PRS_RESET, PRS_TURBO};

#define PRESS_HOLD	4	// frames --bench-keys holds a press when none are given
#define PRESS_MAX	3000	// the most a command holds one: a minute
#define PRESS_COUNT	16	// keys and joysticks the commands hold at once

struct xPress {
	int kind = PRS_KEYS;
	int mask = 0;		// XJ_* for a joystick
	int id = 0;		// the key id of a PC key
	keyEntry ent = {};	// ...and what it pressed, by the layout and the grab of then: let go of the same way
	int grab = 0;
	std::string keys;
	std::string bad;	// the first word that is no joystick row
};

// Matrix names as autostart types them, '_' for space; "joy:" or "joyb:" and joystick rows
// as a .pad names them (up, fire2...) joined by '+' are the two joysticks, "nmi" is the NMI
// button, and "pc:" and a keymap name (UP, F1) is a PC key, scancodes and all; "turbo" is
// the board's turbo switch, one step on; "reset" is the plain reset (the Reset button),
// "power" the Hard Reset. A name not known presses nothing
xPress press_parse(const std::string& key);
// on the emulation's thread or under emu_lock; in a netplay session as the player's own
void press_set(Computer*, xPress&, int down);

// The commands' presses, all under emu_lock: each goes down at the machine's next frame end
// and up that many frame ends later, whatever the speed, or with 0 when it is let go of;
// paused, the count stands. A joystick's new press takes the place of its last.
// Both say why not, empty when it will be. press_release: keys as press_parse() takes them,
// "joy", "joyb", or "all"
QString press_add(Computer*, const QString& key, int frames);
QString press_release(const QString& key);
void press_start(Computer*);		// what waits for a frame end, now: a paused machine is about to run
void press_frame(Computer*);		// the emulation's, at a frame end, before the session takes its input
void press_drop(Computer*);		// all of them up and forgotten
void press_again(Computer*);		// every key of the machine was let go of: the ones still held down again
void press_keep(Computer*);		// a session goes on with them down in the machine: into its slot
bool press_typing();			// one of them is a key
