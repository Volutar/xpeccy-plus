// HFE, the disk image of the HxC and FlashFloppy (Gotek) drive emulators: every
// track as bit cells, one bit a cell, LSb first, in 512-byte blocks that hold 256
// bytes of side 0 and then 256 of side 1. A drive track here is bytes, so reading
// is an MFM data separator and writing an MFM encoder; a track nothing wrote is
// saved back cell for cell as the file had it.

#include "filetypes.h"
#include "../xlog.h"

#include <string.h>
#include <stdlib.h>

#define HFE_MAX_FILE	0x1200000	// 255 cylinders of 64K and the tables

// v3 opcodes as the file holds them: F0..F4 with their bits reversed
#define HFE3_NOP	0x0f
#define HFE3_INDEX	0x8f
#define HFE3_BITRATE	0x4f
#define HFE3_SKIPBITS	0xcf
#define HFE3_RAND	0x2f

#define HFE_ENC_FM	2		// ISO/IBM FM
#define HFE_ENC_EMUFM	3

#define HFE_WEAK_READS	8		// reads made up of a track with random cells
#define HFE_WEAK_JOIN	16		// varying bytes closer than this are one weak run

#define HFE_SYNC_A1	0x4489		// A1 with a clock missing: no MFM data holds it, at any phase
#define HFE_SYNC_C2	0x5224		// C2 with a clock missing (the index mark's)
#define HFE_MAX_BYTES	0x3fff		// a track's bytes a side holds: its cells in 15 bits of length
#define HFE_RATE_MID	375		// kbit/s: above it an HD disk's rate (500), below a DD one's (250)
#define HFE_LONG	0x4800		// the bytes a side's cells decode to at most, and an HD track

static int hfe_le16(const unsigned char* p) {
	return p[0] | (p[1] << 8);
}

// --- reading ---

// A side as cells, the v3 opcodes taken out: one bit a cell, LSb first, and a
// second map of the cells a RAND opcode makes random
typedef struct {
	unsigned char* cell;
	unsigned char* rnd;
	int len;		// cells
	int anyrnd;
} hfeCells;

static void hfe_cell_put(hfeCells* c, int bit, int rnd) {
	if (bit) c->cell[c->len >> 3] |= (1 << (c->len & 7));
	if (rnd) {
		c->rnd[c->len >> 3] |= (1 << (c->len & 7));
		c->anyrnd = 1;
	}
	c->len++;
}

// src: the side's bytes as the file has them; v3: opcodes in it
static int hfe_cells(hfeCells* c, const unsigned char* src, int n, int v3) {
	c->len = 0;
	c->anyrnd = 0;
	c->cell = (unsigned char*)calloc(n + 1, 1);
	c->rnd = (unsigned char*)calloc(n + 1, 1);
	if (!c->cell || !c->rnd) return 0;
	int skip = 0;		// cells the next data byte gives up (SKIPBITS)
	for (int i = 0; i < n; i++) {
		unsigned char x = src[i];
		if (v3 && ((x & 0x0f) == 0x0f)) {
			switch (x) {
				case HFE3_BITRATE:		// the rate is the drive's here: its byte skipped
					i++;
					break;
				case HFE3_SKIPBITS:
					if (i + 1 < n) {
						int r = src[i + 1];
						// its byte is reversed too: the count is in the high bits
						skip = (((r >> 7) & 1) | ((r >> 5) & 2) | ((r >> 3) & 4)) & 7;
					}
					i++;
					break;
				case HFE3_RAND:			// HxC: the cells 1, 3, 5 random, the rest 0
					for (int k = 0; k < 8 - skip; k++)
						hfe_cell_put(c, 0, (k == 1) || (k == 3) || (k == 5));
					skip = 0;
					break;
				default:			// NOP, INDEX and the reserved ones
					break;
			}
			continue;
		}
		for (int k = skip; k < 8; k++)
			hfe_cell_put(c, (x >> k) & 1, 0);
		skip = 0;
	}
	return 1;
}

static void hfe_cells_free(hfeCells* c) {
	free(c->cell);
	free(c->rnd);
	c->cell = c->rnd = NULL;
}

