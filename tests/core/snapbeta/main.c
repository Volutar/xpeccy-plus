// Headless bench of the Beta disk's WD after a snapshot that keeps no state of its own
// (.sna, .z80, Fuse's SZX): the head is left loaded only when the snapshot was taken in
// TR-DOS (the 128K .sna's TR-DOS byte, the SZX's PAGED flag), so it unloads 15 revolutions
// on; any other leaves the WD idle with HLD down - no drive turns, a disk in or not. HLD is
// every drive's motor and READY on the Beta.
//
// Each snapshot is taken on a Pentagon whose head was loaded by a seek, with the app's own
// savers (a Fuse SZX is ours with its creator block made plain), and loaded into a fresh
// Pentagon, Fast Disk Access off and on.
//
//	outside	48K .sna, 128K .sna with TR-DOS off, .z80, Fuse SZX not paged: the head down
//		after the load and 4 s on, drive A with a disk and empty
//	inside	128K .sna in TR-DOS, Fuse SZX paged: the head loaded, unloaded by the disk's
//		15th index; with drive A empty no index comes and it stays
//	midload	a sector read with no seek before it, the head where the loader left it and
//		the track register put back (as a loader holding its track does): after a
//		snapshot in TR-DOS it reads, after one outside it is not ready
//
//	bounds	a read with fast disk access, DRQ up, saved as our .szx and its FDC record made
//		another file's: a byte's budget (hold) of 2e9 ns, a pause (wait) of INT_MIN; the
//		read loaded from it ends, with no one taking the bytes
//
//	allram	a 48K with something in every page: as a file its .szx has the 48K's three pages,
//		as a netplay STATE (szx_set_all_ram) it brings all the RAM a checksum takes
//
//	snapbeta-bench ROMDIR TMPDIR

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "cpu/Z80/z80.h"
#include "filetypes/filetypes.h"
#include "filetypes/szx.h"

#define BACK	0x8000		// JR $ in RAM
#define BUF	0x9000

static int failures;
static const char* romdir;
static char trd[4096];
static char tmpdir[4096];

