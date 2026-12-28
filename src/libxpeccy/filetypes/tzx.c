#include <stdlib.h>
#include "../xlog.h"
#include "filetypes.h"

#include <zlib.h>

#define TZX_HEAD	10		// "ZXTape!", 0x1a, the version

// What reading a file may cost besides the signals it makes, in units of its signal cap:
// bytes of block bodies, #15 bits, #18 bytes inflated, #19 symbols
#define TZX_WORK	2

// The file is read whole and its blocks in place. Past the end a byte is EOF, as fgetc's,
// and a wider field takes it as 0xff, as fgetw does.
typedef struct {
	const unsigned char* buf;
	long size;
	long pos;
	long long max;		// signals the tape may take (tape_sigs_max)
	long long done;		// signals in the blocks closed so far...
	int seen;		// ...the first so many of them
	long long work;		// what the blocks may still cost (TZX_WORK)
	char flag;		// the last #10's flag: an empty #10 or #11 takes it, as an empty TAP entry does
} tzxIn;

static int tzxB(tzxIn* in) {
	return ((in->pos >= 0) && (in->pos < in->size)) ? in->buf[in->pos++] : EOF;
}

// n bytes, little-endian
static unsigned tzxN(tzxIn* in, int n) {
	unsigned res = 0;
	for (int i = 0; i < n; i++)
		res |= (unsigned)(tzxB(in) & 0xff) << (i * 8);
	return res;
}

// what the file has of n bytes from here
static long tzxLeft(tzxIn* in, long n) {
	long left = ((in->pos >= 0) && (in->pos < in->size)) ? in->size - in->pos : 0;
	return (n > left) ? left : (n < 0) ? 0 : n;
}

// n bytes or what is left of them, as fread
static long tzxGet(tzxIn* in, void* dst, long n) {
	n = tzxLeft(in, n);
	if (n < 1) return 0;
	memcpy(dst, in->buf + in->pos, n);
	in->pos += n;
	return n;
}

// a block could not grow, or the tape could not take one: the reading ends
static int tzxFull(Tape* tape) {
	return tape->full || tape->tmpBlock.full;
}

// signals the tape has room for yet, what is pending counted
static long long tzxRoom(tzxIn* in, Tape* tape) {
	if (tzxFull(tape)) return 0;
	while (in->seen < tape->blkCount)
		in->done += tape->blkData[in->seen++].sigCount;
	return in->max - in->done - tape->tmpBlock.sigCount;
}

// the pending block has room for one signal more: it had pre when the tzx block began and may
// grow by fit
static int tzxFits(Tape* tape, int pre, long long fit) {
	return !tape->tmpBlock.full && (tape->tmpBlock.sigCount - pre < fit);
}

// a pulse of len ticks at lev, -1: opposite to the one before; a long one as several at the
// same level, while there is room (tzxFits). One of a file is 2^32 - 1 ticks at most, some 20
// minutes: #18 can ask for years in a few bytes
static void tzxPulse(Tape* tape, int pre, long long fit, long long len, int lev) {
	TapeBlock* blk = &tape->tmpBlock;
	if (lev < 0) lev = blk->vol;
	if (len > 0xffffffffLL) len = 0xffffffffLL;
	do {
		int part = (len > TAPE_SIG_MAX) ? TAPE_SIG_MAX : (int)len;
		blkAddPulseLev(blk, part, lev);
		len -= part;
	} while ((len > 0) && tzxFits(tape, pre, fit));
}