static unsigned hfe_rand(unsigned* s) {
	*s ^= *s << 13;
	*s ^= *s >> 17;
	*s ^= *s << 5;
	return *s;
}

// The MFM data separator: bytes from the cells, the byte phase locked on every
// A1 mark; before the first one the phase is that mark's, and a shift at a mark
// drops the partial byte. mark[]: 1 for an A1 that is a mark (may be NULL).
// seed: a read of the random cells (0: they read as 0). At most max bytes.
static int hfe_mfm_decode(const hfeCells* c, unsigned char* dst, unsigned char* mark, int max, unsigned seed) {
	int n = c->len;
	if (n < 16) return 0;
	// the cells of this read: random ones filled in
	unsigned char* cell = c->cell;
	unsigned char* own = NULL;
	if (seed && c->anyrnd) {
		own = (unsigned char*)malloc((n + 7) >> 3);
		if (!own) return 0;
		for (int i = 0; i < ((n + 7) >> 3); i++)
			own[i] = (c->cell[i] & ~c->rnd[i]) | (c->rnd[i] & (unsigned char)hfe_rand(&seed));
		cell = own;
	}
#define CELL(i) ((cell[(i) >> 3] >> ((i) & 7)) & 1)
	// where the marks are: a cell index each, the mark's first cell
	int* sync = (int*)malloc(sizeof(int) * (n / 16 + 2));
	int ns = 0;
	if (!sync) {
		free(own);
		return 0;
	}
	unsigned w = 0;
	for (int i = 0; i < n; i++) {
		w = ((w << 1) | CELL(i)) & 0xffff;
		if ((i >= 15) && (w == HFE_SYNC_A1)) {
			if (!ns || (sync[ns - 1] + 16 <= i - 15))
				sync[ns++] = i - 15;
		}
	}
	int pos = ns ? (sync[0] & 15) : 0;
	int k = 0;		// the next mark
	int cnt = 0;
	while ((pos + 16 <= n) && (cnt < max)) {
		int at = 0;
		while ((k < ns) && (sync[k] < pos)) k++;
		if ((k < ns) && (sync[k] < pos + 16)) {
			pos = sync[k++];		// a mark: the phase is its
			at = 1;
		}
		if (pos + 16 > n) break;
		unsigned char b = 0;
		for (int j = 1; j < 16; j += 2)
			b = (b << 1) | CELL(pos + j);
		dst[cnt] = b;
		if (mark) mark[cnt] = at;
		cnt++;
		pos += 16;
	}
#undef CELL
	free(sync);
	free(own);
	return cnt;
}

