#include <stdlib.h>
#include "filetypes.h"

#include <zlib.h>

#pragma pack (push, 1)

typedef struct {
	char sign[7];
	char eot;
	char major;
	char minor;
} tzxHead;

#pragma pack (pop)

typedef struct {
	unsigned char id;
	void(*callback)(FILE*, Tape*);
} tzxBCall;

// the levels of signals from..to turned over, a pause's with its pulse's
static void tzxFlip(TapeBlock* blk, int from, int to) {
	for (int i = from; i < to; i++)
		blk->data[i].vol ^= TAP_VOL_PAUSE(blk->data[i].vol) ? 0xff : 0xe0;
}

// a high pause right after a pulse and longer than 1 ms: it falls low after that ms
static int tzxSplits(TapeSignal s, int afterPulse) {
	return TAP_VOL_PAUSE(s.vol) && afterPulse && TAP_VOL_LEV(s.vol) && (s.size > TAPE_MS_TICKS);
}

// A pause is low, after the 1 ms edge that ends the pulse before it (TZX 1.20).
static void tzxAddSettled(Tape* tape, TapeBlock* blk, int prevPulse) {
	int ms1 = TAPE_MS_TICKS;
	int n = blk->sigCount;
	int split = 0;
	int pp = prevPulse;
	for (int i = 0; i < n; i++) {
		TapeSignal* s = &blk->data[i];
		if (tzxSplits(*s, pp))
			split++;
		else if (TAP_VOL_PAUSE(s->vol) && !pp)
			s->vol = TAP_PAUSE_VOL(0);
		pp = !TAP_VOL_PAUSE(s->vol);
	}
	if (!split) {
		tap_add_block(tape, *blk);
		return;
	}
	TapeBlock tmp = *blk;
	tmp.data = malloc((n + split) * sizeof(TapeSignal));
	int k = 0;
	pp = prevPulse;
	for (int i = 0; i < n; i++) {
		TapeSignal s = blk->data[i];
		if (tzxSplits(s, pp)) {
			tmp.data[k].size = ms1;
			tmp.data[k++].vol = TAP_PAUSE_VOL(1);
			s.size -= ms1;
			s.vol = TAP_PAUSE_VOL(0);
			if ((blk->dataPos >= 0) && (i < blk->dataPos))
				tmp.dataPos++;
		}
		pp = !TAP_VOL_PAUSE(s.vol);
		tmp.data[k++] = s;
	}
	tmp.sigCount = k;
	tap_add_block(tape, tmp);
	free(tmp.data);
}

// Levels as TZX 1.20 has them: low at the start and after a pause, else opposite to
// the pulse before; a pause opens with the edge that ends its pulse. Runs at the
// wrong level are turned over; #15/#18/#19 keep their own and only get that edge.
static void tzxAddBlock(Tape* tape) {
	TapeBlock* blk = &tape->tmpBlock;
	int n = blk->sigCount;
	int afterPause = 1;			// how the tape stands before this block
	int lev = 0;
	if ((tape->blkCount > 0) && (tape->blkData[tape->blkCount - 1].sigCount > 0)) {
		TapeBlock* prv = &tape->blkData[tape->blkCount - 1];
		int pv = prv->data[prv->sigCount - 1].vol;
		afterPause = TAP_VOL_PAUSE(pv);
		lev = TAP_VOL_LEV(pv);
	}
	int prevPulse = !afterPause;
	int forced = blk->levSet;		// a #2B: its level, whatever went before
	if (blk->ownLev) {
		if ((n > 0) && !TAP_VOL_PAUSE(blk->data[0].vol)
				&& (forced ? (TAP_VOL_LEV(blk->data[0].vol) != blk->levAt) : (!afterPause && (TAP_VOL_LEV(blk->data[0].vol) == lev))))
			tzxFlip(blk, 0, n);
	} else {
		int i = 0;
		while (i < n) {
			if (TAP_VOL_PAUSE(blk->data[i].vol)) {
				// a pause ahead of any pulse: low after a pause, else the edge
				// that ends the pulse before
				int pl = afterPause ? 0 : !lev;
				blk->data[i].vol = TAP_PAUSE_VOL(pl);
				afterPause = 1;
				lev = pl;
				i++;
				continue;
			}
			int s = i;
			while ((i < n) && !TAP_VOL_PAUSE(blk->data[i].vol)) i++;
			int e = i;
			while ((i < n) && TAP_VOL_PAUSE(blk->data[i].vol)) i++;
			int want = forced ? blk->levAt : afterPause ? 0 : !lev;
			forced = 0;
			if (TAP_VOL_LEV(blk->data[s].vol) != want)
				tzxFlip(blk, s, i);
			lev = TAP_VOL_LEV(blk->data[i - 1].vol);
			afterPause = (i > e);
		}
	}
	tzxAddSettled(tape, blk, prevPulse);
}

