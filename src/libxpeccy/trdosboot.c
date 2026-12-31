// RUN with no name is TR-DOS's RUN "boot". On a disk with no such file its search ends at #18A4,
// JP NZ,#03D9 ("No File(s)"). Here that search is made good: Z set, so the ROM goes on to read a
// descriptor, and at the RET of #18AA either the boot file's descriptor is put in its place, its
// sectors shown to the controller for that load (floppy.c), or the RET goes to run another line,
// as #027B does for a RUN with no name. The disk's bytes stay as they are.
// Known by the ROM's bytes, the same in every TR-DOS 5.0x; the stack tells RUN from LOAD "boot",
// MERGE and a program's own #3D13. The sectors are shown until read (a short BASIC reads the rest
// of its file by #3D13), at most to the end of a command that failed or the start of the next.
// Never with an RZX playing: it holds what its machine did.
// For the file menu the RET of #18AA goes to itself until there is a pick: the program holds the
// machine there between two steps, and a recording stands. The name and zeros left at #5CDD, which
// no file has, say the same to a machine loaded from a snapshot made meanwhile.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "trdosboot.h"
#include "fdc.h"
#include "disktrap.h"
#include "xlog.h"
#include "cpu/Z80/z80.h"
#include "filetypes/filetypes.h"

int tdb_kind = TDB_OFF;
int (*tdb_session)(void) = NULL;

#define TDB_MAX_SECS	32
#define TDB_FILE_MAX	(HOB_HEAD_SIZE + TDB_MAX_SECS * 256)

static char* tdb_path = NULL;
static unsigned char tdb_own[TDB_FILE_MAX];
static int tdb_ownLen = 0;
static int tdb_sesKind = TDB_FILE;
static unsigned char tdb_ses[TDB_FILE_MAX];
static int tdb_sesLen = 0;

// TR-DOS's variables, and the BASIC's
#define TRV_NAME	0x5cdd	// the descriptor: name, type, start, length, sectors, sector, track
#define TRV_BASIC	0x5d0e
#define TRV_DRIVE	0x5d19	// the default drive
#define TRV_CALL	0x5d1f	// #FF in a #3D13 call
#define BAS_FLAGS	0x5c3b
#define BAS_E_LINE	0x5c59
#define BAS_K_CUR	0x5c5b
#define BAS_WORKSP	0x5c61	// STKBOT and STKEND after it

void tdb_set_path(const char* path) {
	char* p = path ? (char*)malloc(strlen(path) + 1) : NULL;
	if (p) strcpy(p, path);
	free(tdb_path);
	tdb_path = p;
}

void tdb_set_builtin(const unsigned char* data, int len) {
	tdb_ownLen = ((len > 0) && (len <= TDB_FILE_MAX)) ? len : 0;
	memcpy(tdb_own, data, tdb_ownLen);
}

static int tdb_in_session(void) {
	return tdb_session && tdb_session();
}

// what a missing boot does now
static int tdb_kind_now(void) {
	if (!tdb_in_session()) return tdb_kind;
	return (tdb_sesKind == TDB_MENU) ? TDB_FILE : tdb_sesKind;
}

static int tdb_rdw(Computer* comp, int adr) {
	return (memRd(comp->mem, adr & 0xffff) & 0xff) | ((memRd(comp->mem, (adr + 1) & 0xffff) & 0xff) << 8);
}

static void tdb_wr(Computer* comp, int adr, int val) {
	comp->cpu->mwr(adr & 0xffff, val & 0xff, comp->cpu->xptr);
}

static void tdb_wrw(Computer* comp, int adr, int val) {
	tdb_wr(comp, adr, val);
	tdb_wr(comp, adr + 1, val >> 8);
}

// inside RUN's call of LOAD_FILE, in its call of GET_PARAMS
static int tdb_in_run(Computer* comp) {
	int sp = comp->cpu->regSP;
	return (tdb_rdw(comp, sp) == 0x1839) && (tdb_rdw(comp, sp + 2) == 0x1d53);
}