// A track longer than the drive's (HxC writes some that way, at the same bit
// rate): keep[] says which bytes stay. The marks, the IDs and the data fields
// stay whole; runs of one byte out in the gaps give up their ends, the longest
// first, down to 4. What that cannot take off goes off the end. 0: no memory.
static int hfe_fit(const unsigned char* b, const unsigned char* mark, int n, int tlen, unsigned char* keep) {
	unsigned char* fixed = (unsigned char*)calloc(n, 1);
	int* rst = (int*)malloc(sizeof(int) * (n / 5 + 1));
	int* rlen = (int*)malloc(sizeof(int) * (n / 5 + 1));
	if (!fixed || !rst || !rlen) {
		free(fixed);
		free(rst);
		free(rlen);
		return 0;
	}
	int size = 2;		// the last ID's N
	for (int i = 0; i < n; i++) {
		if (!mark[i] || (i && mark[i - 1])) continue;
		int j = i;
		while ((j < n) && mark[j]) j++;		// the mark's own byte
		int end = j + 1;
		if ((j < n) && (b[j] == 0xfe)) {
			end = j + 7;
			if (j + 4 < n) size = b[j + 4] & 3;
		} else if ((j < n) && ((b[j] & 0xfc) == 0xf8)) {
			end = j + 1 + (128 << size) + 2;
		}
		for (int k = (i > 12) ? i - 12 : 0; (k < end) && (k < n); k++)
			fixed[k] = 1;		// the sync zeros before it too
	}
	int nr = 0, can = 0, most = 0;
	for (int i = 0; i < n;) {
		int j = i;
		while ((j < n) && !fixed[j] && (b[j] == b[i])) j++;
		if ((j - i > 4) && !fixed[i]) {
			rst[nr] = i;
			rlen[nr] = j - i;
			can += j - i - 4;
			if (j - i > most) most = j - i;
			nr++;
		}
		i = (j > i) ? j : i + 1;
	}
	int over = n - tlen;
	if (over > can) over = can;
	// the level the runs are cut down to: the highest that takes enough off
	int lvl = most;
	while (lvl > 4) {
		int off = 0;
		for (int r = 0; r < nr; r++)
			if (rlen[r] > lvl - 1) off += rlen[r] - (lvl - 1);
		if (off >= over) break;
		lvl--;
	}
	for (int r = 0; (r < nr) && (over > 0); r++) {
		int cut = (rlen[r] > lvl) ? rlen[r] - lvl : 0;
		if (cut > over) cut = over;
		for (int k = 0; k < cut; k++) keep[rst[r] + rlen[r] - 1 - k] = 0;
		rlen[r] -= cut;
		over -= cut;
	}
	for (int r = 0; (r < nr) && (over > 0); r++) {
		if (rlen[r] > 4) {
			keep[rst[r] + rlen[r] - 1] = 0;
			over--;
		}
	}
	free(fixed);
	free(rst);
	free(rlen);
	return 1;
}

// the bytes keep[] holds, at most max of them
static int hfe_squeeze(unsigned char* b, const unsigned char* keep, int n, int max) {
	int o = 0;
	for (int i = 0; (i < n) && (o < max); i++) {
		if (keep[i]) b[o++] = b[i];
	}
	return o;
}

// The fields as the cells have them: a mark wherever an A1 was written with its
// clock missing - inside another sector's data too, as a drive's FDC finds it -
// then the ID or the data field after it. The data runs to the next mark's sync.
static void hfe_mark_fields(flpTrack* t, const unsigned char* mark, int len) {
	unsigned char* b = t->byte;
	memset(t->field, 0, TRKLEN_HD);
	memset(t->map, 0, sizeof(t->map));
	int r = -1;
	for (int i = 0; i < len; i++) {
		if (!mark[i] || (i && mark[i - 1])) continue;
		t->field[i] = 0x80;
		int j = i + 1;
		while ((j < len) && mark[j]) t->field[j++] = 0x0f;
		if (j >= len) break;
		t->field[j] = 0x0f;
		if (b[j] == 0xfe) {
			for (int k = 1; (k <= 6) && (j + k < len); k++)
				t->field[j + k] = (k <= 4) ? 1 : 4;
			r = (j + 3 < len) ? b[j + 3] : -1;
		} else if ((b[j] & 0xfc) == 0xf8) {
			int end = j + 1;
			while ((end < len) && !mark[end]) end++;
			end = (end < len) ? end - 12 : len;	// up to the next mark's sync zeros
			for (int k = j + 1; k < end; k++)
				t->field[k] = ((b[j] & 0xfe) == 0xfa) ? 2 : 3;
			if ((r >= 0) && !t->map[r]) t->map[r] = j + 1;
			r = -1;
		}
		i = j;
	}
}