// A data block goes after whatever #12/#13 pulses are pending: they are its own
// pilot and sync (a #11 with no pilot relies on that), so they are kept, not replaced.
static void tzxTakeData(Tape* tape, TapeBlock blk) {
	TapeBlock* tmp = &tape->tmpBlock;
	int pre = tmp->sigCount;
	int i;
	if (pre == 0) {
		blk.breakPoint = tmp->breakPoint;	// a #20 stop before it
		blk.stopMark = tmp->stopMark;
		blk.stop48 = tmp->stop48;
		blk.levSet = tmp->levSet;
		blk.levAt = tmp->levAt;
		blkClear(tmp);
		*tmp = blk;
		return;
	}
	for (i = 0; i < blk.sigCount; i++)
		blkAddPulse(tmp, blk.data[i].size, -1);
	tmp->plen = blk.plen;
	tmp->s1len = blk.s1len;
	tmp->s2len = blk.s2len;
	tmp->len0 = blk.len0;
	tmp->len1 = blk.len1;
	tmp->pdur = blk.pdur;
	tmp->hasBytes = blk.hasBytes;
	tmp->isHeader = blk.isHeader;
	tmp->dataPos = pre + blk.dataPos;
	tmp->data14 = 0;		// a pending #14 is this block's lead-in now
	blkClear(&blk);
}

// what is pending becomes a block of its own, closed by a pause of ms. A run of
// #12/#13/#14 whose one #14 ends it in whole bytes is a data block, as a #11 is:
// the pulses before the #14 are its pilot and sync
static void tzxCloseBlock(Tape* tape, int ms) {
	TapeBlock* blk = &tape->tmpBlock;
	if (blk->data14) {
		blk->hasBytes = 1;
		blk->isHeader = !(tapGetBlockByte(blk, 0) & 0x80);	// as tapDataToBlock has it
	}
	blkAddPause(blk, ms * TAPE_MS_TICKS);
	tzxAddBlock(tape);
	blkClear(blk);
}

// pulses are pending, not just a pause that leads into the next block
static int tzxRunPending(Tape* tape) {
	TapeBlock* blk = &tape->tmpBlock;
	for (int i = blk->sigCount - 1; i >= 0; i--)
		if (!TAP_VOL_PAUSE(blk->data[i].vol)) return 1;
	return 0;
}

// A pause, a stop or a block of another kind ends a run of #12/#13/#14 pulses:
// it is a block of its own and not the start of the next one.
static int tzxCloseRun(Tape* tape, int ms) {
	if (!tzxRunPending(tape)) return 0;
	tzxCloseBlock(tape, ms);
	return 1;
}

// #15, #18 and #19 carry levels of their own; a run with a #14 in it ends before them
static void tzxOwnLevels(Tape* tape) {
	if (tape->tmpBlock.pend14) tzxCloseRun(tape, 0);
	tape->tmpBlock.ownLev = 1;
}

// #10: <pause:2>,<datalen:2>,{data}
void tzxBlock10(FILE* file, Tape* tape) {
	int pausems = fgetw(file);
	int len = fgetw(file);
	char buf[0x10000];
	len = (int)fread(buf, 1, len, file);		// a file cut short: what there is
	tzxTakeData(tape, tapDataToBlock(buf, len, NULL));
	tzxCloseBlock(tape, pausems);
}

