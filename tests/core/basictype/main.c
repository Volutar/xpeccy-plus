// Headless bench of BASIC typed letter by letter (basictype.c), on the ROMs in config/roms:
// a machine booted and typed at through its keyboard.
//
//	lines1..3	each line typed by letters into a 48K, the program's bytes as the 128K's own
//		editor makes them of the same line (expected.txt holds them; the 128K types them
//		here too, so the two are compared, not trusted)
//	keys	a line typed by keywords, the switch off, and by letters, the switch on: the RAM
//		from the program up to the free memory the same
//	roms	the same line on every 48 BASIC the clones have
//	edit	a syntax error corrected, EDIT, CAPS LOCK, INPUT left alone, esxDOS's dot commands,
//		variables named as keywords in the lines edited, a program's own EDITOR call, an RZX recorded
//	trdos	the A> prompt; REM : after USR 15619
//	off	the switch off: P is PRINT, the pages not marked; turned with the cursor waiting
//
//	basictype-bench ROMDIR [SECTION]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "basictype.h"
#include "xstate.h"
#include "filetypes/filetypes.h"

#define PROG	0x5c53
#define VARS	0x5c4b
#define E_LINE	0x5c59
#define WORKSP	0x5c61

static int failures;
static const char* romdir;

static void check(const char* name, int ok) {
	printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static void run_frames(Computer* comp, int n) {
	int end = comp->vid->fcnt + n;
	while (comp->vid->fcnt < end)
		comp_exec_quiet(comp);
}

// 16K banks into the ROM, "name:bank" each
static void load_roms(Computer* comp, const char** names) {
	for (int n = 0; names[n]; n++) {
		char path[4096];
		const char* col = strrchr(names[n], ':');
		snprintf(path, sizeof(path), "%s/%.*s", romdir, (int)(col - names[n]), names[n]);
		FILE* f = fopen(path, "rb");
		if (!f || fseek(f, atoi(col + 1) * 0x4000L, SEEK_SET) || (fread(comp->mem->romData + n * 0x4000, 1, 0x4000, f) != 0x4000)) {
			fprintf(stderr, "no rom '%s'\n", names[n]);
			exit(1);
		}
		fclose(f);
	}
}

static Computer* machine(const char* hw, const char** roms, int dif, int res) {
	Computer* comp = compCreate();
	if (!compSetHardware(comp, hw)) {
		fprintf(stderr, "no %s core\n", hw);
		exit(1);
	}
	int n = 0;
	while (roms[n]) n++;
	memSetSize(comp->mem, MEM_128K, (n > 2) ? MEM_64K : (n > 1) ? MEM_32K : MEM_16K);
	load_roms(comp, roms);
	difSetHW(comp->dif, dif);
	compSetBaseFrq(comp, 3.5);
	xhost_time_fixed = 1759665600;
	comp_power_on(comp);
	compReset(comp, res);
	vid_set_nodraw(comp->vid, 1);
	comp_kbd_release(comp);
	run_frames(comp, 200);
	return comp;
}

static const char* rom48[] = {"48.rom:0", NULL};
static const char* rom128[] = {"128-0.rom:0", "128-1.rom:0", NULL};
static const char* romPen[] = {"128p-0.rom:0", "128p-1.rom:0", "gluck.rom:0", "trdos.rom:0", NULL};

static Computer* m48(int on) {
	Computer* comp = machine("ZX48", rom48, DIF_NONE, RES_48);
	btype_set(comp, on);
	return comp;
}

// ---- the keyboard: C and S are the shifts, E Enter, as the keymaps write them

static void key(Computer* comp, const char* keys) {
	keyEntry e;
	memset(&e, 0, sizeof(e));
	strncpy((char*)e.zxKey, keys, KEYSEQ_MAXLEN - 1);
	comp->hw->keyp(comp, &e);
	run_frames(comp, 5);		// the ROM forgets a key five frames after it is up
	comp->hw->keyr(comp, &e);
	run_frames(comp, 5);
}

static void type(Computer* comp, const char* s) {
	static const char sym[] = "!1@2#3$4%5&6'7(8)9_0<r>t;o\"p^h-j+k=l:z?c/v*b,n.m";
	for (; *s; s++) {
		char k[3] = {0, 0, 0};
		if (*s == ' ') {
			k[0] = ' ';
		} else if ((*s >= 'A') && (*s <= 'Z')) {
			k[0] = 'C';
			k[1] = *s + 0x20;
		} else if (((*s >= 'a') && (*s <= 'z')) || ((*s >= '0') && (*s <= '9'))) {
			k[0] = *s;
		} else {
			for (int i = 0; sym[i]; i += 2)
				if (sym[i] == *s) {k[0] = 'S'; k[1] = sym[i + 1];}
		}
		key(comp, k);
	}
}

static void enter(Computer* comp, const char* s) {
	type(comp, s);
	key(comp, "E");
	run_frames(comp, 40);
}

static int rdw(Computer* comp, int a) {return memRd(comp->mem, a) | (memRd(comp->mem, a + 1) << 8);}

static void prog(Computer* comp, char* buf, size_t siz) {
	size_t p = 0;
	buf[0] = 0;
	for (int a = rdw(comp, PROG); (a < rdw(comp, VARS)) && (p + 3 < siz); a++)
		p += snprintf(buf + p, siz - p, "%02x", memRd(comp->mem, a));
}

// ---- lines

static const char* lines[] = {
	"10 print \"print\"", "10 PRINT a", "10 print a and b", "10 print  a  and  b", "10 goto 100", "10 go to 100",
	"10 gosub 100", "10 if a<=b then print \"x\"", "10 if a>=b then go to 20", "10 if a<>b then let c=5",
	"10 for n=1to10: next n", "10 let total=1", "10 let to=1", "10 let printer=1", "10 print1", "10 print\"a\"",
	"10 rem print hello", "10 rem : load \"x\"", "10 print inkey$", "10 print chr$ 65;chr$(66);str$ 5",
	"10 deffn a(x)=x*2", "10 print fn a(2)", "10 open#4,\"s\": close #4", "10 print val  \"1\";val$ \"a\"",
	"10 print pi;rnd;sin pi", "10 poke 23606,0: randomize usr 0", "10 save \"a\" code 1,2: load \"\" screen$",
	"10 data 1,2: read a: restore", "10 print at 1,2;\"x\";tab 5", "10 let ink=0", "10 let a=not b or c",
	"10 let a=bin 11or bin 1", "10 PRINT \"say \"\"go to\"\" now\"", "10 rand 5", "10 let im2int=5",
	"10 let a$=\"x\" + str$  1", "10 print a$(1to 2)", "10 border 1: paper 2: ink 3: cls", NULL
};

static void line_on(Computer* comp, xState* st, const char* line, char* buf, size_t siz) {
	xstate_load(st, comp);
	enter(comp, line);
	prog(comp, buf, siz);
}

// a third of the lines: quick runs the parts side by side
static void t_lines(int part) {
	printf("== lines%d\n", part + 1);
	Computer* c128 = machine("ZX128", rom128, DIF_NONE, RES_128);
	key(c128, "C6");		// 128 BASIC
	key(c128, "E");
	run_frames(c128, 50);
	Computer* c48 = m48(1);
	xState* s128 = xstate_create();
	xState* s48 = xstate_create();
	xstate_save(s128, c128);
	xstate_save(s48, c48);
	for (int i = 0; lines[i]; i++) {
		char a[512], b[512];
		if (i % 3 != part) continue;
		line_on(c128, s128, lines[i], a, sizeof(a));
		line_on(c48, s48, lines[i], b, sizeof(b));
		printf("%s\n  %s\n", lines[i], a[0] ? a : "refused");
		check("  as the 128K", !strcmp(a, b));
	}
	xstate_destroy(s128);
	xstate_destroy(s48);
	compDestroy(c128);
	compDestroy(c48);
}

static void t_lines1(void) {t_lines(0);}
static void t_lines2(void) {t_lines(1);}
static void t_lines3(void) {t_lines(2);}

// ---- keys

// the program, the variables, the line and what is said of them: the RAM the two ways leave
static int same_ram(Computer* a, Computer* b) {
	int end = rdw(a, 0x5c65);
	if (end != rdw(b, 0x5c65)) return 0;
	for (int i = 0x5c3a; i < end; i++) {
		if ((i == 0x5c3b) || ((i >= 0x5c78) && (i <= 0x5c7a))) continue;	// FLAGS (K or L), FRAMES
		if (memRd(a->mem, i) != memRd(b->mem, i)) {
			printf("  %04X: %02X, %02X\n", i, memRd(a->mem, i), memRd(b->mem, i));
			return 0;
		}
	}
	return 1;
}

static void t_keys(void) {
	printf("== keys\n");
	Computer* a = m48(0);
	enter(a, "10p\"hello\"");		// PRINT
	enter(a, "20f");			// FOR, and an error
	Computer* b = m48(1);
	enter(b, "10 print \"hello\"");
	check("one line", rdw(b, VARS) - rdw(b, PROG) == 13);
	enter(b, "20 for");
	check("RAM by letters as by keywords", same_ram(a, b));
	compDestroy(a);
	compDestroy(b);
}

// ---- roms

static const char* clones[] = {
	"48.rom:0", "128-1.rom:0", "plus2-1.rom:0", "plus3-3.rom:0", "plus3-41.rom:3", "256s-1.rom:0", "atm2.rom:0",
	"phoenix.rom:3", "prof39f.rom:1", "prof444.rom:1", "profi-bios10.rom:3", "tsconf.rom:3", "zxevo-fe.rom:7",
	"zxevo-fe.rom:8", "zxevo-fe.rom:12", "robik.rom:0", NULL
};

static void t_roms(void) {
	printf("== roms\n");
	for (int i = 0; clones[i]; i++) {
		const char* r[] = {clones[i], NULL};
		Computer* comp = machine("ZX48", r, DIF_NONE, RES_48);
		btype_set(comp, 1);
		enter(comp, "10 for n=1 to 9");
		char s[256];
		prog(comp, s, sizeof(s));
		check(clones[i], !strcmp(s, "000a1300eb6e3d310e0000010000cc390e00000900000d"));
		compDestroy(comp);
	}
	// a byte of the editor changed: a ROM not known, left alone
	Computer* comp = m48(1);
	comp->mem->romData[0x1030] ^= 1;
	key(comp, "p");
	check("another ROM left alone", memRd(comp->mem, rdw(comp, E_LINE)) == 0xf5);
	compDestroy(comp);
}

// ---- edit

static void t_edit(void) {
	char s[512];
	printf("== edit\n");
	Computer* comp = m48(1);
	enter(comp, "10 prnt 1");
	prog(comp, s, sizeof(s));
	check("an error keeps the line out", !s[0]);
	for (int i = 0; i < 4; i++) key(comp, "C5");
	enter(comp, "i");
	prog(comp, s, sizeof(s));
	check("corrected", !strcmp(s, "000a0900f5310e00000100000d"));
	key(comp, "C1");			// EDIT: the line back, its keyword in it
	key(comp, "E");
	run_frames(comp, 40);
	char t[512];
	prog(comp, t, sizeof(t));
	check("EDIT and ENTER", !strcmp(s, t));
	key(comp, "C2");
	enter(comp, "20 cls");
	key(comp, "C2");
	prog(comp, t, sizeof(t));
	check("CAPS LOCK", !strcmp(t + strlen(s), "00140200fb0d"));
	compDestroy(comp);

	comp = m48(1);
	enter(comp, "10 input line a$");
	enter(comp, "run");
	enter(comp, "print");
	enter(comp, "20 rem");
	prog(comp, s, sizeof(s));
	check("a line after INPUT", !strcmp(s, "000a0500eeca61240d00140200ea0d"));
	int a = rdw(comp, VARS);
	check("INPUT keeps the letters", (memRd(comp->mem, a) == 0x41) && (memRd(comp->mem, a + 1) == 5)
		&& (memRd(comp->mem, a + 3) == 'p'));
	compDestroy(comp);

	// refused with no esxDOS there, so the line is looked at in the editor
	static const char* dots[][2] = {{".cd new: print", ".cd new: print\r"}, {"10 .tapein run.tap", "10 .tapein run.tap\r"},
		{"if a then .ls run", "\xfa" "a\xcb.ls run\r"}, {"cls : .ls new", "\xfb: .ls new\r"}};
	int ok = 1;
	for (int i = 0; i < 4; i++) {
		comp = m48(1);
		enter(comp, dots[i][0]);
		for (int k = 0; dots[i][1][k]; k++)
			if (memRd(comp->mem, rdw(comp, E_LINE) + k) != (unsigned char)dots[i][1][k]) ok = 0;
		compDestroy(comp);
	}
	check("esxDOS dot commands stay", ok);

	comp = m48(0);				// a variable named pi, by keyword keys
	enter(comp, "10lpi=2");			// LET
	enter(comp, "20ppi*12345");		// PRINT
	prog(comp, s, sizeof(s));
	btype_set(comp, 1);
	key(comp, "C1");
	enter(comp, "");
	prog(comp, t, sizeof(t));
	check("EDIT keeps a variable's name", !strcmp(s, t) && strstr(s, "f570692a"));
	enter(comp, "30 print pi");
	prog(comp, t, sizeof(t));
	check("a new line has PI", !!strstr(t, "f5a70d"));
	compDestroy(comp);

	// the names of the line the editor stands on are not another line's, nor a command's
	comp = m48(0);
	enter(comp, "10lcode=5");
	btype_set(comp, 1);
	enter(comp, "20 save \"x\" code 1,2");
	prog(comp, s, sizeof(s));
	check("CODE in the line after LET code", !!strstr(s, "f8227822af31"));
	compDestroy(comp);

	comp = m48(0);
	enter(comp, "10lrun=1");
	btype_set(comp, 1);
	enter(comp, "run");
	check("RUN after LET run", memRd(comp->mem, rdw(comp, VARS)) != 0x80);
	compDestroy(comp);

	comp = m48(1);
	enter(comp, "10 rem tapein run.tap");
	memWr(comp->mem, rdw(comp, PROG) + 4, '.');	// as esxDOS lets it in
	enter(comp, "10 run");
	prog(comp, s, sizeof(s));
	check("a dot command has no names", !strcmp(s, "000a0200f70d"));
	compDestroy(comp);

	comp = m48(0);
	enter(comp, "10lpi=2");
	enter(comp, "k");			// LIST: the editor on no line, EDIT takes the next
	prog(comp, s, sizeof(s));
	btype_set(comp, 1);
	key(comp, "C1");
	check("LIST, then EDIT: the line is there", memRd(comp->mem, rdw(comp, E_LINE)) != 0x0d);
	enter(comp, "");
	prog(comp, t, sizeof(t));
	// the edit line is empty after it: the line was accepted
	check("LIST, then EDIT keeps the name", !strcmp(s, t) && (rdw(comp, E_LINE) + 1 == rdw(comp, WORKSP) - 1));
	compDestroy(comp);

	// a program calls the EDITOR itself: SET_MIN, CHAN_OPEN 0, EDITOR, the line to #9000
	static const unsigned char own[] = {0xcd, 0xb0, 0x16, 0x3e, 0x00, 0xcd, 0x01, 0x16, 0xcd, 0x2c, 0x0f,
		0x2a, 0x59, 0x5c, 0x11, 0x00, 0x90, 0x01, 0x10, 0x00, 0xed, 0xb0, 0xc9};
	comp = m48(1);
	enter(comp, "10 randomize usr 32768");
	for (int i = 0; i < (int)sizeof(own); i++) memWr(comp->mem, 0x8000 + i, own[i]);
	enter(comp, "run");
	enter(comp, "p load x");
	ok = 1;
	for (int i = 0; i < 9; i++)
		if (memRd(comp->mem, 0x9000 + i) != (unsigned char)"\xf5 load x\r"[i]) ok = 0;
	check("a program's own EDITOR call left alone", ok);
	compDestroy(comp);

	comp = m48(1);
	comp->rzx.rec.on = 1;
	key(comp, "p");
	check("an RZX recorded: P is PRINT", memRd(comp->mem, rdw(comp, E_LINE)) == 0xf5);
	comp->rzx.rec.on = 0;
	compDestroy(comp);

	comp = m48(1);				// a recording started at the L cursor
	enter(comp, "10 cls");
	ok = !rzx_rec_start(comp);
	run_frames(comp, 5);
	key(comp, "p");
	check("a recording begins in K mode", ok && (memRd(comp->mem, rdw(comp, E_LINE)) == 0xf5));
	rzx_rec_stop(comp);
	compDestroy(comp);
}

// ---- trdos

static void t_trdos(void) {
	char s[512];
	printf("== trdos\n");
	Computer* comp = machine("Pentagon", romPen, DIF_BDI, RES_48);
	btype_set(comp, 1);
	enter(comp, "10 randomize usr 15619: rem : load \"x\" code");
	prog(comp, s, sizeof(s));
	check("REM : after USR 15619", !strcmp(s, "000a1600f9c031353631390e0000033d003aea3aef227822af0d"));
	enter(comp, "20 rem : load");
	prog(comp, s, sizeof(s));
	check("REM : alone", !!strstr(s, "ea3a206c6f61640d"));
	enter(comp, "randomize usr 15616");
	run_frames(comp, 150);
	type(comp, "list");
	check("letters at A>", memRd(comp->mem, rdw(comp, E_LINE)) == 'l');
	key(comp, "E");
	int seen = 0;
	for (int i = 0; (i < 400) && !seen; i++) {
		run_frames(comp, 1);
		seen = (memRd(comp->mem, rdw(comp, E_LINE)) == 0xf0);
	}
	check("LIST at A>", seen);
	compDestroy(comp);
}

// ---- off

static void t_off(void) {
	printf("== off\n");
	Computer* comp = m48(0);
	check("no page marked", !((comp->mem->m1trap[0x03] | comp->mem->m1trap[0x10] | comp->mem->m1trap[0x18]) & M1T_BASIC));
	key(comp, "p");
	check("P is PRINT", memRd(comp->mem, rdw(comp, E_LINE)) == 0xf5);
	compDestroy(comp);
	// turned while the cursor waits: the next key is the new way
	comp = m48(1);
	enter(comp, "10 cls");
	check("the marks changed, once", btype_set(comp, 0) && !btype_set(comp, 0));
	btype_redraw(comp);
	run_frames(comp, 5);
	key(comp, "p");
	check("turned off: P is PRINT", memRd(comp->mem, rdw(comp, E_LINE)) == 0xf5);
	key(comp, "C0");
	btype_set(comp, 1);
	btype_redraw(comp);
	run_frames(comp, 5);
	check("turned on: the cursor is L", memRd(comp->mem, 0x5c3b) & 0x08);
	key(comp, "p");
	check("turned on: P is p", memRd(comp->mem, rdw(comp, E_LINE)) == 'p');
	// a state brings the marks it was kept with: a netplay session keeps none with them on (npe_keep)
	xState* st = xstate_create();
	xstate_save(st, comp);
	btype_set(comp, 0);
	xstate_load(st, comp);
	check("a state brings its marks", btype_set(comp, 0));
	xstate_save(st, comp);
	xstate_load(st, comp);
	check("kept with none, none come back", !btype_set(comp, 0));
	xstate_destroy(st);
	compDestroy(comp);
}

int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: basictype-bench ROMDIR [SECTION]\n");
		return 2;
	}
	romdir = argv[1];
	static const struct {const char* name; void (*run)(void);} secs[] = {
		{"lines1", t_lines1}, {"lines2", t_lines2}, {"lines3", t_lines3}, {"keys", t_keys}, {"roms", t_roms},
		{"edit", t_edit}, {"trdos", t_trdos}, {"off", t_off}
	};
	for (int i = 0; i < (int)(sizeof(secs) / sizeof(secs[0])); i++)
		if ((argc < 3) || !strcmp(argv[2], secs[i].name)) secs[i].run();
	return failures ? 1 : 0;
}