typedef struct {
	unsigned char id;
	void(*callback)(tzxIn*, Tape*);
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
	TapeSignal* data = split ? (TapeSignal*)realloc(blk->data, (n + split) * sizeof(TapeSignal)) : NULL;
	if (data) {
		// from the end down, in place: a signal only moves up, past the ones before it
		blk->data = data;
		int k = n + split;
		int moved = 0;
		for (int i = n - 1; i >= 0; i--) {
			TapeSignal s = data[i];
			if (tzxSplits(s, (i > 0) ? !TAP_VOL_PAUSE(data[i - 1].vol) : prevPulse)) {
				s.size -= ms1;
				s.vol = TAP_PAUSE_VOL(0);
				data[--k] = s;
				s.size = ms1;
				s.vol = TAP_PAUSE_VOL(1);
				if ((blk->dataPos >= 0) && (i < blk->dataPos))
					moved++;
			}
			data[--k] = s;
		}
		blk->sigCount = n + split;
		blk->dataPos += moved;
	} else if (split) {
		blk->full = 1;			// no room to split: the block as it is, and the reading ends
	}
	tap_take_block(tape, blk);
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
	int forced = blk->levSet;		// a #2B, or a #19's pulse going on: its level, whatever went before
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
	int all = blkAppendPulses(tmp, &blk);
	tmp->full |= blk.full;
	tmp->data14 = 0;		// a pending #14 is this block's lead-in now
	if (!all) {			// cut off at the cap: pulses, no data
		blkClear(&blk);
		return;
	}
	tmp->plen = blk.plen;
	tmp->s1len = blk.s1len;
	tmp->s2len = blk.s2len;
	tmp->len0 = blk.len0;
	tmp->len1 = blk.len1;
	tmp->pdur = blk.pdur;
	tmp->hasBytes = blk.hasBytes;
	tmp->isHeader = blk.isHeader;
	tmp->dataPos = pre + blk.dataPos;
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
	return tape->tmpBlock.pulses > 0;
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
static void tzxBlock10(tzxIn* in, Tape* tape) {
	int pausems = tzxN(in, 2);
	int len = tzxN(in, 2);
	char buf[0x10000];
	buf[0] = in->flag;
	len = (int)tzxGet(in, buf, len);		// a file cut short: what there is
	in->flag = buf[0];
	tzxTakeData(tape, tapDataToBlock(buf, len, NULL));
	tzxCloseBlock(tape, pausems);
}

// #11: <pilot:2>,<sync1:2>,<sync2:2>,<bit0:2>,<bit1:2>,<pilotcnt:2>,<usedbits:1>,<pause:2>,<datalen:3>,{data}
static void tzxBlock11(tzxIn* in, Tape* tape) {
	int altLens[7];
	altLens[0] = tzxN(in, 2);	// pilot
	altLens[1] = tzxN(in, 2);	// sync1
	altLens[2] = tzxN(in, 2);	// sync2
	altLens[3] = tzxN(in, 2);	// 0
	altLens[4] = tzxN(in, 2);	// 1
	altLens[6] = tzxN(in, 2);		// pilot pulses
	int bits = tzxB(in);				// used bits in last byte
	int pausems = tzxN(in, 2);
	int len = tzxN(in, 3);
	long have = tzxLeft(in, len);
	char* buf = (char*)malloc(have > 0 ? have : 1);
	if (!buf) return;
	buf[0] = (have > 0) ? in->buf[in->pos] : in->flag;	// the block's own first byte; an empty block takes the flag before it
	// all but the last byte, which may be part used; none at all in an empty block. No
	// more than the tape has room for, 16 pulses a byte
	long long fit = tzxRoom(in, tape) / 16;
	long want = (len > 1) ? len - 1 : 0;
	if (want > fit) want = (fit > 0) ? (long)fit : 0;
	int got = (int)tzxGet(in, buf, want);
	tzxTakeData(tape, tapDataToBlock(buf, got, altLens));
	int data = (got == len - 1) ? tzxB(in) : EOF;		// last byte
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
static void tzxBlock12(tzxIn* in, Tape* tape) {
	int len = tzxN(in, 2);		// Length of one pulse in T-states
	int count = tzxN(in, 2);	// Number of pulses
	while (count > 0) {
		blkAddPulse(&tape->tmpBlock, len, -1);
		count--;
	}
	tape->tmpBlock.data14 = 0;
	tape->isData = 0;
}

// #13: <count:1>,{len:2*count}		pulse seq
static void tzxBlock13(tzxIn* in, Tape* tape) {
	int len;
	int count = tzxB(in);
	while (count > 0) {
		len = tzxN(in, 2);
		blkAddPulse(&tape->tmpBlock, len, -1);
		count--;
	}
	tape->tmpBlock.data14 = 0;
	tape->isData = 0;
}

// #14: <bit0:2>,<bit1:2>,<usedbits:1>,<pause:2>,<len:3>,{data:len}
static void tzxBlock14(tzxIn* in, Tape* tape) {
	int bit0 = tzxN(in, 2);
	int bit1 = tzxN(in, 2);
	int data;
	int bits = tzxB(in);			// used bits in last byte
	int pausems = tzxN(in, 2);
	int pause = pausems * TAPE_MS_TICKS;
	int len = tzxN(in, 3);
	TapeBlock* blk = &tape->tmpBlock;
	int pre = blk->sigCount;
	long long fit = tzxRoom(in, tape);
	if (bits > 8) bits = 8;
	int asData = !blk->pend14 && (bits == 8);	// the only #14 in the run, whole bytes
	blk->pend14 = 1;
	// the length is the block's word, not the file's: a file cut short ends it, and so
	// does the tape's room
	data = 0;
	while ((len > 1) && (data != EOF) && tzxFits(tape, pre, fit)) {
		data = tzxB(in);
		if (data != EOF) blkAddByte(blk, data & 0xff, bit0, bit1);
		len--;
	}
	// last byte
	data = (data != EOF) ? tzxB(in) : EOF;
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
static void tzxBlock15(tzxIn* in, Tape* tape) {
	tzxOwnLevels(tape);
	int size = tzxN(in, 2);
	int pausems = tzxN(in, 2);
	int pause = pausems * TAPE_MS_TICKS;
	int last = tzxB(in);
	if ((last < 1) || (last > 8)) last = 8;		// bits used in the last byte
	int len = ((int)tzxN(in, 3) - 1) * 8 + last;	// bits
	int data = 0;
	int cnt;
	int bit;
	int lev = -1;					// level of the pulse being measured
	long long memt = 0;
	int pre = tape->tmpBlock.sigCount;
	long long fit = tzxRoom(in, tape);
	for (cnt = 0; (cnt < len) && (cnt < in->work) && tzxFits(tape, pre, fit); cnt++) {
		if ((cnt & 7) == 0) {
			data = tzxB(in);
			if (data == EOF) break;		// a file cut short ends the recording
		}
		bit = (data & 0x80) ? 1 : 0;
		data <<= 1;
		if (lev < 0) {
			lev = bit;			// the level the recording opens on
		} else if (bit != lev) {
			tzxPulse(tape, pre, fit, memt, lev);
			lev = bit;
			memt = 0;
		}
		memt += size;
	}
	in->work -= cnt;
	if (memt > 0)
		tzxPulse(tape, pre, fit, memt, lev);
	blkAddPause(&tape->tmpBlock, pause);
	tape->isData = 0;
}

// #18,<len:4>,<pause:2>,<rate:3>,<compression:1>,<pulses:4>,{data}
// a CSW recording: each byte is a pulse in samples, a 0 byte gives the length in
// the four after it. Compression 2 is that stream deflated. What a length leaves
// over in ticks goes to the next one, so the rounding does not add up.
typedef struct {
	long long rate;
	long long rest;		// samples * TAPTPS not in ticks yet, under rate
	unsigned n;
	int k;			// bytes of a long length still to come
	int pre;		// the pending block's signals before it...
	long long fit;		// ...and how many more it may take
} tzxCsw;

static void tzxCswByte(Tape* tape, tzxCsw* c, int b) {
	if (c->k > 0) {
		c->n |= (unsigned)b << (8 * (4 - c->k));
		if (--c->k) return;
	} else if (b == 0) {
		c->n = 0;
		c->k = 4;
		return;
	} else {
		c->n = b;
	}
	c->rest += (long long)c->n * TAPTPS;
	tzxPulse(tape, c->pre, c->fit, c->rest / c->rate, -1);
	c->rest %= c->rate;
}

// the stream's bytes, while the tape has room: 0 once it has none
static int tzxCswFeed(Tape* tape, tzxCsw* c, const unsigned char* p, long n) {
	for (long i = 0; (i < n) && tzxFits(tape, c->pre, c->fit); i++)
		tzxCswByte(tape, c, p[i]);
	return tzxFits(tape, c->pre, c->fit);
}

static void tzxBlock18(tzxIn* in, Tape* tape) {
	tzxOwnLevels(tape);
	int len = (int)tzxN(in, 4);
	int pausems = tzxN(in, 2);
	long long rate = tzxN(in, 3);
	int comp = tzxB(in);
	tzxN(in, 4);				// pulse count, known from the data
	len -= 10;
	tape->isData = 0;
	if ((len < 1) || (rate < 1)) return;
	len = tzxLeft(in, len);
	const unsigned char* src = in->buf + in->pos;
	tzxCsw csw = {.rate = rate, .pre = tape->tmpBlock.sigCount, .fit = tzxRoom(in, tape)};
	if (comp != 2) {
		tzxCswFeed(tape, &csw, src, len);
	} else {
		unsigned char out[0x4000];		// the stream inflated a piece at a time
		z_stream strm;
		memset(&strm, 0, sizeof(strm));
		if (inflateInit(&strm) == Z_OK) {
			strm.next_in = (Bytef*)src;
			strm.avail_in = len;
			int err = Z_OK;
			int more = 1;
			while ((err == Z_OK) && more && (in->work > 0)) {
				strm.next_out = out;
				strm.avail_out = sizeof(out);
				err = inflate(&strm, Z_NO_FLUSH);
				long got = (long)(sizeof(out) - strm.avail_out);
				in->work -= got;
				more = tzxCswFeed(tape, &csw, out, got);
			}
			inflateEnd(&strm);
		}
	}
	tzxCloseBlock(tape, pausems);
}

// #19 symbols: flags, then up to max pulses in T, a 0 ending them early. The
// flags say what happens at the start: an edge (0), none (1), or the level
// forced low (2) or high (3) - no edge if it is there already.
static int tzxSymbol(Tape* tape, const unsigned char* def, int npulses) {
	TapeBlock* blk = &tape->tmpBlock;
	int was = blk->sigCount;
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
		if (keep && (last->size + len <= TAPE_SIG_MAX)) {
			last->size += len;
			if (blk->sigCount == 0) tape->blkData[tape->blkCount - 1].ticks += len;	// in the block before
		} else if (keep) {			// too long for one: on at the same level
			if ((blk->sigCount == 0) && !blk->levSet) {	// ...in a new block, not turned over as its first
				blk->levSet = 1;
				blk->levAt = cur;
			}
			blkAddPulse(blk, len, last->vol);
		} else if ((i == 0) && (flag > 1)) {
			blkAddPulseLev(blk, len, flag & 1);
		} else {
			blkAddPulse(blk, len, -1);
		}
	}
	return blk->sigCount - was;
}

// one #19 symbol more: while the tape has room and the reading may cost more
static int tzxSymbolOn(tzxIn* in, Tape* tape, int pre, long long fit) {
	return tzxFits(tape, pre, fit) && (in->work > 0);
}

// #19,<len:4>,<pause:2>,<totp:4>,<npp:1>,<asp:1>,<totd:4>,<npd:1>,<asd:1>,
// {pilot symbols},{pilot runs: symbol:1,count:2},{data symbols},{data: bits}
// generalized data: a pilot and sync as runs of symbols, then data as symbols
// of ceil(log2(asd)) bits each, most significant first. A header the file is
// cut short of is passed over.
static void tzxBlock19(tzxIn* in, Tape* tape) {
	if (tzxLeft(in, 18) < 18) return;
	tzxOwnLevels(tape);
	long len = (int)tzxN(in, 4);
	int pausems = tzxN(in, 2);
	long totp = (int)tzxN(in, 4);
	int npp = tzxB(in);
	int asp = tzxB(in);
	long totd = (int)tzxN(in, 4);
	int npd = tzxB(in);
	int asd = tzxB(in);
	if (asp == 0) asp = 256;
	if (asd == 0) asd = 256;
	len -= 14;
	tape->isData = 0;
	if (len < 1) return;
	len = tzxLeft(in, len);
	const unsigned char* buf = in->buf + in->pos;
	int pre = tape->tmpBlock.sigCount;
	long long fit = tzxRoom(in, tape);
	long at = 0;				// where in the body
	int psz = 1 + npp * 2;			// one symbol definition
	int dsz = 1 + npd * 2;
	long i;
	if (totp > 0) {
		long sym = at;
		at += (long)asp * psz;
		for (i = 0; (i < totp) && (at + 3 <= len) && tzxSymbolOn(in, tape, pre, fit); i++, at += 3) {
			int s = buf[at];
			int cnt = buf[at + 1] | (buf[at + 2] << 8);
			in->work--;
			if (s >= asp) continue;
			while ((cnt-- > 0) && tzxSymbolOn(in, tape, pre, fit)) {
				in->work--;
				tzxSymbol(tape, buf + sym + s * psz, npp);
			}
		}
	}
	if (totd > 0) {
		long sym = at;
		at += (long)asd * dsz;
		if (at > len) totd = 0;			// a table the body does not hold: no data
		int nb = 0;
		while ((1 << nb) < asd) nb++;
		long long bit = 0;
		for (i = 0; (i < totd) && tzxSymbolOn(in, tape, pre, fit); i++) {
			int s = 0;
			int k;
			for (k = 0; k < nb; k++, bit++) {
				if (at + (bit >> 3) >= len) break;
				s = (s << 1) | ((buf[at + (bit >> 3)] >> (7 - (bit & 7))) & 1);
			}
			if (k < nb) break;		// the data runs out
			in->work--;
			if (s < asd)
				tzxSymbol(tape, buf + sym + s * dsz, npd);
		}
	}
	tzxCloseBlock(tape, pausems);
}

// #20,<len:2> : pause or stop tape. Pulses pending from #12/#13/#14 end here as a
// block of their own; a stop marks the block after it. A pause with nothing
// pending leads into the next block.
static void tzxBlock20(tzxIn* in, Tape* tape) {
	int ms = tzxN(in, 2);
	if (!tzxCloseRun(tape, ms) && ms)
		blkAddPause(&tape->tmpBlock, ms * TAPE_MS_TICKS);
	if (!ms) {
		tape->tmpBlock.breakPoint = 1;
		tape->tmpBlock.stopMark = 1;
	}
}

// a <len:1>,{text:len} string, and it labels the blocks that follow

static void tzxGetText(tzxIn* in, Tape* tape) {
	char buf[256];
	int len = tzxB(in);
	if (len < 0) len = 0;			// truncated file
	len = (int)tzxGet(in, buf, len);
	buf[len] = 0;
	tap_set_text(tape, buf);
}

// #21,<len:1>,{text:len}		group start
static void tzxBlock21(tzxIn* in, Tape* tape) {
	tzxGetText(in, tape);
}

// #22					group end
static void tzxBlock22(tzxIn* in, Tape* tape) {
	tap_set_text(tape, NULL);
}

// #2A,<len:4>				stop the tape on a 48K
static void tzxBlock2A(tzxIn* in, Tape* tape) {
	tzxCloseRun(tape, 0);
	tape->tmpBlock.stop48 = 1;
}

// #2B,<len:4>,<lev:1>			the level the next pulse is played at
static void tzxBlock2B(tzxIn* in, Tape* tape) {
	in->pos += 4;
	tzxCloseRun(tape, 0);		// it sets the level of the pulses after it
	tape->tmpBlock.levSet = 1;
	tape->tmpBlock.levAt = tzxB(in) ? 1 : 0;
}

// #30,<len:1>,<text:len>		description
static void tzxBlock30(tzxIn* in, Tape* tape) {
	tzxGetText(in, tape);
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
static long long tzxRead(tzxIn* in, long pos, int n) {
	in->pos = pos;
	return tzxN(in, n);
}

// The size of a block after its id, from the fields its header gives. A block
// this list does not name starts with its length, as the spec asks of new ones.
static long long tzxBodySize(tzxIn* in, long pos, int id) {
	switch (id) {
		case 0x10: return 0x04 + tzxRead(in, pos + 0x02, 2);
		case 0x11: return 0x12 + tzxRead(in, pos + 0x0f, 3);
		case 0x12: return 0x04;
		case 0x13: return 0x01 + tzxRead(in, pos, 1) * 2;
		case 0x14: return 0x0a + tzxRead(in, pos + 0x07, 3);
		case 0x15: return 0x08 + tzxRead(in, pos + 0x05, 3);
		case 0x20: case 0x23: case 0x24: return 0x02;
		case 0x21: case 0x30: return 0x01 + tzxRead(in, pos, 1);
		case 0x22: case 0x25: case 0x27: return 0;
		case 0x26: return 0x02 + tzxRead(in, pos, 2) * 2;
		case 0x28: case 0x32: return 0x02 + tzxRead(in, pos, 2);
		case 0x31: return 0x02 + tzxRead(in, pos + 0x01, 1);
		case 0x33: return 0x01 + tzxRead(in, pos, 1) * 3;
		case 0x34: return 0x08;
		case 0x35: return 0x14 + tzxRead(in, pos + 0x10, 4);
		case 0x40: return 0x04 + tzxRead(in, pos + 0x01, 3);
		case 0x5a: return 0x09;
		// fixed, whatever their length field says: some images give #2A a 4 there
		case 0x2a: return 0x04;
		case 0x2b: return 0x05;
	}
	return 0x04 + tzxRead(in, pos, 4);	// 18, 19 and anything newer
}

typedef struct {
	int id;
	long pos;		// where its body starts
	long size;		// ...and how much of it the file has
	int taken;		// a jump taken once already
} tzxBlockPos;

// Blocks read, jumps and calls included, before the file counts as looping for ever
#define TZX_MAX_STEPS	0x100000

// a #23/#24 field, a #26 count or call: what the block's own body has, -1 past it
static int tzxField(tzxIn* in, tzxBlockPos* b, int at) {
	if (at + 2 > b->size) return -1;
	in->pos = b->pos + at;
	return tzxN(in, 2);
}

// the calls a #26 makes: as many as it says, and its body holds
static int tzxCalls(tzxIn* in, tzxBlockPos* b) {
	int n = tzxField(in, b, 0);
	long room = (b->size - 2) / 2;
	return (n < 0) ? 0 : (n > room) ? (int)room : n;
}

// Blocks are read in the order the tape plays them, within the tape's caps, TZX_MAX_STEPS and
// TZX_WORK, by TZX 1.20's flow rules: calls do not nest, a jump or call of 0 ends the tape.
int tzx_read(Tape* tape, const char* name) {
	FILE* file = fopen(name, "rb");
	if (!file) return ERR_CANT_OPEN;
	long fsize = (long)fgetSize(file);	// -1: no size (over 2 GB, a pipe)
	unsigned char* buf = (fsize > 0) ? (unsigned char*)malloc(fsize) : NULL;
	if (buf) fsize = (long)fread(buf, 1, fsize, file);
	fclose(file);
	if (!buf && (fsize != 0)) return ERR_CANT_OPEN;
	if ((fsize < TZX_HEAD) || memcmp(buf, "ZXTape!\x1a", 8)) {
		free(buf);
		return ERR_TZX_SIGN;
	}
	long long max = tape_sigs_max(fsize);
	tzxIn in = {.buf = buf, .size = fsize, .max = max, .work = max * TZX_WORK};
	long pos = TZX_HEAD;
	tzxBlockPos* blk = NULL;
	int flow = 0;		// it has a jump, a call or a loop
	int cnt = 0;
	int room = 0;
	while (pos < fsize) {
		if (cnt == room) {
			tzxBlockPos* more = (tzxBlockPos*)realloc(blk, (room ? room * 2 : 0x100) * sizeof(tzxBlockPos));
			if (!more) break;
			blk = more;
			room = room ? room * 2 : 0x100;
		}
		blk[cnt].id = (int)tzxRead(&in, pos, 1);
		blk[cnt].pos = pos + 1;
		blk[cnt].taken = 0;
		flow |= (blk[cnt].id >= 0x23) && (blk[cnt].id <= 0x27);
		long long size = tzxBodySize(&in, blk[cnt].pos, blk[cnt].id);
		if (size > fsize - blk[cnt].pos) size = fsize - blk[cnt].pos;		// past the end: the last one
		blk[cnt].size = (long)size;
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
	int nexts = flow ? cnt : 0;
	if (nexts > TAPE_FILE_NEXTS) nexts = TAPE_FILE_NEXTS;
	TapeReach* reach = nexts ? (TapeReach*)malloc(nexts * sizeof(TapeReach)) : NULL;
	if (!reach) nexts = 0;
	for (int k = 0; k < nexts; k++)
		reach[k].block = -1;
	int i, n, off;
	while ((pc >= 0) && (pc < cnt) && (steps++ < TZX_MAX_STEPS)) {
		if ((tzxRoom(&in, tape) <= 0) || (tape->blkCount >= TAPE_BLOCKS_MAX) || (in.work <= 0)) {
			xlog(XLG_TAPE, XLL_WARN, "tzx: too %s, read up to block %i", (tape->blkCount >= TAPE_BLOCKS_MAX) ? "many blocks"
				: (in.work <= 0) ? "long to read" : tzxFull(tape) ? "big to hold" : "many pulses", pc);
			break;
		}
		if ((pc < nexts) && (reach[pc].block < 0)) {
			reach[pc].block = tape->blkCount;
			reach[pc].pulses = tape->tmpBlock.pulses;
		}
		switch (blk[pc].id) {
			case 0x23:
				off = tzxField(&in, &blk[pc], 0);
				if (off < 0) {
					pc++;
				} else if ((off == 0) || blk[pc].taken) {
					pc = cnt;
				} else {
					blk[pc].taken = 1;
					pc += (short)off;
				}
				break;
			case 0x24:
				off = tzxField(&in, &blk[pc], 0);
				if (off >= 0) {
					loopCount = off;
					loopPc = pc + 1;
				}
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
				n = tzxCalls(&in, &blk[pc]);
				if ((callPc >= 0) || !n) {
					pc++;
					break;
				}
				callCnt = n;
				callPc = pc;
				callIdx = 0;
				off = (short)tzxField(&in, &blk[pc], 2);
				pc = off ? pc + off : cnt;
				break;
			case 0x27:
				if (callPc < 0) {
					pc++;
					break;
				}
				callIdx++;
				if (callIdx < callCnt) {
					off = (short)tzxField(&in, &blk[callPc], 2 + callIdx * 2);
					pc = off ? callPc + off : cnt;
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
					in.pos = blk[pc].pos;
					in.work -= blk[pc].size;
					tzxBlockTab[i].callback(&in, tape);
					tape_number_new(tape, &num, pc);
				}
				pc++;
				break;
		}
	}
	free(blk);
	free(buf);
	if (!tzxCloseRun(tape, 0) && (tape->tmpBlock.sigCount > 0))
		tzxAddBlock(tape);		// a pause alone at the end
	tape_number_new(tape, &num, cnt);
	tape->fileBlocks = cnt;
	tape_number_flow(tape, reach, nexts);
	free(reach);
	blkClear(&tape->tmpBlock);
	tap_set_text(tape, NULL);
	tape_set_path(tape, name);
	return ERR_OK;
}

int loadTZX(Computer* comp, const char* name, int drv) {
	return tzx_read(comp->tape, name);
}
