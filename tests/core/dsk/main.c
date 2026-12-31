// Headless +3 disk bench: EXTENDED DSK images read into a drive, and the uPD765
// asked for them the way a program on the +3 asks, through its two ports. A
// section each:
//
//	read/<case>	a command, its result bytes, and which sector each block of
//			data the CPU took came from
//	format/*	a track formatted: the IDs asked for, what it holds, and that it counts as
//			a write to the disk, but not in a frame that goes back
//	roundtrip	the image saved back, compared with the file it was read from
//	trd-128		a 1 MB TRD through the Beta disk's WD1793: its last cylinder
//			read and written, saved as TRD and UDI and read back
//	fdi/*, td0/*	FDI and TD0 images of protected disks through the WD1793:
//			IDs with no data, data with no ID, bad CRCs, long tracks
//	wd/dam-window	a data mark at the end of the WD1793's window and one past it
//	hfe/*		disks saved as HFE and read back: every track's bytes, its weak
//			bytes as v3 random cells; cells shifted at a write splice, a v3
//			track of random cells, the header's flags, a track longer than a
//			revolution, a sector inside another's data
//	scl-save	what cannot be a SCL is refused, the file there stays
//	host-names	a disk's files saved to the host: names it cannot take
//	szx/peek	what a netplay STATE's snapshot would take from a guest's own files by
//			the host's names (szx_session_peek): media named, not carried; the card
//
//	dsk-bench			the cases, on an image the bench writes
//	dsk-bench -sweep file.dsk...	load + save for each file, one line a file
//	dsk-bench -hfe file...		any disk image to HFE and back, every track compared;
//					an .hfe: its sectors, its track 0's size code, saved again
//	dsk-bench -pair a b		two images of one disk: every sector's data alike

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define getpid _getpid
#define mkdir(_d, _m) _mkdir(_d)
#define rmdir _rmdir
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "spectrum.h"
#include "filetypes/filetypes.h"
#include "filetypes/szx.h"

int uParked(FDC*);		// upd765.c: after a command, nothing but the spin

// ---- the image

typedef struct {
	unsigned char c, h, r, n, st1, st2;
	int len;		// bytes of one read stored
	int copies;
} tSec;

typedef struct {
	int nsec;
	unsigned char n, gap;
	tSec s[29];
} tTrk;

static int img_b = 0;		// writing the second image: Speedlock's weak sector

static unsigned char pattern(int t, int r, int k, int copy) {
	if (img_b && (r == 2) && (k < 256)) return 0xe5;	// the filler before its weak bits
	return (t * 59 + r * 31 + k * 7 + copy * 101 + (k >> 8) * 13) & 0xff;
}

static int track_bytes(tTrk* t) {
	int sz = 0x100;
	for (int i = 0; i < t->nsec; i++)
		sz += t->s[i].len * t->s[i].copies;
	return t->nsec ? ((sz + 0xff) & ~0xff) : 0;
}

static int write_edsk(const char* path, tTrk* trk, int ntrk) {
	FILE* f = fopen(path, "wb");
	if (!f) return 0;
	unsigned char hdr[0x100];
	memset(hdr, 0, sizeof(hdr));
	memcpy(hdr, "EXTENDED CPC DSK File\r\nDisk-Info\r\n", 34);
	memcpy(hdr + 0x22, "dsk-bench     ", 14);
	hdr[0x30] = ntrk;
	hdr[0x31] = 1;
	for (int i = 0; i < ntrk; i++)
		hdr[0x34 + i] = track_bytes(&trk[i]) >> 8;
	fwrite(hdr, 1, 0x100, f);
	for (int i = 0; i < ntrk; i++) {
		tTrk* t = &trk[i];
		if (!t->nsec) continue;
		unsigned char tib[0x100];
		memset(tib, 0, sizeof(tib));
		memcpy(tib, "Track-Info\r\n", 12);
		tib[0x10] = i;
		tib[0x14] = t->n;
		tib[0x15] = t->nsec;
		tib[0x16] = t->gap;
		tib[0x17] = 0xe5;
		for (int k = 0; k < t->nsec; k++) {
			tSec* s = &t->s[k];
			unsigned char* p = tib + 0x18 + 8 * k;
			int len = s->len * s->copies;
			p[0] = s->c; p[1] = s->h; p[2] = s->r; p[3] = s->n;
			p[4] = s->st1; p[5] = s->st2;
			p[6] = len & 0xff; p[7] = (len >> 8) & 0xff;
		}
		fwrite(tib, 1, 0x100, f);
		int sz = 0x100;
		for (int k = 0; k < t->nsec; k++) {
			tSec* s = &t->s[k];
			for (int c = 0; c < s->copies; c++)
				for (int b = 0; b < s->len; b++)
					fputc(pattern(i, s->r, b, c), f);
			sz += s->len * s->copies;
		}
		for (; sz < track_bytes(t); sz++)
			fputc(0, f);
	}
	fclose(f);
	return 1;
}

static tTrk trk[5];

static void add(int t, int c, int h, int r, int n, int st1, int st2, int len, int copies) {
	tSec* s = &trk[t].s[trk[t].nsec++];
	s->c = c; s->h = h; s->r = r; s->n = n;
	s->st1 = st1; s->st2 = st2;
	s->len = len;
	s->copies = copies;
}

static void make_image(void) {
	memset(trk, 0, sizeof(trk));
	for (int t = 0; t < 5; t++) {
		trk[t].n = 2;
		trk[t].gap = 0x4e;
	}
	for (int r = 1; r <= 9; r++)
		add(0, 0, 0, r, 2, 0, 0, 512, 1);
	add(1, 1, 0, 1, 2, 0, 0, 512, 1);
	add(1, 1, 0, 2, 2, 0, 0x40, 512, 1);		// deleted data mark
	add(1, 1, 0, 3, 2, 0x20, 0x20, 512, 1);		// CRC error in the data: weak, one read
	add(1, 0x11, 0, 4, 2, 0, 0, 512, 1);		// C is not the track's
	add(1, 0xff, 0, 5, 2, 0, 0, 512, 1);		// C = FF
	add(1, 1, 0, 6, 2, 0x20, 0, 512, 1);		// CRC error in the ID
	add(1, 1, 0, 7, 2, 0x01, 0x01, 0, 1);		// no data mark
	add(1, 1, 0, 8, 1, 0, 0, 256, 1);		// N 1 on a track of N 2
	add(1, 1, 0, 9, 2, 0x20, 0x20, 512, 3);		// weak: three reads
	trk[2].n = 6;
	add(2, 2, 0, 1, 6, 0x20, 0x20, 6144, 1);	// N 6: runs to the index
	// track 3 unformatted
	trk[4].n = 0;
	for (int r = 1; r <= 4; r++)
		add(4, 4, 0, r, 0, 0, 0, 128, 1);
}

// ---- the +3's ports

static DiskIF* dif;

static void dummy_irq(int id, void* p) {(void)id; (void)p;}

// The time in steps, given to the interface as a machine gives it (zx_devs_sync_in):
// while a plan runs or a door closes
static void run(int ns) {
	while (ns > 0) {
		int n = (ns > 3999) ? 3999 : ns;
		if (dif->fdc->plan || dif->doors) difSync(dif, n);
		ns -= n;
	}
}

static int msr(void) {
	int r = 0xff;
	difIn(dif, 0x2ffd, &r, 0);
	return r;
}

static int rd(void) {
	int r = 0xff;
	difIn(dif, 0x3ffd, &r, 0);
	return r;
}

static int send_dos = 0;		// difOut's last argument: DIF_FROM_RAM for a game's own loader

static int send(const unsigned char* b, int n) {
	for (int i = 0; i < n; i++) {
		int t = 0;
		while ((msr() & 0xc0) != 0x80) {
			run(2000);
			if (++t > 500000) return 0;
		}
		difOut(dif, 0x3ffd, b[i], send_dos);
		run(2000);
	}
	return 1;
}

// the execution phase, the CPU taking a byte every cpu_ns until it has taken max
static int take(unsigned char* buf, int max, int cpu_ns) {
	int got = 0;
	for (long t = 0; t < 4000000000L; t += cpu_ns) {
		int m = msr();
		if (!(m & 0x20)) break;			// EXM off: the result phase
		if (((m & 0xc0) == 0xc0) && (got < max)) buf[got++] = rd();
		run(cpu_ns);
	}
	return got;
}

static int result(unsigned char* res) {
	int n = 0;
	for (int t = 0; (t < 1000000) && (n < 16); t++) {
		int m = msr();
		if ((m & 0xd0) == 0xd0) {
			res[n++] = rd();
		} else if (!(m & 0x10)) {
			break;
		}
		run(2000);
	}
	return n;
}

static void seek(int cyl) {
	unsigned char c[] = {0x0f, 0x00, cyl};
	unsigned char s[] = {0x08};
	unsigned char res[16];
	send(c, 3);
	run(200000000);
	send(s, 1);
	result(res);
}

// which sectors of the image the bytes taken are, a block of 128 << n each
static void describe(unsigned char* buf, int got, int n) {
	int blk = (n > 7) ? 0x4000 : (0x80 << n);
	printf("  data %d:", got);
	for (int off = 0; off < got; off += blk) {
		int len = (got - off < blk) ? got - off : blk;
		int best = 0;
		char name[32] = "?";
		for (int t = 0; t < 5; t++) {
			for (int k = 0; k < trk[t].nsec; k++) {
				tSec* s = &trk[t].s[k];
				for (int c = 0; c < s->copies; c++) {
					int m = 0;
					while ((m < len) && (m < s->len) && (buf[off + m] == pattern(t, s->r, m, c))) m++;
					if (m > best) {
						best = m;
						if (s->copies > 1) {
							sprintf(name, "T%dR%d/%d", t, s->r, c);
						} else {
							sprintf(name, "T%dR%d", t, s->r);
						}
					}
				}
			}
		}
		if (best == len) {
			printf(" %s", name);
		} else if (best > 0) {
			printf(" %s(%d)", name, best);
		} else {
			printf(" ?");
		}
	}
	printf("\n");
}

static unsigned char data[0x10000];

// one read command: its bytes, the CPU taking at most max bytes
static void cmd(const char* name, int op, int cyl, int c, int h, int r, int n, int eot, int dtl, int max) {
	unsigned char b[9] = {op, 0x00, c, h, r, n, eot, 0x2a, dtl};
	unsigned char res[16];
	seek(cyl);
	printf("== read/%s\n", name);
	printf("  cmd %.2X: C%.2X H%.2X R%.2X N%.2X EOT%.2X DTL%.2X\n", op, c, h, r, n, eot, dtl);
	if (!send(b, 9)) {
		printf("  command not taken\n");
		return;
	}
	int got = take(data, max, 10000);
	int nr = result(res);
	printf("  result");
	for (int i = 0; i < nr; i++) printf(" %.2X", res[i]);
	printf("\n");
	if (got) describe(data, got, n);
}

static void read_id(const char* name, int cyl) {
	unsigned char b[2] = {0x4a, 0x00};
	unsigned char res[16];
	seek(cyl);
	printf("== read/%s\n", name);
	send(b, 2);
	int nr = result(res);
	printf("  result");
	for (int i = 0; i < nr && i < 3; i++) printf(" %.2X", res[i]);
	if ((nr == 7) && !(res[0] & 0xc0)) printf(" - %.2X %.2X %.2X %.2X", res[3], res[4], res[5], res[6]);
	printf("\n");
}

// three reads of the weak sector: a different read each time, all CRC errors
static void weak(void) {
	unsigned char b[9] = {0x46, 0x00, 1, 0, 9, 2, 9, 0x2a, 0xff};
	unsigned char res[16];
	int copy[3];
	seek(1);
	printf("== read/weak\n");
	for (int i = 0; i < 3; i++) {
		send(b, 9);
		int got = take(data, 512, 10000);
		result(res);
		copy[i] = -1;
		for (int c = 0; c < 3; c++) {
			int m = 0;
			while ((m < got) && (data[m] == pattern(1, 9, m, c))) m++;
			if (m == 512) copy[i] = c;
		}
		printf("  result %.2X %.2X %.2X, read %d\n", res[0], res[1], res[2], copy[i]);
	}
	printf("  all three differ: %s\n", ((copy[0] != copy[1]) && (copy[1] != copy[2]) && (copy[0] != copy[2])) ? "yes" : "no");
}

// ---- saving back

static unsigned char* read_all(const char* path, long* len) {
	FILE* f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	*len = ftell(f);
	fseek(f, 0, SEEK_SET);
	unsigned char* buf = malloc(*len > 0 ? *len : 1);
	if (fread(buf, 1, *len, f) != (size_t)*len) *len = 0;
	fclose(f);
	return buf;
}

// The image saved against the file, past the creator's name and the track count
// (42 or 84 when saved): "same", or where it first differs and in which track.
// derived: what is on the tracks alone, the blocks kept from the file dropped.
static void compare(Floppy* flp, const unsigned char* file, long flen, int derived, char* out, size_t osz) {
	if (derived) {
		for (int i = 0; i < 256; i++) {
			free(flp->data[i].raw);
			flp->data[i].raw = NULL;
			flp->data[i].rawlen = 0;
		}
	}
	size_t len = 0;
	unsigned char* img = dsk_build(flp, &len);
	if (!img) {
		snprintf(out, osz, "not built");
		return;
	}
	long n = ((long)len < flen) ? (long)len : flen;
	long at = -1;
	for (long i = 0x31; i < n; i++) {
		if (img[i] != file[i]) {
			at = i;
			break;
		}
	}
	if ((at < 0) && ((long)len != flen)) at = n;
	if (at < 0) {
		snprintf(out, osz, "same");
	} else {
		int trk = -1;
		long pos = 0x100;
		for (int t = 0; (t < 0xcc) && (pos <= at); t++) {
			long sz = file[0x34 + t] << 8;
			if ((at >= pos) && (at < pos + sz)) trk = t;
			pos += sz;
		}
		snprintf(out, osz, "differs at %lX (track %d), %ld bytes against %ld", at, trk, (long)len, flen);
	}
	free(img);
}

// A disk read into a drive that held one with more tracks: nothing of the old one
// stays past the new one's tracks
static void cleared(const char* path) {
	Floppy* flp = flpCreate(0, dummy_irq, NULL);
	unsigned char raw[16] = {0};
	memset(flp->data[200].byte, 0x55, flp->trklen);
	flp_keep_raw(flp, 200, raw, sizeof(raw), FLP_RAW_DSK);
	dsk_read(flp, path);
	printf("== cleared\n  track 200 after a 5-track disk: byte %.2X, raw %d\n", flp->data[200].byte[0], flp->data[200].rawlen);
	flpDestroy(flp);
}

static void roundtrip(const char* path, const char* name) {
	long flen = 0;
	unsigned char* file = read_all(path, &flen);
	char res[2][128];
	for (int k = 0; k < 2; k++) {
		Floppy* flp = flpCreate(0, dummy_irq, NULL);
		dsk_read(flp, path);
		compare(flp, file, flen, k, res[k], sizeof(res[k]));
		flpDestroy(flp);
	}
	if (name) {
		printf("== roundtrip\n  kept: %s\n  derived: %s\n", res[0], res[1]);
	} else {
		printf("%s\tkept: %s\tderived: %s\n", path, res[0], res[1]);
	}
	free(file);
}

// Drive B: track 0 as Speedlock +3 has it - sector 2 with a data CRC error, stored
// as one read: taken for a weak one, its opening filler reads as stored every time,
// the rest differently
static tTrk trk_b[1];