// #11: <pilot:2>,<sync1:2>,<sync2:2>,<bit0:2>,<bit1:2>,<pilotcnt:2>,<usedbits:1>,<pause:2>,<datalen:3>,{data}
void tzxBlock11(FILE* file, Tape* tape) {
	int altLens[7];
	altLens[0] = fgetw(file);	// pilot
	altLens[1] = fgetw(file);	// sync1
	altLens[2] = fgetw(file);	// sync2
	altLens[3] = fgetw(file);	// 0
	altLens[4] = fgetw(file);	// 1
	altLens[6] = fgetw(file);			// pilot pulses
	int bits = fgetc(file);				// used bits in last byte
	int pausems = fgetw(file);
	int len = fgett(file);		// freadLen(file, 3);
	char* buf = (char*)malloc(len > 0 ? len : 1);
	// all but the last byte, which may be part used; none at all in an empty block
	int got = (len > 1) ? (int)fread(buf, 1, len - 1, file) : 0;
	tzxTakeData(tape, tapDataToBlock(buf, got, altLens));
	int data = (got == len - 1) ? fgetc(file) : EOF;		// last byte
	if (data == EOF) bits = 0;
	if (bits > 8) bits = 8;
	if (bits != 8) tape->isData = 0;
	while (bits > 0) {
		blkAddWave(&tape->tmpBlock, (data & 0x80) ? altLens[4] : altLens[3]);
		bits--;
		data <<= 1;
	}
	tzxCloseBlock(tape, pausems);
	free(buf);
}

// #12: <pulselen:2>,<count:2>
void tzxBlock12(FILE* file, Tape* tape) {
	int len = fgetw(file);		// Length of one pulse in T-states
	int count = fgetw(file);		// Number of pulses
	while (count > 0) {
		blkAddPulse(&tape->tmpBlock, len, -1);
		count--;
	}
	tape->tmpBlock.data14 = 0;
	tape->isData = 0;
}

// #13: <count:1>,{len:2*count}		pulse seq
void tzxBlock13(FILE* file, Tape* tape) {
	int len;
	int count = fgetc(file);
	while (count > 0) {
		len = fgetw(file);
		blkAddPulse(&tape->tmpBlock, len, -1);
		count--;
	}
	tape->tmpBlock.data14 = 0;
	tape->isData = 0;
}

// #14: <bit0:2>,<bit1:2>,<usedbits:1>,<pause:2>,<len:3>,{data:len}
void tzxBlock14(FILE* file, Tape* tape) {
	int bit0 = fgetw(file);
	int bit1 = fgetw(file);
	int data;
	int bits = fgetc(file);			// used bits in last byte
	int pausems = fgetw(file);
	int pause = pausems * TAPE_MS_TICKS;
	int len = fgett(file);
	TapeBlock* blk = &tape->tmpBlock;
	int pre = blk->sigCount;
	if (bits > 8) bits = 8;
	int asData = !blk->pend14 && (bits == 8);	// the only #14 in the run, whole bytes
	blk->pend14 = 1;
	// the length is the block's word, not the file's: a file cut short ends it
	data = 0;
	while ((len > 1) && (data != EOF)) {
		data = fgetc(file);
		if (data != EOF) blkAddByte(blk, data & 0xff, bit0, bit1);
		len--;
	}
	// last byte
	data = (data != EOF) ? fgetc(file) : EOF;
	if (data == EOF) bits = 0;
	while (bits > 0) {
		blkAddWave(blk, (data & 0x80) ? bit1 : bit0);
		bits--;
		data <<= 1;
	}
	// whole bytes may be a data block, as a #11 is: the pending #12/#13 are its
	// pilot and sync. Whether it is one is decided when the run closes: by
	// nothing but a pause after it.
	blk->data14 = asData;
	if (asData) {
		blk->dataPos = pre;
		blk->len0 = bit0;
		blk->len1 = bit1;
		blk->pdur = 0;
		blk->plen = (pre > 2) ? blk->data[0].size : 0;
		blk->s1len = (pre > 1) ? blk->data[pre - 2].size : 0;
		blk->s2len = (pre > 0) ? blk->data[pre - 1].size : 0;
	}
	// the pause is on the tape whatever its length; only a long one also
	// parts the blocks in the list - a short one runs into what follows
	if (pausems > 100) {		// .1 sec will be block separator
		tzxCloseBlock(tape, pausems);
	} else {
		blkAddPause(blk, pause);
	}
	tape->isData = 0;
}