// One side into drive track tr: its bytes and fields, its weak runs, its cells
// kept. 0: no memory. all: cleared if the track is too long to be there whole
static int hfe_put_side(Floppy* flp, int tr, const unsigned char* src, int n, int ver, int fm, int* all) {
	int tlen = flp->trklen;
	unsigned char* trk = (unsigned char*)malloc(HFE_LONG);
	unsigned char* mark = (unsigned char*)calloc(HFE_LONG, 1);
	unsigned char* keep = (unsigned char*)malloc(HFE_LONG);
	hfeCells c;
	memset(&c, 0, sizeof(c));
	if (!trk || !mark || !keep || !hfe_cells(&c, src, n, ver == 3)) {
		free(trk);
		free(mark);
		free(keep);
		hfe_cells_free(&c);
		return 0;
	}
	int ok = 1;
	memset(keep, 1, HFE_LONG);		// a weak read may decode longer than the first
	if (fm || (c.len < 16)) {
		// no cells, or FM: the FDCs here are MFM only, and an FM track reads as
		// unformatted, as it does on a drive in MFM mode
		memset(trk, 0, tlen);
		flpPutTrack(flp, tr, trk, tlen);
		if (fm) xlog(XLG_FILE, XLL_INFO, "HFE: TRK %i is FM, kept as it is", tr);
	} else {
		memset(trk, 0x4e, HFE_LONG);
		int got = hfe_mfm_decode(&c, trk, mark, HFE_LONG, c.anyrnd ? 1 : 0);
		int fit = (got > tlen);
		if (fit) {
			ok = hfe_fit(trk, mark, got, tlen, keep);
			hfe_squeeze(mark, keep, got, tlen);
			int left = hfe_squeeze(trk, keep, got, HFE_LONG);
			if (left > tlen) *all = 0;
			xlog(XLG_FILE, XLL_INFO, "HFE: TRK %i is %i bytes: %i kept, its gaps cut short", tr, got, (left < tlen) ? left : tlen);
		}
		flpPutTrack(flp, tr, trk, tlen);
		memset(mark + tlen, 0, HFE_LONG - tlen);
		hfe_mark_fields(&flp->data[tr], mark, tlen);
		if (ok && c.anyrnd) {
			// random cells: reads made up of it, where they differ a weak run
			unsigned char* rd = (unsigned char*)malloc((size_t)HFE_LONG * HFE_WEAK_READS);
			ok = (rd != NULL);
			if (rd) {
				memcpy(rd, trk, tlen);
				for (int k = 1; k < HFE_WEAK_READS; k++) {
					unsigned char* p = rd + k * tlen;
					memset(trk, 0x4e, HFE_LONG);
					int g = hfe_mfm_decode(&c, trk, NULL, HFE_LONG, 0x9e3779b9u * (unsigned)(tr * HFE_WEAK_READS + k + 1));
					if (fit) hfe_squeeze(trk, keep, g, HFE_LONG);
					memcpy(p, trk, tlen);
				}
				int i = 0;
				while (i < tlen) {
					int same = 1;
					for (int k = 1; (k < HFE_WEAK_READS) && same; k++)
						same = (rd[k * tlen + i] == rd[i]);
					if (same) {
						i++;
						continue;
					}
					int st = i;
					int end = i + 1;		// past the last byte that varies
					for (int j = i + 1; (j < tlen) && (j < end + HFE_WEAK_JOIN); j++) {
						for (int k = 1; k < HFE_WEAK_READS; k++) {
							if (rd[k * tlen + j] != rd[j]) {
								end = j + 1;
								break;
							}
						}
					}
					int len = end - st;
					unsigned char* w = (unsigned char*)malloc((size_t)len * HFE_WEAK_READS);
					if (w) {
						for (int k = 0; k < HFE_WEAK_READS; k++)
							memcpy(w + k * len, rd + k * tlen + st, len);
						flp_add_weak(flp, tr, st, len, HFE_WEAK_READS, w, 1);
						free(w);
					} else {
						ok = 0;
					}
					i = end;
				}
				free(rd);
			}
		}
	}
	flp_keep_raw(flp, tr, src, n, FLP_RAW_HFE1 + ver - 1);
	if ((n > 0) && !flp->data[tr].raw) ok = 0;
	hfe_cells_free(&c);
	free(trk);
	free(mark);
	free(keep);
	return ok;
}

// 1-3, the version of an HFE header; 0 none
static int hfe_version(const unsigned char* h) {
	if (!memcmp(h, "HXCPICFE", 8)) {
		if (h[8] == 0) return 1;
		if (h[8] == 1) return 2;	// v2 opcodes are not read: FlashFloppy reads it as v1
	} else if (!memcmp(h, "HXCHFEV3", 8)) {
		if (h[8] == 0) return 3;
	}
	return 0;
}