static int write_image_b(const char* path) {
	memset(trk_b, 0, sizeof(trk_b));
	trk_b[0].n = 2;
	trk_b[0].gap = 0x4e;
	tSec* s = &trk_b[0].s[0];
	s[0] = (tSec){0, 0, 1, 2, 0, 0, 512, 1};
	s[1] = (tSec){0, 0, 2, 2, 0x20, 0x20, 512, 1};
	trk_b[0].nsec = 2;
	img_b = 1;
	int ok = write_edsk(path, trk_b, 1);
	img_b = 0;
	return ok;
}

static void weak_made(const char* name) {
	unsigned char sk[] = {0x0f, 0x01, 0};
	unsigned char si[] = {0x08};
	unsigned char b[9] = {0x46, 0x01, 0, 0, 2, 2, 2, 0x2a, 0xff};
	unsigned char res[16];
	unsigned char got[3][512];
	send(sk, 3);
	run(200000000);
	send(si, 1);
	result(res);
	printf("== read/%s\n", name);
	for (int i = 0; i < 3; i++) {
		send(b, 9);
		take(got[i], 512, 10000);
		result(res);
		int first = 0;
		while ((first < 256) && (got[i][first] == 0xe5)) first++;
		printf("  result %.2X %.2X %.2X, first half as stored: %s\n", res[0], res[1], res[2], (first == 256) ? "yes" : "no");
	}
	int differ = memcmp(got[0] + 256, got[1] + 256, 256) && memcmp(got[1] + 256, got[2] + 256, 256) && memcmp(got[0] + 256, got[2] + 256, 256);
	printf("  second halves all differ: %s\n", differ ? "yes" : "no");
}

// Format Track of sc sectors R 1.. on a track; how many IDs the FDC asked for,
// its result, and what the track then holds: Read ID, and a read of the last
// sector that fits and of the one after
static void format(const char* name, int cyl, int n, int sc, int fill, int fits) {
	unsigned char b[6] = {0x4d, 0x00, n, sc, 0x2a, fill};
	unsigned char res[16];
	seek(cyl);
	printf("== format/%s\n", name);
	send(b, 6);
	int ids = 0, k = 0;
	for (int t = 0; t < 400000; t++) {		// 4 s at most
		int m = msr();
		if (!(m & 0x20)) break;
		if ((m & 0xc0) == 0x80) {
			unsigned char id[4] = {cyl, 0, ids + 1, n};
			difOut(dif, 0x3ffd, id[k], 0);
			if (++k == 4) {
				k = 0;
				ids++;
			}
		}
		run(10000);
	}
	int nr = result(res);
	printf("  IDs taken %d of %d, result", ids, sc);
	for (int i = 0; i < nr && i < 3; i++) printf(" %.2X", res[i]);
	printf("\n");
	unsigned char ri[2] = {0x4a, 0x00};
	send(ri, 2);
	nr = result(res);
	printf("  Read ID: %.2X %.2X %.2X - %.2X %.2X %.2X %.2X\n", res[0], res[1], res[2], res[3], res[4], res[5], res[6]);
	for (int r = fits; fits && (r <= fits + 1); r++) {		// fits 0: no reads
		int len = flp_seclen(n);
		unsigned char c[9] = {0x46, 0x00, cyl, 0, r, n, r, 0x2a, n ? 0xff : 0x80};
		send(c, 9);
		int got = take(data, len, 10000);
		nr = result(res);
		int same = 0;
		while ((same < got) && (data[same] == fill)) same++;
		printf("  R%d: result %.2X %.2X %.2X, %d bytes, %d of them %.2X\n", r, res[0], res[1], res[2], got, same, fill);
	}
}

// a Beta disk machine with fast access on, drive A out of reset, side 0; the RESTORE
// the release of MR runs, done (FD179X)
static void beta_on(void) {
	difSetHW(dif, DIF_BDI);
	fdcFlag = FDC_FAST;
	difOut(dif, 0xff, 0x3c, 1);
	for (long ns = 0; ns < 2000000000L; ns += 9999) {
		int st = 0xff;
		difIn(dif, 0x1f, &st, 1);
		if (!(st & 0x01)) break;
		run(9999);
	}
}

// back to the +3, reset as a machine switch resets it
static void back_to_p3(void) {
	fdcFlag = 0;
	difSetHW(dif, DIF_P3DOS);
	difReset(dif);
	unsigned char spec[] = {0x03, 0xaf, 0x03};
	unsigned char cal[] = {0x07, 0x00};
	send(spec, 3);
	send(cal, 2);
	run(200000000);
}

// A +3 game's own loader reads in real time; the machine then turns into a Beta
// disk one with fast access on: its WD1793 seeks fast, not as the +3 left it
static void beta_after_p3(void) {
	unsigned char b[9] = {0x46, 0x00, 0, 0, 1, 2, 1, 0x2a, 0xff};
	unsigned char res[16];
	printf("== beta-after-p3\n");
	seek(0);
	send_dos = DIF_FROM_RAM;
	send(b, 9);
	send_dos = 0;
	take(data, 512, 10000);
	result(res);
	beta_on();
	difOut(dif, 0x7f, 40, 1);		// the track to seek to
	difOut(dif, 0x1f, 0x10, 1);		// seek, 6 ms a step
	long ns = 0;
	int st = 0x01;
	while ((st & 0x01) && (ns < 2000000000L)) {
		run(9999);
		ns += 9999;
		difIn(dif, 0x1f, &st, 1);
	}
	printf("  seek to 40: %ld ms, fast: %s\n", ns / 1000000, (ns < 50000000L) ? "yes" : "no");
	back_to_p3();
}

// INTRQ on #FF d7, as TR-DOS waits for it
static int beta_irq(void) {
	int v = 0xff;
	difIn(dif, 0xff, &v, 1);
	return (v & 0x80) ? 1 : 0;
}

// a command's end awaited on #FF, 2 s at most
static void beta_wait_irq(void) {
	for (long ns = 0; (ns < 2000000000L) && !beta_irq(); ns += 9999)
		run(9999);
}

// a command, and for one that is not a Force Interrupt its end awaited
static void beta_com(int com) {
	difOut(dif, 0x1f, com, 1);
	run(1000000);
	if ((com & 0xf0) != 0xd0) beta_wait_irq();
}

// n index pulses of #FF bit 3 (low, then high again), the drive and side of sel
static void beta_ip_pulses(int n, int sel) {
	for (int i = 0; i < n; i++) {
		difOut(dif, 0xff, sel & ~0x08, 1);	// bit 3 low: /IP low
		run(5900000);
		difOut(dif, 0xff, sel, 1);
		run(5900000);
	}
}

// INTRQ: none after #D0, held by #D8; #D8 then #D0 is checked only after a status
// read (the datasheet holds it until then, the die resets it with the write)
static void beta_intrq(void) {
	int st;
	printf("== beta-intrq\n");
	beta_on();
	beta_com(0x00);				// restore: the track register known
	difOut(dif, 0x7f, 2, 1);
	beta_com(0x10);				// seek
	printf("  seek done: %d\n", beta_irq());
	difIn(dif, 0x1f, &st, 1);
	printf("  status read: %d\n", beta_irq());
	difOut(dif, 0x7f, 4, 1);
	beta_com(0x10);
	beta_com(0xd0);
	printf("  #D0 after a seek: %d\n", beta_irq());
	fdcFlag = 0;				// a seek of 36 steps, 6 ms each
	difOut(dif, 0x7f, 40, 1);
	difOut(dif, 0x1f, 0x10, 1);
	run(10000000);
	difIn(dif, 0x1f, &st, 1);
	printf("  seek running: busy %d\n", st & 1);
	beta_com(0xd0);
	difIn(dif, 0x1f, &st, 1);
	printf("  #D0 during it: %d, busy %d\n", beta_irq(), st & 1);
	beta_com(0xd8);
	printf("  #D8: %d\n", beta_irq());
	difIn(dif, 0x1f, &st, 1);
	printf("  #D8, status read: %d\n", beta_irq());
	beta_com(0xd0);
	difIn(dif, 0x1f, &st, 1);
	printf("  #D8, #D0, status read: %d\n", beta_irq());
	back_to_p3();
}

static void beta_trk(const char* what) {
	int tr = 0xff;
	difIn(dif, 0x3f, &tr, 1);
	printf("  %s: track register %d, head at %d\n", what, tr & 0xff, dif->flp[0]->trk);
}

// RESTORE stopped by a Force Interrupt: Satisfaction's loader writes #00 and #D0 73 T
// (20.857 us) apart and then reads the track it is on. The command has done nothing yet
// at that point (no step before TDIR, 24 us at 1 MHz); a millisecond later it has stepped.
static void beta_restore_d0(void) {
	printf("== beta-restore-d0\n");
	beta_on();
	beta_com(0x00);
	difOut(dif, 0x7f, 3, 1);
	beta_com(0x10);
	fdcFlag = 0;
	difOut(dif, 0x1f, 0x00, 1);
	run(20857);
	difOut(dif, 0x1f, 0xd0, 1);
	run(1000000);
	beta_trk("#D0 20.9 us after #00");
	difOut(dif, 0x1f, 0x00, 1);
	run(1000000);
	difOut(dif, 0x1f, 0xd0, 1);
	run(1000000);
	beta_trk("#D0 1 ms after #00");
	difOut(dif, 0x3f, 2, 1);		// the track the head is on
	difOut(dif, 0x7f, 2, 1);
	difOut(dif, 0x1f, 0x18, 1);		// a seek to the same track
	long ns = 0;
	while (!beta_irq() && (ns < 1000000L)) {
		run(1000);
		ns += 1000;
	}
	printf("  same-track seek: INTRQ after %ld us\n", ns / 1000);
	back_to_p3();
}

// The head load (FD179X p.6-7): HLD, one line for every drive's motor on the Beta
// boards, stays up until 15 index pulses come while idle, or a type I command with
// h=0, V=0. With no disk the pulses come only from #FF bit 3 (/IP held low while
// it is 0), as TR-DOS makes them at #02B9: 5.9 ms low, 5.9 ms high
static void beta_hld_print(const char* what) {
	int st = 0;
	difIn(dif, 0x1f, &st, 1);
	printf("  %s: motor A %d C %d, head loaded %d\n", what, dif->flp[0]->motor, dif->flp[2]->motor,
		(st & 0x20) ? 1 : 0);
}

static void beta_hld(void) {
	int st = 0;
	printf("== beta-hld\n");
	beta_on();
	fdcFlag = 0;
	difOut(dif, 0xff, 0x3e, 1);		// drive C: no disk
	beta_com(0x08);				// restore, h=1
	beta_hld_print("no disk, restore #08");
	for (int i = 0; i < 6; i++) run(500000000);
	beta_hld_print("3 s later");
	difOut(dif, 0xff, 0x36, 1);		// bit 3 low: /IP low
	difIn(dif, 0x1f, &st, 1);
	printf("  bit 3 low: index %d\n", (st & 0x02) ? 1 : 0);
	run(5900000);
	difOut(dif, 0xff, 0x3e, 1);
	run(5900000);
	difIn(dif, 0x1f, &st, 1);
	printf("  bit 3 high: index %d\n", (st & 0x02) ? 1 : 0);
	beta_ip_pulses(13, 0x3e);
	beta_hld_print("14 pulses");
	beta_ip_pulses(1, 0x3e);
	beta_hld_print("15 pulses");
	beta_com(0x08);
	beta_com(0x00);				// restore, h=0 V=0
	beta_hld_print("#08 then #00");
	difOut(dif, 0xff, 0x3c, 1);		// drive A: a disk
	beta_com(0x08);
	int revs = dif->flp[0]->revs;
	for (int i = 0; (i < 600) && dif->flp[0]->motor; i++)
		run(10000000);
	printf("  a disk: unloaded after %d revolutions idle\n", dif->flp[0]->revs - revs);
	difOut(dif, 0xff, 0x3e, 1);		// drive C: no disk
	beta_com(0x08);
	difOut(dif, 0xff, 0x3c, 1);		// A selected after it: A's disk gives the pulses
	revs = dif->flp[0]->revs;
	for (int i = 0; (i < 600) && dif->flp[0]->motor; i++)
		run(10000000);
	printf("  restore on C, then A selected: unloaded after %d revolutions\n", dif->flp[0]->revs - revs);
	difOut(dif, 0xff, 0x3e, 1);		// loaded on C with no disk, then one put in
	beta_com(0x08);
	flp_insert(dif->flp[2], NULL);
	revs = dif->flp[2]->revs;
	for (int i = 0; (i < 600) && dif->flp[2]->motor; i++)
		run(10000000);
	printf("  restore on empty C, a disk put in: unloaded after %d revolutions\n", dif->flp[2]->revs - revs);
	flp_eject(dif->flp[2]);
	run(600000000);
	back_to_p3();
}

// SPECIFY's step rate: (16 - SRT) ms at 8 MHz, doubled at the +3's 4 MHz (uPD765A);
// +3DOS's #AF is its "12 ms"
static void p3_step(int b1) {
	unsigned char spec[] = {0x03, b1, 0x03};
	unsigned char c[] = {0x0f, 0x00, 40};
	unsigned char s[] = {0x08};
	unsigned char res[16];
	printf("== p3-step-%.2X\n", b1);
	send(spec, 3);
	seek(0);
	send(c, 3);
	long ns = 0;
	while ((dif->flp[0]->trk != 40) && (ns < 2000000000L)) {
		run(99999);
		ns += 99999;
	}
	send(s, 1);
	result(res);
	printf("  seek 0 -> 40: %ld ms\n", (ns + 500000) / 1000000);
	unsigned char back[] = {0x03, 0xaf, 0x03};
	send(back, 3);
	unsigned char z[] = {0x0f, 0x00, 0};
	send(z, 3);
	run(1000000000);
	send(s, 1);
	result(res);
}

// The door opened by hand on the disk in: the disk stops, so no ID and no index pulse
// comes. READY is HLD on the Beta, so the drive is still ready, and a Read Address
// waits - shut, it reads on. With the door open, #FF bit 3's pulses end a search: RNF
static void beta_door(void) {
	int st = 0;
	int sec = 0;
	Floppy* f = dif->flp[0];
	printf("== beta-door\n");
	beta_on();
	beta_com(0x08);
	flp_door(f, 1);
	difIn(dif, 0x1f, &st, 1);
	printf("  open: not ready %d, disk in %d, open %d\n", (st & 0x80) ? 1 : 0, f->insert, flp_door_open(f));
	difOut(dif, 0x1f, 0xc0, 1);
	run(2000000000);
	difIn(dif, 0x1f, &st, 1);
	printf("  open, read address 2 s on: busy %d, INTRQ %d\n", st & 0x01, beta_irq());
	flp_door(f, 0);
	beta_wait_irq();
	difIn(dif, 0x1f, &st, 1);
	difIn(dif, 0x5f, &sec, 1);
	printf("  shut: it ends, status %.2X, track in the sector register %d\n", st & 0xff, sec & 0xff);
	flp_door(f, 1);
	difOut(dif, 0x5f, 1, 1);
	difOut(dif, 0x1f, 0x80, 1);
	run(1000000);
	beta_ip_pulses(5, 0x3c);
	difIn(dif, 0x1f, &st, 1);
	printf("  open, read sector, 5 pulses of bit 3: busy %d, RNF %d\n", st & 0x01, (st & 0x10) ? 1 : 0);
	flp_door(f, 0);
	// opened in the data field: the separator's clock still makes bytes, zeros, to the CRC
	beta_com(0x08);
	difOut(dif, 0x5f, 1, 1);
	difOut(dif, 0x1f, 0x80, 1);
	int n = 0, zeros = 0;
	for (long ns = 0; ns < 2000000000L; ns += 999) {
		int v = 0xff;
		difIn(dif, 0xff, &v, 1);
		if (v & 0x40) {
			difIn(dif, 0x7f, &v, 1);
			if ((n >= 10) && !(v & 0xff)) zeros++;
			if (++n == 10) flp_door(f, 1);
		}
		if (v & 0x80) break;
		run(999);
	}
	difIn(dif, 0x1f, &st, 1);
	printf("  opened at byte 10 of a read: %d bytes, %d zeros after, CRC error %d, busy %d\n", n, zeros, (st & 0x08) ? 1 : 0, st & 0x01);
	flp_door(f, 0);
	// the head loaded on an empty drive C, then the Beta gone: its HLD with it
	difOut(dif, 0xff, 0x3e, 1);
	beta_com(0x08);
	int hld = dif->flp[2]->motor;
	difSetHW(dif, DIF_P3DOS);
	printf("  loaded on empty C %d, the interface switched: motors A %d C %d\n", hld, dif->flp[0]->motor, dif->flp[2]->motor);
	back_to_p3();
}

