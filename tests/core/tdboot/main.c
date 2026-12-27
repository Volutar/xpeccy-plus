// Headless bench of a TR-DOS disk with no "boot" (trdosboot.c): a Pentagon with TR-DOS's own ROM,
// disks made here whose programs POKE a number of their own, and lines typed at A>.
//
//	run	RUN with no boot on the disk: its only program, else the boot file; off, a session, a
//		boot of its own, no TR-DOS disk
//	lines	what is not that: RUN "nosuch", LOAD "boot", a program's name with marks in it
//	show	the boot file's sectors: gone once read, with the head's first step, at a write, an eject
//		and a reset; at the far cylinder; past what fits
//	other	drive B, boot files that are none, an RZX being made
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

#define MARK	40000		// where the programs POKE
#define BOOT	77		// what the boot file does, the disk's own programs 1, 2...
#define BUILTIN	99

static int failures;
static const char* romdir;
static const char* dosrom;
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
		while (!comp->flgFRM) compExec(comp);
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

// at TR-DOS's A>: a reset into it with no disk, which its own run of boot finds missing
static void at_dos(Computer* comp) {
	compReset(comp, RES_DOS);
	run_frames(comp, 150);
}

static void type(Computer* comp, const char* line) {
	for (; *line; line++) {
		char k[3] = {*line, 0, 0};
		if (*line == '"') strcpy(k, "Sp");
		if (*line == ':') strcpy(k, "Sz");
		key(comp, k);
	}
	key(comp, "E");
	run_frames(comp, 400);
}

static int mark(Computer* comp) {
	return memRd(comp->mem, MARK) & 0xff;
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
	compReset(comp, RES_DOS);
	run_frames(comp, 500);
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
	type(comp, keys);
	is(name, mark(comp), want);
	check("  nothing shown", !flp->bootLeft && !comp->dif->bootAsk);
	compDestroy(comp);
}

static void lines(void) {
	printf("== lines-%s\n", dosrom);
	line("RUN \"boot\"", "r\"boot\"", BOOT);
	line("RUN \"two\"", "r\"two\"", 2);
	line("RUN \"nosuch\"", "r\"nosuch\"", 0);
	line("LOAD \"boot\"", "j\"boot\"", 0);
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
	check("  still there", flp->bootLeft != 0);
	unsigned left = flp->bootLeft;
	flpStep(flp, FLP_BACK);
	check("  no step at track 0", flp->bootLeft == left);
	flpStep(flp, FLP_FORWARD);
	check("  gone with a step", !flp->bootLeft);
	compDestroy(comp);
	comp = shown(7, 0);
	flp = comp->dif->flp[0];
	flp_boot_read(flp, 0, 9);
	check("  not by the disk's sector 9", flp->bootLeft != 0);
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
	at_dos(comp);
	run_frames(comp, 350);
	is("the boot file ran", mark(comp), BOOT);
	check("every track the same, to its weak sectors", !memcmp(was, flp->data, size));
	check("not changed", !flp->changed);
	free(was);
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
		show();
		other();
		same_disk();
	}
	return failures ? 1 : 0;
}
