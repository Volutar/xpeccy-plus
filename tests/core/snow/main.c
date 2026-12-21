// Headless ULA snow bench: the snow left out of the picture (vid_snow_hide, a
// netplay side's Turn Off for Now) against a machine that snows and one that
// does not. The picture must be the second's in every frame, all else the first's.
//
//	snow-bench

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "cpu/Z80/z80.h"

#define FRAMES	60

static int failures;

static void check(const char* name, const char* what, int ok) {
	printf("%s: %s: %s\n", name, what, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static unsigned long long mix(unsigned long long h, const void* p, size_t n) {
	const unsigned char* b = p;
	while (n--) h = (h ^ *b++) * 0x100000001b3ull;
	return h;
}

typedef struct {
	unsigned long long pic[FRAMES], mach[FRAMES];
	int hits;
} run;

// NOPs and register loads in upper RAM with I in the screen's bank
static const unsigned char prog[] = {
	0x3e, 0x40, 0xed, 0x47,		// ld a,#40 : ld i,a
	0x21, 0x00, 0x40,		// ld hl,#4000
	0x00, 0x7e, 0x2c, 0x00,		// loop: nop : ld a,(hl) : inc l : nop
	0xd3, 0xfe, 0x18, 0xf8,		// out (#fe),a : jr loop
};

static void one(const char* hw, int early, int snow, int hide, run* r) {
	Computer* comp = compCreate();
	if (!compSetHardware(comp, hw)) {
		fprintf(stderr, "no %s core\n", hw);
		exit(1);
	}
	memSetSize(comp->mem, MEM_128K, MEM_32K);
	compSetBaseFrq(comp, 3.5);
	xhost_time_fixed = 1759665600;
	comp->vid->ula->early = early;
	comp_set_cont_pattern(comp, CONT_PATA);
	comp_set_cont(comp, 1);
	comp_power_on(comp);
	compReset(comp, RES_DEFAULT);		// takes the video mode by the pattern
	for (int i = 0; i < 256; i++)
		comp->vid->pal[i] = 0xff000000u | (i * 0x010307);	// no config here to load one
	bytesPerLine = comp->vid->full.x * 8;
	unsigned rnd = 1;
	for (int i = 0; i < MEM_128K; i++) {
		rnd = rnd * 1103515245 + 12345;
		comp->mem->ramData[i] = rnd >> 16;
	}
	memcpy(comp->mem->ramData + (2 << 14), prog, sizeof(prog));
	comp->cpu->regPC = 0x8000;
	comp->cpu->flgIFF1 = 0;
	comp->cpu->flgIFF2 = 0;
	comp_set_snow(comp, snow);
	vid_snow_hide = hide;
	r->hits = 0;
	for (int f = 0; f < FRAMES; f++) {
		int was = comp->vid->fcnt;
		while (comp->vid->fcnt == was) compExec(comp);
		r->hits += comp->snowHits;
		comp->snowHits = 0;
		r->pic[f] = mix(0xcbf29ce484222325ull, bufimg, vid_raster_bytes(comp->vid));
		unsigned long long h = mix(0xcbf29ce484222325ull, comp->mem->ramData, MEM_128K);
		h = mix(h, comp->cpu->regs, sizeof(comp->cpu->regs));
		h = mix(h, &comp->tickTotal, sizeof(comp->tickTotal));
		h = mix(h, &comp->vid->snowLow, sizeof(int));
		h = mix(h, &comp->vid->snowBank, sizeof(int));
		r->mach[f] = mix(h, &comp->vid->atrbyte, 1);
	}
	vid_snow_hide = 0;
	compDestroy(comp);
}

static int same(const unsigned long long* a, const unsigned long long* b) {
	int n = 0;
	for (int f = 1; f < FRAMES; f++)		// the first picture is a part of one
		if (a[f] == b[f]) n++;
	return n;
}

static void model(const char* hw, int early) {
	static run on, off, hid;
	char name[64];
	snprintf(name, sizeof(name), "%s, %s ULA", hw, early ? "early" : "late");
	one(hw, early, 1, 0, &on);
	one(hw, early, 0, 0, &off);
	one(hw, early, 1, 1, &hid);
	check(name, "it snows, and shows", (on.hits > 1000) && (same(on.pic, off.pic) == 0));
	check(name, "hidden: the picture of a machine without snow", same(hid.pic, off.pic) == FRAMES - 1);
	check(name, "hidden: the machine as with the snow", (same(hid.mach, on.mach) == FRAMES - 1) && (hid.hits == on.hits));
}

int main() {
	printf("== hide\n");
	model("ZX48", 1);
	model("ZX48", 0);
	model("ZX128", 1);
	model("ZX128", 0);
	return failures ? 1 : 0;
}