// A machine reset with the head on track 20: the Beta's #FF is not cleared by it (the
// Pentagon 48 sheet: the 555TM9's /CLR at +5 V); ours writes 0, MR low, and nothing moves.
// TR-DOS then lets MR go: its RESTORE (#03, h=0) starts, unloaded, and #D0 ends it; its #08
// takes the head to track 0 loaded, the motor on
static void beta_reset(void) {
	Floppy* f = dif->flp[0];
	printf("== beta-reset\n");
	beta_on();
	fdcFlag = 0;				// real steps, each one seen
	difOut(dif, 0x7f, 20, 1);
	beta_com(0x18);
	difReset(dif);
	run(100000000);
	printf("  reset: head at %d, motor %d\n", f->trk, f->motor);
	difOut(dif, 0xff, 0x00, 1);
	difOut(dif, 0xff, 0x3c, 1);		// MR high: the RESTORE
	run(5000);
	difOut(dif, 0x1f, 0xd0, 1);
	run(100000000);
	printf("  MR let go, #D0: head at %d, motor %d\n", f->trk, f->motor);
	difOut(dif, 0x1f, 0x08, 1);
	int steps = 0, motor = 1;
	for (long ns = 0; (ns < 2000000000L) && !beta_irq(); ns += 99999) {
		int trk = f->trk;
		run(99999);
		if (f->trk != trk) {
			steps++;
			if (!f->motor) motor = 0;
		}
	}
	printf("  #08: head at %d, %d steps, the motor on at each: %d\n", f->trk, steps, motor);
	// a verify past the disk's tracks: no ID, the index pulses pass, a seek error. The side
	// is #FF bit 4's all through: no WD1793 Type I command changes it (FD179X p.3, p.9)
	fdcFlag = FDC_FAST;
	difOut(dif, 0x7f, 84, 1);
	beta_com(0x1c);
	int st = 0;
	difIn(dif, 0x1f, &st, 1);
	printf("  verify past the tracks: status %.2X, head at %d, disk in %d, side %d\n", st & 0xff, f->trk, f->insert, dif->fdc->side);
	back_to_p3();
}

// MR pulled low and let go on track 5, as a demo stops the motor between blocks (SPACE:
// OUT #FF,0 through #1FF3, then #3C): TR-DOS's #3EB2 reads TR and seeks there 0.3 ms on,
// which takes the place of the RESTORE before its first step. Left alone, the RESTORE
// goes to track 0 at 30 ms a step (r = 3)
static void beta_mr_pulse(int fast) {
	Floppy* f = dif->flp[0];
	printf("== beta-mr-pulse%s\n", fast ? "-fast" : "");
	beta_on();
	fdcFlag = fast ? FDC_FAST : 0;
	difOut(dif, 0x7f, 5, 1);
	beta_com(0x18);
	difOut(dif, 0xff, 0x00, 1);
	run(700000);
	printf("  MR low: motor %d\n", f->motor);
	difOut(dif, 0xff, 0x3c, 1);
	run(300000);
	int tr = 0;
	difIn(dif, 0x3f, &tr, 1);
	difOut(dif, 0x7f, tr, 1);
	beta_com(0x18);
	beta_trk("let go, TR-DOS's seek");
	printf("  motor %d\n", f->motor);
	difOut(dif, 0xff, 0x00, 1);
	run(700000);
	difOut(dif, 0xff, 0x3c, 1);
	long ns = 0;
	for (; (ns < 2000000000L) && !beta_irq(); ns += 99999)
		run(99999);
	beta_trk("let go, nothing written");
	printf("  INTRQ after %ld ms\n", ns / 1000000);
	// a seek written after the RESTORE has stepped twice: TR followed the head, it gets there
	difOut(dif, 0x7f, 5, 1);
	beta_com(0x18);
	difOut(dif, 0xff, 0x00, 1);
	run(700000);
	difOut(dif, 0xff, 0x3c, 1);
	run(75000000);
	difIn(dif, 0x3f, &tr, 1);
	printf("  75 ms on: TR %d, head %d\n", tr, f->trk);
	difOut(dif, 0x7f, 5, 1);
	beta_com(0x18);
	beta_trk("a seek to 5 then");
	fdcFlag = 0;
	back_to_p3();
}

// HUT and HLT in ms, doubled at the +3's 4 MHz (uPD765A sheet): after +3DOS's #AF #03 a
// read leaves the head loaded 480 ms, then it unloads
static void p3_head(void) {
	unsigned char spec[] = {0x03, 0xaf, 0x03};
	unsigned char b[9] = {0x46, 0x00, 0, 0, 1, 2, 1, 0x2a, 0xff};
	unsigned char res[16];
	printf("== p3-head\n");
	send(spec, 3);
	seek(0);
	send(b, 9);
	take(data, 512, 10000);
	result(res);
	printf("  a read: result %.2X, the head loaded %d\n", res[0], dif->fdc->xcnt > 0);
	run(470000000);
	printf("  470 ms on: loaded %d\n", dif->fdc->xcnt > 0);
	run(20000000);
	printf("  490 ms on: loaded %d\n", dif->fdc->xcnt > 0);
	// parked, its time since the last byte goes on past an int's 2.1 s: it stops at 1 s
	run(2000000000);
	printf("  2.5 s on: parked %d, tns %d\n", uParked(dif->fdc), dif->fdc->tns);
}

// a track formatted is a write to the disk; in a frame that goes back it is none
static void format_counts(void) {
	Floppy* flp = dif->flp[0];
	unsigned char* was = malloc(flp->trklen);
	for (int ahead = 1; ahead >= 0; ahead--) {
		const unsigned writes = flp->writes;
		const unsigned media = x_media_writes;
		memcpy(was, flp->data[2 * 50].byte, flp->trklen);
		flp->changed = 0;
		x_runahead = ahead;
		format(ahead ? "rolled-back" : "counted", 50, 2, 9, 0x77, 9);
		x_runahead = 0;
		printf("  changed %d, writes %u %u, the track the same %d, cylinders %d\n", flp->changed, flp->writes - writes, x_media_writes - media,
			!memcmp(was, flp->data[2 * 50].byte, flp->trklen), flp->wcyls);
	}
	free(was);
}

static int (*start_read)(Floppy*, const char*) = dsk_read;	// the drives' images: DSK, or HFE

static void start(const char* path, const char* path_b) {
	fdcFlag = 0;
	dif = difCreate(DIF_P3DOS, dummy_irq, NULL);
	difReset(dif);
	for (int i = 0; i < 4; i++) dif->flp[i]->motor = 1;
	int err = start_read(dif->flp[0], path);
	if (err) printf("dsk_read: %d\n", err);
	err = start_read(dif->flp[1], path_b);
	if (err) printf("dsk_read B: %d\n", err);
	run(600000000);			// the door closes
	unsigned char spec[] = {0x03, 0xaf, 0x03};	// as +3DOS: non-DMA
	unsigned char cal[] = {0x07, 0x00};
	send(spec, 3);
	send(cal, 2);
	run(200000000);
	seek(0);
}

// ---- a TRD of 128 cylinders, 1 MB: the Beta disk's WD1793 reads and writes its
// last cylinder, and it saves back whole as TRD and UDI

static unsigned char trd_byte(int t, int s, int k) {
	return (t * 13 + s * 7 + k * 3 + (k >> 8)) & 0xff;
}

// side-tracks 0..tracks-1 of a TR-DOS disk whose files end on side-track 200:
// 4096 sectors in all, as the system sector counts them
static void trd_wide_image(unsigned char* img, int tracks) {
	for (int t = 0; t < tracks; t++)
		for (int s = 0; s < 16; s++)
			for (int k = 0; k < 256; k++)
				img[(t * 16 + s) * 256 + k] = trd_byte(t, s, k);
	unsigned char* sys = img + 8 * 256;
	sys[0xe1] = 0;			// first free sector
	sys[0xe2] = 200;		// first free side-track
	sys[0xe3] = 0x16;		// 80 DS
	sys[0xe4] = 0;
	sys[0xe5] = (4096 - 3200) & 0xff;	// free sectors
	sys[0xe6] = (4096 - 3200) >> 8;
	sys[0xe7] = 0x10;		// TR-DOS
}

static int write_file(const char* path, const unsigned char* d, size_t len) {
	FILE* f = fopen(path, "wb");
	if (!f) return 0;
	size_t n = fwrite(d, 1, len, f);
	fclose(f);
	return n == len;
}

// a saved file: its length, and whether it is d's first len bytes then zeros
static int saved_as(const char* path, const unsigned char* d, long len, long* flen) {
	unsigned char* b = read_all(path, flen);
	int same = b && (*flen >= len) && !memcmp(b, d, len);
	for (long i = len; same && (i < *flen); i++) same = !b[i];
	free(b);
	return same;
}

// the door closed on the disk, the head at 0
static void beta_disk(void) {
	run(600000000);
	beta_on();
	beta_com(0x08);			// restore
}

static void beta_seek(int cyl) {
	difOut(dif, 0x7f, cyl, 1);
	beta_com(0x18);
	int tr = 0xff;
	difIn(dif, 0x3f, &tr, 1);
	printf("  seek to %d: track register %d, head at %d\n", cyl, tr & 0xff, dif->flp[0]->trk);
}

// a sector read (0x80) or written (0xA0), each byte on DRQ; the status at the end
static int beta_sector(int com, int side, int sec, unsigned char* buf, int* moved) {
	difOut(dif, 0xff, side ? 0x2c : 0x3c, 1);	// #FF b4 low: side 1
	difOut(dif, 0x5f, sec, 1);
	difOut(dif, 0x1f, com, 1);
	int n = 0;
	for (long ns = 0; ns < 2000000000L; ns += 999) {
		int st = 0xff;
		difIn(dif, 0xff, &st, 1);
		if (st & 0x40) {
			if (com & 0x20) {
				difOut(dif, 0x7f, (n < 256) ? buf[n] : 0, 1);
			} else {
				int v = 0xff;
				difIn(dif, 0x7f, &v, 1);
				if (n < 256) buf[n] = v & 0xff;
			}
			n++;
		}
		if (st & 0x80) break;
		run(999);
	}
	*moved = n;
	int st = 0xff;
	difIn(dif, 0x1f, &st, 1);
	return st & 0xff;
}

static Floppy* beta_drive(void) {
	dif = difCreate(DIF_BDI, dummy_irq, NULL);
	difReset(dif);
	return dif->flp[0];
}

static void trd_wide(const char* tmp) {
	char trd[1100], back[1100], udi[1100];
	snprintf(trd, sizeof(trd), "%s.trd", tmp);
	snprintf(back, sizeof(back), "%s.back.trd", tmp);
	snprintf(udi, sizeof(udi), "%s.udi", tmp);
	unsigned char* img = malloc(0x100000);
	unsigned char buf[256];
	size_t len;
	long flen;
	int n;

	printf("== trd-128\n");
	trd_wide_image(img, 256);
	write_file(trd, img, 0x100000);
	Floppy* flp = beta_drive();
	int err = trd_read(flp, trd);
	printf("  read: err %d, %d cylinders\n", err, flp->cyls);
	beta_disk();
	beta_seek(127);
	int st = beta_sector(0x80, 1, 16, buf, &n);
	printf("  read C127 H1 R16: status %.2X, %d bytes, as the file: %s\n", st, n,
	       ((n == 256) && !memcmp(buf, img + 0xfff00, 256)) ? "yes" : "no");
	for (int k = 0; k < 256; k++) img[0xfff00 + k] = buf[k] = 255 - k;
	st = beta_sector(0xa0, 1, 16, buf, &n);
	printf("  write C127 H1 R16: status %.2X, %d bytes\n", st, n);
	err = trd_write(flp, back);
	n = saved_as(back, img, 0x100000, &flen);
	printf("  saved as TRD: err %d, %ld bytes, as written: %s\n", err, flen, n ? "yes" : "no");
	unsigned char* u = udi_build(flp, &len);
	printf("  UDI: last cylinder %d\n", u ? u[9] : -1);
	if (u) write_file(udi, u, len);
	free(u);
	difDestroy(dif);

	// both files back, each into a drive of its own
	for (int f = 0; f < 2; f++) {
		flp = beta_drive();
		err = f ? udi_read(flp, udi) : trd_read(flp, back);
		int same = 1;
		for (int t = 0; (t < 256) && same; t++)
			for (int s = 0; (s < 16) && same; s++)
				same = diskGetSectorData(flp, t, s + 1, buf, 256) && !memcmp(buf, img + (t * 16 + s) * 256, 256);
		printf("  %s back: err %d, %d cylinders, every sector as written: %s\n", f ? "UDI" : "TRD", err, flp->cyls, same ? "yes" : "no");
		beta_disk();
		beta_seek(127);
		st = beta_sector(0x80, 1, 16, buf, &n);
		printf("  read C127 H1 R16: status %.2X, as written: %s\n", st,
		       ((n == 256) && !memcmp(buf, img + 0xfff00, 256)) ? "yes" : "no");
		difDestroy(dif);
	}

	// past 1 MB: refused
	FILE* fl = fopen(back, "ab");
	if (fl) {
		fputc(0, fl);
		fclose(fl);
	}
	flp = beta_drive();
	printf("  1 MB and a byte: err %d\n", trd_read(flp, back));
	difDestroy(dif);

	// a 640K disk: the head stops at 86 as always, and its UDI is the one it always was
	printf("== trd-128/640k\n");
	trd_wide_image(img, 160);
	img[8 * 256 + 0xe2] = 100;
	img[8 * 256 + 0xe5] = (2560 - 1600) & 0xff;
	img[8 * 256 + 0xe6] = (2560 - 1600) >> 8;
	write_file(trd, img, 0xa0000);
	flp = beta_drive();
	err = trd_read(flp, trd);
	printf("  read: err %d, %d cylinders\n", err, flp->cyls);
	beta_disk();
	beta_seek(100);
	u = udi_build(flp, &len);
	unsigned int sum = 0;
	for (size_t i = 0; u && (i < len); i++) sum = sum * 31 + u[i];
	printf("  UDI: %d bytes, last cylinder %d, sum %.8X\n", (int)len, u ? u[9] : -1, sum);
	free(u);
	// a new blank disk after a wide one: nothing of it left past cylinder 80
	difDestroy(dif);
	flp = beta_drive();
	trd_wide_image(img, 256);
	write_file(trd, img, 0x100000);
	trd_read(flp, trd);
	flp_insert(flp, NULL);
	printf("  blank after 1 MB: %d cylinders, side-track 200 holds a sector: %s\n", flp->cyls,
	       diskGetSectorData(flp, 200, 1, buf, 256) ? "yes" : "no");
	beta_disk();
	beta_seek(120);
	// a 640K TRD read into the same drive after a 1 MB one, as an open does
	trd_read(flp, trd);
	trd_wide_image(img, 160);
	img[8 * 256 + 0xe2] = 100;
	img[8 * 256 + 0xe5] = (2560 - 1600) & 0xff;
	img[8 * 256 + 0xe6] = (2560 - 1600) >> 8;
	write_file(trd, img, 0xa0000);
	err = trd_read(flp, trd);
	printf("  640K after 1 MB: err %d, %d cylinders, side-track 200 holds a sector: %s\n", err, flp->cyls,
	       diskGetSectorData(flp, 200, 1, buf, 256) ? "yes" : "no");
	beta_disk();
	beta_seek(120);
	// a 40-track drive stops at 43 with it, as always
	flp->trk80 = 0;
	beta_com(0x08);
	beta_seek(60);
	difDestroy(dif);

	// 1 MB with no TR-DOS system sector: saved whole all the same
	trd_wide_image(img, 256);
	img[8 * 256 + 0xe7] = 0;
	write_file(trd, img, 0x100000);
	flp = beta_drive();
	trd_read(flp, trd);
	err = trd_write(flp, back);
	n = saved_as(back, img, 0x100000, &flen);
	printf("  1 MB, not TR-DOS, saved: err %d, %ld bytes, as read: %s\n", err, flen, n ? "yes" : "no");
	difDestroy(dif);

	// files cut short: the disk is as wide as the file or its system sector, in whole
	// cylinders, and what the file lacks is zeros - never a copy of its last track
	printf("== trd-128/cut\n");
	static const struct {long len; int trdos;} cut[] = {
		{0xc0000, 1},		// a 1 MB TR-DOS disk trimmed to its used sectors
		{0xb0100, 0},		// ends inside an even side-track past cylinder 87
		{0xb1000, 0},		// an odd count of side-tracks
		{0xff000, 0},
	};
	for (int c = 0; c < 4; c++) {
		trd_wide_image(img, 256);
		if (!cut[c].trdos) img[8 * 256 + 0xe7] = 0;
		memset(img + cut[c].len, 0, 0x100000 - cut[c].len);
		write_file(trd, img, cut[c].len);
		flp = beta_drive();
		err = trd_read(flp, trd);
		int last = (int)((cut[c].len - 1) >> 12);	// the file's last side-track
		int zero = diskGetSectorData(flp, last + 1, 1, buf, 256);
		for (int k = 0; zero && (k < 256); k++) zero = !buf[k];
		printf("  %lX%s: err %d, %d cylinders, side-track %d after the file blank: %s\n", cut[c].len,
		       cut[c].trdos ? " TR-DOS" : "", err, flp->cyls, last + 1, zero ? "yes" : "no");
		if (cut[c].trdos) {
			beta_disk();
			beta_seek(120);
			for (int k = 0; k < 256; k++) img[120 * 0x2000 + k] = buf[k] = k ^ 0x5a;
			st = beta_sector(0xa0, 0, 1, buf, &n);
			printf("  write C120 H0 R1: status %.2X, %d bytes\n", st, n);
		}
		err = trd_write(flp, back);
		n = saved_as(back, img, cut[c].trdos ? 0x100000 : cut[c].len, &flen);
		printf("  saved: err %d, %ld bytes, the file then zeros: %s\n", err, flen, n ? "yes" : "no");
		difDestroy(dif);
	}

	remove(trd);
	remove(back);
	remove(udi);
	free(img);
}

