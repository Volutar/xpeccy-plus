#pragma once

// Fast disk access's ROM traps (disktrap.c)

#include "spectrum.h"
#include "fdc.h"

#define DTRAP_PG_BOOT	0x18		// TR-DOS's search for boot (trdosboot.c), fast disk access or not
#define DTRAP_PG_CMD	0x03		// a command's start
#define DTRAP_PG_END	0x01		// and its end

extern int dtrap_off;			// tests: the ROM's code run as it is

int dtrap_rom_is(Computer*, int adr, const unsigned char* code, int len);	// the ROM's code at adr, byte for byte
void dtrap_arm(Computer* comp);			// the trap pages marked as the switch and the interface say
void dtrap_fetch(Computer* comp, int adr);	// an opcode fetch on a marked page

// Before a step: the trap pages as the switch and the interface want them now, whatever
// state, machine or switch came in since
static inline void dtrap_sync(Computer* comp) {
	int type = (fdcFlag & FDC_FAST) ? comp->dif->type : DIF_NONE;
	const unsigned char* t = comp->mem->m1trap;
	if ((!(t[0x3e] & M1T_DISK) != (type != DIF_BDI)) || (!(t[0x20] & M1T_DISK) != (type != DIF_P3DOS))
			|| (!(t[DTRAP_PG_BOOT] & M1T_TRDOS) != (comp->dif->type != DIF_BDI)))
		dtrap_arm(comp);
}
