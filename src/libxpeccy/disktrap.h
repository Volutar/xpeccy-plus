#pragma once

// Fast disk access's ROM traps: TR-DOS's and +3DOS's own delays end at once, and a
// sector's bytes go to memory in one go (disktrap.c)

#include "spectrum.h"

extern int dtrap_off;			// tests: the controller fast, the ROM's code run as it is

void dtrap_arm(Computer* comp);		// the trap pages marked or not, as the switch says
void dtrap_fetch(Computer* comp, int adr);	// an opcode fetch on a marked page