// ---- FDI and TD0 images of protected disks, read by the Beta disk's WD1793:
// IDs with no data, data with no ID, bad CRCs, tracks the standard layout does
// not hold; and the WD1793's window for a data mark

static Floppy* beta_drive_flp = NULL;	// the drive of the image under test

typedef struct {
	unsigned char c, h, r, n, flag;
} fSec;

typedef struct {
	int nsec;
	fSec s[40];
} fTrk;

static unsigned char fpat(int t, int r, int k) {
	return (t * 37 + r * 11 + k * 5 + (k >> 8)) & 0xff;
}

static void put16(unsigned char* p, int v) {
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
}

// an FDI of one side; a sector's data is the pattern, none for flag 0x40
static int write_fdi(const char* path, fTrk* trk, int ntrk) {
	int hsize = 14;
	long dsize = 0;
	for (int t = 0; t < ntrk; t++) {
		hsize += 7 + 7 * trk[t].nsec;
		for (int i = 0; i < trk[t].nsec; i++)
			if (!(trk[t].s[i].flag & 0x40)) dsize += 128 << (trk[t].s[i].n & 3);
	}
	unsigned char* f = calloc(1, hsize + 1 + dsize);
	if (!f) return 0;
	memcpy(f, "FDI", 3);
	put16(f + 4, ntrk);
	put16(f + 6, 1);
	put16(f + 8, hsize);		// the comment: one 0
	put16(f + 10, hsize + 1);	// the data
	unsigned char* h = f + 14;
	unsigned char* d = f + hsize + 1;
	long toff = 0;
	for (int t = 0; t < ntrk; t++) {
		h[0] = toff & 0xff; h[1] = (toff >> 8) & 0xff; h[2] = (toff >> 16) & 0xff; h[3] = 0;
		h[6] = trk[t].nsec;
		h += 7;
		int soff = 0;
		for (int i = 0; i < trk[t].nsec; i++) {
			fSec* s = &trk[t].s[i];
			h[0] = s->c; h[1] = s->h; h[2] = s->r; h[3] = s->n; h[4] = s->flag;
			put16(h + 5, soff);	// one with no data: the next one's, as ANAMORIG has it
			h += 7;
			if (s->flag & 0x40) continue;
			int len = 128 << (s->n & 3);
			for (int k = 0; k < len; k++) d[toff + soff + k] = fpat(t, s->r, k);
			soff += len;
		}
		toff += soff;
	}
	int ok = write_file(path, f, hsize + 1 + dsize);
	free(f);
	return ok;
}

// a TD0, uncompressed, one side: the pattern as raw data, no data block after
// flags 0x10 or 0x20
static int write_td0(const char* path, fTrk* trk, int ntrk) {
	unsigned char* f = calloc(1, 0x40000);
	if (!f) return 0;
	unsigned char* p = f;
	*(p++) = 'T'; *(p++) = 'D';
	*(p++) = 0; *(p++) = 0;		// volume, check sequence
	*(p++) = 0x15;			// version
	*(p++) = 0;			// 250 kbps
	*(p++) = 2;			// drive type
	*(p++) = 0;			// no comment
	*(p++) = 0;			// all sectors
	*(p++) = 1;			// sides
	*(p++) = 0; *(p++) = 0;		// header CRC: not checked
	for (int t = 0; t < ntrk; t++) {
		*(p++) = trk[t].nsec;
		*(p++) = t;
		*(p++) = 0;
		*(p++) = 0;
		for (int i = 0; i < trk[t].nsec; i++) {
			fSec* s = &trk[t].s[i];
			*(p++) = s->c; *(p++) = s->h; *(p++) = s->r; *(p++) = s->n; *(p++) = s->flag;
			*(p++) = 0;
			if (s->flag & 0x30) continue;
			int len = 128 << (s->n & 3);
			put16(p, len + 1);
			p += 2;
			*(p++) = 0;		// raw
			for (int k = 0; k < len; k++) *(p++) = fpat(t, s->r, k);
		}
	}
	*(p++) = 0xff;
	int ok = write_file(path, f, p - f);
	free(f);
	return ok;
}

static void fadd(fTrk* t, int c, int r, int n, int flag) {
	fSec* s = &t->s[t->nsec++];
	s->c = c; s->h = 0; s->r = r; s->n = n; s->flag = flag;
}

// a sector read on side 0: its status, the bytes the CPU took, and whether the
// first 256 of them are the pattern
static void fread_sec(int t, int r) {
	unsigned char buf[256];
	int n;
	int st = beta_sector(0x80, 0, r, buf, &n);
	int same = 0, zero = 0;
	int m = (n < 256) ? n : 256;
	while ((same < m) && (buf[same] == fpat(t, r, same))) same++;
	while ((zero < m) && !buf[zero]) zero++;
	printf("  R%d: status %.2X, %d bytes, %s\n", r, st, n, !n ? "-" : (same == m) ? "as the image" : (zero == m) ? "zeros" : "other");
}

// READ ADDRESS n times on side 0: the R of each ID, in turn
static void beta_ids(int n) {
	difOut(dif, 0xff, 0x3c, 1);
	printf("  IDs:");
	for (int i = 0; i < n; i++) {
		unsigned char id[6] = {0};
		int k = 0;
		difOut(dif, 0x1f, 0xc0, 1);
		for (long ns = 0; ns < 2000000000L; ns += 999) {
			int st = 0xff;
			difIn(dif, 0xff, &st, 1);
			if (st & 0x40) {
				int v = 0xff;
				difIn(dif, 0x7f, &v, 1);
				if (k < 6) id[k] = v & 0xff;
				k++;
			}
			if (st & 0x80) break;
			run(999);
		}
		int st = 0xff;
		difIn(dif, 0x1f, &st, 1);
		if ((k < 6) || (st & 0x18))
			printf(" ?%.2X", st & 0xff);
		else
			printf(" %d", id[2]);
	}
	printf("\n");
}

// A data field with no ID, which no command but Read Track reaches: on the track
// with the image's data, its CRC the right one
static void data_alone(int tr, int t, int r, int len) {
	unsigned char* b = beta_drive_flp->data[tr].byte;
	int tl = beta_drive_flp->trklen;
	int at = -1;
	for (int i = 3; (i + 1 + len + 2 <= tl) && (at < 0); i++) {
		if ((b[i - 3] != 0xa1) || (b[i - 2] != 0xa1) || (b[i - 1] != 0xa1) || (b[i] != 0xfb)) continue;
		int k = 0;
		while ((k < len) && (b[i + 1 + k] == fpat(t, r, k))) k++;
		if (k == len) at = i;
	}
	int crc = (at >= 0) ? getCrc(b + at - 3, len + 4) : -1;
	int good = (at >= 0) && (b[at + 1 + len] == ((crc >> 8) & 0xff)) && (b[at + 2 + len] == (crc & 0xff));
	printf("  data with no ID, %d bytes: on the track %s, CRC right: %s\n", len, (at >= 0) ? "yes" : "no", good ? "yes" : "no");
}

static void protected_fdi(const char* path) {
	static fTrk t[4];
	memset(t, 0, sizeof(t));
	// cylinder 0 as ANAMORIG's: each sector after an ID of its own with no data
	for (int i = 0; i < 16; i++) {
		int r = (i + 15) % 16 + 1;		// 16, 1, 2 ... 15
		fadd(&t[0], 0, 64 + r, 1, 0x40);
		fadd(&t[0], 0, r, 1, 0x02);
	}
	// cylinder 1: the CRC flags
	fadd(&t[1], 1, 1, 1, 0x02);		// good at 256
	fadd(&t[1], 1, 2, 1, 0x00);		// written with a CRC error
	fadd(&t[1], 1, 3, 1, 0x04);		// good at 512 only
	fadd(&t[1], 1, 4, 1, 0x82);		// deleted, good
	// cylinder 2: 11 x 512, one in front of R1 (Gallows)
	fadd(&t[2], 2, 110, 2, 0x04);
	for (int r = 1; r <= 10; r++) fadd(&t[2], 2, r, 2, 0x04);
	// cylinder 3: 6 x 1K (Supaplex)
	static const int r3[6] = {105, 9, 161, 178, 195, 212};
	for (int i = 0; i < 6; i++) fadd(&t[3], 3, r3[i], 3, 0x08);
	if (!write_fdi(path, t, 4)) {
		printf("can't write %s\n", path);
		return;
	}

	Floppy* flp = beta_drive();
	beta_drive_flp = flp;
	int err = fdi_read(flp, path);
	printf("== fdi/no-data\n");
	printf("  read: err %d\n", err);
	beta_disk();
	fread_sec(0, 1);
	fread_sec(0, 16);
	fread_sec(0, 65);
	fread_sec(0, 80);
	beta_ids(34);

	printf("== fdi/crc\n");
	beta_seek(1);
	for (int r = 1; r <= 4; r++) fread_sec(1, r);

	printf("== fdi/long\n");
	beta_seek(2);
	fread_sec(2, 110);
	fread_sec(2, 1);
	fread_sec(2, 10);
	beta_ids(12);
	beta_seek(3);
	for (int i = 0; i < 6; i++) fread_sec(3, r3[i]);
	difDestroy(dif);

	// an HD track that holds no 18 x 1K: the last one cut at the end, not left out
	memset(t, 0, sizeof(t));
	for (int r = 1; r <= 18; r++) fadd(&t[0], 0, r, 3, 0x08);
	write_fdi(path, t, 1);
	beta_drive_flp = beta_drive();
	flp_set_hd(beta_drive_flp, 1);
	fdi_read(beta_drive_flp, path);
	printf("== fdi/long-hd\n");
	beta_disk();
	fread_sec(0, 17);
	fread_sec(0, 18);
	difDestroy(dif);

	// a writer that sets no CRC flag at all: its sectors are not all bad
	memset(t, 0, sizeof(t));
	for (int r = 1; r <= 4; r++) fadd(&t[0], 0, r, 1, (r == 4) ? 0x80 : 0x00);
	write_fdi(path, t, 1);
	beta_drive_flp = beta_drive();
	err = fdi_read(beta_drive_flp, path);
	printf("== fdi/no-crc-flags\n");
	printf("  read: err %d\n", err);
	beta_disk();
	for (int r = 1; r <= 4; r++) fread_sec(0, r);
	difDestroy(dif);
}

static void protected_td0(const char* path) {
	static fTrk t[2];
	memset(t, 0, sizeof(t));
	fadd(&t[0], 0, 1, 1, 0x00);
	fadd(&t[0], 0, 2, 1, 0x20);		// an ID, no data
	fadd(&t[0], 0, 7, 1, 0x40);		// data, no ID: not R2's
	fadd(&t[0], 0, 3, 1, 0x00);		// read right only if 2 took no data block
	fadd(&t[0], 0, 4, 1, 0x04);		// deleted
	fadd(&t[0], 0, 5, 1, 0x02);		// CRC error
	fadd(&t[0], 0, 6, 1, 0x10);		// skipped as unallocated: zeros
	fadd(&t[0], 0, 8, 1, 0x00);
	fadd(&t[0], 0, 9, 1, 0x60);		// neither ID nor data: nothing
	// cylinder 1 as MK_LGN's: data with no ID in front of 9 x 512
	fadd(&t[1], 1, 109, 2, 0x40);
	for (int r = 1; r <= 9; r++) fadd(&t[1], 1, r, 2, 0x00);
	if (!write_td0(path, t, 2)) {
		printf("can't write %s\n", path);
		return;
	}
	Floppy* flp = beta_drive();
	beta_drive_flp = flp;
	int err = td0_read(flp, path);
	printf("== td0/flags\n");
	printf("  read: err %d, %d cylinders\n", err, flp->cyls);
	beta_disk();
	for (int r = 1; r <= 9; r++) fread_sec(0, r);
	beta_ids(9);
	data_alone(0, 0, 7, 256);
	beta_seek(1);
	fread_sec(1, 1);
	fread_sec(1, 9);
	fread_sec(1, 109);
	beta_ids(11);
	data_alone(2, 1, 109, 512);
	difDestroy(dif);
}