// #15,<step:2>,<pause:2>,<last:1>,<len:3>,{data:len}
// direct recording: one bit per sample, 1 is the high level. A change opens the
// next pulse, so the sample it happens on is the first of that one and not the
// last of the one it closes - counting it into neither made every pulse a
// sample short, which a loader reading four samples to a bit cannot survive.
void tzxBlock15(FILE* file, Tape* tape) {
	tzxOwnLevels(tape);
	int size = fgetw(file);
	int pausems = fgetw(file);
	int pause = pausems * TAPE_MS_TICKS;
	int last = fgetc(file);
	if ((last < 1) || (last > 8)) last = 8;		// bits used in the last byte
	int len = (fgett(file) - 1) * 8 + last;		// bits
	int data = 0;
	int cnt;
	int bit;
	int lev = -1;					// level of the pulse being measured
	int memt = 0;
	for (cnt = 0; cnt < len; cnt++) {
		if ((cnt & 7) == 0) {
			data = fgetc(file);
			if (data == EOF) break;		// a file cut short ends the recording
		}
		bit = (data & 0x80) ? 1 : 0;
		data <<= 1;
		if (lev < 0) {
			lev = bit;			// the level the recording opens on
		} else if (bit != lev) {
			blkAddPulseLev(&tape->tmpBlock, memt, lev);
			lev = bit;
			memt = 0;
		}
		memt += size;
	}
	if (memt > 0)
		blkAddPulseLev(&tape->tmpBlock, memt, lev);
	blkAddPause(&tape->tmpBlock, pause);
	tape->isData = 0;
}

// #18,<len:4>,<pause:2>,<rate:3>,<compression:1>,<pulses:4>,{data}
// a CSW recording: each byte is a pulse in samples, a 0 byte gives the length in
// the four after it. Compression 2 is that stream deflated. The lengths are
// summed before they are turned into ticks, so the rounding does not add up.
void tzxBlock18(FILE* file, Tape* tape) {
	tzxOwnLevels(tape);
	int len = fgeti(file);
	int pausems = fgetw(file);
	long long rate = fgett(file);
	int comp = fgetc(file);
	fgeti(file);				// pulse count, known from the data
	len -= 10;
	tape->isData = 0;
	if ((len < 1) || (rate < 1)) return;
	unsigned char* buf = (unsigned char*)malloc(len);
	len = fread(buf, 1, len, file);
	unsigned char* rle = buf;
	long rlen = len;
	if (comp == 2) {
		rle = NULL;
		rlen = 0;
		z_stream strm;
		long cap = 0;
		memset(&strm, 0, sizeof(strm));
		if (inflateInit(&strm) == Z_OK) {
			strm.next_in = buf;
			strm.avail_in = len;
			int err = Z_OK;
			while (err == Z_OK) {
				if (rlen == cap) {
					cap = cap ? cap * 2 : len * 4 + 256;
					rle = (unsigned char*)realloc(rle, cap);
				}
				strm.next_out = rle + rlen;
				strm.avail_out = cap - rlen;
				err = inflate(&strm, Z_NO_FLUSH);
				rlen = cap - strm.avail_out;
			}
			inflateEnd(&strm);
		}
	}
	long long samples = 0;
	long long ticks = 0;
	long i = 0;
	while (i < rlen) {
		long n = rle[i++];
		if (n == 0) {
			if (i + 4 > rlen) break;
			n = rle[i] | (rle[i + 1] << 8) | (rle[i + 2] << 16) | ((long)rle[i + 3] << 24);
			i += 4;
		}
		samples += n;
		long long end = samples * TAPTPS / rate;
		blkAddPulse(&tape->tmpBlock, (int)(end - ticks), -1);
		ticks = end;
	}
	if (rle != buf) free(rle);
	free(buf);
	tzxCloseBlock(tape, pausems);
}

