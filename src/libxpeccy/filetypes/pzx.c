#include <stdlib.h>
#include "../xlog.h"
#include "filetypes.h"

// PZX 1.0 (Patrik Rak): levels go in as the file gives them, never normalized as in TZX

#define PZX_SIG_MAX	(1 << 30)	// longest signal: the tape counts what is left of one in an int

typedef struct {
	Tape* tape;
	TapeBlock* blk;		// the tape's tmpBlock: what is pending
	int pulses;		// pulses pending, not just pauses leading into the next block
	int data;		// ...and a DATA among them
	long long sigs;		// signals read so far...
	long long max;		// ...up to tape_sigs_max()
} pzxRead;

static unsigned pzx_u16(const unsigned char* p) {
	return p[0] | (p[1] << 8);
}

static unsigned pzx_u32(const unsigned char* p) {
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

// the tape may take a signal more
static int pzx_room(pzxRead* rd) {
	return (rd->sigs < rd->max) && !rd->blk->full && !rd->tape->full;
}

// a pulse or a pause of len ticks at lev; a long one as several at the same level
static void pzx_signal(pzxRead* rd, unsigned len, int lev, int pause) {
	while ((len > 0) && pzx_room(rd)) {
		unsigned part = (len > PZX_SIG_MAX) ? PZX_SIG_MAX : len;
		if (pause)
			blkAddPulse(rd->blk, part, TAP_PAUSE_VOL(lev));
		else
			blkAddPulseLev(rd->blk, part, lev);
		rd->sigs++;
		len -= part;
	}
}

// a pulse at lev; one of no length only turns the level, which the caller does, but
// counts toward the cap so a DATA of zero pulses cannot spin through gigabits
static void pzx_pulse(pzxRead* rd, unsigned len, int lev) {
	if (len == 0) {
		rd->sigs++;
		return;
	}
	pzx_signal(rd, len, lev, 0);
	rd->pulses = 1;
}

// pending pulses become a block; pauses alone wait to lead into the next one
static void pzx_close(pzxRead* rd) {
	TapeBlock* blk = rd->blk;
	if (!rd->pulses) {
		rd->data = 0;
		return;
	}
	if (!blk->hasBytes)
		rd->tape->isData = 0;
	tap_take_block(rd->tape, blk);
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
	tap_set_text(tape, buf);		// an empty one clears the label
	tape->blkUtf8 = 1;
}

// PULS: {[#8000+count:2] duration:2 [low:2]}, low at the start
static void pzx_puls(pzxRead* rd, const unsigned char* p, unsigned n) {
	if (rd->data) pzx_close(rd);		// pulses after a DATA start a block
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
		while ((cnt-- > 0) && pzx_room(rd)) {
			pzx_pulse(rd, len, lev);
			lev ^= 1;
		}
	}
}

// DATA: bytes (pending pulses its pilot and sync) when each bit is two equal pulses, 0 < 1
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
	if (rd->data) pzx_close(rd);		// one DATA to a block
	const unsigned char* s0 = p + 8;
	const unsigned char* s1 = s0 + 2 * p0;
	const unsigned char* dat = p + head;
	TapeBlock* blk = rd->blk;
	int start = blk->sigCount;
	unsigned z = (p0 == 2) ? pzx_u16(s0) : 0;
	unsigned o = (p1 == 2) ? pzx_u16(s1) : 0;
	if (z && (z < o) && (z == pzx_u16(s0 + 2)) && (o == pzx_u16(s1 + 2)) && bits && !(bits & 7)) {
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
	for (long long b = 0; (b < bits) && pzx_room(rd); b++) {
		int one = (dat[b >> 3] >> (7 - (b & 7))) & 1;
		const unsigned char* seq = one ? s1 : s0;
		int np = one ? p1 : p0;
		for (int k = 0; k < np; k++) {
			pzx_pulse(rd, pzx_u16(seq + 2 * k), lev);
			lev ^= 1;
		}
	}
	pzx_pulse(rd, tail, lev);
	if (blk->sigCount > start) rd->data = 1;	// a DATA of no pulses leaves the pilot before it open
}

// PAUS: <length:4, top bit the level>; ends the block of the pulses before it
static void pzx_paus(pzxRead* rd, const unsigned char* p, unsigned n) {
	if (n < 4) return;
	unsigned v = pzx_u32(p);
	unsigned len = v & 0x7fffffff;
	if (len == 0) return;
	pzx_signal(rd, len, (v >> 31) & 1, 1);
	pzx_close(rd);
}

// STOP: <flags:2>, 1 on a 48K only, anything else always. It marks the block after it.
static void pzx_stop(pzxRead* rd, const unsigned char* p, unsigned n) {
	pzx_close(rd);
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
	long fsize = (long)fgetSize(file);	// -1: no size (over 2 GB, a pipe)
	if (fsize == 0) {
		fclose(file);
		return ERR_PZX_SIGN;		// empty: no PZXT
	}
	unsigned char* buf = (fsize > 0) ? (unsigned char*)malloc(fsize) : NULL;
	if (!buf) {
		fclose(file);
		return ERR_CANT_OPEN;
	}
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
	pzxRead rd = {tape, &tape->tmpBlock, 0, 0, 0, tape_sigs_max(fsize)};
	long pos = 0;
	int at = 0;			// the file's block, PZXT left out as SpecEmu counts (tape_file_block)
	TapeNumber num;
	tape_number_start(tape, &num);
	while ((pos + 8 <= fsize) && pzx_room(&rd) && (tape->blkCount < TAPE_BLOCKS_MAX)) {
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
			pzx_close(&rd);
			pzx_text(tape, p, n);
		} else if (!memcmp(tag, "PZXT", 4)) {
			// files put one after another: each part's version checked, its title a label
			if (n < 2) continue;
			if (p[0] != 1) {
				xlog(XLG_TAPE, XLL_WARN, "pzx: a part of version %i.%i, read up to it", p[0], p[1]);
				break;
			}
			pzx_close(&rd);
			pzx_text(tape, p + 2, n - 2);
		}
		// anything else, a custom block among them, is passed over
		tape_number_new(tape, &num, at);
		if (memcmp(tag, "PZXT", 4)) at++;
	}
	if (!pzx_room(&rd))
		xlog(XLG_TAPE, XLL_WARN, "pzx: too %s, read up to %lld pulses", (rd.sigs >= rd.max) ? "many pulses" : "big to hold", rd.sigs);
	if (tape->blkCount >= TAPE_BLOCKS_MAX)
		xlog(XLG_TAPE, XLL_WARN, "pzx: too many blocks, read up to %i", TAPE_BLOCKS_MAX);
	free(buf);
	pzx_close(&rd);		// pauses alone at the end are dropped: silence after the last block
	tape_number_new(tape, &num, at);
	tape->fileBlocks = at;
	blkClear(&tape->tmpBlock);
	tap_set_text(tape, NULL);
	tape_set_path(tape, name);
	return ERR_OK;
}

int loadPZX(Computer* comp, const char* name, int drv) {
	return pzx_read(comp->tape, name);
}