// A track laid by hand: R1's data mark the last byte of the WD1793's window
// after its ID's CRC, R2's the byte after it - Record Not Found
static void dam_window(void) {
	unsigned char b[TRKLEN_DD];
	memset(b, 0x4e, sizeof(b));
	int p = 80;
	for (int r = 1; r <= 2; r++) {
		memset(b + p, 0, 12); p += 12;
		int c0 = p;
		b[p++] = 0xa1; b[p++] = 0xa1; b[p++] = 0xa1; b[p++] = 0xfe;
		b[p++] = 0; b[p++] = 0; b[p++] = r; b[p++] = 1;
		int crc = getCrc(b + c0, 8);
		b[p++] = (crc >> 8) & 0xff; b[p++] = crc & 0xff;
		int gap = WD_DAM_WINDOW - 4 + (r - 1);	// the mark is byte gap + 4 after the CRC
		memset(b + p + gap - 12, 0, 12);
		p += gap;
		c0 = p;
		b[p++] = 0xa1; b[p++] = 0xa1; b[p++] = 0xa1; b[p++] = 0xfb;
		for (int k = 0; k < 256; k++) b[p++] = fpat(0, r, k);
		crc = getCrc(b + c0, 260);
		b[p++] = (crc >> 8) & 0xff; b[p++] = crc & 0xff;
		p += 60;
	}
	Floppy* flp = beta_drive();
	beta_drive_flp = flp;
	flp_insert(flp, NULL);
	flpPutTrack(flp, 0, b, sizeof(b));
	printf("== wd/dam-window\n");
	beta_disk();
	fread_sec(0, 1);
	fread_sec(0, 2);
	difDestroy(dif);
}

// Write Sector with the cpu giving <give> bytes in all (-1: every one asked for), and
// the byte <late> a byte-time too late. The status, and the bytes it gave
static int beta_write(int com, int sec, int give, int late, int* moved) {
	difOut(dif, 0xff, 0x3c, 1);
	difOut(dif, 0x5f, sec, 1);
	difOut(dif, 0x1f, com, 1);
	int n = 0;
	for (long ns = 0; ns < 2000000000L; ns += 999) {
		int st = 0xff;
		difIn(dif, 0xff, &st, 1);
		if ((st & 0x40) && ((give < 0) || (n < give))) {
			if (n == late) run(40000);		// past the byte's time
			difOut(dif, 0x7f, (0x11 + n) & 0xff, 1);
			n++;
		}
		if (st & 0x80) break;
		run(999);
	}
	*moved = n;
	int st = 0xff;
	difIn(dif, 0x1f, &st, 1);
	return st & 0xff;
}

// FD179X, Write Sector: the first byte not loaded by the data field - nothing written,
// Lost Data; a byte missed later - a zero written, Lost Data, the command goes on
static void write_rules(const char* path) {
	static fTrk t[1];
	memset(t, 0, sizeof(t));
	for (int r = 1; r <= 4; r++) fadd(&t[0], 0, r, 1, 0x02);
	write_fdi(path, t, 1);
	beta_drive_flp = beta_drive();
	fdi_read(beta_drive_flp, path);
	printf("== wd/write-lost\n");
	beta_disk();
	unsigned char buf[256];
	int n;
	int st = beta_write(0xa0, 1, 0, -1, &n);
	printf("  no byte given: status %.2X, %d bytes\n", st, n);
	fread_sec(0, 1);
	st = beta_write(0xa0, 2, -1, 10, &n);
	int zero = diskGetSectorData(beta_drive_flp, 0, 2, buf, 256) && !buf[10] && (buf[9] == 0x11 + 9);
	printf("  byte 10 late: status %.2X, %d bytes; read back: byte 10 zero: %s\n", st, n, zero ? "yes" : "no");
	st = beta_sector(0x80, 0, 2, buf, &n);
	printf("  R2 read: status %.2X\n", st);
	st = beta_write(0xb0, 3, 256, -1, &n);
	printf("  multi, R3 given, R4 not: status %.2X, %d bytes\n", st, n);
	fread_sec(0, 4);
	st = beta_write(0xf4, 1, 0, -1, &n);
	printf("  Write Track, no byte given: status %.2X, %d bytes\n", st, n);
	fread_sec(0, 1);
	difDestroy(dif);
}

// the same 256-byte sectors on each side-track
static int same_tracks(Floppy* a, Floppy* b, int from, int to) {
	for (int t = from; t < to; t++) {
		for (int s = 0; s < 256; s++) {
			const unsigned char* p = diskGetSectorDataPtr(a, t, s);
			const unsigned char* q = diskGetSectorDataPtr(b, t, s);
			if (!p != !q) return 0;
			if (p && memcmp(p, q, 256)) return 0;
		}
	}
	return 1;
}

// A disk saved whole whatever the drive is set to: single-sided, 40-track; and one of 81-86
// cylinders. The disk as read against the file read back
static void drive_set(const char* tmp) {
	static const char* ext[] = {"trd", "udi", "hfe", "dsk"};
	static const struct {int trk80, ds, tracks, sys; const char* name;} set[] = {
		{1, 1, 160, 100, "80 tracks, two sides"},
		{1, 0, 160, 100, "80 tracks, one side"},
		{0, 1, 160, 100, "40 tracks, two sides"},
		{0, 0, 160, 100, "40 tracks, one side"},
		{1, 1, 172, 100, "86 cylinders, 80 said"},
		{0, 0, 172, 100, "86 cylinders, 80 said, 40 tracks, one side"},
	};
	char trd[1100], out[1100];
	unsigned char* img = malloc(0x100000);
	Computer* c = calloc(1, sizeof(Computer));	// only its drive A
	c->dif = calloc(1, sizeof(DiskIF));
	snprintf(trd, sizeof(trd), "%s.trd", tmp);
	printf("== drive-set\n");
	for (int i = 0; i < 6; i++) {
		trd_wide_image(img, set[i].tracks);
		img[8 * 256 + 0xe1] = 0;
		img[8 * 256 + 0xe2] = set[i].sys;
		img[8 * 256 + 0xe5] = (2560 - set[i].sys * 16) & 0xff;
		img[8 * 256 + 0xe6] = (2560 - set[i].sys * 16) >> 8;
		write_file(trd, img, set[i].tracks * 0x1000);
		printf("  %s:", set[i].name);
		for (int k = 0; k < 4; k++) {
			Floppy* a = c->dif->flp[0] = flpCreate(0, dummy_irq, NULL);
			Floppy* b = flpCreate(0, dummy_irq, NULL);
			a->trk80 = set[i].trk80;
			a->doubleSide = set[i].ds;
			snprintf(out, sizeof(out), "%s.set.%s", tmp, ext[k]);
			trd_read(a, trd);
			int err = (k == 0) ? saveTRD(c, out, 0) : (k == 1) ? saveUDI(c, out, 0) : (k == 2) ? saveHFE(c, out, 0) : saveDSK(c, out, 0);
			if (!err) err = (k == 0) ? trd_read(b, out) : (k == 1) ? udi_read(b, out) : (k == 2) ? hfe_read(b, out) : dsk_read(b, out);
			printf(" %s %s", ext[k], err ? "error" : same_tracks(a, b, 0, set[i].tracks) ? "whole" : "CUT");
			remove(out);
			flpDestroy(a);
			flpDestroy(b);
		}
		printf("\n");
	}
	// a netplay guest's: every track the head reaches, those the reader laid out past the disk too
	Floppy* f = flpCreate(0, dummy_irq, NULL);
	size_t len = 0;
	trd_wide_image(img, 160);
	img[8 * 256 + 0xe2] = 100;
	img[8 * 256 + 0xe5] = (2560 - 1600) & 0xff;
	img[8 * 256 + 0xe6] = (2560 - 1600) >> 8;
	snprintf(out, sizeof(out), "%s.set.trd", tmp);
	write_file(out, img, 0xa0000);
	trd_read(f, out);
	remove(out);
	unsigned char* u = udi_build(f, &len);
	for (int live = 0; live < 2; live++) {
		if (live) {
			free(u);
			u = udi_build_as(f, flp_live_cyls(f), flp_save_sides(f), &len);
		}
		snprintf(out, sizeof(out), "%s.set.udi", tmp);
		write_file(out, u, len);
		Floppy* g = flpCreate(0, dummy_irq, NULL);
		udi_read(g, out);
		int same = 1;
		for (int t = 0; t <= flp_last_cyl(f) * 2 + 1; t++)
			same &= !memcmp(f->data[t].byte, g->data[t].byte, f->trklen) && !memcmp(f->data[t].field, g->data[t].field, f->trklen);
		printf("  %s: %d cylinders, all the head reaches: %s\n", live ? "for a guest" : "saved", u[9] + 1, same ? "the same" : "not all there");
		flpDestroy(g);
	}
	// a one-sided image after a two-sided one, read into the drive itself: nothing of the old one left
	Floppy* one = flpCreate(0, dummy_irq, NULL);
	one->doubleSide = 0;
	trd_format(one);
	for (int t = 1; t < 256; t += 2) flpClearTrack(one, t);
	free(u);
	u = udi_build(one, &len);
	snprintf(out, sizeof(out), "%s.set.udi", tmp);
	write_file(out, u, len);
	udi_read(f, out);
	printf("  a one-sided UDI after a two-sided disk: sides in the file %d, side 1 holds a sector: %s\n", u[10] + 1,
	       diskGetSectorDataPtr(f, 1, 1) ? "yes" : "no");
	free(u);
	remove(out);
	remove(trd);
	flpDestroy(f);
	flpDestroy(one);
	free(c->dif);
	free(c);
	free(img);
}

// Save as SCL: a file there already, the disk's own changes, what is said
static void scl_try(Computer* c, const char* out, const char* name, int want) {
	static const unsigned char old[5] = "older";
	Floppy* flp = c->dif->flp[0];
	long len = 0;
	write_file(out, old, 5);
	flp->changed = 1;
	int err = saveSCL(c, out, 0);
	unsigned char* p = file_load(out, 1, 1 << 24, &len);
	int kept = p && (len == 5) && !memcmp(p, old, 5);
	printf("  %s: %s, the file %s, the disk %s: %s\n", name, (err == ERR_NOTRD) ? "not TR-DOS" : (err == ERR_SCL_CAT) ? "catalog damaged" : err ? "error" : "saved",
		kept ? "as it was" : "written", flp->changed ? "changed" : "saved", ((err == want) && (kept == !!err) && (flp->changed == !!err)) ? "ok" : "FAIL");
	free(p);
}

static void scl_cases(const char* tmp) {
	char trd[1100], out[1100];
	unsigned char* img = calloc(1, 0xa0000);
	Computer* c = calloc(1, sizeof(Computer));	// only its drive A
	c->dif = calloc(1, sizeof(DiskIF));
	Floppy* f = c->dif->flp[0] = flpCreate(0, dummy_irq, NULL);
	snprintf(trd, sizeof(trd), "%s.trd", tmp);
	snprintf(out, sizeof(out), "%s.cat.scl", tmp);
	printf("== scl-save\n");
	// two files and an erased one between them; the sectors of each hold its number
	for (int i = 0; i < 3; i++) {
		unsigned char* e = img + i * 16;
		memcpy(e, "file0   C", 9);
		e[4] += i;
		if (i == 1) e[0] = 1;
		e[13] = 20;
		e[14] = (i * 20) & 15;
		e[15] = 1 + ((i * 20) >> 4);
		memset(img + 0x1000 + i * 20 * 256, 0x11 * (i + 1), 20 * 256);
	}
	img[0x8e2] = 5;
	img[0x8e4] = 3;
	img[0x8e7] = 0x10;
	write_file(trd, img, 0xa0000);
	trd_read(f, trd);
	scl_try(c, out, "two files and an erased one", ERR_OK);
	long len = 0;
	unsigned char* p = file_load(out, 1, 1 << 24, &len);
	int good = p && (len == 9 + 2 * 14 + 40 * 256 + 4) && !memcmp(p, "SINCLAIR\2file0   C", 18) && (p[9 + 14 + 4] == '2');
	for (int i = 0; good && (i < 40 * 256); i++) good = p[37 + i] == ((i < 20 * 256) ? 0x11 : 0x33);
	printf("  ...%ld bytes, its files' sectors in order: %s\n", len, good ? "ok" : "FAIL");
	free(p);
	static const struct {const char* name; int at, val, want;} bad[] = {
		{"a file past the last track", 15, 250, ERR_SCL_CAT},
		{"a sector past 16", 14, 200, ERR_SCL_CAT},
		{"a file to the last track there may be", 15, 255, ERR_SCL_CAT},
	};
	for (int i = 0; i < 3; i++) {
		unsigned char was = img[bad[i].at];
		img[bad[i].at] = bad[i].val;
		write_file(trd, img, 0xa0000);
		trd_read(f, trd);
		scl_try(c, out, bad[i].name, bad[i].want);
		img[bad[i].at] = was;
	}
	unsigned char* cat = malloc(0x800);
	memcpy(cat, img, 0x800);
	for (int i = 0; i < 128; i++) {
		memcpy(img + i * 16, cat, 16);
		img[i * 16 + 13] = 255;
	}
	write_file(trd, img, 0xa0000);
	trd_read(f, trd);
	scl_try(c, out, "128 files of 255 sectors", ERR_SCL_CAT);
	memset(img, 0xe5, 0x800);
	write_file(trd, img, 0xa0000);
	trd_read(f, trd);
	scl_try(c, out, "a catalog of E5", ERR_SCL_CAT);
	diskClear(f);
	flp_insert(f, NULL);
	scl_try(c, out, "a blank disk", ERR_NOTRD);
	char* sec = malloc(9 * 512);
	memset(sec, 0xe5, 9 * 512);
	for (int t = 0; t < 80; t++) flp_format_trk(f, t, 9, 512, sec);
	scl_try(c, out, "a +3 disk", ERR_NOTRD);
	remove(out);
	remove(trd);
	flpDestroy(f);
	free(sec);
	free(cat);
	free(c->dif);
	free(c);
	free(img);
}

static void protected_images(const char* tmp) {
	char path[1100];
	snprintf(path, sizeof(path), "%s.fdi", tmp);
	protected_fdi(path);
	write_rules(path);
	remove(path);
	snprintf(path, sizeof(path), "%s.td0", tmp);
	protected_td0(path);
	remove(path);
	dam_window();
}

// ---- a netplay STATE's snapshot, read before it goes in

typedef struct {
	unsigned char b[512];
	size_t n;
} tSzx;

static void sz_put(tSzx* s, const void* p, size_t n) {
	memcpy(s->b + s->n, p, n);
	s->n += n;
}

static void sz_dword(unsigned char* p, unsigned v) {
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
	p[3] = (v >> 24) & 0xff;
}

// a block: [id 4][size 4][data]; size past the data when cut
static void sz_block(tSzx* s, const char* id, const unsigned char* p, size_t n, size_t say) {
	unsigned char h[8];
	memcpy(h, id, 4);
	sz_dword(h + 4, (unsigned)say);
	sz_put(s, h, 8);
	sz_put(s, p, n);
}

static void sz_start(tSzx* s) {
	static const unsigned char head[8] = {'Z', 'X', 'S', 'T', 1, 4, 0, 0};
	s->n = 0;
	sz_put(s, head, 8);
}

