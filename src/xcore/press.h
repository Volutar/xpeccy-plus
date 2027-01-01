// Keys, joysticks and buttons pressed by name: --bench-keys, --np-keys

#pragma once

#include <string>

#include "../libxpeccy/spectrum.h"

enum {PRS_KEYS = 0, PRS_JOY, PRS_JOYB, PRS_NMI, PRS_PC, PRS_POWER, PRS_RESET, PRS_TURBO};

#define PRESS_HOLD	4	// frames a press is held when none are given

struct xPress {
	int kind = PRS_KEYS;
	int mask = 0;		// XJ_* for a joystick
	int id = 0;		// the key id of a PC key
	std::string keys;
};

// Matrix names as autostart types them, '_' for space; "joy:" or "joyb:" and joystick rows
// as a .pad names them (up, fire2...) joined by '+' are the two joysticks, "nmi" is the NMI
// button, and "pc:" and a keymap name (UP, F1) is a PC key, scancodes and all; "turbo" is
// the board's turbo switch, one step on; "reset" is the plain reset (the Reset button),
// "power" the Hard Reset. A name not known presses nothing
xPress press_parse(const std::string& key);
// on the emulation's thread or under emu_lock; in a netplay session as the player's own
void press_set(Computer*, const xPress&, int down);