static int tdb_known_rom(Computer* comp) {
	static const unsigned char found[] = {0xc2, 0xd9, 0x03, 0xcd, 0x5d, 0x16, 0xc9};	// #18A4 to its RET
	static const unsigned char load[] = {0xcd, 0x7a, 0x18};
	static const unsigned char run[] = {0xcd, 0x36, 0x18};
	return dtrap_rom_is(comp, 0x18a4, found, sizeof(found)) && dtrap_rom_is(comp, 0x1836, load, sizeof(load))
		&& dtrap_rom_is(comp, 0x1d50, run, sizeof(run));
}

// GO2RUNBOOT, which runs the line at E_LINE: the JR that ends #027B. 0: not there
static int tdb_run_line(Computer* comp) {
	static const unsigned char end[] = {0xfd, 0xcb, 0x01, 0xde, 0x18};	// SET 3,(IY+1): JR
	static const unsigned char begin[] = {0x2a, 0x59, 0x5c};		// LD HL,(E_LINE)
	if (!dtrap_rom_is(comp, 0x027b, begin, sizeof(begin))) return 0;
	for (int adr = 0x027e; adr < 0x02c0; adr++) {
		if (!dtrap_rom_is(comp, adr, end, sizeof(end))) continue;
		adr += sizeof(end);
		return adr + 1 + (signed char)mem_page_rd(mem_get_page(comp->mem, adr), adr);
	}
	return 0;
}

// The sectors of the Hobeta file at buf (they start at HOB_HEAD_SIZE), 0: it is not a BASIC program
// in Hobeta. Its checksum is not looked at: TR-DOS tools leave wrong ones
static int tdb_sectors(const unsigned char* buf, int len) {
	int secs = buf[14];
	if ((len < HOB_HEAD_SIZE) || (buf[8] != 'B') || buf[13] || (secs < 1) || (secs > TDB_MAX_SECS)) return 0;
	return (len > HOB_HEAD_SIZE + (secs - 1) * 256) ? secs : 0;
}

static int tdb_read_builtin(unsigned char* buf) {
	memset(buf, 0, TDB_FILE_MAX);
	memcpy(buf, tdb_own, tdb_ownLen);
	return tdb_sectors(buf, tdb_ownLen);
}

// this side's own, whatever a session has
static int tdb_read_own(unsigned char* buf) {
	if (tdb_path) {
		memset(buf, 0, TDB_FILE_MAX);
		FILE* file = x_open_plain(tdb_path);
		int secs = 0;
		if (file) {
			secs = tdb_sectors(buf, (int)fread(buf, 1, TDB_FILE_MAX, file));
			fclose(file);
		}
		if (secs) return secs;
		if (!x_runahead) xlog(XLG_FILE, XLL_WARN, "boot file %s: no BASIC program in Hobeta of 1-%i sectors", tdb_path, TDB_MAX_SECS);
	}
	return tdb_read_builtin(buf);
}

static int tdb_read(unsigned char* buf) {
	if (!tdb_in_session()) return tdb_read_own(buf);
	memset(buf, 0, TDB_FILE_MAX);
	memcpy(buf, tdb_ses, tdb_sesLen);
	int secs = tdb_sectors(buf, tdb_sesLen);
	return secs ? secs : tdb_read_builtin(buf);
}

// this side's own file as a session has it: its length, 0 with none
static int tdb_own_file(unsigned char* buf) {
	int secs = tdb_read_own(buf);
	return secs ? HOB_HEAD_SIZE + secs * 256 : 0;
}

void tdb_session_set(int kind, const unsigned char* data, int len) {
	tdb_sesKind = ((kind >= TDB_OFF) && (kind <= TDB_MENU)) ? kind : TDB_FILE;
	tdb_sesLen = (data && (len > 0) && (len <= TDB_FILE_MAX)) ? len : 0;
	if (tdb_sesLen) memcpy(tdb_ses, data, tdb_sesLen);
}

int tdb_session_get(const unsigned char** data, int* len) {
	*data = tdb_ses;
	*len = tdb_sesLen;
	return tdb_sesKind;
}

void tdb_session_own(void) {
	unsigned char buf[TDB_FILE_MAX];
	int len = tdb_own_file(buf);
	tdb_session_set(tdb_kind, buf, len);
}