// the creator block with our records: a card record naming path ("" a broken one)
static void sz_card(tSzx* s, const char* path) {
	unsigned char p[128];
	size_t n = 0;
	memset(p, 0, sizeof(p));
	memcpy(p, "Xpeccy+", 7);		// 32 bytes of name, the version, flags
	n = 36;
	memcpy(p + n, "Xpeccy+", 8);		// our tag
	n += 8;
	unsigned char* rec = p + n;
	memcpy(rec, "SDCD", 4);
	size_t len = 9;				// flags, the old print
	if (*path) {
		strcpy((char*)rec + 8 + len, path);
		len += strlen(path) + 1;
		rec[8 + len++] = 0;		// no folders put on
	}
	sz_dword(rec + 4, (unsigned)len);
	n += 8 + len;
	sz_block(s, "CRTR", p, n, n);
}

static void szx_peek_case(const char* name, const tSzx* s) {
	int r = szx_session_peek(s->b, s->n);
	const char* say = (r == (SZXP_LINK | SZXP_CARD)) ? "link card" : (r == SZXP_LINK) ? "link" : (r == SZXP_CARD) ? "card" : r ? "?" : "none";
	printf("  %-22s %s\n", name, say);
}

static void szx_peek(void) {
	tSzx s;
	unsigned char d[64];
	printf("== szx/peek\n");
	// a Beta disk: flags 1 embedded, drive, cylinder, type, then the image or its name
	memset(d, 0, sizeof(d));
	sz_start(&s);
	sz_dword(d, 1);
	sz_block(&s, "BDSK", d, 16, 16);
	szx_peek_case("disk carried", &s);
	sz_start(&s);
	sz_dword(d, 0);
	strcpy((char*)d + 7, "\\\\host\\share\\a.trd");
	sz_block(&s, "BDSK", d, 32, 32);
	szx_peek_case("disk named", &s);
	// a +3 disk: flags 2 embedded
	memset(d, 0, sizeof(d));
	sz_start(&s);
	strcpy((char*)d + 7, "a.dsk");
	sz_block(&s, "DSK\0", d, 16, 16);
	szx_peek_case("+3 disk named", &s);
	// a tape: block, flags 1 embedded, sizes, ext, then the file or its name
	memset(d, 0, sizeof(d));
	sz_start(&s);
	d[2] = 1;
	memcpy(d + 12, "/../../a.bat", 12);
	sz_block(&s, "TAPE", d, 40, 40);
	szx_peek_case("tape carried", &s);
	memset(d, 0, sizeof(d));
	sz_start(&s);
	strcpy((char*)d + 28, "c:/users/a/config.conf");
	sz_block(&s, "TAPE", d, 52, 52);
	szx_peek_case("tape named", &s);
	sz_start(&s);
	sz_card(&s, "c:/zx/next.img");
	szx_peek_case("card", &s);
	sz_start(&s);
	sz_card(&s, "");
	szx_peek_case("card broken", &s);
	sz_start(&s);
	sz_card(&s, "c:/zx/next.img");
	sz_block(&s, "TAPE", d, 52, 52);
	szx_peek_case("card and tape named", &s);
	// a block that says more than the file has: not read
	memset(d, 0, sizeof(d));
	sz_start(&s);
	sz_block(&s, "TAPE", d, 30, 4000);
	szx_peek_case("cut short", &s);
	// one too short for a medium is none (as the load skips it)
	sz_start(&s);
	sz_block(&s, "TAPE", d, 20, 20);
	szx_peek_case("tape too short", &s);
}

// ---- HFE: a disk saved as HFE and read back

// the bytes of a track whose weak reads differ
static void hfe_varies(Floppy* flp, int tr, unsigned char* v) {
	flpTrack* t = &flp->data[tr];
	memset(v, 0, TRKLEN_HD);
	for (int i = 0; i < t->nweak; i++) {
		flpWeak* w = &t->weak[i];
		for (int off = 0; off < w->len; off++)
			for (int k = 1; k < w->copies; k++)
				if (w->data[k * w->len + off] != w->data[off]) v[w->pos + off] = 1;
	}
}

// the field an FDC sees at byte i: the start of an ID or data field, after its
// mark; past its start a field is read 128 << N bytes whatever is marked
static int hfe_fdc_field(flpTrack* t, int i) {
	int f = t->field[i];
	if ((f >= 1) && (f <= 3) && i && ((t->field[i - 1] & 0x0f) == 0x0f)) return f;
	return 0;
}

// The first ntr tracks of a and b alike: the bytes, the fields an FDC looks at,
// and the bytes that read differently each time; out says where they first differ
static int hfe_same(Floppy* a, Floppy* b, int ntr, char* out, size_t osz) {
	static unsigned char va[TRKLEN_HD], vb[TRKLEN_HD];
	for (int tr = 0; tr < ntr; tr++) {
		hfe_varies(a, tr, va);
		hfe_varies(b, tr, vb);
		for (int i = 0; i < a->trklen; i++) {
			const char* what = NULL;
			if (va[i] != vb[i]) what = "weak";
			else if (!va[i] && (a->data[tr].byte[i] != b->data[tr].byte[i])) what = "byte";
			else if (hfe_fdc_field(&a->data[tr], i) != hfe_fdc_field(&b->data[tr], i)) what = "field";
			if (what) {
				snprintf(out, osz, "%s at track %d byte %d", what, tr, i);
				return 0;
			}
		}
	}
	snprintf(out, osz, "yes");
	return 1;
}

static int hfe_weak_runs(Floppy* flp) {
	int n = 0;
	for (int tr = 0; tr < 256; tr++) n += flp->data[tr].nweak;
	return n;
}

// flp saved as an HFE file at path; the file in memory too, when file
static int hfe_save(Floppy* flp, const char* path, unsigned char** file, size_t* len) {
	size_t n = 0;
	unsigned char* img = hfe_build(flp, &n);
	if (!img) return 0;
	int ok = write_file(path, img, n);
	if (file) {
		*file = img;
		*len = n;
	} else {
		free(img);
	}
	return ok;
}

static const char* hfe_sign(const unsigned char* img) {
	static char s[16];
	snprintf(s, sizeof(s), "%.8s rev %d", (const char*)img, img[8]);
	return s;
}

// a disk as HFE and back: the file's version, every track, and the file saved
// again from what was read - with the cells kept, then made anew from the bytes
static void hfe_trip(Floppy* a, const char* hfe, const char* name) {
	unsigned char* f1 = NULL;
	unsigned char* f2 = NULL;
	size_t l1 = 0, l2 = 0;
	char why[128];
	hfe_save(a, hfe, &f1, &l1);
	Floppy* b = flpCreate(0, dummy_irq, NULL);
	int err = hfe_read(b, hfe);
	hfe_same(a, b, f1 ? f1[9] * 2 : 0, why, sizeof(why));
	printf("  %s: %s, %d bytes, read: err %d, every track as it was: %s, weak runs %d/%d\n", name,
	       f1 ? hfe_sign(f1) : "-", (int)l1, err, why, hfe_weak_runs(a), hfe_weak_runs(b));
	for (int k = 0; k < 2; k++) {
		if (k) {
			for (int tr = 0; tr < 256; tr++) {
				free(b->data[tr].raw);
				b->data[tr].raw = NULL;
				b->data[tr].rawlen = 0;
			}
		}
		hfe_save(b, hfe, &f2, &l2);
		printf("  %s saved again, %s: %s\n", name, k ? "from its bytes" : "its cells kept",
		       (f1 && f2 && (l1 == l2) && !memcmp(f1, f2, l1)) ? "the same file" : "another file");
		free(f2);
		f2 = NULL;
	}
	flpDestroy(b);
	free(f1);
}

// the cell n of a side of a cylinder in an HFE file in memory
static unsigned char* hfe_cell_byte(unsigned char* img, int cyl, int side, int n) {
	int toff = (img[0x200 + cyl * 4] | (img[0x201 + cyl * 4] << 8)) * 0x200;
	int i = n >> 3;
	return img + toff + (i >> 8) * 0x200 + side * 0x100 + (i & 0xff);
}

static int hfe_cell(unsigned char* img, int cyl, int side, int n) {
	return (*hfe_cell_byte(img, cyl, side, n) >> (n & 7)) & 1;
}

static void hfe_set_cell(unsigned char* img, int cyl, int side, int n, int v) {
	unsigned char* p = hfe_cell_byte(img, cyl, side, n);
	*p = v ? (*p | (1 << (n & 7))) : (*p & ~(1 << (n & 7)));
}

// TR-DOS's 16 sectors of side-track tr as the TRD has them at its side-track src
static int hfe_trd_at(Floppy* flp, int tr, const unsigned char* img, int src) {
	unsigned char buf[256];
	for (int s = 0; s < 16; s++) {
		if (!diskGetSectorData(flp, tr, s + 1, buf, 256) || memcmp(buf, img + (src * 16 + s) * 256, 256))
			return 0;
	}
	return 1;
}