// A side's bytes, gathered from the 256-byte halves of the track's blocks: as
// many as the file has, at most n
static int hfe_side(const unsigned char* buf, long len, long toff, int side, unsigned char* dst, int n) {
	int i;
	for (i = 0; i < n; i++) {
		long at = toff + (long)(i >> 8) * 0x200 + side * 0x100 + (i & 0xff);
		if (at >= len) break;
		dst[i] = buf[at];
	}
	return i;
}

int hfe_read(Floppy* flp, const char* name) {
	return disk_read_by(hfe_read_from, flp, name);
}

int hfe_read_from(Floppy* flp, FILE* file, const char* name) {
	long len = 0;
	const xFileStamp was = x_stamp_of(file);
	unsigned char* buf = file_load_from(file, 0x200, HFE_MAX_FILE, &len);
	if (!buf) return ERR_CANT_OPEN;
	int ver = hfe_version(buf);
	int ntrk = buf[9];
	int nsid = buf[10];
	int enc = buf[11];
	if (!ver || !ntrk || (nsid < 1) || (nsid > 2) || !hfe_le16(buf + 12)) {
		free(buf);
		return ERR_HFE_SIGN;
	}
	int dstep = (buf[0x15] == 0x00);		// image cylinder n is the drive's 2n and 2n+1
	long lut = (long)hfe_le16(buf + 0x12) * 0x200;
	int protect = (buf[0x14] == 0x00);
	diskClear(flp);
	unsigned char* side = (unsigned char*)malloc(0x8000);
	int cyls = 0;
	int all = (lut + ntrk * 4 <= len);	// nothing of the file left out
	int ok = (side != NULL);
	for (int i = 0; ok && (i < ntrk) && (lut + i * 4 + 4 <= len); i++) {
		long toff = (long)hfe_le16(buf + lut + i * 4) * 0x200;
		int n = hfe_le16(buf + lut + i * 4 + 2) / 2;		// a side: half, exactly
		for (int s = 0; s < nsid; s++) {
			int e = enc;
			if ((i == 0) && (buf[0x16 + s * 2] == 0x00))	// track 0's own encoding
				e = buf[0x17 + s * 2];
			int got = hfe_side(buf, len, toff, s, side, n);
			if (got < n) {
				xlog(XLG_FILE, XLL_WARN, "HFE: cylinder %i cut short", i);
				all = 0;
			}
			for (int d = 0; d < (dstep ? 2 : 1); d++) {
				int cyl = dstep ? (i * 2 + d) : i;
				if (cyl > 127) {
					all = 0;
					continue;
				}
				if (!hfe_put_side(flp, (cyl << 1) | s, side, got, ver, (e == HFE_ENC_FM) || (e == HFE_ENC_EMUFM), &all))
					ok = 0;
				if (cyl + 1 > cyls) cyls = cyl + 1;
			}
		}
	}
	free(side);
	if (!ok) {
		// no memory: no half-read disk (saved back, its empty tracks would go in)
		diskClear(flp);
		free(buf);
		return ERR_CANT_OPEN;
	}
	flp->cyls = cyls;
	flp_insert(flp, name);
	flp->hfe = ver;
	memcpy(flp->hfeHead, buf, sizeof(flp->hfeHead));
	if ((hfe_le16(buf + 12) > HFE_RATE_MID) != (flp->trklen > TRKLEN_DD)) {
		xlog(XLG_FILE, XLL_WARN, "HFE: %i kbit/s on a drive of the other density", hfe_le16(buf + 12));
		all = 0;
	}
	if (all) flp->file = was;
	free(buf);
	flp->protect = protect;
	return ERR_OK;
}

int loadHFE(Computer* comp, const char* name, int drv) {
	return hfe_read(comp->dif->flp[drv & 3], name);
}