int tdb_session_stale(void) {
	unsigned char buf[TDB_FILE_MAX];
	int len = tdb_own_file(buf);
	return (tdb_kind != tdb_sesKind) || (len != tdb_sesLen) || memcmp(buf, tdb_ses, len);
}

// a name TR-DOS takes back from a line: no letter the line ends or skips at
static int tdb_name_len(const unsigned char* name) {
	int len = 8;
	while (len && (name[len - 1] == ' ')) len--;
	if (name[0] <= ' ') return 0;
	for (int i = 0; i < len; i++)
		if ((name[i] == 0x0d) || (name[i] == 0x0e)) return 0;
	return len;
}

static int tdb_may_ask(void) {
	return tdb_kind_now() == TDB_MENU;
}

// Magic's 48K or the first of its 128K set: 192 sectors of code named @ and what the user added.
// @0 to @8 are the set's pages
static int tdb_is_magic(const TRFile* f) {
	return (f->ext == 'C') && (f->name[0] == '@') && (f->slen == 0xc0);
}

// The disk's one BASIC program that can be run by its name. 0: none or more. menu: also 0 with
// Magic's memory on the disk, which only the menu can start
static int tdb_only_program(Floppy* flp, unsigned char* name, int menu) {
	TRFile cat[128];
	int cnt = diskGetTRCatalog(flp, cat);
	int res = -1;
	for (int i = 0; i < cnt; i++) {
		if (cat[i].name[0] == 0x01) continue;
		if (menu && tdb_is_magic(&cat[i])) return 0;
		if (cat[i].ext != 'B') continue;
		if (res >= 0) return 0;
		res = i;
	}
	if ((res < 0) || !tdb_name_len(cat[res].name)) return 0;
	memcpy(name, &cat[res], 9);
	return 1;
}

static int tdb_is_page(const TRFile* f) {
	return (f->ext == 'C') && (f->name[0] == '@') && (f->name[1] >= '0') && (f->name[1] <= '8')
		&& !memcmp(f->name + 2, "      ", 6) && (f->slen != 0xc0);
}

int tdb_files(Floppy* flp, tdbFile* dst, int all) {
	TRFile cat[128];
	int cnt = flp->insert ? diskGetTRCatalog(flp, cat) : 0;
	int n = 0;
	for (int code = all ? 1 : 0; (code < 2) && !n; code++) {	// code files alone where there is nothing else
		for (int i = 0; i < cnt; i++) {
			TRFile* f = &cat[i];
			int magic = tdb_is_magic(f);
			if (!tdb_name_len(f->name) || tdb_is_page(f)) continue;
			if ((f->ext != 'B') && !magic && !(code && (f->ext == 'C'))) continue;
			int k = 0;
			while ((k < n) && memcmp(dst[k].name, f, 9)) k++;
			if (k < n) continue;		// TR-DOS finds the first by that name
			memcpy(dst[n].name, f, 9);
			dst[n++].magic = magic;
		}
	}
	return n;
}

int tdb_held(Computer* comp) {
	return (comp->dif->bootAsk == TDB_ASK_HOLD) && !comp->dif->bootPick && tdb_may_ask() && !comp->rzx.play
		&& comp->flgDOS && (comp->cpu->regPC == 0x18aa);	// not where the Debugger has taken it
}

void tdb_pick(Computer* comp, const tdbFile* f) {
	DiskIF* dif = comp->dif;
	dif->bootPick = !f ? TDB_PICK_LEAVE : f->magic ? TDB_PICK_MAGIC : TDB_PICK_FILE;
	if (f) memcpy(dif->bootName, f->name, 9);
}

static void tdb_missing(Computer* comp) {
	DiskIF* dif = comp->dif;
	dif->bootAsk = TDB_ASK_NONE;
	dif->bootPick = TDB_PICK_NONE;
	if (comp->cpu->flgZ || (tdb_kind_now() == TDB_OFF)) return;
	if (!tdb_in_run(comp) || !tdb_known_rom(comp)) return;
	for (int i = 0; i < 9; i++)
		if ((memRd(comp->mem, TRV_NAME + i) & 0xff) != "boot    B"[i]) return;
	Floppy* flp = dif->fdc->flp;
	if (flp->virt && (comp->hw->id == HW_TSLAB)) return;	// TSConf's own disk, whatever is in the drive
	if (!flp->insert || (diskGetType(flp) != DISK_TYPE_TRD)) return;
	dif->bootAsk = TDB_ASK_BOOT;
	comp->cpu->flgZ = 1;
	if (!x_runahead) rzx_rec_touch();	// a playback is not trapped, and the ROM reads a sector on
}

