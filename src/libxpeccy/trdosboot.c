// RUN with no name is TR-DOS's RUN "boot". On a disk with no such file its search ends at #18A4,
// JP NZ,#03D9 ("No File(s)"). Here that search is made good: Z set, so the ROM goes on to read a
// descriptor, and at the RET of #18AA either the boot file's descriptor is put in its place, its
// sectors shown to the controller for that load (floppy.c), or the RET goes to run another line,
// as #027B does for a RUN with no name. The disk's bytes stay as they are.
// Known by the ROM's bytes, the same in every TR-DOS 5.0x; the stack tells RUN from LOAD "boot",
// MERGE and a program's own #3D13. The sectors are shown until read (a short BASIC reads the rest
// of its file by #3D13), at most to the end of a command that failed or the start of the next.
// Never with an RZX playing: it holds what its machine did.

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

static int tdb_read(unsigned char* buf) {
	memset(buf, 0, TDB_FILE_MAX);
	if (tdb_path && !tdb_in_session()) {
		FILE* file = x_open_plain(tdb_path);
		int secs = 0;
		if (file) {
			secs = tdb_sectors(buf, (int)fread(buf, 1, TDB_FILE_MAX, file));
			fclose(file);
		}
		if (secs) return secs;
		if (!x_runahead) xlog(XLG_FILE, XLL_WARN, "boot file %s: no BASIC program in Hobeta of 1-%i sectors", tdb_path, TDB_MAX_SECS);
		memset(buf, 0, TDB_FILE_MAX);
	}
	memcpy(buf, tdb_own, tdb_ownLen);
	return tdb_sectors(buf, tdb_ownLen);
}

// a name TR-DOS takes back from a line: no letter the line ends or skips at
static int tdb_name_len(const TRFile* f) {
	int len = 8;
	while (len && (f->name[len - 1] == ' ')) len--;
	if (f->name[0] <= ' ') return 0;
	for (int i = 0; i < len; i++)
		if ((f->name[i] == 0x0d) || (f->name[i] == 0x0e)) return 0;
	return len;
}

// The disk's one BASIC program that can be run by its name, -1 with none or more
static int tdb_only_program(const TRFile* cat, int n) {
	int res = -1;
	for (int i = 0; i < n; i++) {
		if ((cat[i].name[0] == 0x01) || (cat[i].ext != 'B')) continue;
		if (res >= 0) return -1;
		res = i;
	}
	return ((res >= 0) && tdb_name_len(&cat[res])) ? res : -1;
}

static void tdb_missing(Computer* comp) {
	DiskIF* dif = comp->dif;
	dif->bootAsk = 0;
	if (comp->cpu->flgZ || ((tdb_kind == TDB_OFF) && !tdb_in_session())) return;
	if (!tdb_in_run(comp) || !tdb_known_rom(comp)) return;
	for (int i = 0; i < 9; i++)
		if ((memRd(comp->mem, TRV_NAME + i) & 0xff) != "boot    B"[i]) return;
	Floppy* flp = dif->fdc->flp;
	if (flp->virt && (comp->hw->id == HW_TSLAB)) return;	// TSConf's own disk, whatever is in the drive
	if (!flp->insert || (diskGetType(flp) != DISK_TYPE_TRD)) return;
	dif->bootAsk = 1;
	comp->cpu->flgZ = 1;
	if (!x_runahead) rzx_rec_touch();	// a playback is not trapped, and the ROM reads a sector on
}

// the RET goes to adr, the stack under it as TR-DOS's own jump there has it
static void tdb_ret_to(Computer* comp, int adr) {
	comp->cpu->regSP -= 2;
	tdb_wrw(comp, comp->cpu->regSP, adr);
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
	for (int i = 0; i < 13; i++)
		tdb_wr(comp, TRV_NAME + i, buf[i]);
	tdb_wr(comp, TRV_NAME + 13, secs);
	tdb_wr(comp, TRV_NAME + 14, place & 0xff);
	tdb_wr(comp, TRV_NAME + 15, place >> 8);
	return 1;
}

// RUN "name" of the disk's only program at E_LINE, the variables as #027B leaves them
static int tdb_plant_line(Computer* comp) {
	TRFile cat[128];
	int file = tdb_only_program(cat, diskGetTRCatalog(comp->dif->fdc->flp, cat));
	int run = tdb_run_line(comp);
	if (!run || (file < 0)) return 0;
	int len = tdb_name_len(&cat[file]);
	int start = tdb_rdw(comp, BAS_E_LINE);
	int adr = start;
	tdb_wr(comp, adr++, 0xf7);
	tdb_wr(comp, adr++, '"');
	int drv = comp->dif->sys & 3;
	// RUN "b:boot"; and "x:" of a name would be a drive
	if ((cat[file].name[1] == ':') || (memRd(comp->mem, TRV_DRIVE) != drv)) {
		tdb_wr(comp, adr++, 'A' + drv);
		tdb_wr(comp, adr++, ':');
	}
	for (int i = 0; i < len; i++) {
		tdb_wr(comp, adr++, cat[file].name[i]);
		if (cat[file].name[i] == '"') tdb_wr(comp, adr++, '"');
	}
	tdb_wr(comp, adr++, '"');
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

static void tdb_found(Computer* comp) {
	int ask = comp->dif->bootAsk;
	comp->dif->bootAsk = 0;
	if (!ask || !tdb_in_run(comp) || !tdb_known_rom(comp)) return;
	if (!tdb_plant_line(comp) && !tdb_plant_boot(comp)) tdb_ret_to(comp, 0x03d9);	// "No File(s)" after all
	if (!x_runahead) rzx_rec_touch();	// none of it came through a port
}

// A command that failed, or the next one: nothing is left to load. A #3D13 call ends at #01D3 too
static void tdb_command(Computer* comp, int adr) {
	static const unsigned char end[] = {0x21, 0x00, 0x00, 0x22, 0xf8, 0x5c};
	static const unsigned char start[] = {0x7e, 0x47, 0xe6, 0x80, 0x78, 0x28};
	int shown = 0;
	for (int i = 0; i < 4; i++) shown |= (comp->dif->flp[i]->bootLeft != 0);
	if (!shown || !dtrap_rom_is(comp, adr, (adr == 0x01d3) ? end : start, 6)) return;
	if ((adr == 0x01d3) && (memRd(comp->mem, TRV_CALL) & 0xff)) return;
	for (int i = 0; i < 4; i++) comp->dif->flp[i]->bootLeft = 0;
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