static void check(const char* name, int ok) {
	printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static const char* pen_roms[] = {"128p-0.rom", "128p-1.rom", "gluck.rom", "trdos.rom", NULL};

static int load_roms(Computer* comp) {
	int n = 0;
	for (const char** names = pen_roms; *names; names++) {
		char path[4096];
		snprintf(path, sizeof(path), "%s/%s", romdir, *names);
		FILE* f = fopen(path, "rb");
		if (!f) {
			fprintf(stderr, "no rom '%s'\n", path);
			exit(1);
		}
		n += (int)fread(comp->mem->romData + n, 1, MEM_512K - n, f);
		fclose(f);
	}
	return n;
}

// the byte of track t, sector s (1..16), offset k
static unsigned char trd_byte(int t, int s, int k) {
	return (t * 29 + s * 13 + k * 7 + (k >> 5)) & 0xff;
}

static void make_trd(const char* path) {
	unsigned char* img = calloc(160, 0x1000);
	for (int t = 0; t < 160; t++)
		for (int s = 0; s < 16; s++)
			for (int k = 0; k < 256; k++)
				img[(t * 16 + s) * 256 + k] = trd_byte(t, s + 1, k);
	unsigned char* sys = img + 8 * 256;
	memset(sys, 0, 256);
	sys[0xe2] = 1;
	sys[0xe3] = 0x16;		// 80 DS
	sys[0xe5] = 2544 & 0xff;
	sys[0xe6] = 2544 >> 8;
	sys[0xe7] = 0x10;		// TR-DOS
	FILE* f = fopen(path, "wb");
	fwrite(img, 0x1000, 160, f);
	fclose(f);
	free(img);
}

static void run_frames(Computer* comp, int n) {
	int end = comp->vid->fcnt + n;
	while (comp->vid->fcnt < end)
		compExec(comp);
}

static void push(Computer* comp, int w) {
	CPU* cpu = comp->cpu;
	cpu->regSP -= 2;
	memWr(comp->mem, cpu->regSP, w & 0xff);
	memWr(comp->mem, cpu->regSP + 1, (w >> 8) & 0xff);
}

// steps until PC is at stop, at most 10 s
static int run_to(Computer* comp, int stop) {
	long long limit = comp->tickTotal + 3500000LL * 10;
	do {
		compExec(comp);
	} while ((comp->cpu->regPC != stop) && (comp->tickTotal < limit));
	return comp->cpu->regPC == stop;
}

// A Pentagon in 48 BASIC's paging (#3Dxx pages TR-DOS in), the disk in drive A or none,
// the CPU in a JR $ at BACK with interrupts off
static Computer* machine(int disk) {
	Computer* comp = compCreate();
	if (!compSetHardware(comp, "Pentagon")) {
		fprintf(stderr, "no Pentagon core\n");
		exit(1);
	}
	memSetSize(comp->mem, MEM_128K, MEM_128K);
	memSetSize(comp->mem, MEM_128K, load_roms(comp));
	difSetHW(comp->dif, DIF_BDI);
	compSetBaseFrq(comp, 3.5);
	xhost_time_fixed = 1759665600;
	comp_power_on(comp);
	compReset(comp, RES_128);
	comp_kbd_release(comp);
	if (disk && (trd_read(comp->dif->flp[0], trd) != ERR_OK)) {
		fprintf(stderr, "can't read %s\n", trd);
		exit(1);
	}
	run_frames(comp, 100);
	CPU* cpu = comp->cpu;
	cpu->flgIFF1 = cpu->flgIFF2 = 0;
	memWr(comp->mem, BACK, 0x18);
	memWr(comp->mem, BACK + 1, 0xfe);
	cpu->regPC = BACK;
	cpu->regSP = 0xbf00;
	cpu->iwr(0x7ffd, 0x10, cpu->xptr);
	run_frames(comp, 2);
	return comp;
}

static void beta(Computer* comp, int port, int val) {
	difOut(comp->dif, port, val, 1);
}

static int beta_in(Computer* comp, int port) {
	int v = 0xff;
	difIn(comp->dif, port, &v, 1);
	return v;
}

static int hld(Computer* comp) {
	return comp->dif->fdc->flop[0]->motor;
}

// drive A's head stepped to track trk by a seek, the head loaded (h=1) or not
static void beta_seek(Computer* comp, int trk, int h) {
	beta(comp, 0xff, 0x3c);
	beta(comp, 0x7f, trk);
	beta(comp, 0x1f, h ? 0x18 : 0x10);
	for (int i = 0; (i < 200) && !comp->dif->fdc->idle; i++) run_frames(comp, 1);
	beta_in(comp, 0x1f);
}

// The machine a snapshot is taken on: the head on track 5 and loaded by a seek, as a
// loader's last read leaves it; dos: the CPU then inside TR-DOS's delay #3DFD, at the
// real speed (fast disk access cuts the delay short)
static Computer* source(int dos) {
	int flag = fdcFlag;
	fdcFlag &= ~FDC_FAST;
	Computer* comp = machine(1);
	beta_seek(comp, 5, 1);
	if (dos) {
		CPU* cpu = comp->cpu;
		push(comp, BACK);
		push(comp, 0x3dfd);
		cpu->regBC = 0x1234;
		cpu->regPC = 0x3d2f;		// NOP, RET: TR-DOS in, to #3DFD
		long long end = comp->tickTotal + 35000;
		while (comp->tickTotal < end) compExec(comp);
	}
	if (!hld(comp) || (comp->flgDOS != dos)) {
		fprintf(stderr, "source machine: HLD %d, DOS %d\n", hld(comp), comp->flgDOS);
		exit(1);
	}
	fdcFlag = flag;
	return comp;
}

enum {SNA48, SNA128, Z80, FUSE_SZX};
static const char* kind_name[] = {"48K .sna", "128K .sna", ".z80", "Fuse SZX"};

static void put32(unsigned char* p, unsigned v) {
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
	p[3] = (v >> 24) & 0xff;
}

static unsigned get32(const unsigned char* p) {
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

// Ours made Fuse's: its creator block without the records that are ours alone, the B128
// block's PAGED flag as dos says
static unsigned char* fuse_szx(Computer* comp, int dos, size_t* len) {
	szxBuf b;
	if (szx_build(comp, &b) != ERR_OK) {
		fprintf(stderr, "szx_build failed\n");
		exit(1);
	}
	unsigned char* out = calloc(1, b.len + 64);
	memcpy(out, b.data, 8);
	size_t o = 8;
	for (size_t i = 8; i + 8 <= b.len; ) {
		unsigned n = get32(b.data + i + 4);
		if (!memcmp(b.data + i, "CRTR", 4)) {
			memcpy(out + o, "CRTR", 4);
			put32(out + o + 4, 36);
			memset(out + o + 8, 0, 36);
			memcpy(out + o + 8, "Fuse", 4);
			out[o + 8 + 32] = 1;
			out[o + 8 + 34] = 6;
			o += 44;
		} else {
			memcpy(out + o, b.data + i, 8 + n);
			if (!memcmp(out + o, "B128", 4))
				out[o + 8] = dos ? (out[o + 8] | 4) : (out[o + 8] & ~4);
			o += 8 + n;
		}
		i += 8 + n;
	}
	free(b.data);
	*len = o;
	return out;
}

// The snapshot of src loaded into a fresh Pentagon, drive A with the disk or empty; trk > 0:
// the head left on that track before (a snapshot moves no head)
static Computer* reload(Computer* src, int kind, int dos, int disk, int trk) {
	char path[4096];
	snprintf(path, sizeof(path), "%s/snapbeta.%s", tmpdir, (kind == Z80) ? "z80" : "sna");
	Computer* comp = machine(disk);
	if (trk > 0) beta_seek(comp, trk, 0);
	int err = ERR_OK;
	if (kind == FUSE_SZX) {
		size_t len;
		unsigned char* buf = fuse_szx(src, dos, &len);
		err = loadSZX_buf(comp, buf, len);
		free(buf);
	} else if (kind == Z80) {
		saveZ80(src, path, 0);
		err = loadZ80(comp, path, 0);
	} else {
		int sp = src->cpu->regSP;
		if (kind == SNA48) push(src, src->cpu->regPC);	// a 48K one takes the PC off the stack
		saveSNA(src, path, 0);
		src->cpu->regSP = sp;
		if (kind == SNA48) {		// the header and the 48K: what a 48K's file is
			FILE* f = fopen(path, "rb");
			unsigned char* d = malloc(49179);
			size_t got = fread(d, 1, 49179, f);
			fclose(f);
			f = fopen(path, "wb");
			fwrite(d, 1, got, f);
			fclose(f);
			free(d);
		}
		err = loadSNA(comp, path, 0);
	}
	remove(path);
	if (err != ERR_OK) {
		fprintf(stderr, "%s: load error %d\n", kind_name[kind], err);
		exit(1);
	}
	return comp;
}

static const char* fda_name(void) {
	return (fdcFlag & FDC_FAST) ? "fast disk access" : "real speed";
}

// head down after the load and 4 s on
static void outside(void) {
	printf("== outside\n");
	Computer* src = source(0);
	for (int fast = 0; fast < 2; fast++) {
		fdcFlag = fast ? (fdcFlag | FDC_FAST) : (fdcFlag & ~FDC_FAST);
		for (int kind = SNA48; kind <= FUSE_SZX; kind++) {
			for (int disk = 1; disk >= 0; disk--) {
				Computer* comp = reload(src, kind, 0, disk, 0);
				int at_load = hld(comp);
				int busy = !comp->dif->fdc->idle;
				run_frames(comp, 200);
				char name[128];
				snprintf(name, sizeof(name), "%s, %s, %s: HLD after the load %d, 4 s on %d", kind_name[kind],
					disk ? "a disk in" : "drive empty", fda_name(), at_load, hld(comp));
				check(name, !at_load && !hld(comp) && !busy && comp->dif->fdc->mr);
				compDestroy(comp);
			}
		}
	}
	fdcFlag &= ~FDC_FAST;
	compDestroy(src);
}

// the head loaded; with a disk, frames until the 15th index unloads it
static void inside(void) {
	printf("== inside\n");
	Computer* src = source(1);
	static const int kinds[] = {SNA128, FUSE_SZX};
	for (int fast = 0; fast < 2; fast++) {
		fdcFlag = fast ? (fdcFlag | FDC_FAST) : (fdcFlag & ~FDC_FAST);
		for (int k = 0; k < 2; k++) {
			int kind = kinds[k];
			for (int disk = 1; disk >= 0; disk--) {
				Computer* comp = reload(src, kind, 1, disk, 0);
				int at_load = hld(comp);
				int frames = 0;
				while (hld(comp) && (frames < 400)) {
					run_frames(comp, 1);
					frames++;
				}
				char name[128];
				if (disk) {
					// the 15th index at 300 rpm, the first anywhere in its revolution: 2.8..3 s,
					// 140..150 frames of the Pentagon's 20 ms
					snprintf(name, sizeof(name), "%s, a disk in, %s: HLD after the load %d, unloaded at %.1f s",
						kind_name[kind], fda_name(), at_load, frames * 0.02);
					check(name, at_load && (frames >= 140) && (frames <= 151));
				} else {
					snprintf(name, sizeof(name), "%s, drive empty, %s: HLD after the load %d, 8 s on %d",
						kind_name[kind], fda_name(), at_load, hld(comp));
					check(name, at_load && hld(comp));
				}
				compDestroy(comp);
			}
		}
	}
	fdcFlag &= ~FDC_FAST;
	compDestroy(src);
}

// sector 4 of cylinder 5 read through #3FD5 with no seek first; 1 when all of it came
static int bare_read(Computer* comp, int* status) {
	beta(comp, 0xff, 0x3c);
	beta(comp, 0x3f, 5);			// the loader's own track, the snapshot kept none
	beta(comp, 0x5f, 4);
	beta(comp, 0x1f, 0x80);
	CPU* cpu = comp->cpu;
	cpu->flgIFF1 = cpu->flgIFF2 = 0;
	cpu->regSP = 0xbf00;
	cpu->regHL = BUF;
	cpu->regC = 0x7f;
	cpu->regDE = 0;
	for (int i = 0; i < 256; i++) memWr(comp->mem, BUF + i, 0);
	push(comp, BACK);
	push(comp, 0x3fd5);
	cpu->regPC = 0x3d2f;
	int back = run_to(comp, BACK);
	*status = beta_in(comp, 0x1f);
	int ok = back;
	for (int i = 0; ok && (i < 256); i++)
		ok = (memRd(comp->mem, BUF + i) == trd_byte(10, 4, i));	// cylinder 5, side 0
	return ok;
}

static void midload(void) {
	printf("== midload\n");
	for (int fast = 0; fast < 2; fast++) {
		fdcFlag = fast ? (fdcFlag | FDC_FAST) : (fdcFlag & ~FDC_FAST);
		for (int dos = 1; dos >= 0; dos--) {
			Computer* src = source(dos);
			Computer* comp = reload(src, SNA128, dos, 1, 5);
			int status;
			int ok = bare_read(comp, &status);
			char name[128];
			snprintf(name, sizeof(name), "128K .sna %s TR-DOS, %s: the read %s, status %02X", dos ? "in" : "outside",
				fda_name(), ok ? "reads" : "does not", status);
			check(name, dos ? (ok && !(status & 0x80)) : (!ok && (status & 0x80)));
			compDestroy(comp);
			compDestroy(src);
		}
	}
	fdcFlag &= ~FDC_FAST;
}

// the int field key of our FDC record set to v; 0 with no such field
static int fdc_field(szxBuf* b, const char* key, int v) {
	size_t k = strlen(key);
	for (size_t i = 0; i + 8 <= b->len; i++) {
		if (memcmp(b->data + i, "FDC ", 4)) continue;
		size_t end = i + 8 + get32(b->data + i + 4);
		for (size_t j = i + 8; (j + 1 + k + 6 <= end) && (end <= b->len); j++) {
			unsigned char* f = b->data + j;
			if ((f[0] != k) || memcmp(f + 1, key, k) || (f[1 + k] != 4) || f[2 + k]) continue;
			put32(f + 3 + k, (unsigned)v);
			return 1;
		}
	}
	return 0;
}

static void bounds_one(const char* key, int v, int frames) {
	Computer* src = machine(1);
	beta_seek(src, 5, 1);
	beta(src, 0xff, 0x3c);
	beta(src, 0x5f, 4);
	beta(src, 0x1f, 0x80);		// Read Sector, the track register on 5 already
	for (int i = 0; (i < 50) && !src->dif->fdc->drq; i++) run_frames(src, 1);
	szxBuf b;
	int err = (szx_build(src, &b) != ERR_OK) || b.fail || !fdc_field(&b, key, v);
	Computer* comp = machine(1);
	err = err || (loadSZX_buf(comp, b.data, b.len) != ERR_OK);
	if (!err) szx_ext_media(comp, 0, 1);	// the drives as the program puts them back
	int turns = !err && hld(comp);		// the fast path's: a disk turning under a loaded head
	if (!err) run_frames(comp, frames);
	int status = beta_in(comp, 0x1f);
	char name[128];
	snprintf(name, sizeof(name), "a read with DRQ up, the file's %s %d: %d ms on, %s, status %02X", key, v, frames * 20,
		turns ? "turning" : "still", status);
	check(name, turns && !(status & 0x01) && (status & 0x04));	// over, with Lost Data
	free(b.data);
	compDestroy(comp);
	compDestroy(src);
}

static void bounds(void) {
	printf("== bounds\n");
	fdcFlag |= FDC_FAST;
	bounds_one("hold", 2000000000, 150);
	bounds_one("wait", INT_MIN, 50);
	fdcFlag &= ~FDC_FAST;
}

static Computer* machine48(int fill) {
	Computer* comp = compCreate();
	compSetHardware(comp, "ZX48");
	memSetSize(comp->mem, MEM_64K, MEM_16K);	// as the machine file's 48
	compReset(comp, RES_48);
	size_t n = mem_ram_extent(comp->mem);
	for (size_t i = 0; i < n; i++)
		comp->mem->ramData[i] = fill ? (unsigned char)(i * 7 + (i >> 14) * 31 + 1) : 0;
	return comp;
}

static void allram(void) {
	printf("== allram\n");
	for (int all = 0; all < 2; all++) {
		Computer* src = machine48(1);
		Computer* comp = machine48(0);
		szxBuf b;
		szx_set_all_ram(all);
		int err = (szx_build(src, &b) != ERR_OK) || b.fail;
		szx_set_all_ram(0);
		int pages = 0;
		for (size_t i = 8; !err && (i + 8 <= b.len); i += 8 + get32(b.data + i + 4))
			if (!memcmp(b.data + i, "RAMP", 4)) pages++;
		err = err || (loadSZX_buf(comp, b.data, b.len) != ERR_OK);
		int same = !err && !memcmp(comp->mem->ramData, src->mem->ramData, mem_ram_extent(src->mem));
		char name[128];
		snprintf(name, sizeof(name), "a 48K as a %s: %d pages, the RAM %s", all ? "STATE" : "file", pages,
			same ? "all there" : "its own pages only");
		check(name, !err && (all ? same : (pages == 3)));
		free(b.data);
		compDestroy(comp);
		compDestroy(src);
	}
}

int main(int argc, char** argv) {
	if (argc < 3) {
		fprintf(stderr, "snapbeta-bench ROMDIR TMPDIR\n");
		return 2;
	}
	romdir = argv[1];
	snprintf(tmpdir, sizeof(tmpdir), "%s", argv[2]);
	snprintf(trd, sizeof(trd), "%s/snapbeta.trd", tmpdir);
	make_trd(trd);
	outside();
	inside();
	midload();
	bounds();
	allram();
	remove(trd);
	return failures ? 1 : 0;
}