// the RET goes to adr, the stack under it as TR-DOS's own jump there has it
static void tdb_ret_to(Computer* comp, int adr) {
	comp->cpu->regSP -= 2;
	tdb_wrw(comp, comp->cpu->regSP, adr);
}

// Only while a boot file is shown: a trapped page runs slower, and the 48K's BEEPER is on #03
static void tdb_arm_end(Computer* comp, int on) {
	mem_set_m1trap(comp->mem, 0x01d3 >> 8, M1T_TRDOS, on);
	mem_set_m1trap(comp->mem, 0x030a >> 8, M1T_TRDOS, on);
}

void tdb_loaded(Computer* comp) {
	for (int i = 0; i < 4; i++)
		if (flp_boot_shown(comp->dif->flp[i])) tdb_arm_end(comp, 1);
}

static int tdb_plant_boot(Computer* comp) {
	unsigned char buf[TDB_FILE_MAX];
	unsigned char sys[256];
	Floppy* flp = comp->dif->fdc->flp;
	int secs = tdb_read(buf);
	int dside = diskGetSectorData(flp, 0, 9, sys, 256) && (sys[0xe3] == 0x16);
	// TR-DOS looks for the autostart line in the 4 bytes after the BASIC. If they reach the next
	// sector, it reads that one too, and the BASIC may want it again for itself
	int len = buf[9] | (buf[10] << 8);
	int last = (len + 4) >> 8;
	int twice = (last > ((len - 1) >> 8)) ? last : -1;
	int place = flp_boot_show(flp, buf + HOB_HEAD_SIZE, secs, twice, dside);
	if (place < 0) {
		if (!x_runahead) xlog(XLG_FILE, XLL_WARN, "boot file: no place for its %i sectors beside this disk", secs);
		return 0;
	}
	tdb_arm_end(comp, 1);
	for (int i = 0; i < 13; i++)
		tdb_wr(comp, TRV_NAME + i, buf[i]);
	tdb_wr(comp, TRV_NAME + 13, secs);
	tdb_wr(comp, TRV_NAME + 14, place & 0xff);
	tdb_wr(comp, TRV_NAME + 15, place >> 8);
	return 1;
}

// The file's line at E_LINE, the variables as #027B leaves them: RUN "name", for code RUN "name" CODE,
// for Magic's memory GO TO "name" CODE
static int tdb_plant_line(Computer* comp, const unsigned char* name, int magic) {
	int run = tdb_run_line(comp);
	int len = tdb_name_len(name);
	if (!run || !len) return 0;
	int start = tdb_rdw(comp, BAS_E_LINE);
	int adr = start;
	tdb_wr(comp, adr++, magic ? 0xec : 0xf7);
	tdb_wr(comp, adr++, '"');
	int drv = comp->dif->sys & 3;
	// RUN "b:boot"; and "x:" of a name would be a drive
	if ((name[1] == ':') || (memRd(comp->mem, TRV_DRIVE) != drv)) {
		tdb_wr(comp, adr++, 'A' + drv);
		tdb_wr(comp, adr++, ':');
	}
	for (int i = 0; i < len; i++) {
		tdb_wr(comp, adr++, name[i]);
		if (name[i] == '"') tdb_wr(comp, adr++, '"');
	}
	tdb_wr(comp, adr++, '"');
	if (name[8] != 'B') tdb_wr(comp, adr++, 0xaf);
	tdb_wrw(comp, BAS_K_CUR, adr);
	tdb_wr(comp, adr++, 0x0d);
	tdb_wr(comp, adr++, 0x80);
	for (int i = 0; i < 3; i++)
		tdb_wrw(comp, BAS_WORKSP + i * 2, adr);
	tdb_wr(comp, BAS_FLAGS, memRd(comp->mem, BAS_FLAGS) | 0x08);
	tdb_wr(comp, TRV_BASIC, 0);
	tdb_ret_to(comp, run);
	return 1;
}