// The size code of track 0's sectors, as the IDs on side 0 say most often: 1 a
// TR-DOS disk, 2 a +3 one. -1: not an HFE, or no IDs there.
int hfe_sector_size(const char* name) {
	long len = 0;
	unsigned char* buf = file_load(name, 0x200, HFE_MAX_FILE, &len);
	if (!buf) return -1;
	int res = -1;
	int ver = hfe_version(buf);
	long lut = (long)hfe_le16(buf + 0x12) * 0x200;
	if (ver && (lut + 4 <= len)) {
		long toff = (long)hfe_le16(buf + lut) * 0x200;
		int n = hfe_le16(buf + lut + 2) / 2;
		unsigned char* side = (unsigned char*)malloc(n + 1);
		unsigned char* trk = (unsigned char*)malloc(HFE_LONG);
		hfeCells c;
		memset(&c, 0, sizeof(c));
		if (side && trk && hfe_cells(&c, side, hfe_side(buf, len, toff, 0, side, n), ver == 3)) {
			int got = hfe_mfm_decode(&c, trk, NULL, HFE_LONG, 0);
			int cnt[4] = {0, 0, 0, 0};
			for (int i = 0; i + 8 <= got; i++) {
				if (dsk_is_mark(trk + i, 1)) cnt[trk[i + 7] & 3]++;
			}
			for (int k = 0; k < 4; k++) {
				if (cnt[k] && ((res < 0) || (cnt[k] > cnt[res]))) res = k;
			}
		}
		hfe_cells_free(&c);
		free(trk);
		free(side);
	}
	free(buf);
	return res;
}

// --- writing ---

static int hfe_has_weak(Floppy* flp, int cyls) {
	for (int i = 0; i < cyls * 2; i++) {
		if (flp->data[i].nweak) return 1;
	}
	return 0;
}

// a byte of a weak run whose reads differ
static int hfe_byte_weak(flpTrack* t, int pos) {
	for (int i = 0; i < t->nweak; i++) {
		flpWeak* w = &t->weak[i];
		int off = pos - w->pos;
		if ((off < 0) || (off >= w->len)) continue;
		for (int k = 1; k < w->copies; k++) {
			if (w->data[k * w->len + off] != w->data[off]) return 1;
		}
	}
	return 0;
}

// An A1 written as a mark, its clock missing: one the fields say starts a mark,
// in a run of them or right before the mark's byte - a lone A1 of data out in a
// gap is a byte like any other
static int hfe_a1_mark(const unsigned char* b, const unsigned char* f, int i, int n) {
	if ((b[i] != 0xa1) || ((f[i] != 0x80) && (f[i] != 0x0f))) return 0;
	unsigned char prev = b[(i + n - 1) % n];
	unsigned char next = b[(i + 1) % n];
	if ((prev == 0xa1) || (next == 0xa1)) return 1;
	return (next == 0xfe) || ((next & 0xfc) == 0xf8);
}

// a C2 of the index mark: C2 C2 C2 FC, in a gap
static int hfe_c2_mark(const unsigned char* b, const unsigned char* f, int i, int n) {
	if ((b[i] != 0xc2) || (f[i] & 0x0f)) return 0;
	for (int k = 1; (k <= 3) && (i + k < n); k++) {
		if (b[i + k] == 0xfc) return 1;
		if (b[i + k] != 0xc2) return 0;
	}
	return 0;
}

static void hfe_word(unsigned char* dst, int at, unsigned w) {
	// 16 cells, the first the word's top bit, LSb first in the file
	for (int k = 0; k < 16; k++) {
		if ((w >> (15 - k)) & 1) dst[(at + k) >> 3] |= (1 << ((at + k) & 7));
	}
}

