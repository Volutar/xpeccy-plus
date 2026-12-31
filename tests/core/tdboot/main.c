// Headless bench of a TR-DOS disk with no "boot" (trdosboot.c): a Pentagon with TR-DOS's own ROM,
// disks made here whose programs POKE a number of their own, and lines typed at A>.
//
//	run	RUN with no boot on the disk: its only program, else the boot file; off, a session, a
//		boot of its own, no TR-DOS disk
//	lines	what is not that: RUN "nosuch", LOAD "boot", MERGE "boot", a program's own #3D13
//	show	the boot file's sectors: gone once read, with the head's first step, at a write, an eject,
//		a reset, a file added to the disk, a failed load and the next command, but not with a
//		read that lost data or the end of a #3D13 call; at the far cylinder; past what fits
//	other	drive B, boot files that are none, an RZX being made and one playing
//	menu	the machine held for the file menu, what is picked in it, a snapshot made meanwhile
//	session	the host's kind and file on every side, the menu as the file; a snapshot from the middle of
//		a boot's load goes on as the machine it was taken of, and has its checksum
//	print	what the checksum is made of, on six machines: one number whatever the machine does
//	drives	a netplay guest's drive and its cards' locks: the host's in a session, the user's own after,
//		and in a state gone back to
//	disk	every byte, mark, weak sector and bad CRC of the disk the same after
//
//	tdboot-bench ROMDIR TMPDIR

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "cpu/Z80/z80.h"
#include "input/input.h"
#include "filetypes/filetypes.h"
#include "trdosboot.h"
#include "npinput.h"
#include "sdcard.h"
#include "xstate.h"
#include "filetypes/szx.h"

#define MARK	40000		// where the programs POKE
#define BOOT	77		// what the boot file does, the disk's own programs 1, 2...
#define BUILTIN	99

static int failures;
static int asked;		// #18A4 was reached: TR-DOS looked for a file by its name
static const char* romdir;
static const char* dosrom;
static int otherLine;	// a TR-DOS that runs its line by other bytes: SET 3,(IY+1) as SET 3,(IY+1),A
static char hob[4096];

