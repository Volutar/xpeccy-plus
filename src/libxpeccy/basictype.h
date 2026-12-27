#pragma once

// BASIC typed letter by letter on the 48 BASIC ROM (basictype.c)

#ifdef __cplusplus
extern "C" {
#endif

#include "spectrum.h"

void btype_set(Computer* comp, int on);		// the trap pages marked or not
void btype_redraw(Computer* comp);		// the switch turned: the ROM draws its cursor again
void btype_fetch(Computer* comp, int adr);	// an opcode fetch on a marked page

#ifdef __cplusplus
}
#endif