// A track's first n bytes as MFM cells, 2n bytes: an A1 that is a mark with its
// clock missing, the index mark's C2s too; v3: the bytes of a weak run that read
// differently become random cells (two RAND opcodes a byte)
static void hfe_mfm_encode(Floppy* flp, int tr, unsigned char* dst, int n, int v3) {
	flpTrack* t = &flp->data[tr];
	unsigned char* b = t->byte;
	unsigned char* f = t->field;
	memset(dst, 0, n * 2);
	int prev = b[n - 1] & 1;		// a track is a circle: its last bit is before its first
	for (int i = 0; i < n; i++) {
		if (v3 && t->nweak && hfe_byte_weak(t, i)) {
			dst[i * 2] = HFE3_RAND;
			dst[i * 2 + 1] = HFE3_RAND;
			prev = b[i] & 1;
			continue;
		}
		unsigned w;
		if (hfe_a1_mark(b, f, i, n)) {
			w = HFE_SYNC_A1;
		} else if (hfe_c2_mark(b, f, i, n)) {
			w = HFE_SYNC_C2;
		} else {
			w = 0;
			int p = prev;
			for (int k = 7; k >= 0; k--) {
				int d = (b[i] >> k) & 1;
				w = (w << 2) | ((!p && !d) ? 2 : 0) | d;
				p = d;
			}
		}
		hfe_word(dst, i * 16, w);
		prev = b[i] & 1;
	}
}

// the block's tail past a side's cells, as HxC fills it: v3 NOPs, else its
// last two bytes again
static void hfe_pad(unsigned char* s, int len, int size, int v3) {
	for (int i = len; i < size; i++)
		s[i] = v3 ? HFE3_NOP : (len >= 2) ? s[len - 2 + ((i - len) & 1)] : 0x55;
}

// a track that goes back as the file's cells: read in from it, not written on
static int hfe_kept(const flpTrack* t, int keep, int ver) {
	return keep && t->raw && (t->rawfmt == FLP_RAW_HFE1 + ver - 1);
}

static int hfe_enc_fm(int e) {
	return (e == HFE_ENC_FM) || (e == HFE_ENC_EMUFM);
}