static void check(const char* name, int ok) {
	printf("  %s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static void is(const char* name, int got, int want) {
	printf("  %s: %d: %s\n", name, got, (got == want) ? "ok" : "FAIL");
	if (got != want) failures++;
}

static Computer* machine(void) {
	const char* names[] = {"128p-0.rom", "128p-1.rom", "gluck.rom", dosrom};
	Computer* comp = compCreate();
	int n = 0;
	compSetHardware(comp, "Pentagon");
	for (int i = 0; i < 4; i++) {
		char path[4096];
		snprintf(path, sizeof(path), "%s/%s", romdir, names[i]);
		FILE* f = fopen(path, "rb");
		if (!f) {
			fprintf(stderr, "no rom '%s'\n", path);
			exit(1);
		}
		n += (int)fread(comp->mem->romData + n, 1, MEM_512K - n, f);
		fclose(f);
	}
	if (otherLine) {
		static const unsigned char set[] = {0xfd, 0xcb, 0x01, 0xde, 0x18};
		unsigned char* p = comp->mem->romData + n - 0x4000 + 0x027e;
		int i = 0;
		while ((i < 0x40) && memcmp(p + i, set, sizeof(set))) i++;
		if (i < 0x40) p[i + 3] = 0xdf;
		else failures++;
	}
	memSetSize(comp->mem, MEM_128K, n);
	difSetHW(comp->dif, DIF_BDI);
	compSetBaseFrq(comp, 3.5);
	xhost_time_fixed = 1759665600;
	comp_power_on(comp);
	comp_kbd_release(comp);
	fdcFlag |= FDC_FAST;
	return comp;
}

static void run_frames(Computer* comp, int n) {
	while (n > 0) {
		comp->flgFRM = 0;
		while (!comp->flgFRM) {
			if (comp->flgDOS && (comp->cpu->regPC == 0x18a4)) asked++;
			compExec(comp);
			comp->flgBRK = 0;		// the program's own cue to open the menu
		}
		n--;
	}
}

// 10 POKE 40000,val: 20 STOP
static int program(unsigned char* p, int val) {
	int n = 0;
	unsigned char body[32];
	int b = sprintf((char*)body, "\xf4" "40000");
	const unsigned char big[] = {0x0e, 0, 0, MARK & 0xff, MARK >> 8, 0};
	memcpy(body + b, big, 6);
	b += 6;
	b += sprintf((char*)body + b, ",%d", val);
	const unsigned char small[] = {0x0e, 0, 0, (unsigned char)val, 0, 0, 0x0d};
	memcpy(body + b, small, 7);
	b += 7;
	p[n++] = 0;
	p[n++] = 10;
	p[n++] = b;
	p[n++] = 0;
	memcpy(p + n, body, b);
	n += b;
	const unsigned char stop[] = {0, 20, 2, 0, 0xe2, 0x0d};
	memcpy(p + n, stop, 6);
	return n + 6;
}

static void add_file(Floppy* flp, const char* name, char ext, int val) {
	unsigned char data[256] = {0};
	int len = program(data, val);
	data[len] = 0x80;
	data[len + 1] = 0xaa;
	data[len + 2] = 10;
	TRFile f = diskMakeDescriptor(name, ext, len, len);
	f.slen = 1;
	if (diskCreateFile(flp, f, data, 256) != ERR_OK) failures++;
}

// a boot file of so many sectors: a BASIC of the first whole ones (a REM after it), 0: a short one
static void make_boot(int secs, int whole, int val) {
	unsigned char buf[17 + 64 * 256] = {0};
	unsigned char* data = buf + 17;
	int len = program(data, val);
	if (whole) {
		int rest = whole * 256 - 4 - len - 4;
		data[len] = 0;
		data[len + 1] = 30;
		data[len + 2] = rest & 0xff;
		data[len + 3] = rest >> 8;
		data[len + 4] = 0xea;
		memset(data + len + 5, 'x', rest - 2);
		data[len + 3 + rest] = 0x0d;
		len += rest + 4;
	}
	data[len] = 0x80;
	data[len + 1] = 0xaa;
	data[len + 2] = 10;
	TRFile f = diskMakeDescriptor("boot", 'B', len, len);
	f.slen = secs;
	hobeta_head(f, buf);
	FILE* file = fopen(hob, "wb");
	if (!file) {
		fprintf(stderr, "can't write %s\n", hob);
		exit(1);
	}
	fwrite(buf, 1, 17 + secs * 256, file);
	fclose(file);
}

static Floppy* disk(Computer* comp) {
	Floppy* flp = comp->dif->flp[0];
	disk_new(flp, 1);
	return flp;
}

static void key(Computer* comp, const char* k) {
	keyEntry ent;
	memset(&ent, 0, sizeof(ent));
	strncpy((char*)ent.zxKey, k, KEYSEQ_MAXLEN - 1);
	kbd_press(comp->keyb, &ent);
	run_frames(comp, 5);
	kbd_release(comp->keyb, &ent);
	run_frames(comp, 6);
}

static int mark(Computer* comp) {
	return memRd(comp->mem, MARK) & 0xff;
}

// at TR-DOS's A>: a reset into it with no disk, which its own run of boot finds missing
static void at_dos(Computer* comp) {
	compReset(comp, RES_DOS);
	run_frames(comp, 150);
}

// until a program has left its number or the menu is asked for, else as long as any of it takes
static void wait_mark(Computer* comp) {
	for (int i = 0; (i < 400) && !mark(comp) && !tdb_held(comp); i++) run_frames(comp, 1);
}

static void type(Computer* comp, const char* line) {
	for (; *line; line++) {
		char k[3] = {*line, 0, 0};
		if (*line == 'M') {		// MERGE
			key(comp, "CS");
			strcpy(k, "St");
		}
		if (*line == '"') strcpy(k, "Sp");
		if (*line == ':') strcpy(k, "Sz");
		key(comp, k);
	}
	key(comp, "E");
	wait_mark(comp);
}

// to the ROM's adr with the key down, 0: it was not there
static int run_to(Computer* comp, const char* k, int adr) {
	keyEntry ent;
	memset(&ent, 0, sizeof(ent));
	strncpy((char*)ent.zxKey, k, KEYSEQ_MAXLEN - 1);
	kbd_press(comp->keyb, &ent);
	int i = 0;
	for (; (i < 3000000) && !(comp->flgDOS && (comp->cpu->regPC == adr)); i++) compExec(comp);
	kbd_release(comp->keyb, &ent);
	return i < 3000000;
}

static int always(void) {return 1;}

// ---- run

static int ran(const char* name, int files, const char* ext, int kind, int session) {
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	for (int i = 0; i < files; i++) {
		char fn[9];
		sprintf(fn, "file%d", i + 1);
		add_file(flp, name && !i ? name : fn, ext[i], i + 1);
	}
	run_frames(comp, 40);			// the door
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = kind;
	tdb_session = session ? always : NULL;
	memWr(comp->mem, MARK, 0);
	type(comp, "r");
	int res = mark(comp);
	tdb_session = NULL;
	compDestroy(comp);
	return res;
}

static void runs(void) {
	printf("== run-%s\n", dosrom);
	is("two programs: the boot file", ran(NULL, 2, "BB", TDB_FILE, 0), BOOT);
	is("one program: that one", ran(NULL, 1, "B", TDB_FILE, 0), 1);
	is("one among others", ran(NULL, 3, "CBD", TDB_FILE, 0), 2);
	is("no program at all: the boot file", ran(NULL, 1, "C", TDB_FILE, 0), BOOT);
	is("an empty disk: the boot file", ran(NULL, 0, "", TDB_FILE, 0), BOOT);
	is("a boot of its own", ran("boot", 2, "BB", TDB_FILE, 0), 1);
	is("off, one program", ran(NULL, 1, "B", TDB_OFF, 0), 0);
	is("off, two", ran(NULL, 2, "BB", TDB_OFF, 0), 0);
	is("off, in a session: the built-in boot", ran(NULL, 2, "BB", TDB_OFF, 1), BUILTIN);
	is("a name with a quote", ran("a\"b", 1, "B", TDB_FILE, 0), 1);
	is("a name with a colon second", ran("a:b", 1, "B", TDB_FILE, 0), 1);
	is("a name of 8 letters", ran("eightlet", 1, "B", TDB_FILE, 0), 1);
	is("a name with a token", ran("a\xf7" "b", 1, "B", TDB_FILE, 0), 1);
	is("a name no line can hold: the boot file", ran("a\rb", 1, "B", TDB_FILE, 0), BOOT);
	// not a TR-DOS disk
	Computer* comp = machine();
	disk_new(comp->dif->flp[0], 0);
	run_frames(comp, 40);
	tdb_kind = TDB_FILE;
	at_dos(comp);
	check("a disk not formatted: nothing shown", !comp->dif->flp[0]->bootLeft && !comp->dif->bootAsk && !mark(comp));
	compDestroy(comp);
	// a reset into TR-DOS runs boot by itself
	comp = machine();
	add_file(disk(comp), "one", 'B', 1);
	add_file(comp->dif->flp[0], "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_FILE;
	compReset(comp, RES_DOS);
	run_frames(comp, 150);
	wait_mark(comp);
	is("a reset into TR-DOS", mark(comp), BOOT);
	compDestroy(comp);
}

// ---- lines

static void line(const char* name, const char* keys, int want) {
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	asked = 0;
	type(comp, keys);
	is(name, mark(comp), want);
	check("  looked for", asked);
	check("  nothing shown", !flp->bootLeft && !comp->dif->bootAsk);
	compDestroy(comp);
}

// #3D13 with C = 14, the load of a file by its name
static void own_call(void) {
	static const unsigned char code[] = {
		0x21, 0xe8, 0xaf, 0x11, 0xdd, 0x5c, 0x01, 9, 0, 0xed, 0xb0,	// 45000: "boot    B" of 45032 to #5CDD
		0x21, 0, 0xc0, 0x11, 0, 1, 0x3e, 1, 0x0e, 14, 0xcd, 0x13, 0x3d,
		0x3a, 0x0f, 0x5d, 0x32, 0x40, 0x9c, 0x18, 0xfe,			// its error to MARK, JR $
		'b', 'o', 'o', 't', ' ', ' ', ' ', ' ', 'B'};
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	for (int i = 0; i < (int)sizeof(code); i++) memWr(comp->mem, 45000 + i, code[i]);
	comp->cpu->regPC = 45000;
	asked = 0;
	wait_mark(comp);
	is("a program's own load of boot: No File(s)", mark(comp), 1);
	check("  looked for", asked);
	check("  nothing shown", !flp->bootLeft && !comp->dif->bootAsk);
	compDestroy(comp);
}

static void lines(void) {
	printf("== lines-%s\n", dosrom);
	line("RUN \"boot\"", "r\"boot\"", BOOT);
	line("RUN \"two\"", "r\"two\"", 2);
	line("RUN \"nosuch\"", "r\"nosuch\"", 0);
	line("LOAD \"boot\"", "j\"boot\"", 0);
	line("MERGE \"boot\"", "M\"boot\"", 0);
	own_call();
}

// ---- show

static Computer* shown(int secs, int whole) {
	make_boot(secs, whole, BOOT);
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	type(comp, "r");
	return comp;
}

// The controller reads a sector of track 0, the CPU taking its bytes or not. Its status
static int read_sec(Computer* comp, int sec, int take) {
	DiskIF* dif = comp->dif;
	int st = 1;
	int val;
	difOut(dif, 0x5f, sec, 1);
	difOut(dif, 0x1f, 0x80, 1);
	for (int i = 0; (i < 5000000) && (st & 1); i++) {
		difSync(dif, 1000);
		if (take && dif->fdc->drq) difIn(dif, 0x7f, &val, 1);
		difIn(dif, 0x1f, &st, 1);
	}
	return st & 0xff;
}

static TRFile entry(Floppy* flp, int i) {
	TRFile cat[128];
	memset(cat, 0, sizeof(cat));
	diskGetTRCatalog(flp, cat);
	return cat[i];
}

// the ways a file gets on a disk while a boot's sectors may still be shown
static void added(void) {
	make_boot(7, 0, BOOT);
	FILE* f = fopen(hob, "r+b");
	fseek(f, 9, SEEK_SET);
	fwrite("\x00\xe0\x00\xe0", 1, 4, f);	// 57344 bytes of BASIC
	fclose(f);
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	key(comp, "r");
	check("a boot file too long for the memory: shown", run_to(comp, "E", 0x18aa) && (compExec(comp), flp->bootLeft == 0xfe00));
	run_frames(comp, 400);
	check("  gone when the load fails", !flp->bootLeft && !mark(comp));
	add_file(flp, "added", 'C', 3);
	type(comp, "s\"new\"");
	TRFile a = entry(flp, 2);
	TRFile b = entry(flp, 3);
	check("  a file added and one saved: a place each", !memcmp(a.name, "added", 5) && !memcmp(b.name, "new", 3)
		&& (a.trk == 1) && (a.sec == 2) && (b.trk == 1) && (b.sec == 3));
	compDestroy(comp);
	comp = shown(7, 0);
	flp = comp->dif->flp[0];
	unsigned writes = x_media_writes;
	add_file(flp, "added", 'C', 3);
	check("gone with a file added", !flp->bootLeft);
	check("  and no rewind goes back past it", x_media_writes != writes);
	compDestroy(comp);
	// the rest read by #3D13 with C = 5, a sector a call
	static const unsigned char code[] = {
		0x21, 0, 0xc0, 0x11, 10, 0, 0x01, 5, 1, 0xcd, 0x13, 0x3d,
		0x21, 0, 0xc1, 0x11, 11, 0, 0x01, 5, 1, 0xcd, 0x13, 0x3d,
		0x3e, 1, 0x32, 0x40, 0x9c, 0x18, 0xfe};
	comp = shown(7, 0);
	flp = comp->dif->flp[0];
	int same = 1;
	for (int s = 11; s < 13; s++) {
		unsigned char* p = flp->bootTrk[0].byte + flp->bootTrk[0].map[s];
		memset(p, s * 5, 256);
		unsigned short crc = getCrc(p - 4, 260);
		p[256] = crc >> 8;
		p[257] = crc & 0xff;
	}
	memWr(comp->mem, MARK, 0);
	for (int i = 0; i < (int)sizeof(code); i++) memWr(comp->mem, 45000 + i, code[i]);
	memWr(comp->mem, 0x5c3a, 0xff);		// ERR_NR: no STOP, as in a program that runs
	comp->cpu->regPC = 45000;
	wait_mark(comp);
	for (int i = 0; i < 512; i++) same &= ((memRd(comp->mem, 0xc000 + i) & 0xff) == ((11 + i / 256) * 5));
	check("two sectors more read by #3D13: the boot's", mark(comp) && same);
	check("  the rest still there", flp->bootLeft == 0xf000);
	compDestroy(comp);
	// back at A>: a COPY or a BACKUP may read track 0
	comp = shown(7, 0);
	flp = comp->dif->flp[0];
	comp->cpu->regPC = 0x3d00;
	run_frames(comp, 100);
	check("at A> again: still there", flp->bootLeft == 0xfc00);
	key(comp, "s");
	check("  gone with the next command", run_to(comp, "E", 0x030a) && (compExec(comp), !flp->bootLeft));
	compDestroy(comp);
}

static void show(void) {
	printf("== show-%s\n", dosrom);
	Computer* comp = shown(7, 7);
	is("7 sectors of BASIC", mark(comp), BOOT);
	check("  all read: gone", !comp->dif->flp[0]->bootLeft);
	compDestroy(comp);
	// the last sector of BASIC holds the end: the 6 after it are the program's to read
	comp = shown(7, 0);
	Floppy* flp = comp->dif->flp[0];
	is("1 sector of BASIC, 6 more", mark(comp), BOOT);
	check("  those still there", flp->bootLeft == 0xfc00);
	unsigned left = flp->bootLeft;
	flpStep(flp, FLP_BACK);
	check("  no step at track 0", flp->bootLeft == left);
	flpStep(flp, FLP_FORWARD);
	check("  gone with a step", !flp->bootLeft);
	compDestroy(comp);
	comp = shown(7, 0);
	flp = comp->dif->flp[0];
	left = flp->bootLeft;
	flp_boot_read(flp, 0, 9);
	check("  not by the disk's sector 9", flp->bootLeft == left);
	check("  not by a read that lost data", ((read_sec(comp, 16, 0) & 0x1d) == 0x04) && (flp->bootLeft == left));
	check("  gone with the next read", (read_sec(comp, 16, 1) == 0) && (flp->bootLeft == (left & 0x7fff)));
	flp_boot_read(flp, 1, 1);
	check("  gone with the other side read", !flp->bootLeft);
	compDestroy(comp);
	comp = shown(7, 0);
	flp = comp->dif->flp[0];
	int was = flp->pos = flp->data[0].map[10] + 1;	// the line's number, 0 on the disk
	int real = flp->data[0].byte[was];
	check("  its byte under the head, not the disk's", flpRd(flp, 0) != real);
	flpWr(flp, 0, real);
	check("  gone with a write", !flp->bootLeft && (flpRd(flp, 0) == real));
	compDestroy(comp);
	comp = shown(7, 0);
	flp_eject(comp->dif->flp[0]);
	check("  gone with an eject", !comp->dif->flp[0]->bootLeft);
	compDestroy(comp);
	comp = shown(7, 0);
	compReset(comp, RES_128);
	check("  gone with a reset", !comp->dif->flp[0]->bootLeft);
	compDestroy(comp);
	comp = shown(12, 12);
	flp = comp->dif->flp[0];
	is("12 sectors, past the image", mark(comp), BOOT);
	check("  still there", flp->bootLeft && (flp->trk == flp->bootCyl));
	flpStep(flp, FLP_BACK);
	check("  gone with a step", !flp->bootLeft);
	compDestroy(comp);
	comp = shown(31, 31);			// TR-DOS reads one past the end
	is("31 sectors of BASIC, both sides there", mark(comp), BOOT);
	compDestroy(comp);
	comp = shown(32, 0);
	is("32 sectors, 1 of BASIC", mark(comp), BOOT);
	check("  the 31 more still there", comp->dif->flp[0]->bootLeft != 0);
	compDestroy(comp);
	comp = shown(2, 1);			// the DOS reads one past a BASIC that ends its sector
	is("2 sectors, 1 full of BASIC", mark(comp), BOOT);
	check("  the other still there", comp->dif->flp[0]->bootLeft == 1 << 10);
	compDestroy(comp);
	comp = shown(33, 33);
	is("33 sectors: the built-in boot", mark(comp), BUILTIN);
	compDestroy(comp);
	added();
	make_boot(7, 7, BOOT);
}

// ---- where it does not step in, and drive B

static void other(void) {
	printf("== other-%s\n", dosrom);
	Computer* comp = machine();
	add_file(disk(comp), "one", 'B', 1);
	Floppy* b = comp->dif->flp[1];
	disk_new(b, 1);
	add_file(b, "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	type(comp, "r\"b:boot\"");
	is("RUN \"b:boot\": B's only program", mark(comp), 2);
	compDestroy(comp);
	// boot files that are none
	FILE* f = fopen(hob, "r+b");
	fseek(f, 8, SEEK_SET);
	fputc('C', f);
	fclose(f);
	is("a boot file of code: the built-in boot", ran(NULL, 2, "BB", TDB_FILE, 0), BUILTIN);
	make_boot(7, 7, BOOT);
	f = fopen(hob, "r+b");
	fseek(f, 13, SEEK_SET);
	fputc(7, f);
	fclose(f);
	is("a TRD as a boot file: the built-in boot", ran(NULL, 2, "BB", TDB_FILE, 0), BUILTIN);
	make_boot(7, 7, BOOT);
	// an RZX being made takes the machine anew at each of the two steps
	comp = machine();
	add_file(disk(comp), "one", 'B', 1);
	add_file(comp->dif->flp[0], "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	rzx_recording = 1;
	rzx_rec_touched = 0;
	int touched = 0;
	key(comp, "r");
	keyEntry ent;
	memset(&ent, 0, sizeof(ent));
	ent.zxKey[0] = 'E';
	kbd_press(comp->keyb, &ent);
	for (int i = 0; (i < 3000000) && (touched < 2); i++) {
		compExec(comp);
		if (rzx_rec_touched) touched++;
		rzx_rec_touched = 0;
	}
	rzx_recording = 0;
	is("a recording told of both steps", touched, 2);
	compDestroy(comp);
	// an RZX playing: the ROM's own way
	comp = machine();
	add_file(disk(comp), "one", 'B', 1);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	key(comp, "r");
	int there = run_to(comp, "E", 0x18a4);
	comp->rzx.play = 1;
	comp->rzx.frm.fetches = 100;
	compExec(comp);
	comp->rzx.play = 0;
	check("an RZX playing: No File(s)", there && !comp->dif->bootAsk && (comp->cpu->regPC == 0x03d9));
	compDestroy(comp);
}

// ---- menu

// a program of machine code: LD A,val: LD (MARK),A: JR $
static void add_code(Floppy* flp, const char* name, int val) {
	unsigned char data[256] = {0x3e, 0, 0x32, MARK & 0xff, MARK >> 8, 0x18, 0xfe};
	data[1] = val;
	TRFile f = diskMakeDescriptor(name, 'C', 45000, 7);
	f.slen = 1;
	if (diskCreateFile(flp, f, data, 256) != ERR_OK) failures++;
}

// what Magic's memory looks like in a catalog; it cannot be gone on from
static void add_magic(Floppy* flp, const char* name) {
	static unsigned char data[0xc0 * 256];
	TRFile f = diskMakeDescriptor(name, 'C', 16384, 0xc000);
	f.slen = 0xc0;
	if (diskCreateFile(flp, f, data, sizeof(data)) != ERR_OK) failures++;
}

// RUN on a disk of these: B a program, C code, @ Magic's memory, + that with a name added; each
// one's number its place from 1
static Computer* menu_kind(const char* ext, int session, int kind) {
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	for (int i = 0; ext[i]; i++) {
		char fn[9];
		sprintf(fn, "file%d", i + 1);
		if (ext[i] == 'C') add_code(flp, fn, i + 1);
		else if (ext[i] == '@') add_magic(flp, "@");
		else if (ext[i] == '+') add_magic(flp, "@name");
		else add_file(flp, fn, ext[i], i + 1);
	}
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = kind;
	tdb_session = session ? always : NULL;
	memWr(comp->mem, MARK, 0);
	type(comp, "r");
	return comp;
}

static Computer* menu(const char* ext, int session) {
	return menu_kind(ext, session, TDB_MENU);
}

// Magic's files cannot be started but from the menu
static void beside_magic(const char* ext, int files) {
	Computer* comp = menu(ext, 0);
	tdbFile list[128];
	int n = tdb_files(comp->dif->fdc->flp, list, 0);
	int magics = 0;
	for (int i = 0; i < n; i++) magics += list[i].magic ? 1 : 0;
	char name[32];
	snprintf(name, sizeof(name), "%s: held, listed", ext);
	is(name, (tdb_held(comp) && !mark(comp) && (magics == 1)) ? n : -1, files);
	compDestroy(comp);
}

static int picked(const char* ext, int all, int file) {
	Computer* comp = menu(ext, 0);
	tdbFile list[128];
	int n = tdb_files(comp->dif->fdc->flp, list, all);
	if (!tdb_held(comp) || (file >= n)) {
		compDestroy(comp);
		return -1;
	}
	tdb_pick(comp, (file < 0) ? NULL : &list[file]);
	run_frames(comp, 1);
	int done = !tdb_held(comp) && !comp->dif->bootAsk;
	wait_mark(comp);
	int res = done ? mark(comp) : -2;
	compDestroy(comp);
	return res;
}

static void menus(void) {
	printf("== menu-%s\n", dosrom);
	Computer* comp = menu("BCB", 0);
	CPU* cpu = comp->cpu;
	tdbFile list[128];
	check("three files: held", tdb_held(comp) && !mark(comp));
	is("  listed", tdb_files(comp->dif->fdc->flp, list, 0), 2);
	is("  with the code", tdb_files(comp->dif->fdc->flp, list, 1), 3);
	int sp = cpu->regSP, hl = cpu->regHL, de = cpu->regDE, bc = cpu->regBC;
	run_frames(comp, 50);
	check("  the same a second later", tdb_held(comp) && (cpu->regPC == 0x18aa) && (cpu->regSP == sp)
		&& (cpu->regHL == hl) && (cpu->regDE == de) && (cpu->regBC == bc));
	comp->dif->bootAsk = TDB_ASK_NONE;	// as a snapshot loaded has it
	run_frames(comp, 1);
	check("  loaded from a snapshot: held again", tdb_held(comp));
	cpu->regPC = 0x18a4;
	check("  PC moved by hand: not held", !tdb_held(comp));
	cpu->regPC = 0x18aa;
	tdb_kind = TDB_FILE;
	run_frames(comp, 1);
	wait_mark(comp);
	is("  the boot file chosen in Options meanwhile", mark(comp), BOOT);
	compDestroy(comp);
	is("the second program", picked("BCB", 0, 1), 3);
	is("the code", picked("BCB", 1, 1), 2);
	is("code files alone", picked("CC", 0, 1), 2);
	is("left with none", picked("BB", 0, -1), 0);
	comp = menu("B", 0);
	is("one program: no menu", mark(comp), 1);
	compDestroy(comp);
	comp = menu("CBC", 0);
	is("  with code files, no menu", mark(comp), 2);
	compDestroy(comp);
	beside_magic("B@", 2);
	beside_magic("@B", 2);
	beside_magic("+B", 2);
	beside_magic("@", 1);
	beside_magic("+", 1);
	is("a program and Magic's: the program", picked("B@", 0, 0), 1);
	comp = menu("B@", 1);
	is("  in a session, no menu", mark(comp), 1);
	tdb_session = NULL;
	compDestroy(comp);
	comp = menu_kind("B@", 0, TDB_FILE);
	is("  with a boot file, no menu", mark(comp), 1);
	compDestroy(comp);
	otherLine = 1;
	comp = menu("B@", 0);
	is("  a TR-DOS with no way to a menu: the boot file", mark(comp), BOOT);
	compDestroy(comp);
	otherLine = 0;
	comp = menu("", 0);
	check("an empty disk: no menu", !tdb_held(comp) && !comp->dif->bootAsk);
	compDestroy(comp);
	comp = menu("BB", 1);
	is("a session: the built-in boot", mark(comp), BUILTIN);
	tdb_session = NULL;
	compDestroy(comp);
}

// A recording made while the machine goes round with no menu over it (a rewind asked for, an
// autostart typing): played, it comes to the same end
static void recorded(void) {
	char path[4200];
	snprintf(path, sizeof(path), "%s.rzx", hob);
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_MENU;
	memWr(comp->mem, MARK, 0);
	int err = rzx_rec_start(comp);
	type(comp, "r");
	run_frames(comp, 50);
	tdbFile list[128];
	int there = tdb_held(comp) && (tdb_files(flp, list, 0) == 2);
	int at = rzx_rec_frames(comp);
	if (there) tdb_pick(comp, &list[1]);
	wait_mark(comp);
	run_frames(comp, 5);
	there = there && (err == ERR_OK) && (mark(comp) == 2);
	rzxRecImage* img = rzx_rec_take(comp);
	rzx_rec_stop(comp);
	err = rzx_rec_image_write(img, path, "tdboot", 1, 0, NULL, 0);
	rzx_rec_image_free(img);
	compDestroy(comp);
	comp = machine();
	check("recorded", there && (err == ERR_OK) && (loadRZX(comp, path, 0) == ERR_OK));
	remove(path);
	comp->rzx.start = 0;
	comp->rzx.play = 1;
	comp->rzx.fCount = 0;
	comp->rzx.fCurrent = 0;
	rewind(comp->rzx.file);
	rzxGetFrame(comp);
	comp->rzx.noint = 0;
	int last = 0;
	for (int i = 0; (i < 30000000) && comp->rzx.play; i++) {
		if (mark(comp) != 2) last = comp->rzx.fCurrent;
		compExec(comp);
	}
	check("  played to its end", !comp->rzx.overio && (mark(comp) == 2) && (last >= at));
	if (comp->rzx.overio) fprintf(stderr, "over at %i of %i, held to %i\n", comp->rzx.fCurrent, comp->rzx.fTotal, at);
	compDestroy(comp);
}

// The Magic button saves a running program, and the menu has it going on
static void magic(int programs) {
	static const unsigned char code[] = {0xf3, 0x21, MARK & 0xff, MARK >> 8, 0x34, 0x18, 0xfd};	// INC (MARK) forever
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	if (programs > 1) add_file(flp, "two", 'B', 2);
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	comp->flgDOS = 0;
	comp->hw->mapMem(comp);
	for (int i = 0; i < (int)sizeof(code); i++) memWr(comp->mem, 45000 + i, code[i]);
	comp->cpu->regSP = 45900;
	comp->cpu->regPC = 45000;
	run_frames(comp, 5);
	comp_irq(IRQ_NMI, comp);
	run_frames(comp, 5);
	comp_irq(IRQ_NMI_UP, comp);
	run_frames(comp, 400);
	at_dos(comp);
	tdb_kind = TDB_MENU;
	type(comp, "r");
	tdbFile list[128];
	int n = tdb_files(flp, list, 0);
	is("saved, one file listed", n, programs + 1);
	check("  held", tdb_held(comp));
	for (int i = 0; i < n; i++)
		if (list[i].magic) tdb_pick(comp, &list[i]);
	run_frames(comp, 400);
	int was = mark(comp);
	run_frames(comp, 1);
	check("  goes on", (comp->cpu->regPC >= 45003) && (comp->cpu->regPC <= 45007) && (mark(comp) != was));
	compDestroy(comp);
}

// ---- an HFE, whose sectors have no field of a CRC

static void hfe(void) {
	printf("== hfe-%s\n", dosrom);
	char path[4200];
	snprintf(path, sizeof(path), "%s.hfe", hob);
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	check("written", saveHFE(comp, path, 0) == ERR_OK);
	compDestroy(comp);
	comp = machine();
	check("read", loadHFE(comp, path, 0) == ERR_OK);
	remove(path);
	flp = comp->dif->flp[0];
	run_frames(comp, 40);
	tdb_kind = TDB_OFF;
	at_dos(comp);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	key(comp, "r");
	check("a boot file shown on track 0", run_to(comp, "E", 0x18aa) && (compExec(comp), flp->bootLeft && !flp->bootCyl));
	wait_mark(comp);
	is("  and run", mark(comp), BOOT);
	compDestroy(comp);
}

// ---- disk

static void same_disk(void) {
	printf("== disk-%s\n", dosrom);
	Computer* comp = machine();
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	unsigned char sec[256];
	for (int s = 10; s < 17; s++) {			// data the free sectors of track 0 hold
		memset(sec, s * 3, 256);
		diskPutSectorData(flp, 0, s, sec, 256);
	}
	int bad = flp->data[9].map[3];
	flp->data[9].byte[bad + 256] ^= 0x55;		// a bad CRC
	unsigned char weak[512];
	for (int i = 0; i < 512; i++) weak[i] = i * 7;
	flp_add_weak(flp, 0, flp->data[0].map[12], 256, 2, weak, 0);
	flp_add_weak(flp, 11, flp->data[11].map[1], 256, 2, weak, 0);
	flp->changed = 0;
	size_t size = 256 * sizeof(flpTrack);
	flpTrack* was = malloc(size);
	memcpy(was, flp->data, size);
	run_frames(comp, 40);
	tdb_kind = TDB_FILE;
	memWr(comp->mem, MARK, 0);
	at_dos(comp);
	wait_mark(comp);
	is("the boot file ran", mark(comp), BOOT);
	check("every track the same, to its weak sectors", !memcmp(was, flp->data, size));
	check("not changed", !flp->changed);
	free(was);
	compDestroy(comp);
}

// ---- a session

// the disk of one machine in another's drive, as a STATE brings it
static void same_programs(Computer* comp) {
	Floppy* flp = disk(comp);
	add_file(flp, "one", 'B', 1);
	add_file(flp, "two", 'B', 2);
	run_frames(comp, 40);
}

static int host_boot(int kind, const unsigned char* data, int len) {
	tdb_session_set(kind, data, len);
	return ran(NULL, 2, "BB", TDB_OFF, 1);
}

// Taken at every so many instructions of a RUN's load, loaded into another machine and both run on
static void midboot(const char* name, int secs, int whole) {
	int shownAt = 0, asks = 0, sums = 1, marks = 1, tried = 0;
	make_boot(secs, whole, BOOT);
	for (int step = 0; step < 24; step++) {
		Computer* comp = machine();
		same_programs(comp);
		tdb_kind = TDB_OFF;
		at_dos(comp);
		tdb_kind = TDB_FILE;
		memWr(comp->mem, MARK, 0);
		key(comp, "r");
		if (!run_to(comp, "E", 0x18a4)) failures++;
		for (int i = 0; i < 1 + step * 2000; i++) compExec(comp);
		if (mark(comp)) {
			compDestroy(comp);
			break;
		}
		tried++;
		npMach m, om;
		memset(&m, 0, sizeof(m));
		memset(&om, 0, sizeof(om));
		szxBuf b;
		memset(&b, 0, sizeof(b));
		npRec hold = {NULL, 0, 0};
		if (comp->dif->flp[0]->bootLeft) shownAt++;
		if (comp->dif->bootAsk == TDB_ASK_BOOT) asks++;
		if ((szx_build(comp, &b) != ERR_OK) || b.fail) failures++;
		npr_hold(&hold, comp, &m);
		Computer* other = machine();
		same_programs(other);
		if (loadSZX_buf(other, b.data, b.len) != ERR_OK) failures++;
		szx_ext_media(other, 0, 1);
		if (!np_hold_read(other, &om, hold.data, hold.len)) failures++;
		if (np_checksum(comp, &m) != np_checksum(other, &om)) sums = 0;
		wait_mark(comp);
		wait_mark(other);
		if ((mark(comp) != BOOT) || (mark(other) != BOOT)) marks = 0;
		sb_free(&b);
		npr_free(&hold);
		compDestroy(comp);
		compDestroy(other);
	}
	printf("  %s: %d snapshots, %d with the file shown, %d before it\n", name, tried, shownAt, asks);
	check("  the sums alike", sums);
	check("  both start it", marks);
}

static void session(void) {
	printf("== session\n");
	unsigned char file[17 + 256];
	const unsigned char* data;
	int len;
	make_boot(1, 0, BOOT);
	FILE* f = fopen(hob, "rb");
	if (!f || (fread(file, 1, sizeof(file), f) != sizeof(file))) failures++;
	if (f) fclose(f);
	remove(hob);			// a side without the host's file
	is("the host's file", host_boot(TDB_FILE, file, sizeof(file)), BOOT);
	is("the host's Off", host_boot(TDB_OFF, file, sizeof(file)), 0);
	is("the host's menu: the file", host_boot(TDB_MENU, file, sizeof(file)), BOOT);
	is("a file that is none: the built-in boot", host_boot(TDB_FILE, file, 10), BUILTIN);
	is("a kind that is none: the file", host_boot(77, file, sizeof(file)), BOOT);
	make_boot(1, 0, BOOT);
	tdb_kind = TDB_MENU;
	tdb_session_set(TDB_FILE, NULL, 0);
	check("the host's own settings, others than the session's", tdb_session_stale());
	tdb_session_own();
	int kind = tdb_session_get(&data, &len);
	check("  taken", !tdb_session_stale() && (kind == TDB_MENU) && (len == sizeof(file)) && !memcmp(data, file, len));
	tdb_session_set(TDB_FILE, NULL, 0);
	midboot("a file on track 0", 7, 7);
	midboot("a file past the image", 12, 12);
	Computer* comp = machine();
	unsigned long long p = np_print(comp);
	same_programs(comp);
	at_dos(comp);
	int same = (np_print(comp) == p);
	run_to(comp, "r", 0x18a4);
	compExec(comp);
	same = same && (np_print(comp) == p);
	check("the fields' print, a boot or none", same);
	compDestroy(comp);
	make_boot(7, 7, BOOT);
}

// What the sum is made of (np_print): the same whatever the machine does. A wrong one refuses
// two equal builds
static void prints(void) {
	static const struct {
		const char* name;
		const char* hw;
		int mem, dif, chip, neogs;
	} macs[] = {
		{"48K, nothing fitted", "ZX48", MEM_48K, DIF_NONE, SND_NONE, 0},
		{"Pentagon, TurboSound FM, NeoGS", "Pentagon", MEM_128K, DIF_BDI, SND_YM2203, 1},
		{"+3", "Plus3", MEM_128K, DIF_P3DOS, SND_AY, 0},
		{"TSConf", "TSConf", MEM_4M, DIF_BDI, SND_YM, 1},
		{"Next", "ZXNext", MEM_2M, DIF_NONE, SND_AY, 0},
		{"Next KS3", "ZXNextKS3", MEM_4M, DIF_NONE, SND_AY, 0},
	};
	static unsigned char data[300];
	unsigned long long of[sizeof(macs) / sizeof(macs[0])];
	printf("== print\n");
	for (int m = 0; m < (int)(sizeof(macs) / sizeof(macs[0])); m++) {
		Computer* comp = compCreate();
		char name[80];
		snprintf(name, sizeof(name), "%s: the core", macs[m].name);
		if (!compSetHardware(comp, macs[m].hw)) {
			check(name, 0);
			compDestroy(comp);
			continue;
		}
		memSetSize(comp->mem, macs[m].mem, MEM_64K);
		difSetHW(comp->dif, macs[m].dif);
		aymChip* chips[2] = {comp->ts->chipA, comp->ts->chipB};
		for (int i = 0; i < 2; i++) chip_set_type(chips[i], macs[m].chip);
		if (macs[m].neogs) {
			comp->gs->enable = 1;
			gs_set_model(comp->gs, GS_NEOGS);
		}
		compReset(comp, RES_DEFAULT);
		const unsigned long long p = of[m] = np_print(comp);
		const char* moved = NULL;	// the first state with another print
		#define STATE(what) do {if (!moved && (np_print(comp) != p)) moved = what;} while (0)
		for (int f = 0; f < 5; f++) {
			comp->flgFRM = 0;
			for (int i = 0; (i < 200000) && !comp->flgFRM; i++) compExec(comp);
		}
		STATE("after frames");
		tapAddFile(comp->tape, "DATA", 3, sizeof(data), 0x8000, 0x8000, data, 1);
		tapPlay(comp->tape);
		STATE("a tape plays");
		tapEject(comp->tape);
		STATE("the tape out");
		tapRec(comp->tape);
		STATE("a tape recorded");
		tapStop(comp->tape);
		tapEject(comp->tape);
		if (macs[m].dif != DIF_NONE) {
			flp_insert(comp->dif->flp[0], NULL);
			STATE("a disk in");
			flp_eject(comp->dif->flp[0]);
			STATE("the disk out");
		}
		if (macs[m].dif == DIF_P3DOS) {
			// in a Format's step that takes the sectors: a record more, longer with each
			FDC* fdc = comp->dif->fdc;
			int id = 0;
			do {
				dif_plan_set(comp->dif, id);
				fdc->pos = 3;
				fdc->scnt = 9;
			} while ((upd_format_ids(fdc) != 9) && (++id < 40));
			check("+3: in a Format", id < 40);
			STATE("a Format runs");
		}
		if (macs[m].neogs) {
			comp->gs->dmaOn = 1;		// its DMA used: a record more
			STATE("the NeoGS's DMA");
		}
		#undef STATE
		snprintf(name, sizeof(name), "%s: one print%s%s", macs[m].name, moved ? ", another " : "", moved ? moved : "");
		check(name, !moved);
		for (int i = 0; i < m; i++)
			if (of[i] == of[m]) check("  another machine's", 0);
		compDestroy(comp);
	}
	Computer* comp = machine();
	const unsigned long long p = np_print(comp);
	difSetHW(comp->dif, DIF_P3DOS);
	check("another disk interface, another print", np_print(comp) != p);
	compDestroy(comp);
}

// A netplay guest's drive: the host's while its disk is in, the user's own back after
static void drives(void) {
	const int host = FLP_80 | FLP_DS;
	Floppy* flp = flp_spare();
	Floppy* disk = flp_spare();
	printf("== drives\n");
	flp_set_kind(flp, FLP_RO);
	flp_own_keep(flp);
	flp_set_kind(flp, host);
	flp_insert(flp, NULL);
	flp_eject(flp);
	check("in the session, a disk in and out: the host's", flp->trk80 && flp->doubleSide && !flp->protect);
	check("the config has the user's own", flp_own_kind(flp) == FLP_RO);
	flp_insert(flp, NULL);
	flp_own_end(flp);
	check("over, the host's disk in: the host's", flp->trk80 && flp->doubleSide && !flp->protect);
	flp_own_keep(flp);
	flp_own_end(flp);
	check("a second session: the user's own still kept", flp_own_kind(flp) == FLP_RO);
	flp_user_kind(flp, FLP_DS, FLP_DS);
	check("one setting changed: only that one", flp->trk80 && (flp_own_kind(flp) == (FLP_RO | FLP_DS)));
	flp_user_kind(flp, FLP_DS | FLP_RO, FLP_RO);
	check("the tab too, the host's disk in", flp->protect && (flp_own_kind(flp) == FLP_RO));
	flp_set_kind(disk, flp_own_kind(flp));
	flp_take_disk(flp, disk);
	check("another disk in: the user's own", !flp->trk80 && !flp->doubleSide && flp->protect);
	flp_own_keep(flp);
	flp_set_kind(flp, host);
	flp_own_end(flp);
	flp_eject(flp);
	check("the host's disk out: the user's own", !flp->trk80 && !flp->doubleSide && flp->protect);
	flp_own_keep(flp);
	flp_set_kind(flp, host);
	flp_own_end(flp);
	check("over with no disk in: the user's own", !flp->trk80 && !flp->doubleSide && flp->protect);
	flpDestroy(disk);
	flpDestroy(flp);
	// a state from the session, the host's disk in; then the user's own disk and locks
	Computer* comp = machine();
	xState* st = xstate_create();
	flp = comp->dif->flp[1];
	flp_set_kind(flp, FLP_80 | FLP_DS | FLP_RO);
	flp_own_keep(flp);
	flp_set_kind(flp, 0);
	flp_insert(flp, NULL);
	flp_own_end(flp);
	sdcSetLock(comp->sdc, 0);
	int ok = xstate_save(st, comp);
	flp_insert(flp, NULL);
	sdcSetLock(comp->sdc, 1);
	ok = ok && xstate_go_back(st, comp);
	check("gone back to a state from then: the drive the user's own", ok && flp->trk80 && flp->doubleSide && flp->protect && (flp->own == FLP_OWN_LIVE));
	check("...and the card's lock", ok && comp->sdc->lock);
	xstate_destroy(st);
	// a snapshot of a machine whose card is not protected
	szxBuf b;
	memset(&b, 0, sizeof(b));
	sdcSetLock(comp->sdc, 0);
	ok = (szx_build(comp, &b) == ERR_OK) && !b.fail;
	sdcSetLock(comp->sdc, 1);
	ok = ok && (loadSZX_buf(comp, b.data, b.len) == ERR_OK);
	check("a snapshot opened: the card's lock the user's", ok && comp->sdc->lock);
	szx_ext_session = 1;
	ok = ok && (loadSZX_buf(comp, b.data, b.len) == ERR_OK);
	szx_ext_session = 0;
	check("a session's: the host's", ok && !comp->sdc->lock);
	sb_free(&b);
	// a block just written, the card idle: its place in the buffer is past the last byte
	comp->sdc->state = SDC_FREE;
	comp->sdc->buf.pos = (int)sizeof(comp->sdc->buf.data);
	memset(&b, 0, sizeof(b));
	ok = (szx_build(comp, &b) == ERR_OK) && !b.fail;
	comp->sdc->buf.pos = -1;
	ok = ok && (loadSZX_buf(comp, b.data, b.len) == ERR_OK);
	check("a card after a write: as it was", ok && (comp->sdc->buf.pos == (int)sizeof(comp->sdc->buf.data)));
	sb_free(&b);
	compDestroy(comp);
}

int main(int ac, char** av) {
	if (ac < 3) {
		fprintf(stderr, "usage: tdboot-bench ROMDIR TMPDIR\n");
		return 2;
	}
	romdir = av[1];
	snprintf(hob, sizeof(hob), "%s/boot.$B", av[2]);
	make_boot(1, 0, BUILTIN);
	unsigned char own[17 + 256];
	FILE* f = fopen(hob, "rb");
	if (!f || (fread(own, 1, sizeof(own), f) != sizeof(own))) return 2;
	fclose(f);
	tdb_set_builtin(own, sizeof(own));
	make_boot(7, 7, BOOT);
	tdb_set_path(hob);
	const char* roms[] = {"trdos.rom", "trdos504t.rom"};
	for (int i = 0; i < 2; i++) {
		dosrom = roms[i];
		runs();
		lines();
		menus();
		recorded();
		printf("== magic-%s\n", dosrom);
		magic(2);
		magic(1);
	}
	dosrom = roms[0];
	show();
	other();
	hfe();
	session();
	prints();
	drives();
	same_disk();
	return failures ? 1 : 0;
}