static void hfe_cases(const char* tmp, const char* tmp_b) {
	char hfe[1100], trd[1100], back[1100], fdi[1100];
	snprintf(hfe, sizeof(hfe), "%s.hfe", tmp);
	snprintf(trd, sizeof(trd), "%s.trd", tmp);
	snprintf(back, sizeof(back), "%s.back.trd", tmp);
	snprintf(fdi, sizeof(fdi), "%s.fdi", tmp);
	unsigned char* img = malloc(0x100000);
	unsigned char* f = NULL;
	size_t len = 0;
	long flen = 0;
	Floppy* flp;
	int err;

	// the bench's +3 images: CRC errors, deleted marks, a sector to the index, an
	// unformatted track, weak sectors of three reads and of one
	printf("== hfe/dsk\n");
	const char* dsk[2] = {tmp, tmp_b};
	for (int i = 0; i < 2; i++) {
		flp = flpCreate(0, dummy_irq, NULL);
		dsk_read(flp, dsk[i]);
		hfe_trip(flp, hfe, i ? "image B" : "image A");
		// a DSK saved from the HFE: what DSK keeps as it came is not an HFE's cells
		Floppy* b = flpCreate(0, dummy_irq, NULL);
		hfe_read(b, hfe);
		size_t dl = 0;
		unsigned char* d = dsk_build(b, &dl);
		printf("  as DSK from the HFE: %s\n", (d && !memcmp(d, "EXTENDED", 8)) ? "a DSK" : "not a DSK");
		free(d);
		flpDestroy(b);
		flpDestroy(flp);
	}

	// the uPD765 on images A and B through HFE: as on the DSKs (read/*), but for the
	// weak sector of three reads, which HFE keeps as random cells
	{
		char ha[1100], hb[1100];
		snprintf(ha, sizeof(ha), "%s.a.hfe", tmp);
		snprintf(hb, sizeof(hb), "%s.b.hfe", tmp);
		for (int i = 0; i < 2; i++) {
			flp = flpCreate(0, dummy_irq, NULL);
			dsk_read(flp, dsk[i]);
			hfe_save(flp, i ? hb : ha, NULL, NULL);
			flpDestroy(flp);
		}
		start_read = hfe_read;
		start(ha, hb);
		read_id("hfe-id-t0", 0);
		cmd("hfe-multi", 0x46, 0, 0, 0, 1, 2, 3, 0xff, 0x10000);
		cmd("hfe-deleted", 0x46, 1, 1, 0, 2, 2, 9, 0xff, 0x10000);
		cmd("hfe-data-crc", 0x46, 1, 1, 0, 3, 2, 9, 0xff, 0x10000);
		cmd("hfe-bad-cyl", 0x46, 1, 1, 0, 5, 2, 5, 0xff, 0x10000);
		cmd("hfe-id-crc", 0x46, 1, 1, 0, 6, 2, 6, 0xff, 0x10000);
		cmd("hfe-no-data-mark", 0x46, 1, 1, 0, 7, 2, 7, 0xff, 0x10000);
		cmd("hfe-n-differs", 0x46, 1, 1, 0, 8, 2, 8, 0xff, 0x10000);
		cmd("hfe-long", 0x46, 2, 2, 0, 1, 6, 1, 0xff, 0x10000);
		read_id("hfe-id-unformatted", 3);
		cmd("hfe-dtl", 0x46, 4, 4, 0, 1, 0, 1, 0x40, 0x10000);
		cmd("hfe-track-t1", 0x42, 1, 1, 0, 1, 2, 9, 0xff, 0x10000);
		weak_made("hfe-weak-made");
		difDestroy(dif);
		start_read = dsk_read;
		remove(ha);
		remove(hb);
	}

	// a TR-DOS disk: TRD -> HFE -> TRD
	printf("== hfe/trd\n");
	trd_wide_image(img, 160);
	img[8 * 256 + 0xe2] = 100;
	write_file(trd, img, 0xa0000);
	flp = flpCreate(0, dummy_irq, NULL);
	trd_read(flp, trd);
	hfe_trip(flp, hfe, "640K");
	flpDestroy(flp);
	flp = flpCreate(0, dummy_irq, NULL);
	err = hfe_read(flp, hfe);
	trd_write(flp, back);
	int n = saved_as(back, img, 0xa0000, &flen);
	printf("  TRD -> HFE -> TRD: err %d, %ld bytes, the same: %s\n", err, flen, n ? "yes" : "no");
	printf("  track 0's size code: %d\n", hfe_sector_size(hfe));
	flpDestroy(flp);
	flp = flpCreate(0, dummy_irq, NULL);
	dsk_read(flp, tmp);
	hfe_save(flp, hfe, NULL, NULL);
	printf("  a +3 disk's: %d\n", hfe_sector_size(hfe));
	flpDestroy(flp);

	// protected TR-DOS disks: IDs with no data, CRC flags, long sectors
	printf("== hfe/fdi\n");
	{
		static fTrk ft[4];
		memset(ft, 0, sizeof(ft));
		for (int i = 0; i < 16; i++) {
			int r = (i + 15) % 16 + 1;
			fadd(&ft[0], 0, 64 + r, 1, 0x40);
			fadd(&ft[0], 0, r, 1, 0x02);
		}
		fadd(&ft[1], 1, 1, 1, 0x02);
		fadd(&ft[1], 1, 2, 1, 0x00);
		fadd(&ft[1], 1, 3, 1, 0x04);
		fadd(&ft[1], 1, 4, 1, 0x82);
		fadd(&ft[2], 2, 110, 2, 0x04);
		for (int r = 1; r <= 10; r++) fadd(&ft[2], 2, r, 2, 0x04);
		static const int r3[6] = {105, 9, 161, 178, 195, 212};
		for (int i = 0; i < 6; i++) fadd(&ft[3], 3, r3[i], 3, 0x08);
		write_fdi(fdi, ft, 4);
		flp = flpCreate(0, dummy_irq, NULL);
		fdi_read(flp, fdi);
		hfe_trip(flp, hfe, "fdi");
		flpDestroy(flp);
	}

	// A write splice: k cells more on track 0, ten bytes before sector 2's ID. The
	// separator locks on its marks again, every sector reads
	printf("== hfe/splice\n");
	trd_wide_image(img, 160);
	img[8 * 256 + 0xe2] = 100;
	write_file(trd, img, 0xa0000);
	flp = flpCreate(0, dummy_irq, NULL);
	trd_read(flp, trd);
	hfe_save(flp, hfe, &f, &len);
	flpDestroy(flp);
	int cells = (f[0x202] | (f[0x203] << 8)) / 2 * 8;
	int at = -1, marks = 0;
	unsigned w = 0;
	for (int i = 0; (i < cells) && (at < 0); i++) {
		w = ((w << 1) | hfe_cell(f, 0, 0, i)) & 0xffff;
		if ((w == 0x4489) && (++marks == 7)) at = i - 15 - 16 * 10;	// sector 2's first A1
	}
	unsigned char* g = malloc(len);
	for (int k = 1; k < 16; k++) {
		memcpy(g, f, len);
		for (int i = cells - 1; i >= at + k; i--) hfe_set_cell(g, 0, 0, i, hfe_cell(f, 0, 0, i - k));
		for (int i = at; i < at + k; i++) hfe_set_cell(g, 0, 0, i, 0);
		write_file(hfe, g, len);
		flp = flpCreate(0, dummy_irq, NULL);
		hfe_read(flp, hfe);
		printf("  %2d cells at %d: track 0's sectors as the TRD: %s\n", k, at, hfe_trd_at(flp, 0, img, 0) ? "yes" : "no");
		flpDestroy(flp);
	}

	// v3: ten bytes of sector 1's data on track 0 random cells (RAND opcodes)
	printf("== hfe/v3-rand\n");
	flp = flpCreate(0, dummy_irq, NULL);
	printf("  a TRD as HFE: err %d\n", hfe_read(flp, trd));
	memcpy(g, f, len);
	memcpy(g, "HXCHFEV3", 8);
	write_file(hfe, g, len);
	err = hfe_read(flp, hfe);
	int dpos = flp->data[0].map[1];
	flpDestroy(flp);
	for (int i = dpos + 10; i < dpos + 20; i++) {
		*hfe_cell_byte(g, 0, 0, i * 16) = 0x2f;
		*hfe_cell_byte(g, 0, 0, i * 16 + 8) = 0x2f;
	}
	write_file(hfe, g, len);
	for (int k = 0; k < 2; k++) {
		flp = flpCreate(0, dummy_irq, NULL);
		err = hfe_read(flp, hfe);
		flpTrack* t = &flp->data[0];
		printf("  %s: err %d, v%d, weak runs %d", k ? "saved and read again" : "read", err, flp->hfe, t->nweak);
		if (t->nweak) printf(", at data + %d, %d bytes, %d reads", t->weak[0].pos - dpos, t->weak[0].len, t->weak[0].copies);
		unsigned char buf[256];
		diskGetSectorData(flp, 0, 1, buf, 256);
		int same = 1;
		for (int i = 0; i < 256; i++)
			if (((i < 10) || (i >= 20)) && (buf[i] != img[i])) same = 0;
		printf(", the other bytes as the TRD: %s\n", same ? "yes" : "no");
		unsigned char* h = NULL;
		size_t hl = 0;
		hfe_save(flp, back, &h, &hl);
		printf("  saved: %s\n", h ? hfe_sign(h) : "-");
		free(h);
		flpDestroy(flp);
		if (!k) {
			// the same disk once its weak track is written: v3 still, as it was read
			flp = flpCreate(0, dummy_irq, NULL);
			hfe_read(flp, hfe);
			diskPutSectorData(flp, 0, 1, img, 256);
			hfe_save(flp, fdi, &h, &hl);
			printf("  weak track written, saved: %s\n", h ? hfe_sign(h) : "-");
			free(h);
			flpDestroy(flp);
		}
		remove(hfe);
		rename(back, hfe);
	}

	// the header's flags: the file with some of its bytes set, read in, saved,
	// and saved again once a side-track is formatted
	printf("== hfe/header\n");
	static const struct {
		const char* what;
		int at[3];		// header bytes set, at 0 the list ends
		int val[3];
		int touch;		// the side-track formatted, -1 none
	} hdr[] = {
		{"double step", {9, 0x15}, {40, 0x00}, -1},	// a Gotek gives cylinder n for 2n and 2n+1
		{"40 cylinders", {9}, {40}, 90},		// saved as 40, as 46 once cylinder 45 is formatted
		{"write protected", {0x14}, {0x00}, -1},
		{"v2", {8}, {1}, -1},				// read as v1, saved as v2
		{"one side", {10}, {1}, 3},			// two once side 1 is formatted
		{"HxC's header", {0x0e, 0x0f, 0x10}, {0, 0, 6}, 3},	// RPM 0, interface 6: kept
		{"500 kbit/s", {0x0c, 0x0d}, {500 & 0xff, 500 >> 8}, -1},	// on a DD drive: written anew, at 250
		{"FM", {0x0b}, {2}, 3},				// reads blank; a formatted track makes it MFM
		{"track 0 FM", {0x16, 0x17}, {0x00, 2}, 0},	// track 0's own encoding
	};
	unsigned char* h = NULL;
	size_t hl = 0;
	for (int i = 0; i < (int)(sizeof(hdr) / sizeof(hdr[0])); i++) {
		memcpy(g, f, len);
		for (int k = 0; (k < 3) && hdr[i].at[k]; k++)
			g[hdr[i].at[k]] = hdr[i].val[k];
		write_file(hfe, g, len);
		flp = flpCreate(0, dummy_irq, NULL);
		err = hfe_read(flp, hfe);
		unsigned char* h2 = NULL;
		h = NULL;
		hfe_save(flp, back, &h, &hl);
		if (hdr[i].touch >= 0) {
			diskFormTRDTrack(flp, hdr[i].touch, img + hdr[i].touch * 4096);
			hfe_save(flp, back, &h2, &hl);
		}
		printf("  %s: err %d", hdr[i].what, err);
		switch (i) {
			case 0:
				printf(", %d cylinders, cylinder 1 at 2 and 3: %s %s, cylinder 2 at 4: %s\n", flp->cyls,
				       hfe_trd_at(flp, 4, img, 2) ? "yes" : "no", hfe_trd_at(flp, 6, img, 2) ? "yes" : "no",
				       hfe_trd_at(flp, 8, img, 4) ? "yes" : "no");
				break;
			case 1:
				printf(", saved with %d, cylinder 45 formatted: %d\n", h ? h[9] : -1, h2 ? h2[9] : -1);
				break;
			case 2:
				printf(", protect %d, saved with %.2X\n", flp->protect, h ? h[0x14] : 0);
				break;
			case 3:
				printf(", v%d, track 0 as the TRD: %s, saved: %s\n", flp->hfe, hfe_trd_at(flp, 0, img, 0) ? "yes" : "no", h ? hfe_sign(h) : "-");
				break;
			case 4:
				printf(", saved with %d, side 1 formatted: %d\n", h ? h[10] : -1, h2 ? h2[10] : -1);
				break;
			case 5:
				printf(", saved with RPM %d, interface %d, a track formatted: RPM %d, interface %d\n",
				       h ? h[0x0e] | (h[0x0f] << 8) : -1, h ? h[0x10] : -1, h2 ? h2[0x0e] | (h2[0x0f] << 8) : -1, h2 ? h2[0x10] : -1);
				break;
			case 6:
				printf(", saved at %d kbit/s", h ? h[0x0c] | (h[0x0d] << 8) : -1);
				break;
			case 7:
				printf(", track 0 as the TRD: %s, saved with encoding %d, a track formatted: %d, track 0 its own %.2X %.2X",
				       hfe_trd_at(flp, 0, img, 0) ? "yes" : "no", h ? h[0x0b] : -1, h2 ? h2[0x0b] : -1, h2 ? h2[0x16] : 0, h2 ? h2[0x17] : 0);
				break;
			case 8:
				printf(", saved with its own %.2X %.2X, track 0 formatted: %.2X %.2X, encoding %d",
				       h ? h[0x16] : 0, h ? h[0x17] : 0, h2 ? h2[0x16] : 0, h2 ? h2[0x17] : 0, h2 ? h2[0x0b] : -1);
				break;
		}
		free(h);
		free(h2);
		h = NULL;
		flpDestroy(flp);
		if (i >= 6) {
			// read back: the track as it was (500 kbit/s) or as formatted (FM)
			int t = (hdr[i].touch >= 0) ? hdr[i].touch : 0;
			flp = flpCreate(0, dummy_irq, NULL);
			err = hfe_read(flp, back);
			printf(", read back: err %d, track %d as the TRD: %s\n", err, t, hfe_trd_at(flp, t, img, t) ? "yes" : "no");
			flpDestroy(flp);
		}
	}
	static const struct {int at; int val; const char* what;} bad[] = {
		{8, 2, "v1 rev 2"}, {0, 'X', "another signature"}, {9, 0, "no tracks"}, {10, 3, "3 sides"}, {12, 0, "bitrate 0"}
	};
	for (int i = 0; i < 5; i++) {
		memcpy(g, f, len);
		g[bad[i].at] = bad[i].val;
		if (bad[i].at == 12) g[13] = 0;
		write_file(hfe, g, len);
		flp = flpCreate(0, dummy_irq, NULL);
		printf("  %s: err %d\n", bad[i].what, hfe_read(flp, hfe));
		flpDestroy(flp);
	}
	// cut short in the middle of cylinder 40: what is there goes in
	write_file(hfe, f, (f[0x200 + 40 * 4] | (f[0x201 + 40 * 4] << 8)) * 0x200 + 0x1000);
	flp = flpCreate(0, dummy_irq, NULL);
	err = hfe_read(flp, hfe);
	printf("  cut at cylinder 40: err %d, %d cylinders, cylinder 39 as the TRD: %s\n", err, flp->cyls, hfe_trd_at(flp, 78, img, 78) ? "yes" : "no");
	flpDestroy(flp);

	// A track longer than the drive's, as HxC writes some: 20 bytes more of gap
	// after each sector of cylinder 0, side 0. Its gaps are cut short, every
	// sector stays; saved untouched it is the same file
	printf("== hfe/long\n");
	{
		flp = flpCreate(0, dummy_irq, NULL);
		write_file(hfe, f, len);
		hfe_read(flp, hfe);
		int side = (f[0x202] | (f[0x203] << 8)) / 2;
		int more = 16 * 20 * 2;			// cells' bytes added
		int nside = side + more;
		int whole = (nside + 0xff) & ~0xff;
		unsigned char* s0 = malloc(whole);
		unsigned char* s1 = malloc(whole);
		int o = 0;
		for (int i = 0; i < side; i += 2) {
			int b = i / 2;			// the track byte these cells are
			s0[o++] = *hfe_cell_byte(f, 0, 0, i * 8);
			s0[o++] = *hfe_cell_byte(f, 0, 0, i * 8 + 8);
			for (int s = 1; s <= 16; s++) {
				if (b == flp->data[0].map[s] + 256 + 4)		// in the gap after it: that 4E 20 times more
					for (int k = 0; k < 20; k++) {
						s0[o++] = *hfe_cell_byte(f, 0, 0, i * 8);
						s0[o++] = *hfe_cell_byte(f, 0, 0, i * 8 + 8);
					}
			}
		}
		for (int i = 0; i < nside; i++) s1[i] = (i < side) ? *hfe_cell_byte(f, 0, 1, i * 8) : 0x55;
		for (int i = nside; i < whole; i++) {		// the block's tail as HxC fills it
			s0[i] = s0[nside - 2 + ((i - nside) & 1)];
			s1[i] = s1[nside - 2 + ((i - nside) & 1)];
		}
		flpDestroy(flp);
		// cylinder 0 moved to the file's end, longer
		size_t nl = len + (whole / 0x100) * 0x200;
		unsigned char* g2 = calloc(1, nl);
		memcpy(g2, f, len);
		int blk = (int)(len / 0x200);
		g2[0x200] = blk & 0xff;
		g2[0x201] = blk >> 8;
		g2[0x202] = (nside * 2) & 0xff;
		g2[0x203] = (nside * 2) >> 8;
		for (int i = 0; i < whole; i++) {
			g2[len + (i >> 8) * 0x200 + (i & 0xff)] = s0[i];
			g2[len + (i >> 8) * 0x200 + 0x100 + (i & 0xff)] = s1[i];
		}
		write_file(hfe, g2, nl);
		flp = flpCreate(0, dummy_irq, NULL);
		err = hfe_read(flp, hfe);
		printf("  %d bytes a revolution: err %d, track 0's sectors as the TRD: %s, track 1's: %s\n", nside / 2, err,
		       hfe_trd_at(flp, 0, img, 0) ? "yes" : "no", hfe_trd_at(flp, 1, img, 1) ? "yes" : "no");
		h = NULL;
		hfe_save(flp, back, &h, &hl);
		int cs = h && (h[0x202] == g2[0x202]) && (h[0x203] == g2[0x203]);
		for (int i = 0; cs && (i < whole * 8); i += 8)
			cs = (*hfe_cell_byte(h, 0, 0, i) == *hfe_cell_byte(g2, 0, 0, i)) && (*hfe_cell_byte(h, 0, 1, i) == *hfe_cell_byte(g2, 0, 1, i));
		printf("  saved untouched: cylinder 0 %s\n", cs ? "the same cells" : "other cells");
		free(h);
		flpDestroy(flp);
		free(g2);
		free(s0);
		free(s1);
	}

	// A sector inside another's data, as Driller's tracks have them: its marks
	// written as marks, its ID found where it is
	printf("== hfe/inside\n");
	{
		flp = flpCreate(0, dummy_irq, NULL);
		unsigned char tb[TRKLEN_DD];
		memset(tb, 0x4e, sizeof(tb));
		int p = 100;
		memset(tb + p, 0, 12);
		p += 12;
		int outer = p;
		static const unsigned char id1[] = {0xa1, 0xa1, 0xa1, 0xfe, 0, 0, 1, 6};
		memcpy(tb + p, id1, 8);
		p += 8;
		unsigned short crc = getCrc(tb + outer, 8);
		tb[p++] = crc >> 8;
		tb[p++] = crc & 0xff;
		p += 22;
		memset(tb + p - 12, 0, 12);
		memcpy(tb + p, "\xa1\xa1\xa1\xfb", 4);
		int data1 = p + 4;
		p = data1 + 200;			// inside sector 1's data: sector 2, whole
		memset(tb + p, 0, 12);
		p += 12;
		int in = p;
		static const unsigned char id2[] = {0xa1, 0xa1, 0xa1, 0xfe, 0, 0, 2, 1};
		memcpy(tb + p, id2, 8);
		p += 8;
		crc = getCrc(tb + in, 8);
		tb[p++] = crc >> 8;
		tb[p++] = crc & 0xff;
		p += 22;
		memset(tb + p - 12, 0, 12);
		int dm = p;
		memcpy(tb + p, "\xa1\xa1\xa1\xfb", 4);
		p += 4;
		for (int i = 0; i < 256; i++) tb[p + i] = i ^ 0x3c;
		crc = getCrc(tb + dm, 260);
		tb[p + 256] = crc >> 8;
		tb[p + 257] = crc & 0xff;
		flpPutTrack(flp, 0, tb, TRKLEN_DD);
		// the inner marks as a DSK's stream track has them
		for (int m = 0; m < 2; m++) {
			int at = m ? dm : in;
			flp->data[0].field[at] = 0x80;
			flp->data[0].field[at + 1] = flp->data[0].field[at + 2] = flp->data[0].field[at + 3] = 0x0f;
		}
		printf("  the fields worked out from the bytes: sector 2 %s\n", flp->data[0].map[2] ? "found" : "not found");
		hfe_save(flp, hfe, NULL, NULL);
		flpDestroy(flp);
		flp = flpCreate(0, dummy_irq, NULL);
		err = hfe_read(flp, hfe);
		unsigned char buf[256];
		int ok = diskGetSectorData(flp, 0, 2, buf, 256);
		for (int i = 0; ok && (i < 256); i++) ok = (buf[i] == (i ^ 0x3c));
		printf("  read: err %d, sector 1 at %d, sector 2 at %d (inside it), as written: %s\n", err,
		       flp->data[0].map[1] - data1, flp->data[0].map[2] - data1, ok ? "yes" : "no");
		flpDestroy(flp);
	}

	// one sector written: only its cylinder's cells change
	printf("== hfe/written\n");
	write_file(hfe, f, len);
	flp = flpCreate(0, dummy_irq, NULL);
	hfe_read(flp, hfe);
	unsigned char sec[256];
	for (int i = 0; i < 256; i++) sec[i] = i ^ 0xa5;
	diskPutSectorData(flp, 11, 5, sec, 256);	// cylinder 5, side 1
	h = NULL;
	hfe_save(flp, back, &h, &hl);
	int first = -1, last = -1;
	for (size_t i = 0; h && (i < hl) && (i < len); i++) {
		if (h[i] != f[i]) {
			if (first < 0) first = (int)i;
			last = (int)i;
		}
	}
	int c5 = (f[0x200 + 5 * 4] | (f[0x201 + 5 * 4] << 8)) * 0x200;
	int c6 = (f[0x200 + 6 * 4] | (f[0x201 + 6 * 4] << 8)) * 0x200;
	printf("  %d bytes, the same length: %s, changed only inside cylinder 5: %s\n", (int)hl, (hl == len) ? "yes" : "no",
	       ((first >= c5) && (last < c6)) ? "yes" : "no");
	flpDestroy(flp);
	flp = flpCreate(0, dummy_irq, NULL);
	hfe_read(flp, back);
	diskGetSectorData(flp, 11, 5, img, 256);
	printf("  read back: the sector as written: %s\n", !memcmp(img, sec, 256) ? "yes" : "no");
	flpDestroy(flp);

	// a sector numbered 0, as protections have: mapped, read by its number
	printf("== hfe/r0\n");
	flp = flpCreate(0, dummy_irq, NULL);
	hfe_read(flp, hfe);
	static Sector rs[4];
	for (int k = 0; k < 4; k++) {
		memset(&rs[k], 0, sizeof(Sector));
		rs[k].trk = 2;
		rs[k].head = 1;
		rs[k].sec = k;
		rs[k].sz = 1;
		rs[k].type = 0xfb;
		rs[k].crc = -1;
		for (int i = 0; i < 256; i++) rs[k].data[i] = (i + k * 37) & 0xff;
	}
	diskFormTrack(flp, 5, rs, 4);
	hfe_save(flp, back, NULL, NULL);
	flpDestroy(flp);
	flp = flpCreate(0, dummy_irq, NULL);
	hfe_read(flp, back);
	int r0 = diskGetSectorData(flp, 5, 0, sec, 256);
	printf("  read back: sector 0 mapped: %s, its data: %s\n", flp->data[5].map[0] ? "yes" : "no",
	       (r0 && !memcmp(sec, rs[0].data, 256)) ? "yes" : "no");
	flpDestroy(flp);

	free(g);
	free(f);
	free(img);
	remove(hfe);
	remove(trd);
	remove(back);
	remove(fdi);
}