// #19 symbols: flags, then up to max pulses in T, a 0 ending them early. The
// flags say what happens at the start: an edge (0), none (1), or the level
// forced low (2) or high (3) - no edge if it is there already.
static void tzxSymbol(Tape* tape, unsigned char* def, int npulses) {
	TapeBlock* blk = &tape->tmpBlock;
	int flag = def[0] & 3;
	int i;
	for (i = 0; i < npulses; i++) {
		int len = def[1 + i * 2] | (def[2 + i * 2] << 8);
		if (len == 0) break;
		// the signal the symbol goes on from: the last one played, which is
		// in the block before when this one has none yet
		TapeSignal* last = NULL;
		if (blk->sigCount > 0) {
			last = &blk->data[blk->sigCount - 1];
		} else if ((tape->blkCount > 0) && (tape->blkData[tape->blkCount - 1].sigCount > 0)) {
			TapeBlock* prv = &tape->blkData[tape->blkCount - 1];
			last = &prv->data[prv->sigCount - 1];
		}
		int cur = last ? TAP_VOL_LEV(last->vol) : -1;
		int keep = 0;				// no edge: the last pulse goes on
		if (i == 0) {
			if (flag == 1) keep = (cur >= 0);
			else if (flag > 1) keep = (cur == (flag & 1));
		}
		if (keep) {
			last->size += len;
		} else if ((i == 0) && (flag > 1)) {
			blkAddPulseLev(blk, len, flag & 1);
		} else {
			blkAddPulse(blk, len, -1);
		}
	}
}

// #19,<len:4>,<pause:2>,<totp:4>,<npp:1>,<asp:1>,<totd:4>,<npd:1>,<asd:1>,
// {pilot symbols},{pilot runs: symbol:1,count:2},{data symbols},{data: bits}
// generalized data: a pilot and sync as runs of symbols, then data as symbols
// of ceil(log2(asd)) bits each, most significant first
void tzxBlock19(FILE* file, Tape* tape) {
	tzxOwnLevels(tape);
	int len = fgeti(file);
	int pausems = fgetw(file);
	long totp = fgeti(file);
	int npp = fgetc(file);
	int asp = fgetc(file);
	long totd = fgeti(file);
	int npd = fgetc(file);
	int asd = fgetc(file);
	if (asp == 0) asp = 256;
	if (asd == 0) asd = 256;
	len -= 14;
	tape->isData = 0;
	if (len < 1) return;
	unsigned char* buf = (unsigned char*)calloc(len + 4, 1);
	len = fread(buf, 1, len, file);
	unsigned char* end = buf + len;
	unsigned char* ptr = buf;
	int psz = 1 + npp * 2;			// one symbol definition
	int dsz = 1 + npd * 2;
	long i;
	if (totp > 0) {
		unsigned char* sym = ptr;
		ptr += asp * psz;
		for (i = 0; (i < totp) && (ptr + 3 <= end); i++, ptr += 3) {
			int s = ptr[0];
			int cnt = ptr[1] | (ptr[2] << 8);
			if (s >= asp) continue;
			while (cnt-- > 0)
				tzxSymbol(tape, sym + s * psz, npp);
		}
	}
	if (totd > 0) {
		unsigned char* sym = ptr;
		ptr += asd * dsz;
		int nb = 0;
		while ((1 << nb) < asd) nb++;
		long bit = 0;
		for (i = 0; i < totd; i++) {
			int s = 0;
			int k;
			for (k = 0; k < nb; k++, bit++) {
				if (ptr + (bit >> 3) >= end) break;
				s = (s << 1) | ((ptr[bit >> 3] >> (7 - (bit & 7))) & 1);
			}
			if (k < nb) break;		// the data runs out
			if (s < asd)
				tzxSymbol(tape, sym + s * dsz, npd);
		}
	}
	free(buf);
	tzxCloseBlock(tape, pausems);
}

// #20,<len:2> : pause or stop tape. Pulses pending from #12/#13/#14 end here as a
// block of their own; a stop marks the block after it. A pause with nothing
// pending leads into the next block.
void tzxBlock20(FILE* file, Tape* tape) {
	int ms = fgetw(file);
	if (!tzxCloseRun(tape, ms) && ms)
		blkAddPause(&tape->tmpBlock, ms * TAPE_MS_TICKS);
	if (!ms) {
		tape->tmpBlock.breakPoint = 1;
		tape->tmpBlock.stopMark = 1;
	}
}

// a <len:1>,{text:len} string, and it labels the blocks that follow