// The disk as an HFE file in memory: the version it was read from, v3 when it has
// weak sectors, v1 when it came from another image. NULL if there is no room; free() it.
unsigned char* hfe_build(Floppy* flp, size_t* len) {
	// an HFE's own count, and any cylinder past it that something was written on
	// (read in, they were blank)
	int cyls = flp_save_cyls(flp);
	if (flp->hfe && flp->cyls) {
		cyls = flp->cyls;
		for (int tr = 255; tr >= cyls * 2; tr--) {
			if (!flp_track_blank(flp, tr)) {
				cyls = (tr >> 1) + 1;
				break;
			}
		}
	}
	if (cyls > 128) cyls = 128;
	int hd = (flp->trklen > TRKLEN_DD);
	// an HFE's cells and header go back as they came, at its density; at the
	// other one every track is written anew from its bytes
	int keep = flp->hfe && ((hfe_le16(flp->hfeHead + 12) > HFE_RATE_MID) == hd);
	int sides = flp->hfe ? 2 : flp_save_sides(flp);
	if (flp->hfe) {
		// an HFE's own sides; one more if something was written on side 1
		sides = flp->hfeHead[10];
		for (int i = 0; (sides < 2) && (i < cyls); i++) {
			flpTrack* t = &flp->data[(i << 1) | 1];
			if (t->raw && (t->rawfmt >= FLP_RAW_HFE1)) continue;	// as read in
			if (!flp_track_blank(flp, (i << 1) | 1)) sides = 2;
		}
	}
	int ver = flp->hfe ? flp->hfe : 1;
	if (hfe_has_weak(flp, cyls)) ver = 3;
	int elen = (flp->trklen > HFE_MAX_BYTES) ? HFE_MAX_BYTES : flp->trklen;	// an HD buffer is longer than a track
	int lutblk = (cyls * 4 + 0x1ff) / 0x200;
	// a side: its raw cells, or the encoding of trklen bytes
	unsigned char* cells[2] = {NULL, NULL};
	int clen[2];
	int toff[256];
	int tsize[256];
	size_t total = 0x200 * (1 + lutblk);
	int made = 0;		// sides made anew: MFM
	for (int i = 0; i < cyls; i++) {
		int most = 0;
		for (int s = 0; s < sides; s++) {
			flpTrack* t = &flp->data[(i << 1) | s];
			int kept = hfe_kept(t, keep, ver);
			int n = kept ? t->rawlen : elen * 2;
			if (!kept) made = 1;
			if (n > most) most = n;
		}
		toff[i] = (int)(total / 0x200);
		tsize[i] = most * 2;
		total += (size_t)((most + 0xff) / 0x100) * 0x200;
	}
	unsigned char* img = (unsigned char*)malloc(total);
	cells[0] = (unsigned char*)malloc(0x10000);
	cells[1] = (unsigned char*)malloc(0x10000);
	if (!img || !cells[0] || !cells[1]) {
		free(img);
		free(cells[0]);
		free(cells[1]);
		return NULL;
	}
	memset(img, 0xff, total);
	memcpy(img, (ver == 3) ? "HXCHFEV3" : "HXCPICFE", 8);
	img[0x08] = (ver == 2) ? 1 : 0;
	img[0x09] = cyls;
	img[0x0a] = sides;
	img[0x0b] = 0x00;			// ISO/IBM MFM
	img[0x0c] = hd ? 500 & 0xff : 250;	// kbit/s
	img[0x0d] = hd ? 500 >> 8 : 0;
	img[0x0e] = 300 & 0xff;			// RPM
	img[0x0f] = 300 >> 8;
	img[0x10] = hd ? 0x01 : 0x07;		// IBM PC HD, generic Shugart DD
	img[0x12] = 1;				// the track list at block 1
	img[0x13] = 0;
	img[0x14] = flp->protect ? 0x00 : 0xff;
	if (keep) {
		memcpy(img + 0x0b, flp->hfeHead + 0x0b, 7);		// encoding, rate, RPM, interface, 0x11
		memcpy(img + 0x16, flp->hfeHead + 0x16, 4);		// track 0's own encodings
		// a side made anew is MFM: under an FM encoding it would read back blank.
		// The file's FM becomes MFM then, and a side of track 0 keeps what it is.
		if (made && hfe_enc_fm(img[0x0b])) img[0x0b] = 0x00;
		for (int s = 0; s < sides; s++) {
			unsigned char* a = img + 0x16 + s * 2;		// 0x00: its own encoding, a[1]
			int was = (a[0] == 0x00) ? a[1] : flp->hfeHead[0x0b];
			int want = hfe_kept(&flp->data[s], keep, ver) ? was : 0x00;
			if (hfe_enc_fm((a[0] == 0x00) ? a[1] : img[0x0b]) == hfe_enc_fm(want)) continue;
			int own = (hfe_enc_fm(want) != hfe_enc_fm(img[0x0b]));
			a[0] = own ? 0x00 : 0xff;
			a[1] = own ? want : 0xff;
		}
	}
	for (int i = 0; i < cyls; i++) {
		img[0x200 + i * 4] = toff[i] & 0xff;
		img[0x200 + i * 4 + 1] = (toff[i] >> 8) & 0xff;
		img[0x200 + i * 4 + 2] = tsize[i] & 0xff;
		img[0x200 + i * 4 + 3] = (tsize[i] >> 8) & 0xff;
		int size = ((tsize[i] / 2) + 0xff) & ~0xff;		// a side, in whole halves of blocks
		for (int s = 0; s < 2; s++) {
			int tr = (i << 1) | s;
			flpTrack* t = &flp->data[tr];
			if (s >= sides) {
				clen[s] = 0;
			} else if (hfe_kept(t, keep, ver)) {
				memcpy(cells[s], t->raw, t->rawlen);
				clen[s] = t->rawlen;
			} else {
				hfe_mfm_encode(flp, tr, cells[s], elen, ver == 3);
				clen[s] = elen * 2;
			}
			hfe_pad(cells[s], clen[s], size, ver == 3);
			for (int k = 0; k < size; k++)
				img[(size_t)toff[i] * 0x200 + (k >> 8) * 0x200 + s * 0x100 + (k & 0xff)] = cells[s][k];
		}
	}
	free(cells[0]);
	free(cells[1]);
	*len = total;
	return img;
}

int saveHFE(Computer* comp, const char* name, int drv) {
	Floppy* flp = comp->dif->flp[drv & 3];
	size_t len = 0;
	unsigned char* img = hfe_build(flp, &len);
	if (!img) return ERR_CANT_OPEN;
	return disk_save_img(flp, name, img, len);
}