// an image of any kind into flp, by its extension
static int hfe_any_read(Floppy* flp, const char* p) {
	const char* ext = strrchr(p, '.');
	ext = ext ? ext + 1 : "";
	if (!strcasecmp(ext, "hfe")) return hfe_read(flp, p);
	if (!strcasecmp(ext, "trd")) return trd_read(flp, p);
	if (!strcasecmp(ext, "scl")) return scl_read(flp, p);
	if (!strcasecmp(ext, "fdi")) return fdi_read(flp, p);
	if (!strcasecmp(ext, "udi")) return udi_read(flp, p);
	if (!strcasecmp(ext, "td0")) return td0_read(flp, p);
	return dsk_read(flp, p);
}

// -pair a b: two images of one disk, sector by sector - every ID's data field as
// the drive reads it, in track order, 128 << N bytes and its CRC
static int hfe_pair(const char* pa, const char* pb) {
	Floppy* f[2];
	int err[2];
	f[0] = flpCreate(0, dummy_irq, NULL);
	f[1] = flpCreate(1, dummy_irq, NULL);
	err[0] = hfe_any_read(f[0], pa);
	err[1] = hfe_any_read(f[1], pb);
	int same = 0, differ = 0, only[2] = {0, 0}, first = -1;
	for (int tr = 0; tr < 256; tr++) {
		for (int k = 0; k < 2; k++) {
			flpTrack* t = &f[k]->data[tr];
			flpTrack* o = &f[k ^ 1]->data[tr];
			for (int r = 1; r < 256; r++) {
				if (!t->map[r]) continue;
				if (!o->map[r]) {
					only[k]++;
					if (first < 0) first = tr;
					continue;
				}
				if (k) continue;		// counted from a's side
				int pos = t->map[r];
				int len = 0;
				// the size the ID before it says
				for (int i = pos - 1; i >= 7; i--) {
					if ((t->field[i] == 1) && (t->field[i - 1] != 1)) {	// the ID's C
						len = 128 << (t->byte[i + 3] & 3);
						break;
					}
				}
				if (!len) len = 256;
				int ok = 1;
				for (int i = 0; (i < len + 2) && ok; i++)
					ok = (t->byte[(pos + i) % f[0]->trklen] == o->byte[(o->map[r] + i) % f[1]->trklen]);
				if (ok) same++;
				else {
					differ++;
					if (first < 0) first = tr;
				}
			}
		}
	}
	printf("%s | %s\terr %d/%d, sectors alike %d, differ %d, only in the first %d, only in the second %d%s",
	       pa, pb, err[0], err[1], same, differ, only[0], only[1], (first >= 0) ? "" : "\n");
	if (first >= 0) printf(", first at side-track %d\n", first);
	flpDestroy(f[0]);
	flpDestroy(f[1]);
	return 0;
}

// -hfe: an image of any kind to HFE and back; an .hfe read, its sectors listed
static int hfe_sweep(int ac, char** av, const char* tmp) {
	char hfe[1100];
	snprintf(hfe, sizeof(hfe), "%s.sweep.hfe", tmp);
	for (int i = 0; i < ac; i++) {
		const char* p = av[i];
		const char* ext = strrchr(p, '.');
		ext = ext ? ext + 1 : "";
		Floppy* flp = flpCreate(0, dummy_irq, NULL);
		int err;
		if (!strcasecmp(ext, "hfe")) {
			err = hfe_read(flp, p);
			int secs = 0, n1;
			for (int tr = 0; tr < 256; tr++)
				for (int s = 0; s < 256; s++)
					if (flp->data[tr].map[s]) secs++;
			n1 = hfe_sector_size(p);
			printf("%s\terr %d, v%d, %d cylinders, %d sectors mapped, track 0 size code %d, protect %d\n", p, err, flp->hfe, flp->cyls, secs, n1, flp->protect);
			if (!err) {
				// the file saved again untouched: the same cells
				long fl = 0;
				unsigned char* fb = read_all(p, &fl);
				size_t hl = 0;
				unsigned char* h = hfe_build(flp, &hl);
				long same = 0;
				long m = ((long)hl < fl) ? (long)hl : fl;
				for (long k = 0x200; k < m; k++) if (h[k] == fb[k]) same++;
				printf("\tsaved again: %ld bytes against %ld, %ld of the track bytes past the header alike\n", (long)hl, fl, same);
				free(h);
				free(fb);
			}
		} else {
			err = hfe_any_read(flp, p);
			char why[128] = "-";
			int back = -1;
			if (!err) {
				hfe_save(flp, hfe, NULL, NULL);
				Floppy* b = flpCreate(0, dummy_irq, NULL);
				back = hfe_read(b, hfe);
				hfe_same(flp, b, (flp->cyls > 80 ? flp->cyls : 80) * 2, why, sizeof(why));
				flpDestroy(b);
			}
			printf("%s\terr %d, HFE read: err %d, every track as it was: %s\n", p, err, back, why);
		}
		flpDestroy(flp);
	}
	remove(hfe);
	return 0;
}

// a TR-DOS and a +3 file saved to the host: the name it gets there, and the bytes under it
static void host_names(const char* dir) {
	static const struct {const char* name; const char* ext;} nm[] = {
		{"ABCDEFGH", "C"}, {"boot    ", "B"}, {"..\\up   ", "C"}, {"../up   ", "C"}, {"a/b:c   ", "$"}, {"q?*<>|\"\1", "C"},
		{"AUX     ", "C"}, {"com1    ", "C"}, {"        ", "C"}, {"dots..  ", " "}, {"GAME    ", "BAS"}, {"a       ", "/.."}};
	static const char* mode[] = {"raw", "hobeta"};
	unsigned char buf[0x100], back[0x200];
	printf("== host-names\n");
	for (size_t i = 0; i < sizeof(nm) / sizeof(nm[0]); i++) {
		char* path = disk_host_path(dir, nm[i].name, nm[i].ext);
		printf("  %s\n", path ? path + strlen(dir) + 1 : "none");
		free(path);
	}
	Floppy* flp = beta_drive();
	flp_insert(flp, NULL);
	trd_format(flp);
	for (int i = 0; i < 0x100; i++) buf[i] = i * 3 + 1;
	diskCreateFile(flp, diskMakeDescriptor("ABCDEFGH", 'C', 0x8000, 0x100), buf, 0x100);
	diskCreateFile(flp, diskMakeDescriptor("..\\x/y  ", 'C', 0x8000, 0x100), buf, 0x100);
	for (int f = 0; f < 2; f++) {
		for (int hob = 0; hob < 2; hob++) {
			int err = hob ? saveHobetaFile(flp, f, dir) : saveRawFile(flp, f, dir);
			char* path = disk_host_path(dir, f ? "..\\x/y  " : "ABCDEFGH", hob ? "$C" : "C");
			FILE* fl = path ? fopen(path, "rb") : NULL;
			size_t n = fl ? fread(back, 1, sizeof(back), fl) : 0;
			if (fl) fclose(fl);
			if (path) remove(path);
			int head = hob ? 17 : 0;
			printf("  %s: err %d, %s\n", mode[hob], err, ((n == (size_t)(0x100 + head)) && !memcmp(back + head, buf, 0x100)) ? "there" : "NOT THERE");
			free(path);
		}
	}
	difDestroy(dif);
}

static int cases(const char* tmp, const char* dir) {
	char tmp_b[1100];
	snprintf(tmp_b, sizeof(tmp_b), "%s.b.dsk", tmp);
	make_image();
	if (!write_edsk(tmp, trk, 5) || !write_image_b(tmp_b)) {
		printf("can't write %s\n", tmp);
		return 1;
	}
	start(tmp, tmp_b);
	read_id("id-t0", 0);
	cmd("eot", 0x46, 0, 0, 0, 1, 2, 1, 0xff, 0x10000);
	cmd("multi", 0x46, 0, 0, 0, 1, 2, 3, 0xff, 0x10000);
	cmd("past-eot", 0x46, 0, 0, 0, 9, 2, 5, 0xff, 0x10000);
	cmd("overrun", 0x46, 0, 0, 0, 1, 2, 9, 0xff, 100);
	cmd("deleted", 0x46, 1, 1, 0, 2, 2, 9, 0xff, 0x10000);
	cmd("deleted-sk", 0x66, 1, 1, 0, 2, 2, 2, 0xff, 0x10000);
	cmd("deleted-sk-next", 0x66, 1, 1, 0, 1, 2, 3, 0xff, 0x10000);
	cmd("read-deleted-normal", 0x4c, 1, 1, 0, 1, 2, 1, 0xff, 0x10000);
	cmd("read-deleted", 0x4c, 1, 1, 0, 2, 2, 2, 0xff, 0x10000);
	cmd("data-crc", 0x46, 1, 1, 0, 3, 2, 9, 0xff, 0x10000);
	cmd("wrong-cyl", 0x46, 1, 1, 0, 4, 2, 4, 0xff, 0x10000);
	cmd("its-cyl", 0x46, 1, 0x11, 0, 4, 2, 4, 0xff, 0x10000);
	cmd("bad-cyl", 0x46, 1, 1, 0, 5, 2, 5, 0xff, 0x10000);
	cmd("id-crc", 0x46, 1, 1, 0, 6, 2, 6, 0xff, 0x10000);
	cmd("no-data-mark", 0x46, 1, 1, 0, 7, 2, 7, 0xff, 0x10000);
	cmd("n-differs", 0x46, 1, 1, 0, 8, 2, 8, 0xff, 0x10000);
	cmd("n-1", 0x46, 1, 1, 0, 8, 1, 8, 0xff, 0x10000);
	weak();
	weak_made("weak-made");
	cmd("long", 0x46, 2, 2, 0, 1, 6, 1, 0xff, 0x10000);
	read_id("id-unformatted", 3);
	cmd("unformatted", 0x46, 3, 3, 0, 1, 2, 1, 0xff, 0x10000);
	cmd("dtl", 0x46, 4, 4, 0, 1, 0, 1, 0x40, 0x10000);
	cmd("track-t0", 0x42, 0, 0, 0, 1, 2, 9, 0xff, 0x10000);
	cmd("track-t1", 0x42, 1, 1, 0, 1, 2, 9, 0xff, 0x10000);
	fdcFlag = FDC_FAST;
	cmd("turbo-multi", 0x46, 0, 0, 0, 1, 2, 3, 0xff, 0x10000);
	cmd("turbo-overrun", 0x46, 0, 0, 0, 1, 2, 9, 0xff, 100);
	fdcFlag = 0;
	beta_after_p3();
	beta_intrq();
	beta_restore_d0();
	beta_hld();
	beta_door();
	beta_reset();
	beta_mr_pulse(0);
	beta_mr_pulse(1);	// Fast Disk Access, the default: the wait before the first step is still real
	p3_head();
	p3_step(0xaf);
	p3_step(0xdf);
	format("sc11", 3, 2, 11, 0x5a, 10);
	format("sc255", 3, 0, 255, 0xa5, 29);
	format_counts();
	format("n-ff", 3, 0xff, 64, 0x33, 0);	// N past 23 counts as 0 bytes, yet 1K each is written
	difDestroy(dif);
	cleared(tmp);
	roundtrip(tmp, "bench");
	trd_wide(tmp);
	drive_set(tmp);
	scl_cases(tmp);
	protected_images(tmp);
	szx_peek();
	hfe_cases(tmp, tmp_b);
	remove(tmp);
	remove(tmp_b);
	host_names(dir);
	return 0;
}

int main(int ac, char** av) {
	const char* tdir = getenv("TEMP");
	if (!tdir) tdir = getenv("TMPDIR");
	if (!tdir) tdir = "/tmp";
	if ((ac > 3) && !strcmp(av[1], "-pair"))
		return hfe_pair(av[2], av[3]);
	if ((ac > 1) && !strcmp(av[1], "-sweep")) {
		for (int i = 2; i < ac; i++)
			roundtrip(av[i], NULL);
		return 0;
	}
	// a folder of this run's own: another worktree's may be running
	char dir[1000], tmp[1024];
	snprintf(dir, sizeof(dir), "%s/dsk-bench-%d", tdir, (int)getpid());
	if (mkdir(dir, 0700)) {
		printf("can't make %s\n", dir);
		return 1;
	}
	snprintf(tmp, sizeof(tmp), "%s/disk.dsk", dir);
	int res;
	if ((ac > 1) && !strcmp(av[1], "-hfe")) {
		make_image();
		res = hfe_sweep(ac - 2, av + 2, tmp);
	} else {
		res = cases(tmp, dir);
	}
	if (rmdir(dir)) fprintf(stderr, "note: files left in %s\n", dir);
	return res;
}