static void tzxGetText(FILE* file, Tape* tape) {
	char buf[256];
	int len = fgetc(file);
	if (len < 0) len = 0;			// truncated file
	len = (int)fread(buf, 1, len, file);
	buf[len] = 0;
	tap_set_text(tape, buf);
}

// #21,<len:1>,{text:len}		group start
void tzxBlock21(FILE* file, Tape* tape) {
	tzxGetText(file, tape);
}

// #22					group end
void tzxBlock22(FILE* file, Tape* tape) {
	tap_set_text(tape, NULL);
}

// #2A,<len:4>				stop the tape on a 48K
void tzxBlock2A(FILE* file, Tape* tape) {
	tzxCloseRun(tape, 0);
	tape->tmpBlock.stop48 = 1;
}

// #2B,<len:4>,<lev:1>			the level the next pulse is played at
void tzxBlock2B(FILE* file, Tape* tape) {
	fseek(file, 4, SEEK_CUR);
	tzxCloseRun(tape, 0);		// it sets the level of the pulses after it
	tape->tmpBlock.levSet = 1;
	tape->tmpBlock.levAt = fgetc(file) ? 1 : 0;
}

// #30,<len:1>,<text:len>		description
void tzxBlock30(FILE* file, Tape* tape) {
	tzxGetText(file, tape);
}

// Everything else is information or a menu for a person (#28, #31-#35, #40, #5A)
// and is stepped over; the reader knows every block's size, so an unknown one
// costs nothing either.
tzxBCall tzxBlockTab[] = {
	{0x10, tzxBlock10},
	{0x11, tzxBlock11},
	{0x12, tzxBlock12},
	{0x13, tzxBlock13},
	{0x14, tzxBlock14},
	{0x15, tzxBlock15},
	{0x18, tzxBlock18},
	{0x19, tzxBlock19},
	{0x20, tzxBlock20},
	{0x21, tzxBlock21},
	{0x22, tzxBlock22},
	{0x2a, tzxBlock2A},
	{0x2b, tzxBlock2B},
	{0x30, tzxBlock30},

	{0xff, NULL}
};

// long long: a 4-byte field with its top bit set would go negative in a 32-bit
// long (Windows), and a negative size walks the index back for ever
static long long tzxRead(FILE* file, long pos, int n) {
	long long res = 0;
	int i;
	fseek(file, pos, SEEK_SET);
	for (i = 0; i < n; i++)
		res |= (long long)(fgetc(file) & 0xff) << (i * 8);
	return res;
}

// The size of a block after its id, from the fields its header gives. A block
// this list does not name starts with its length, as the spec asks of new ones.
static long long tzxBodySize(FILE* file, long pos, int id) {
	switch (id) {
		case 0x10: return 0x04 + tzxRead(file, pos + 0x02, 2);
		case 0x11: return 0x12 + tzxRead(file, pos + 0x0f, 3);
		case 0x12: return 0x04;
		case 0x13: return 0x01 + tzxRead(file, pos, 1) * 2;
		case 0x14: return 0x0a + tzxRead(file, pos + 0x07, 3);
		case 0x15: return 0x08 + tzxRead(file, pos + 0x05, 3);
		case 0x20: case 0x23: case 0x24: return 0x02;
		case 0x21: case 0x30: return 0x01 + tzxRead(file, pos, 1);
		case 0x22: case 0x25: case 0x27: return 0;
		case 0x26: return 0x02 + tzxRead(file, pos, 2) * 2;
		case 0x28: case 0x32: return 0x02 + tzxRead(file, pos, 2);
		case 0x31: return 0x02 + tzxRead(file, pos + 0x01, 1);
		case 0x33: return 0x01 + tzxRead(file, pos, 1) * 3;
		case 0x34: return 0x08;
		case 0x35: return 0x14 + tzxRead(file, pos + 0x10, 4);
		case 0x40: return 0x04 + tzxRead(file, pos + 0x01, 3);
		case 0x5a: return 0x09;
		// fixed, whatever their length field says: some images give #2A a 4 there
		case 0x2a: return 0x04;
		case 0x2b: return 0x05;
	}
	return 0x04 + tzxRead(file, pos, 4);	// 18, 19 and anything newer
}

typedef struct {
	int id;
	long pos;		// where its body starts
	int taken;		// a jump taken once already
} tzxBlockPos;

