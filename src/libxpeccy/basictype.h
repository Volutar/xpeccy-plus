#pragma once

// BASIC typed letter by letter on the 48 BASIC ROM (basictype.c)

#ifdef __cplusplus
extern "C" {
#endif

#include "spectrum.h"

int btype_set(Computer* comp, int on);		// the trap pages marked or not; 1: they were not so
void btype_redraw(Computer* comp);		// after that: the ROM draws its cursor again. Writes RAM
void btype_fetch(Computer* comp, int adr);	// an opcode fetch on a marked page

#ifdef __cplusplus
}
#endif
