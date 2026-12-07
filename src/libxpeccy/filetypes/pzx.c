#include <stdlib.h>
#include "../xlog.h"
#include "filetypes.h"

// PZX 1.0 (Patrik Rak): blocks of tag:4, size:4, data, little-endian. Every block
// gives the level it starts at, and the level turns after each pulse, a pulse of
// no length too - so the levels go in as the file has them, never set by the
// rules the TZX reader follows.

// longest signal: the tape counts what is left of one in an int
#define PZX_SIG_MAX	(1 << 30)

typedef struct {
	Tape* tape;
	TapeBlock* blk;		// the tape's tmpBlock: what is pending
	int pulses;		// pulses pending, not just pauses leading into the next block
	int data;		// ...and a DATA among them
} pzxRead;

static unsigned pzx_u16(const unsigned char* p) {
	return p[0] | (p[1] << 8);
}

static unsigned pzx_u32(const unsigned char* p) {
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

// a signal of len ticks at vol; a long one as several at the same level
static void pzx_signal(TapeBlock* blk, unsigned len, int vol) {
	while (len > PZX_SIG_MAX) {
		blkAddPulse(blk, PZX_SIG_MAX, vol);
		len -= PZX_SIG_MAX;
	}
	if (len > 0)
		blkAddPulse(blk, len, vol);
}

// a pulse at lev; one of no length only turns the level, which the caller does
static void pzx_pulse(pzxRead* rd, unsigned len, int lev) {
	if (len == 0) return;
	pzx_signal(rd->blk, len, lev ? 0xb0 : 0x50);
	rd->pulses = 1;
}

// What is pending becomes a block of the list. A block with pulses that is not
// bytes is one a TAP cannot hold. all: pauses alone too (the end of the file).
static void pzx_close(pzxRead* rd, int all) {
	TapeBlock* blk = rd->blk;
	if (!rd->pulses && !all) return;
	if (rd->pulses && !blk->hasBytes)
		rd->tape->isData = 0;
	tap_add_block(rd->tape, *blk);
	blkClear(blk);
	blk->plen = blk->s1len = blk->s2len = 0;
	blk->len0 = blk->len1 = blk->pdur = 0;
	rd->pulses = 0;
	rd->data = 0;
}

// A label for the blocks after it: up to the first 0, control codes as spaces, cut
// where a UTF-8 character starts so none is left half
static void pzx_text(Tape* tape, const unsigned char* p, unsigned n) {
	char buf[TAPE_TEXT_LEN];
	unsigned i = 0;
	while ((i < n) && (i < TAPE_TEXT_LEN - 1) && p[i]) {
		buf[i] = (p[i] < 0x20) ? ' ' : (char)p[i];
		i++;
	}
	if ((i < n) && p[i] && (i == TAPE_TEXT_LEN - 1)) {
		while ((i > 0) && ((p[i] & 0xc0) == 0x80))
			i--;
	}
	buf[i] = 0;
	tap_set_text(tape, i ? buf : NULL);
	tape->blkUtf8 = (i > 0);
}

// PULS: {[count:2] duration:2 [low:2]}. Low at the start. A count word over #8000
// repeats the pulse after it; a duration word of #8000 and over is the top half
// of a 31-bit one.
static void pzx_puls(pzxRead* rd, const unsigned char* p, unsigned n) {
	if (rd->data) pzx_close(rd, 0);		// pulses after a DATA start a block
	int lev = 0;
	unsigned i = 0;
	while (i + 2 <= n) {
		unsigned cnt = 1;
		unsigned len = pzx_u16(p + i);
		i += 2;
		if (len > 0x8000) {
			if (i + 2 > n) break;
			cnt = len & 0x7fff;
			len = pzx_u16(p + i);
			i += 2;
		}
		if (len >= 0x8000) {
			if (i + 2 > n) break;
			len = ((len & 0x7fff) << 16) | pzx_u16(p + i);
			i += 2;
		}
		if (len == 0) {
			lev ^= cnt & 1;		// pulses of no length: an odd count turns the level
			continue;
		}
		while (cnt-- > 0) {
			pzx_pulse(rd, len, lev);
			lev ^= 1;
		}
	}
}

// DATA: <bits:4, top bit the level>,<tail:2>,<p0:1>,<p1:1>,{s0:2*p0},{s1:2*p1},{data}.
// Each bit, most significant first, is the pulses of s0 or s1; then the tail. As a
// TZX #14 is, it is a data block when every bit is two equal pulses, a 0 shorter
// than a 1, in whole bytes (the spec's own test): the pulses pending are its pilot
// and sync.
static void pzx_data(pzxRead* rd, const unsigned char* p, unsigned n) {
	if (n < 8) return;			// shorter than its header: skipped
	unsigned cnt = pzx_u32(p);
	int lev = (cnt >> 31) & 1;
	long long bits = cnt & 0x7fffffff;
	unsigned tail = pzx_u16(p + 4);
	int p0 = p[6];
	int p1 = p[7];
	unsigned head = 8 + 2 * (p0 + p1);
	if (head > n) return;
	if (bits > (long long)(n - head) * 8) bits = (long long)(n - head) * 8;	// what the block holds
	if (rd->data) pzx_close(rd, 0);		// one DATA to a block
	const unsigned char* s0 = p + 8;
	const unsigned char* s1 = s0 + 2 * p0;
	const unsigned char* dat = p + head;
	TapeBlock* blk = rd->blk;
	unsigned z = (p0 == 2) ? pzx_u16(s0) : 0;
	unsigned o = (p1 == 2) ? pzx_u16(s1) : 0;
	if (z && (z == pzx_u16(s0 + 2)) && (o == pzx_u16(s1 + 2)) && (z < o) && bits && !(bits & 7)) {
		int pre = blk->sigCount;
		int first = 0;
		while ((first < pre) && TAP_VOL_PAUSE(blk->data[first].vol)) first++;
		int np = pre - first;
		blk->plen = (np > 2) ? blk->data[first].size : 0;
		blk->s1len = (np > 1) ? blk->data[pre - 2].size : 0;
		blk->s2len = (np > 0) ? blk->data[pre - 1].size : 0;
		blk->len0 = z;
		blk->len1 = o;
		blk->pdur = 0;
		blk->dataPos = pre;
		blk->hasBytes = 1;
		blk->isHeader = !(dat[0] & 0x80);	// as tapDataToBlock has it
	}
	for (long long b = 0; b < bits; b++) {
		int one = (dat[b >> 3] >> (7 - (b & 7))) & 1;
		const unsigned char* seq = one ? s1 : s0;
		int np = one ? p1 : p0;
		for (int k = 0; k < np; k++) {
			pzx_pulse(rd, pzx_u16(seq + 2 * k), lev);
			lev ^= 1;
		}
	}
	pzx_pulse(rd, tail, lev);
	rd->data = 1;
}

// PAUS: <length:4, top bit the level>. After pulses it ends their block; alone it
// leads into the next one.
static void pzx_paus(pzxRead* rd, const unsigned char* p, unsigned n) {
	if (n < 4) return;
	unsigned v = pzx_u32(p);
	unsigned len = v & 0x7fffffff;
	if (len == 0) return;
	pzx_signal(rd->blk, len, TAP_PAUSE_VOL((v >> 31) & 1));
	pzx_close(rd, 0);
}

// STOP: <flags:2>, 1 on a 48K only, anything else always. It marks the block after it.
static void pzx_stop(pzxRead* rd, const unsigned char* p, unsigned n) {
	pzx_close(rd, 0);
	if ((n >= 2) && (pzx_u16(p) == 1)) {
		rd->blk->stop48 = 1;
	} else {
		rd->blk->breakPoint = 1;
		rd->blk->stopMark = 1;
	}
}

int pzx_read(Tape* tape, const char* name) {
	FILE* file = fopen(name, "rb");
	if (!file) return ERR_CANT_OPEN;
	long fsize = (long)fgetSize(file);
	unsigned char* buf = (unsigned char*)malloc(fsize > 0 ? fsize : 1);
	fsize = (long)fread(buf, 1, fsize, file);
	fclose(file);
	if ((fsize < 10) || memcmp(buf, "PZXT", 4) || (pzx_u32(buf + 4) < 2)) {
		free(buf);
		return ERR_PZX_SIGN;
	}
	if (buf[8] != 1) {
		free(buf);
		return ERR_PZX_VERSION;
	}

	tapEject(tape);
	tape->isData = 1;
	pzxRead rd = {tape, &tape->tmpBlock, 0, 0};
	long pos = 0;
	while (pos + 8 <= fsize) {
		const unsigned char* tag = buf + pos;
		unsigned long long size = pzx_u32(buf + pos + 4);
		pos += 8;
		if (size > (unsigned long long)(fsize - pos)) size = fsize - pos;	// past the end: what there is
		const unsigned char* p = buf + pos;
		unsigned n = (unsigned)size;
		pos += (long)size;
		if (!memcmp(tag, "PULS", 4)) {
			pzx_puls(&rd, p, n);
		} else if (!memcmp(tag, "DATA", 4)) {
			pzx_data(&rd, p, n);
		} else if (!memcmp(tag, "PAUS", 4)) {
			pzx_paus(&rd, p, n);
		} else if (!memcmp(tag, "STOP", 4)) {
			pzx_stop(&rd, p, n);
		} else if (!memcmp(tag, "BRWS", 4)) {
			pzx_close(&rd, 0);
			pzx_text(tape, p, n);
		} else if (!memcmp(tag, "PZXT", 4)) {
			// files put one after another: each part is checked, and its title
			// labels its blocks
			if (n < 2) continue;
			if (p[0] != 1) {
				xlog(XLG_TAPE, XLL_WARN, "pzx: a part of version %i.%i, read up to it", p[0], p[1]);
				break;
			}
			pzx_close(&rd, 0);
			pzx_text(tape, p + 2, n - 2);
		}
		// anything else, a custom block among them, is passed over
	}
	free(buf);
	pzx_close(&rd, 1);
	blkClear(&tape->tmpBlock);
	tap_set_text(tape, NULL);
	tape_set_path(tape, name);
	return ERR_OK;
}

int loadPZX(Computer* comp, const char* name, int drv) {
	return pzx_read(comp->tape, name);
}