// Blocks read, jumps and calls included, before the file counts as looping for ever
#define TZX_MAX_STEPS	0x100000

// The blocks are read in the order the tape plays them: #23 jumps, #24/#25 loop
// and #26/#27 call - all relative to the block they stand in. A jump taken a
// second time is a tape that loops for ever, and the reading ends there.
int tzx_read(Tape* tape, const char* name) {
	FILE* file = fopen(name, "rb");
	if (!file) return ERR_CANT_OPEN;

	tzxHead hd;
	if (fread((char*)&hd, sizeof(tzxHead), 1, file) != 1) memset(&hd, 0, sizeof(hd));	// no sign then
	if ((strncmp(hd.sign, "ZXTape!",7) != 0) || (hd.eot != 0x1a)) {
		fclose(file);
		return ERR_TZX_SIGN;
	}
	fseek(file, 0, SEEK_END);
	long fsize = ftell(file);
	long pos = sizeof(tzxHead);
	tzxBlockPos* blk = NULL;
	int cnt = 0;
	while (pos < fsize) {
		if ((cnt & 0xff) == 0)
			blk = (tzxBlockPos*)realloc(blk, (cnt + 0x100) * sizeof(tzxBlockPos));
		blk[cnt].id = (int)tzxRead(file, pos, 1);
		blk[cnt].pos = pos + 1;
		blk[cnt].taken = 0;
		long long size = tzxBodySize(file, blk[cnt].pos, blk[cnt].id);
		if (size > fsize - blk[cnt].pos) size = fsize - blk[cnt].pos;		// past the end: the last one
		pos = blk[cnt].pos + (long)size;
		cnt++;
	}

	tapEject(tape);
	tape->isData = 1;

	int pc = 0;
	int steps = 0;
	int loopPc = -1;
	int loopCount = 0;
	int callPc = -1;		// the #26 being run
	int callIdx = 0;
	int callCnt = 0;
	TapeNumber num;			// what is pending, as the file numbers it
	tape_number_start(tape, &num);
	int i, off;
	while ((pc >= 0) && (pc < cnt) && (steps++ < TZX_MAX_STEPS)) {
		fseek(file, blk[pc].pos, SEEK_SET);
		switch (blk[pc].id) {
			case 0x23:
				off = (short)fgetw(file);
				if ((off == 0) || blk[pc].taken) {
					pc = cnt;
				} else {
					blk[pc].taken = 1;
					pc += off;
				}
				break;
			case 0x24:
				loopCount = fgetw(file);
				loopPc = pc + 1;
				pc++;
				break;
			case 0x25:
				if ((loopPc >= 0) && (loopCount > 1)) {
					loopCount--;
					pc = loopPc;
				} else {
					loopPc = -1;
					pc++;
				}
				break;
			case 0x26:
				callCnt = fgetw(file);
				if (callCnt > 0) {
					callPc = pc;
					callIdx = 0;
					pc += (short)fgetw(file);
				} else {
					pc++;
				}
				break;
			case 0x27:
				if (callPc < 0) {
					pc++;
					break;
				}
				callIdx++;
				if (callIdx < callCnt) {
					fseek(file, blk[callPc].pos + 2 + callIdx * 2, SEEK_SET);
					pc = callPc + (short)fgetw(file);
				} else {
					pc = callPc + 1;
					callPc = -1;
				}
				break;
			default:
				i = 0;
				while ((tzxBlockTab[i].id != 0xff) && (tzxBlockTab[i].id != blk[pc].id))
					i++;
				if (tzxBlockTab[i].callback) {
					tzxBlockTab[i].callback(file, tape);
					tape_number_new(tape, &num, pc);
				}
				pc++;
				break;
		}
	}
	free(blk);
	if (!tzxCloseRun(tape, 0) && (tape->tmpBlock.sigCount > 0))
		tzxAddBlock(tape);		// a pause alone at the end
	tape_number_new(tape, &num, cnt);
	tape->fileBlocks = cnt;
	blkClear(&tape->tmpBlock);
	tap_set_text(tape, NULL);
	tape_set_path(tape, name);
	fclose(file);
	return ERR_OK;
}

int loadTZX(Computer* comp, const char* name, int drv) {
	return tzx_read(comp->tape, name);
}