static int tdb_marked(Computer* comp) {
	for (int i = 0; i < 16; i++)
		if ((memRd(comp->mem, TRV_NAME + i) & 0xff) != ((i < 9) ? "boot    B"[i] : 0)) return 0;
	return 1;
}

// 1: the machine waits for a pick
static int tdb_ask(Computer* comp) {
	DiskIF* dif = comp->dif;
	tdbFile list[128];
	if (!tdb_may_ask()) return 0;
	if (dif->bootAsk != TDB_ASK_HOLD) {
		if (!tdb_run_line(comp) || !tdb_files(dif->fdc->flp, list, 0)) return 0;
		dif->bootAsk = TDB_ASK_HOLD;
		dif->bootPick = TDB_PICK_NONE;
		for (int i = 0; i < 16; i++)
			tdb_wr(comp, TRV_NAME + i, (i < 9) ? "boot    B"[i] : 0);
		if (!x_runahead) rzx_rec_touch();
	}
	tdb_ret_to(comp, 0x18aa);
	if (!x_runahead) comp->flgBRK = 1;		// the program looks before the next step
	return 1;
}

static void tdb_found(Computer* comp) {
	DiskIF* dif = comp->dif;
	if (!tdb_in_run(comp) || !tdb_known_rom(comp)) {
		dif->bootAsk = TDB_ASK_NONE;
		return;
	}
	if (!dif->bootAsk && !tdb_marked(comp)) return;
	if ((dif->bootAsk == TDB_ASK_HOLD) && !x_runahead) rzx_rec_stand(comp);
	unsigned char name[9];
	int ok = 0;
	if ((dif->bootAsk == TDB_ASK_HOLD) && dif->bootPick) {
		ok = (dif->bootPick != TDB_PICK_LEAVE) && tdb_plant_line(comp, dif->bootName, dif->bootPick == TDB_PICK_MAGIC);
	} else if ((dif->bootAsk == TDB_ASK_HOLD) && tdb_ask(comp)) {
		return;			// held already: the disk is not read again at every step
	} else if (tdb_only_program(dif->fdc->flp, name, tdb_may_ask() && tdb_run_line(comp))) {
		ok = tdb_plant_line(comp, name, 0) || tdb_plant_boot(comp);
	} else if (tdb_ask(comp)) {
		return;
	} else if (tdb_kind_now() == TDB_FILE) {
		ok = tdb_plant_boot(comp);
	}
	dif->bootAsk = TDB_ASK_NONE;
	dif->bootPick = TDB_PICK_NONE;
	if (!ok) tdb_ret_to(comp, 0x03d9);		// "No File(s)" after all
	if (!x_runahead) rzx_rec_touch();		// none of it came through a port
}

// A command that failed, or the next one: nothing is left to load. A #3D13 call ends at #01D3 too
static void tdb_command(Computer* comp, int adr) {
	static const unsigned char end[] = {0x21, 0x00, 0x00, 0x22, 0xf8, 0x5c};
	static const unsigned char start[] = {0x7e, 0x47, 0xe6, 0x80, 0x78, 0x28};
	if (!dtrap_rom_is(comp, adr, (adr == 0x01d3) ? end : start, 6)) return;
	if ((adr == 0x01d3) && (memRd(comp->mem, TRV_CALL) & 0xff)) return;
	for (int i = 0; i < 4; i++) comp->dif->flp[i]->bootLeft = 0;
	tdb_arm_end(comp, 0);
}

void tdb_fetch(Computer* comp, int adr) {
	if ((adr != 0x18a4) && (adr != 0x18aa) && (adr != 0x01d3) && (adr != 0x030a)) return;
	if (!comp->flgDOS || (comp->dif->type != DIF_BDI) || comp->rzx.play) return;
	if (adr == 0x18a4)
		tdb_missing(comp);
	else if (adr == 0x18aa)
		tdb_found(comp);
	else
		tdb_command(comp, adr);
}
