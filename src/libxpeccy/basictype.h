#pragma once

// BASIC typed letter by letter on the 48 BASIC ROM (basictype.c)

#ifdef __cplusplus
extern "C" {
#endif

#include "spectrum.h"

int btype_set(Computer* comp, int on);		// marks the trap pages or not; 1 if that changed them
void btype_redraw(Computer* comp);		// the ROM draws its cursor again; writes RAM, so never in a session
void btype_fetch(Computer* comp, int adr);	// an opcode fetch on a marked page

#ifdef __cplusplus
}
#endif
