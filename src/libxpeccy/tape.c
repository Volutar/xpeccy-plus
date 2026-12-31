#include <stdlib.h>
#include <limits.h>
#include "xlog.h"
#include <stdio.h>
#include <string.h>

#include "tape.h"
#include "filetypes/szx.h"

static unsigned tape_gen = 0;		// the last Tape.gen given, of every machine's tape

// Room grows by doubling past its first step, so a block of millions of signals or a tape of
// thousands of blocks is not copied over at every step: room for n, and whether n fills it
#define TAPE_SIG_STEP	0x10000		// signals in a block's first room
#define TAPE_BLK_STEP	16		// blocks in a tape's

static size_t tape_room(size_t n, size_t step) {
	while (step < n) step <<= 1;
	return step;
}

static int tape_full(size_t n, size_t step) {
	return (n == 0) || ((n >= step) && !(n & (n - 1)));
}

_Static_assert(!(TAPE_BLOCK_SIGS & (TAPE_BLOCK_SIGS - 1)) && (TAPE_BLOCK_SIGS >= TAPE_SIG_STEP), "a block's cap must be a power of two, at least TAPE_SIG_STEP");

static long long tape_sigs_base = TAPE_SIGS_BASE;
static int tape_block_sigs = TAPE_BLOCK_SIGS;

// NEW STUFF

Tape* tape_create(cbirq cb, void* p) {
	Tape* tap = (Tape*)malloc(sizeof(Tape));
	memset(tap,0x00,sizeof(Tape));
	tap->isData = 1;
	tap->path = NULL;
	tap->blkData = NULL;
	tap->tmpBlock.data = NULL;
	tap->xirq = cb;
	tap->xptr = p;
	tap->volPlay = 0x80;
	tap->speed = 100;
	tap->autorew = 1;
	tap->ldBase = -1;
	tap->earBlock = -1;
	tap->inPc = -1;
	blkClear(&tap->tmpBlock);
	return tap;
}

void tape_destroy(Tape* tap) {
	tapEject(tap);		// frees the path too
	if (tap->tmpBlock.data)
		free(tap->tmpBlock.data);
	free(tap);
}

// A loader names the tape once its blocks are in, and a save once they are out,
// so this is also where the tape stops counting as changed.
void tape_set_path(Tape* tap, const char* path) {
	tap->changed = 0;
	tap->gen = ++tape_gen;
	tap->file.ok = 0;
	if (path != NULL) {
		tap->path = realloc(tap->path, strlen(path) + 1);
		strcpy(tap->path, path);
	} else {
		free(tap->path);
		tap->path = NULL;
	}
}

// signal edge detector

#define EDGE_FIX	8			// fraction bits of the running averages
#define EDGE_FLOOR	(150 << EDGE_FIX)	// a swing smaller than this is silence, not a signal

// the averages follow the tape over ~12 ms, an order above the shortest pulse
void tape_edge_reset(TapeEdge* det, int rate) {
	int n = rate / 80;
	det->shift = 1;
	while ((1 << (det->shift + 1)) <= n)
		det->shift++;
	det->lev = 0;
	det->first = 1;
	det->dc = 0;
	det->env = 0;
}

int tape_edge_step(TapeEdge* det, int amp) {
	int val = amp << EDGE_FIX;
	int dev, hyst;
	if (det->first) {				// start on the signal, not on zero
		det->first = 0;
		det->dc = val;
	}
	det->dc += (val - det->dc) >> det->shift;
	dev = val - det->dc;
	det->env += (((dev < 0) ? -dev : dev) - det->env) >> (det->shift + 1);
	hyst = det->env >> 2;				// the trip point follows the level of the recording
	if (hyst < EDGE_FLOOR) hyst = EDGE_FLOOR;
	if (det->lev ? (dev < -hyst) : (dev > hyst)) {
		det->lev = !det->lev;
		return 1;
	}
	return 0;
}

// blocks

void blkClear(TapeBlock *blk) {
	if (blk->data) {
		free(blk->data);
		blk->data = NULL;
	}
	blk->breakPoint = 0;
	blk->stopMark = 0;
	blk->stop48 = 0;
	blk->isHeader = 0;
	blk->hasBytes = 0;
	blk->pend14 = 0;
	blk->data14 = 0;
	blk->ownLev = 0;
	blk->levSet = 0;
	blk->sigCount = 0;
	blk->pulses = 0;
	blk->full = 0;
	blk->dataPos = -1;
	blk->text[0] = 0;
}

// the label blocks read in from here on will carry. NULL clears it

void tap_set_text(Tape* tap, const char* txt) {
	tap->blkUtf8 = 0;
	if (txt == NULL) {
		tap->blkText[0] = 0;
	} else {
		strncpy(tap->blkText, txt, TAPE_TEXT_LEN - 1);
		tap->blkText[TAPE_TEXT_LEN - 1] = 0;
	}
}

// add signal (1 level change)
void blkAddPulse(TapeBlock* blk, int len, int vol) {
	if (blk->full) return;
	if (tape_full(blk->sigCount, TAPE_SIG_STEP)) {
		TapeSignal* data = NULL;
		if (blk->sigCount < tape_block_sigs)
			data = (TapeSignal*)realloc(blk->data, tape_room(blk->sigCount + 1, TAPE_SIG_STEP) * sizeof(TapeSignal));
		if (!data) {
			blk->full = 1;
			return;
		}
		blk->data = data;
	}
	if (vol < 0)
		vol = TAP_PULSE_VOL(blk->vol);
	blk->data[blk->sigCount].size = len;
	blk->data[blk->sigCount].vol = vol & 0xff;
	blk->vol = (vol & 0x80) ? 0 : 1;
	blk->sigCount++;
	if (!TAP_VOL_PAUSE(vol & 0xff)) blk->pulses++;
}

// src's signals after dst's own, alternating on as blkAddPulse(-1) adds them, up to the cap.
// When src has more, they stay in its room and dst's go in front, so no second room of src's
// size is made. 0 if not all of them went in.
int blkAppendPulses(TapeBlock* dst, TapeBlock* src) {
	size_t pre = dst->sigCount;
	size_t take = src->sigCount;
	int cut = (pre + take > (size_t)tape_block_sigs);
	if (cut) take = (pre < (size_t)tape_block_sigs) ? tape_block_sigs - pre : 0;
	size_t n = pre + take;
	TapeSignal* data = NULL;
	if (!dst->full && (pre < take))
		data = (TapeSignal*)realloc(src->data, tape_room(n, TAPE_SIG_STEP) * sizeof(TapeSignal));
	if (!data) {
		for (int i = 0; i < src->sigCount; i++)
			blkAddPulse(dst, src->data[i].size, -1);
		return (size_t)dst->sigCount == pre + src->sigCount;
	}
	dst->full |= cut;
	memmove(data + pre, data, take * sizeof(TapeSignal));
	if (pre) memcpy(data, dst->data, pre * sizeof(TapeSignal));
	for (size_t i = pre; i < n; i++) {
		data[i].vol = TAP_PULSE_VOL(dst->vol);
		dst->vol = !dst->vol;
		dst->pulses++;
	}
	free(dst->data);
	dst->data = data;
	dst->sigCount = (int)n;
	src->data = NULL;
	src->sigCount = 0;
	return !cut;
}

// A pulse at a level of its own: a direct recording says what its level is
// instead of letting it alternate.
void blkAddPulseLev(TapeBlock* blk, int len, int lev) {
	blkAddPulse(blk, len, TAP_PULSE_VOL(lev));
}

// add pause. duration in ticks
// A pause is silence on the tape, not a level held: the centre puts no dc step in
// the mix. Bit 7 is the ear bit and still flips, so a loader sees no change.
void blkAddPause(TapeBlock* blk, int len) {
	if (len < 1) return;
	blkAddPulse(blk, len, TAP_PAUSE_VOL(blk->vol));
}

// add wave (2 pulses)
void blkAddWave(TapeBlock* blk, int len) {
	if (len < 1) return;
	blkAddPulse(blk,len, -1);
	blkAddPulse(blk,len, -1);
}

// add byte. b0len/b1len = duration of 0/1 bits. When 0, it takes from block signals data
void blkAddByte(TapeBlock* blk, unsigned char data, int b0len, int b1len) {
	if (b0len == 0) b0len = blk->len0;
	if (b1len == 0) b1len = blk->len1;
	for (int i = 0; i < 8; i++) {
		blkAddWave(blk, (data & 0x80) ? b1len : b0len);
		data <<= 1;
	}
}

// bytes in the block, flag and parity among them; none in a pure signal
int tap_block_bytes(TapeBlock* block) {
	return ((block->dataPos >= 0) && (block->dataPos < block->sigCount)) ? ((block->sigCount - block->dataPos) >> 4) : 0;
}

// the bytes between the flag and the parity
int tapGetBlockSize(TapeBlock* block) {
	int res = tap_block_bytes(block) - 2;
	return (res < 0) ? 0 : res;
}

unsigned char tapGetBlockByte(TapeBlock* block, int bytePos) {
	unsigned char res = 0x00;
	int i, sigPos;
	if (block->dataPos < 0) return 0;
	sigPos = block->dataPos + (bytePos << 4);
	for (i = 0; i < 8; i++) {
		res <<= 1;
		if (sigPos < (int)(block->sigCount - 1)) {
			if ((block->data[sigPos].size == block->len1) && (block->data[sigPos + 1].size == block->len1)) {
				res |= 1;
			}
			sigPos += 2;
		}
	}
	return res;
}

int tapGetBlockData(Tape* tape, int blockNum, unsigned char* dst,int maxsize) {
	TapeBlock* block = &tape->blkData[blockNum];
	int pos = block->dataPos;
	int bytePos = 0;
	do {
		dst[bytePos] = tapGetBlockByte(block,bytePos);
		bytePos++;
		pos += 16;
	} while ((pos < (block->sigCount - 1)) && (bytePos < maxsize));
	return bytePos;
}

int tap_block_image(TapeBlock* block, unsigned char* out) {
	const int len = tapGetBlockSize(block) + 2;	// the flag and the parity
	if (len > 0xffff) return 0;
	*(out++) = len & 0xff;
	*(out++) = len >> 8;
	for (int i = 0; i < len; i++) *(out++) = tapGetBlockByte(block, i);
	return len + 2;
}

// a standard header is 19 bytes: flag, type, 10 chars of name, the length of the
// data block that follows, and two parameters whose meaning depends on the type

int tapGetBlockHeader(TapeBlock* block, TapeBlockInfo* inf) {
	int i;
	if (!block->isHeader) return 0;
	if (tapGetBlockSize(block) != 17) return 0;
	inf->htype = tapGetBlockByte(block, 1);
	for (i = 0; i < TAPE_NAME_LEN; i++)			// padding and all: it is shown trimmed
		inf->name[i] = tapGetBlockByte(block, i + 2);
	inf->dlen = tapGetBlockByte(block, 12) | (tapGetBlockByte(block, 13) << 8);
	inf->par1 = tapGetBlockByte(block, 14) | (tapGetBlockByte(block, 15) << 8);
	return 1;
}

TapeBlockInfo tapGetBlockInfo(Tape* tap, int blk) {
	TapeBlock* block = &tap->blkData[blk];
	TapeBlockInfo inf;
	memset(&inf, 0x00, sizeof(TapeBlockInfo));
	inf.htype = TAPE_HT_NONE;
	inf.type = TAPE_DATA;
	if (tapGetBlockHeader(block, &inf)) inf.type = TAPE_HEAD;
	strcpy(inf.text, block->text);
	inf.textUtf8 = block->textUtf8;
	inf.hasBytes = block->hasBytes;
	inf.size = tapGetBlockSize(block);
	inf.ticks = block->ticks;
	inf.breakPoint = block->breakPoint;
	inf.stopMark = block->stopMark;
	inf.stop48 = block->stop48;
	return inf;
}

int tapGetBlocksInfo(Tape* tap, TapeBlockInfo* dst) {
	int cnt = 0;
	int i;
	for (i=0; i < (int)tap->blkCount; i++) {
		dst[cnt] = tapGetBlockInfo(tap,i);
		cnt++;
	}
	return cnt;
}

// a recorded pulse is a few ticks off (contended memory, the loop's turns): the nearest of the block's lengths
void tapNormSignals(TapeBlock* block) {
	const int lens[] = {block->plen, block->s1len, block->s2len, block->len0, block->len1};
	for (int i = 0; i < block->sigCount; i++) {
		const int size = (int)block->data[i].size;
		int best = -1;
		int off = block->hasBytes ? size / 20 : 2;	// as tapStoreBlock() tells lengths apart
		for (int k = 0; k < 5; k++) {
			const int d = abs(size - lens[k]);
			if (d <= off) {
				best = lens[k];
				off = d;
			}
		}
		if (best >= 0) block->data[i].size = best;
	}
}

void tapSwapBlocks(Tape* tap, int b1, int b2) {
	if ((b1 < tap->blkCount) && (b2 < tap->blkCount)) {
		TapeBlock tmp = tap->blkData[b1];
		tap->blkData[b1] = tap->blkData[b2];
		tap->blkData[b2] = tmp;
		tap->changed = 1;
		tap->edits++;
	}
}

// tapStoreBlock() taken back: the last block is the recording's again, with what was
// recorded since after it - its save did not happen. tap->changed is the caller's.
void tapUnstoreBlock(Tape* tap) {
	if (tap->blkCount < 1) return;
	TapeBlock* last = &tap->blkData[tap->blkCount - 1];
	TapeBlock* now = &tap->tmpBlock;
	int cnt = last->sigCount + now->sigCount;
	// room as blkAddPulse() grows it
	TapeSignal* data = (TapeSignal*)malloc(tape_room(cnt, TAPE_SIG_STEP) * sizeof(TapeSignal));
	if (!data) return;
	memcpy(data, last->data, last->sigCount * sizeof(TapeSignal));
	if (now->sigCount) {
		memcpy(data + last->sigCount, now->data, now->sigCount * sizeof(TapeSignal));
	} else {
		now->vol = last->vol;
		tap->wait = 0;		// the next edge goes on from the block's last pulse
	}
	free(now->data);
	now->data = data;
	now->sigCount = cnt;
	tapDelBlock(tap, tap->blkCount - 1);
}

void tapDelBlock(Tape* tap, int blk) {
	if (blk < tap->blkCount) {
		int idx = blk;
		if (tap->blkData[idx].data) {
			free(tap->blkData[idx].data);
			tap->blkData[idx].data = NULL;
		}
		while (idx < tap->blkCount - 1) {
			tap->blkData[idx] = tap->blkData[idx+1];
			idx++;
		}
		tap->blkCount--;
		tap->changed = 1;
		tap->edits++;
	}
}

// tape

// FIXME: non-zx must skip this part (do only tapAddBlock + blkClear + wait=1)
void tapStoreBlock(Tape* tap) {
	unsigned int i,j;
	int same;
	int diff;
	int siglens[11];
	for (i = 0; i < 11; i++) siglens[i]=0;
	int cnt = 0;
	TapeBlock* tblk = &tap->tmpBlock;
	if (tblk->sigCount < 1) return;
	if (!tblk->data) return;
	for (i = 0; i < tblk->sigCount; i++) {
		same = 0;
		for (j = 0; j < cnt; j++) {
			if (siglens[j] > 0) {
//				printf("%i %i %p %i\n",i,j,tblk->data,tblk->data->size);
				diff = (int)(((long long)tblk->data[i].size - siglens[j]) * 100 / siglens[j]);
//				printf("%i\n",diff);
				if ((diff > -5) && (diff < 5)) {
					same = 1;
				}
			} else {
				same = 1;
			}
		}
		if ((same == 0) && (cnt < 10)) {
			siglens[cnt] = tblk->data[i].size;
			cnt++;
		}
	}
//	tblk->data[tblk->sigCount-1].size = 1e6;		// last signal is 1 sec (pause)
//	tblk->data[tblk->sigCount-1].vol = tblk->vol ? 0x60 : 0xa0;

	// if there's only 00 or FF (1 bit not presented)
	if (cnt == 5) {
		siglens[5] = siglens[4];
		siglens[4] = siglens[3];
		siglens[3] = (siglens[3] > (SIGN0LEN + SIGN1LEN) / 2) ? SIGN0LEN : SIGN1LEN;
		cnt++;
	}
	if (xlog_on(XLG_TAPE, XLL_DEBUG)) {	// one record, one line
		char lens[128];
		int pos = 0;
		for (i = 0; (i < cnt) && (pos < (int)sizeof(lens) - 12); i++)
			pos += snprintf(lens + pos, sizeof(lens) - pos, " %i", siglens[i]);
		xlog_put(XLG_TAPE, XLL_DEBUG, "signals: %i:%s", cnt, lens);
	}

	tblk->breakPoint = 0;
	tblk->stopMark = 0;
	tblk->stop48 = 0;
	tblk->hasBytes = 0;
	tblk->isHeader = 0;
	if (cnt == 6) {
		tblk->plen = siglens[0];
		tblk->s1len = siglens[1];
		tblk->s2len = siglens[2];
		if (siglens[4] > siglens[3]) {
			tblk->len0 = siglens[3];
			tblk->len1 = siglens[4];
		} else {
			tblk->len0 = siglens[4];
			tblk->len1 = siglens[3];
		}
		tblk->hasBytes = 1;
	} else {
		tblk->plen = PILOTLEN;
		tblk->s1len = SYNC1LEN;
		tblk->s2len = SYNC2LEN;
		tblk->len0 = SIGN0LEN;
		tblk->len1 = SIGN1LEN;
	}
	tblk->dataPos = -1;
	tapNormSignals(tblk);
	i = 1;
	while ((i < tblk->sigCount) && (tblk->data[i].size != tblk->s2len))
		i++;
	if (i < tblk->sigCount)
		tblk->dataPos = i + 1;
	if (tblk->dataPos != -1) {
		if (tapGetBlockByte(tblk,0) == 0) {
			tblk->isHeader = 1;
		}
	}
	tap_take_block(tap, tblk);
	blkClear(tblk);
	tap->wait = 1;
}

static void tape_drop_next(Tape* tap) {
	free(tap->fileNext);
	tap->fileNext = NULL;
	tap->fileNexts = 0;
}

// A cassette comes out of a deck that is not running, and one goes into the
// same. Leaving it rolling left the next image starting in the middle of its
// first block, and nothing put that right: tapPlay returns early on a tape that
// is already on, so the lead-in it gives a loader was never laid down.
void tapEject(Tape* tap) {
	int i;
	tape_settle(tap);
	tap->on = 0;
	tap->rec = 0;
	tap->wait = 0;
	tap->tail = 0;
	tap->sigLen = 0;			// tapSync puts the level at rest from here
	tap->detectReads = 0;
	blkClear(&tap->tmpBlock);		// a part-recorded block goes with the tape
	tap->isData = 1;
	tap->armed = 0;
	tap->paused.ok = 0;
	tap->userStop = 0;
	tap->inSet = 0;
	tap->wantNext = 0;
	tap->block = 0;
	tap->pos = 0;
	tap->fileBlocks = 0;
	tape_drop_next(tap);
	tap->full = 0;
	tap_set_text(tap, NULL);
	tape_set_path(tap, NULL);
	if (tap->blkData) {
		for (i = 0; i < tap->blkCount; i++) {
			if (tap->blkData[i].data) {
				free(tap->blkData[i].data);
				tap->blkData[i].data = NULL;
			}
		}
		free(tap->blkData);
	}
	tap->blkCount = 0;
	tap->blkData = NULL;
}

// A tape read elsewhere goes into the deck: the deck left as tapEject leaves it, the
// image's blocks and name put in, and what the deck held handed back in img, to be
// freed away from the emulation
void tap_take_image(Tape* deck, Tape* img) {
	TapeBlock* blk = deck->blkData;
	int cnt = deck->blkCount;
	char* path = deck->path;
	int numbered = deck->fileBlocks;
	int* next = deck->fileNext;
	int nexts = deck->fileNexts;
	deck->blkData = NULL;
	deck->blkCount = 0;
	deck->path = NULL;
	deck->fileNext = NULL;
	tapEject(deck);
	deck->blkData = img->blkData;
	deck->blkCount = img->blkCount;
	deck->path = img->path;
	deck->file = img->file;
	deck->isData = img->isData;
	deck->changed = img->changed;
	deck->fileBlocks = img->fileBlocks;
	deck->fileNext = img->fileNext;
	deck->fileNexts = img->fileNexts;
	memcpy(deck->blkText, img->blkText, sizeof(deck->blkText));
	img->blkData = blk;
	img->blkCount = cnt;
	img->path = path;
	img->fileBlocks = numbered;
	img->fileNext = next;
	img->fileNexts = nexts;
	deck->newBlock = 1;		// another tape's blocks: the Tape Player lists them again
}

void tapStop(Tape* tap) {
	tape_settle(tap);
	if (tap->on) {
		xlog(XLG_TAPE, XLL_INFO, "stop, block %i of %i", tap->block, tap->blkCount);
		tap->on = 0;
		// at the end there is no pulse to go on from: a block added later starts afresh
		tap->paused.ok = !tap->rec && !tap->tail && (tap->block < tap->blkCount);
		tap->paused.block = tap->block;
		tap->paused.pos = tap->pos;
		// a stop at a pulse's end (sigLen < 1) stands at that end however late a
		// step or a HALT run on saw it: the time past it is not the tape's
		tap->paused.sigLen = (tap->sigLen > 0) ? tap->sigLen : 0;
		tap->paused.vol = tap->volPlay;
		if (tap->rec)
			tapStoreBlock(tap);
		tap->volPlay = (tap->volPlay & 0x80) ? 0x7f : 0x81;
		//tap->volPlay = 0x80;
		// tap->pos = 0;
	}
	tap->armed = 0;
	tap->detectReads = 0;
}

// Stop, as a person pressing the button: it beats the automatics. The rom trap
// and the loader detector are both still looking, so without this the tape is
// playing again a few opcodes after the button comes up - and on a tape that
// has run out there is nothing else to break the loop. Play, a rewind or
// another tape hands control back.
void tapUserStop(Tape* tap) {
	tapStop(tap);
	tap->userStop = 1;
}

// aut: the automatics press Play, not a person - a tape a person plays is
// theirs, and is not stopped before a block the rom trap reads
static int tap_play(Tape* tap, int aut) {
	tape_settle(tap);
	if (tap->userStop) return tap->on;
	if (!aut)
		tap->autoPlay = 0;
	if ((tap->block < tap->blkCount) && !tap->on) {
		xlog(XLG_TAPE, XLL_INFO, "play, block %i of %i", tap->block, tap->blkCount);
		tap->rec = 0;
		tap->on = 1;
		tap->autoPlay = aut;
		tap->tail = 0;
		if (tap->paused.ok && (tap->paused.block == tap->block) && (tap->paused.pos == tap->pos)) {
			// nothing has moved it since it stopped: it goes on from the
			// same point of the same pulse, as a deck does - the loader
			// detector stops and starts it that way (Fuse)
			tap->sigLen = tap->paused.sigLen;
			tap->volPlay = tap->paused.vol;
		} else {
			tap->blkData[tap->block].vol = 0;
			tap->sigLen = TAPTPS / 2;	// .5 sec
		}
		tap->paused.ok = 0;
		tap->alien = 0;
		// tap->volPlay = (tap->volPlay & 0x80) ? 0x7f : 0x81;
	}
	tap->armed = 0;
	tap->detectReads = 0;
	return tap->on;
}

int tapPlay(Tape* tap) {
	return tap_play(tap, 1);
}

// "Rewind at end": a tape read to its end goes back the next time it is asked
// for - under the Play button, at the rom's load trap, and when auto play hears
// a loader of its own, as often as that comes: a multi-load game reloads its
// level after every game over (Narc). Not at the end itself. A game that wants
// another side gets this one over again (Echelon's "rewind to start of side 2");
// with the option off the tape stays at its end for the side to be changed.
static int tap_at_end(Tape* tap) {
	return tap->autorew && !tap->on && (tap->blkCount > 0) && (tap->block >= tap->blkCount);
}

int tap_rewind_at_end(Tape* tap) {
	if (!tap_at_end(tap)) return 0;
	tapRewind(tap, 0);
	return 1;
}

// A tape of a set goes on to the next one instead, as a person puts in side B: auto play,
// or a load through the ROM whose block is not on this tape, asks the gui for it and
// leaves this one at its end. Play stays with this tape, and so does one recorded on: it
// would have to be saved first.
static int tap_next_at_end(Tape* tap) {
	if (!tap->inSet || tap->changed || !tap_at_end(tap)) return 0;
	if (!tap->wantNext)
		xlog(XLG_TAPE, XLL_INFO, "the tape has run out: the next one of its set is asked for");
	tap->wantNext = 1;
	return 1;
}

// A block with this flag byte and this many bytes of data
static int tap_block_fits(TapeBlock* blk, int flag, int len) {
	return blk->hasBytes && (tapGetBlockSize(blk) == len) && (tapGetBlockByte(blk, 0) == flag);
}

// The first such block from this one on, -1: none
static int tap_find_block(Tape* tap, int from, int flag, int len) {
	for (int i = from; i < tap->blkCount; i++) {
		if (tap_block_fits(&tap->blkData[i], flag, len))
			return i;
	}
	return -1;
}

// "Rewind at end" for a load: back to the first block it can take, its flag and
// its length - the block a rewound tape gives a loader that passes the others
// by. Not to the start: a program's loader may fail on the first block with its
// flag and reset (Narco Police asks for side B's level so, with block 0 a
// header). A block not on the tape is a program's part on another tape (Saigon's,
// Narc's Erbe release): the next tape of its set, else nothing. Basic's LOAD always
// finds one, the first header. LD-BYTES looks for a pilot as long as it takes, so the
// load waits the frame the gui needs to put that tape in.
int tap_rewind_for(Tape* tap, int flag, int len) {
	if (!tap_at_end(tap)) return 0;
	int blk = tap_find_block(tap, 0, flag, len);
	if (blk < 0) return tap_next_at_end(tap);
	tapRewind(tap, blk);
	return 1;
}

// A load through the rom on a stopped tape whose next block cannot be the one it
// asks for - another flag, or fewer bytes than asked - while one that is comes
// further on: the tape is wound on to it, as a person winds a deck on to side B.
// Narco Police's TAP holds both sides: "SIDE B" finds side A's shorter level 1
// next and resets on it. A longer block stays: a loader may have the rom read
// only its first bytes and read the rest itself (Chuckie Egg asks for 2 of 82,
// with a block of 2 later on). Nothing when no block further on fits: the rom
// reads on as it would.
int tap_wind_on_for(Tape* tap, int flag, int len) {
	if (tap->on) return 0;
	int blk = tap->block;
	while ((blk < tap->blkCount) && !tap->blkData[blk].hasBytes)
		blk++;
	if (blk >= tap->blkCount) return 0;
	TapeBlock* cur = &tap->blkData[blk];
	if ((tapGetBlockByte(cur, 0) == flag) && (tapGetBlockSize(cur) >= len)) return 0;
	int to = tap_find_block(tap, blk + 1, flag, len);
	if (to < 0) return 0;
	xlog(XLG_TAPE, XLL_INFO, "wind on: a load asks for block %i, not %i", to, blk);
	tapRewind(tap, to);
	return 1;
}

// Play, as a person pressing the button: a tape sitting at its end starts over,
// else play would do nothing until it is rewound by hand. The button clears a
// Stop pressed by hand; the automatics do not, so they do not come through here.
int tapUserPlay(Tape* tap) {
	tap->userStop = 0;
	tap_rewind_at_end(tap);
	return tap_play(tap, 0);
}

// Flash loading hands a block over without the tape ever moving, so a loader
// that follows the rom's part has to be given the tape at the moment it starts
// listening: a fixed lead-in either cuts into its own set-up or lets the block
// run past it. tapArmPlay leaves the tape standing on the block, and it is
// pressed when the loader's reads begin - the reads the detector starts a
// tape on, not just any read: a game between two loads reads the keys in
// shapes not known for a key scan (Dragon Breed's ENTER).
void tapArmPlay(Tape* tap) {
	if (!tap->userStop)
		tap->armed = 1;
}

// A pulse is still to come on the tape: a pause playing now is a gap before it
static int tap_pulse_ahead(Tape* tap) {
	for (int b = tap->block, p = tap->pos; b < tap->blkCount; b++, p = 0) {
		TapeBlock* blk = &tap->blkData[b];
		for (; p < blk->sigCount; p++)
			if (!TAP_VOL_PAUSE(blk->data[p].vol)) return 1;
	}
	return 0;
}

// Auto play / stop, after Fuse's loader_detect_loader(). Ten reads in a row
// within 500 T of each other, from the same place with one register moved,
// start a stopped tape: an edge loop moves its counter and that is all (ZXMAK2
// asks the same; DeciLoad counts in D and reloads it), where code that samples
// the port for a signal stores what it reads (Popeye 3's title, which
// Spectaculator leaves the tape stopped for), and a loop that moves nothing is
// waiting for a key (Insult's LD A,#7F / IN / RRCA / JR C). Nor does a read
// the playing tape would take for no loader's: B jumping, or what the IN read
// alone moving.
// Started, it would stop a frame later and start again, every frame
// (Overlander's IN A,(C) from a table of half-rows, B #FB / #BF). A tape flash
// loading armed is pressed by such a read as before: play disarms it, so it
// is pressed once, and auto play may be off. Not every loader
// counts: Styx calls a one-read edge test, so a read whose code tests the ear
// bit is a loader's too. A keyboard scan never starts the tape, however it
// steps B (Black Tiger's key definition), and the rom's edge routine never
// does: the trap serves it. Nor does any other read from rom: TR-DOS calls the
// 48 rom's BREAK-KEY over and over while it works the disk.
// Fuse stops a playing tape on two reads in a row unlike a loader's. Here it
// takes a whole frame of reads unlike a loader's, and none like it: an interrupt
// that scans the keys halfway through a load (Joe Blade 2), or a loader whose B
// jumps between its ear tests (Speedlock), would otherwise stop the tape in the
// middle of a pulse. The test for a loader's read is looser here than for a
// start: a wrong stop costs a load, a wrong start only a play. But once a read
// unlike a loader's has come, the loose test has to be met as a loader polls -
// dozens of times in the frame, not a few: a game that reads its keys from a
// table (Shadow Warriors) reads two of one half-row a few hundred T apart, the
// table's byte counting down in D, and held the tape to the end of its last
// pause, 48 s in fast mode. A loader busy
// between blocks, or unpacking what it has read (DeciLoad with ZX0), reads
// nothing, and is waited for. Basic between two LOADs does stop it, as in Fuse:
// the pilot is kept for a loader that sits out the rom's second of LD-WAIT
// (Saigon Combat Unit's). Nor does a key scan stop it in a pause: a deck plays
// the whole gap, and a loader may time it. Once the next pulses come and only
// the keys are read, the loader has gone - and in the last pause on the tape
// there is nothing to wait for (Destiny Mission's 27 s after its game): the tape
// goes to its end, where "Rewind at end" and the next tape of a set look for it. A loop
// that moves nothing but the register its IN wrote, which holds what it read, is
// waiting for a key on a playing tape too (Donald's Alphabet Chase's SPACE).
// That register is inReg (A 0, B..L 1..6), -1 for none: OTLA reads by IN F,(C)
// and counts in A.
void tapDetectLoader(Tape* tap, int tick, int pc, const unsigned char* regs, int inReg, int kind, int fromRam) {
	int tickDiff = tick - tap->detectLastTick;
	int bDiff = (regs[1] - tap->detectRegs[1]) & 0xff;
	int step = (bDiff == 1) || (bDiff == 0xff);
	// one register alone, the loop's counter, moved since a read from the same place
	int moved = 0;
	int idle = (pc == tap->detectLastPc);
	for (int i = 0; i < 7; i++) {
		int m = (regs[i] != tap->detectRegs[i]);
		moved += m;
		if (m && (i != inReg))
			idle = 0;
	}
	int turn = (pc == tap->detectLastPc) && (moved == 1);
	int loose = (kind != TAPE_RD_KEYS) && (tickDiff <= 1000) && (step || !bDiff) && !idle;
	tap->detectLastTick = tick;
	tap->detectLastPc = pc;
	memcpy(tap->detectRegs, regs, 7);
	if (tap->rec) return;
	if (tap->on) {
		// once a read unlike a loader's has come, the loose test answers for
		// the loader only when it is met as often as a loader polls
		if (loose && tap->alien && (++tap->looseReads < TAPE_LOOSE_READS))
			loose = 0;
		int loader = (kind == TAPE_RD_EDGE) || (kind == TAPE_RD_EAR) || loose;
		if (loader) {
			tap->alien = 0;
			tap->loaderReads++;		// fast loading's too: where the loader left
		} else if (!tap->detectOn) {
			return;
		} else if ((kind == TAPE_RD_KEYS) && TAP_VOL_PAUSE(tap->volPlay) && tap_pulse_ahead(tap)) {
			return;
		} else if (!tap->alien) {
			tap->alien = 1;
			tap->detectAlien = tick;
			tap->looseReads = 0;
		} else if (tick - tap->detectAlien > TAPE_GONE_TICKS) {
			xlog(XLG_TAPE, XLL_INFO, "auto stop: the tape port is read as no loader reads it");
			if (TAP_VOL_PAUSE(tap->volPlay) && !tap_pulse_ahead(tap)) {
				// not tapNextBlock(): its blkChange marks the tape as in use, and the title
				// and the saves would leave a snapshot opened meanwhile for the tape
				tape_settle(tap);
				tap->tail = 0;
				tap->block = tap->blkCount;
				tap->pos = 0;
			}
			tapStop(tap);
		}
	} else if (tap->armed && (kind == TAPE_RD_EAR)) {
		// The arm is flash loading's own doing, so it answers whether or
		// not "auto play / stop" is on; stop by hand still blocks it,
		// through tapArmPlay. A read that tests the ear bit plays it at
		// once: a loader may go on with the rom's edge routine, whose
		// reads are not counted (Licence to Kill jumps into #05EC from its
		// copy of LD-BYTES).
		tapPlay(tap);
	} else if ((tap->detectOn || tap->armed) && (kind != TAPE_RD_EDGE) && (kind != TAPE_RD_KEYS) && (tickDiff <= 500)
			&& ((kind == TAPE_RD_EAR) || (turn && fromRam && (loose || tap->armed)))) {
		if (++tap->detectReads >= 10) {
			if (tap->detectOn && tap_next_at_end(tap)) {
				tap->detectReads = 0;
				return;
			}
			if (tap->detectOn)
				tap_rewind_at_end(tap);
			tapPlay(tap);
		}
	} else {
		tap->detectReads = 0;
	}
}

// Fast loading counted the turns of an edge loop instead of running them: to
// the detector they were a loader's reads, as Fuse's acceleration has it
void tap_detect_skipped(Tape* tap, int tick, int regB) {
	tap->detectLastTick = tick;
	tap->detectRegs[1] = regB & 0xff;
	tap->alien = 0;
}

// A block the rom's LD-BYTES reads: standard timings, and bytes in it
int tap_block_rom(TapeBlock* blk) {
	return blk->hasBytes && (blk->plen == PILOTLEN) && (blk->s1len == SYNC1LEN) && (blk->s2len == SYNC2LEN)
		&& (blk->len0 == SIGN0LEN) && (blk->len1 == SIGN1LEN);
}

static int tap_near(int len, int std) {
	return (len > std - std / 10) && (len < std + std / 10);
}

int tap_block_plain(TapeBlock* blk) {
	const int cnt = tap_block_bytes(blk);
	if (!blk->hasBytes || (cnt < 2) || (cnt > 0xffff) || (blk->sigCount - blk->dataPos - cnt * 16 > 2)) return 0;
	if (!tap_near(blk->plen, PILOTLEN) || !tap_near(blk->len0, SIGN0LEN) || !tap_near(blk->len1, SIGN1LEN)) return 0;
	for (int i = blk->dataPos; i < blk->dataPos + cnt * 16; i += 2) {
		const unsigned size = blk->data[i].size;
		if (((size != (unsigned)blk->len0) && (size != (unsigned)blk->len1)) || (blk->data[i + 1].size != blk->data[i].size)) return 0;
	}
	return 1;
}

void tapRec(Tape* tap) {
	tape_settle(tap);
	xlog(XLG_TAPE, XLL_INFO, "record");
	tap->userStop = 0;
	tap->on = 1;
	tap->rec = 1;
	tap->wait = 1;
	tap->levRec = 1;
	tap->oldRec = 1;
	blkClear(&tap->tmpBlock);
}

// Where a playing tape stands, carried from a copy of the same image: what a
// caller winding the machine back has to put back itself.
int tap_same_image(const Tape* a, const Tape* b) {
	return (a->blkData == b->blkData) && (a->blkCount == b->blkCount);
}

void tap_copy_pos(Tape* dst, const Tape* src) {
	dst->nsCalm = 0;			// worked out again at the next tapSync()
	dst->nsLazy = src->nsLazy;
	dst->on = src->on;
	dst->tail = src->tail;
	dst->wait = src->wait;
	dst->isData = src->isData;
	dst->armed = src->armed;
	dst->block = src->block;
	dst->pos = src->pos;
	dst->sigLen = src->sigLen;
	dst->tickAcc = src->tickAcc;
	dst->volPlay = src->volPlay;
	dst->detectLastTick = src->detectLastTick;
	dst->detectLastPc = src->detectLastPc;
	memcpy(dst->detectRegs, src->detectRegs, sizeof(dst->detectRegs));
	dst->detectReads = src->detectReads;
}

void tapRewind(Tape* tap, int blk) {
	tape_settle(tap);
	xlog(XLG_TAPE, XLL_INFO, "rewind to block %i of %i", blk, tap->blkCount);
	tap->armed = 0;
	tap->paused.ok = 0;
	tap->userStop = 0;
	tap->wantNext = 0;
	if (blk < tap->blkCount) {
		tap->block = blk;
		tap->pos = 0;
	} else {
		tapStop(tap);
	}
}

// nothing more to play once this block is done: it is the last one, or the one
// after it is marked to stop on - by the user, or by the image for a 48K
static int tap_stops_after(Tape* tap) {
	if ((tap->block + 1) >= tap->blkCount) return 1;
	TapeBlock* nxt = &tap->blkData[tap->block + 1];
	return nxt->breakPoint || (nxt->stop48 && tap->is48);
}

// The ns tapSync() only counted, at speed 100
static void tap_take_lazy(Tape* tap) {
	tap->tickAcc += (long long)tap->nsLazy * TAPE_TICKS_PER_NS;
	tap->nsLazy = 0;
}

// How many ns can pass before the pulse the tape stands in ends: until then
// tapSync() would only count. Not while recording, nor at any other speed.
static void tap_calm(Tape* tap) {
	long long tpn = TAPE_TICKS_PER_NS;
	int sig = (tap->sigLen < (1 << 28)) ? tap->sigLen : (1 << 28);
	tap->nsCalm = 0;
	if (tap->rec || (tap->speed != 100) || (tpn <= 0) || (sig < 1)) return;
	long long room = ((long long)sig << TAPE_RATE_BITS) - tap->tickAcc;
	long long n = (room + tpn - 1) / tpn;
	tap->nsCalm = (n < (1 << 30)) ? (int)n : (1 << 30);
}

// Before anything reads or moves where the tape stands: the ns counted are
// played, and counting starts over at the next tapSync()
void tape_settle(Tape* tap) {
	if (tap->nsLazy)
		tap_sync_slow(tap, 0);
	tap->nsCalm = 0;
}

// sigLen as it would stand with the counted ns played, without playing them
int tape_sig_len(Tape* tap) {
	return tap->sigLen - (int)((tap->tickAcc + (long long)tap->nsLazy * TAPE_TICKS_PER_NS) >> TAPE_RATE_BITS);
}

TapePos tape_pos(Tape* tap) {
	tape_settle(tap);
	TapePos p;
	p.block = tap->block;
	p.pos = tap->pos;
	p.sigLen = tap->sigLen;
	p.tickAcc = tap->tickAcc;
	return p;
}

long long tape_played(Tape* tap, TapeCount* cnt) {
	if ((tap->block < 0) || (tap->block >= tap->blkCount)) return 0;
	const TapeBlock* blk = &tap->blkData[tap->block];
	const int pos = (tap->pos < blk->sigCount) ? tap->pos : blk->sigCount;
	if ((cnt->data != blk->data) || (cnt->pos > pos)) {
		cnt->data = blk->data;
		cnt->pos = 0;
		cnt->ticks = 0;
	}
	while (cnt->pos < pos) cnt->ticks += blk->data[cnt->pos++].size;
	// what is left of the last of them; a stopped tape keeps it aside, sigLen runs on
	int left = 0;
	if (pos && tap->on && !tap->tail) left = tape_sig_len(tap);
	else if (pos && !tap->on && tap->paused.ok && (tap->paused.block == tap->block) && (tap->paused.pos == tap->pos)) left = tap->paused.sigLen;
	const long long res = cnt->ticks - ((left > 0) ? left : 0);
	return (res > 0) ? res : 0;
}

// Play from level vol with no lead-in: a block that runs straight on from one
// the rom trap handed over
int tap_play_on(Tape* tap, int vol) {
	int on = tapPlay(tap);
	tap->sigLen = 0;
	tap->volPlay = vol & 0xff;
	return on;
}

void tape_set_speed(Tape* tap, int speed) {
	tape_settle(tap);
	tap->speed = speed;
}

// the automatics play what the rom trap cannot read and stop before a block it
// reads: it reads that one when asked (Fuse)
static int tap_trap_stops(Tape* tap, int blk) {
	return tap->autoPlay && tap->flash && (blk < tap->blkCount) && tap_block_rom(&tap->blkData[blk]);
}

void tap_sync_slow(Tape* tap, int ns) {
	tap_take_lazy(tap);
	// rounded in the rate, not in the sum: the same time in any pieces makes the same ticks
	tap->tickAcc += ns * (TAPE_TICKS_PER_NS * tap->speed / 100);
	int ticks = (int)(tap->tickAcc >> TAPE_RATE_BITS);
	int sig;
	tap->tickAcc &= (1LL << TAPE_RATE_BITS) - 1;
	if (tap->on) {
		if (tap->rec && x_media_spec) {
			// a guessed frame writes no medium; a recording waiting for its first edge writes none
			if ((tap->oldRec != tap->levRec) || (!tap->wait && (tap->tmpBlock.sigCount > 0)))
				x_media_wanted++;
		} else if (tap->rec) {
			if (tap->wait) {
				if (tap->oldRec != tap->levRec) {
					tap->oldRec = tap->levRec;
					tap->wait = 0;
					blkAddPulse(&tap->tmpBlock,0,-1);
				}
			} else {
				if (tap->oldRec != tap->levRec) {
					tap->oldRec = tap->levRec;
					blkAddPulse(&tap->tmpBlock,ticks,-1);
				} else if (tap->tmpBlock.sigCount > 0) {
					tap->tmpBlock.data[tap->tmpBlock.sigCount - 1].size += ticks;
					if (tap->tmpBlock.data[tap->tmpBlock.sigCount - 1].size > TAPE_PAUSE_TICKS) {
						tap->tmpBlock.sigCount--;
						tapStoreBlock(tap);
					}
				}
			}
		} else if (tap->blkCount > 0) {
			tap->sigLen -= ticks;
			while ((tap->sigLen < 1) && tap->on) {
				if (tap->pos >= (int)tap->blkData[tap->block].sigCount) {
					// the automatics stop short of a block the rom trap reads
					// (below); one that follows a pulse with no pause stops
					// after the run-out too: a stopped tape is not heard, so
					// the edge would hang on the last pulse's level (AGAS)
					int romNext = tap_trap_stops(tap, tap->block + 1) && !TAP_VOL_PAUSE(tap->volPlay);
					if ((tap_stops_after(tap) || romNext) && !tap->tail) {
						// A pulse is a level held, so the one the last pulse ends
						// on is a level change of its own - and a loader reading
						// the last byte of a block is waiting for exactly that.
						// Stopping on the pulse swallowed it, so run the tape out
						// at the new level the way it would past the recording.
						if (romNext)
							xlog(XLG_TAPE, XLL_INFO, "auto stop after the run-out: block %i is the rom trap's", tap->block + 1);
						tap->tail = 1;
						tap->volPlay = (tap->volPlay & 0x80) ? 0x7f : 0x80;	// silence, the way a pause is written
						tap->sigLen += TAPE_TAIL_TICKS;
					} else {
						tap->blkChange = 1;
						tap->block++;
						tap->pos = 0;
						if (tap->tail) {
							tap->tail = 0;
							tapStop(tap);
						} else if (tap_trap_stops(tap, tap->block)) {
							xlog(XLG_TAPE, XLL_INFO, "auto stop: block %i is the rom trap's", tap->block);
							tapStop(tap);
						}
						tap->xirq(IRQ_TAP_BLK, tap->xptr);
					}
				} else {
					sig = tap->volPlay;
					tap->sigLen += tap->blkData[tap->block].data[tap->pos].size;
					tap->volPlay = tap->blkData[tap->block].data[tap->pos].vol;
					tap->pos++;
					if (tap->xen && ((sig ^ tap->volPlay) & 0x80)) {	// signal changed
						tap->xirq(tap->volPlay & 0x80 ? IRQ_TAP_1 : IRQ_TAP_0, tap->xptr);
					}
				}
			}
		} else {
			tap->sigLen -= ticks;
			while (tap->sigLen < 1) {
				tap->volPlay = 0x7f;
				// tap->volPlay = (tap->volPlay & 0x80) ? 0x7f : 0x81;
				tap->sigLen += TAPTPS / 2; // 5e5;	// .5 sec
			}
		}
	} else {
		// tape stoped
		tap->sigLen -= ticks;
		while (tap->sigLen < 1) {
			tap->volPlay = 0x81;
			// tap->volPlay = (tap->volPlay & 0x80) ? 0x7f : 0x81;
			tap->sigLen += TAPTPS / 2; // 5e5;	// .5 sec
		}
	}
	tap_calm(tap);
}

void tapNextBlock(Tape* tap) {
	tape_settle(tap);
	tap->tail = 0;
	tap->block++;
	tap->pos = 0;
	tap->blkChange = 1;
	if (tap->block < tap->blkCount) {
		tap->blkData[tap->block].vol = 0;
		tap->volPlay = 0x7f;
	} else {
		// past the last block: stay there. "Rewind at end" is acted on when a
		// load asks for the tape again (tap_rewind_at_end), not at the end.
		tapStop(tap);
	}
	tap->xirq(IRQ_TAP_BLK, tap->xptr);
}

// add file to tape

TapeBlock makeTapeBlock(unsigned char* ptr, int ln, int hd) {
	TapeBlock nblk;
	int i;
	unsigned char tmp;
	unsigned char crc;
	nblk.plen = PILOTLEN;
	nblk.s1len = SYNC1LEN;
	nblk.s2len = SYNC2LEN;
	nblk.len0 = SIGN0LEN;
	nblk.len1 = SIGN1LEN;
	nblk.breakPoint = 0;
	nblk.stopMark = 0;
	nblk.stop48 = 0;
	nblk.hasBytes = 1;
	nblk.isHeader = 0;
	nblk.sigCount = 0;
	nblk.pulses = 0;
	nblk.full = 0;
	nblk.data = NULL;
	nblk.vol = 0;
	if (hd) {
		nblk.pdur = 8063;
		nblk.isHeader = 1;
		crc = 0x00;
	} else {
		nblk.pdur = 3223;
		crc = 0xff;
	}
	for (i = 0; i < nblk.pdur; i++)
		blkAddPulse(&nblk,nblk.plen,-1);
	if (nblk.s1len != 0)
		blkAddPulse(&nblk,nblk.s1len,-1);
	if (nblk.s2len != 0)
		blkAddPulse(&nblk,nblk.s2len,-1);
	nblk.dataPos = nblk.sigCount;
	blkAddByte(&nblk,crc,0,0);
	for (i = 0; i < ln; i++) {
		tmp = *ptr;
		crc ^= tmp;
		blkAddByte(&nblk,tmp,0,0);
		ptr++;
	}
	blkAddByte(&nblk,crc,0,0);
	return nblk;
}

// A file as a header and a data block. len, p1 and p2 are the header's own
// words: the data's length, then what the type makes of the other two (a
// program: autostart line, length without the variables; code: address)
void tapAddFile(Tape* tap, const char* nm, int tp, unsigned short len, unsigned short p1, unsigned short p2, unsigned char* ptr, int hdr) {
	TapeBlock block;
	if (hdr) {
		unsigned char hdbuf[19];
		hdbuf[0] = tp & 0xff;
		memset(hdbuf + 1,' ',10);
		memcpy(hdbuf + 1, nm, (strlen(nm) < 10) ? strlen(nm) : 10);
		hdbuf[11] = len & 0xff; hdbuf[12] = ((len & 0xff00) >> 8);
		hdbuf[13] = p1 & 0xff; hdbuf[14] = ((p1 & 0xff00) >> 8);
		hdbuf[15] = p2 & 0xff; hdbuf[16] = ((p2 & 0xff00) >> 8);
		block = makeTapeBlock(hdbuf,17,1);
		tap_take_block(tap, &block);
		blkClear(&block);
	}
	block = makeTapeBlock(ptr, len, 0);
	tap_take_block(tap, &block);
	blkClear(&block);
}

// A block past its first room gives its signals and is left empty; a smaller one is copied,
// so no first room stays. A full block, or one the tape cannot take, ends the reading.
// 1 if it went on the tape.
int tap_take_block(Tape* tap, TapeBlock* block) {
	if (block->full) tap->full = 1;
	if (block->sigCount == 0) return 0;
	if (tape_full(tap->blkCount, TAPE_BLK_STEP)) {
		TapeBlock* list = (TapeBlock*)realloc(tap->blkData, tape_room(tap->blkCount + 1, TAPE_BLK_STEP) * sizeof(TapeBlock));
		if (!list) {
			tap->full = 1;
			return 0;
		}
		tap->blkData = list;
	}
	TapeBlock blk = *block;
	size_t size = blk.sigCount * sizeof(TapeSignal);
	if (blk.sigCount > TAPE_SIG_STEP) {
		blk.data = (TapeSignal*)realloc(block->data, size);	// its own size: the room may be twice that
		if (!blk.data) blk.data = block->data;
		block->data = NULL;
		block->sigCount = 0;
	} else {
		blk.data = (TapeSignal*)malloc(size);
		if (!blk.data) {
			tap->full = 1;
			return 0;
		}
		memcpy(blk.data, block->data, size);
	}
	blk.full = 0;
	tap->changed = 1;		// a loader clears it again as it names the tape
	tap->edits++;
	blk.fileBlock = -1;			// the reader's to say (tape_number_new)
	blk.fileLast = -1;
	strcpy(blk.text, tap->blkText);
	blk.textUtf8 = tap->blkUtf8 ? 1 : 0;

	long long total = 0;
	for (int i = 0; i < blk.sigCount; i++)
		total += blk.data[i].size;		// total time (ticks)
	blk.ticks = total;
	total /= TAPTPS;
	blk.time = (total > INT_MAX) ? INT_MAX : (int)total;	// seconds

	tap->blkCount++;
	tap->blkData[tap->blkCount - 1] = blk;

	tap->newBlock = 1;
	return 1;
}

void tape_set_caps(long long base, int block) {
	tape_sigs_base = base;
	tape_block_sigs = block;
}

long long tape_sigs_max(long long fsize) {
	if (fsize < 0) fsize = 0;
	if (fsize > TAPE_SIGS_TOP / TAPE_SIGS_BYTE) fsize = TAPE_SIGS_TOP / TAPE_SIGS_BYTE;
	long long max = tape_sigs_base + fsize * TAPE_SIGS_BYTE;
	return (max < TAPE_SIGS_TOP) ? max : TAPE_SIGS_TOP;
}

// numbered by its file: as it was read, or saved since (saveTAP)
static int tape_numbered(const Tape* tap) {
	return (tap->fileBlocks > 0) && !tap->changed;
}

int tape_file_block(const Tape* tap, int block) {
	if (!tape_numbered(tap)) return block;
	if ((block >= 0) && (block < tap->blkCount) && (tap->blkData[block].fileBlock >= 0))
		return tap->blkData[block].fileBlock;
	return tap->fileBlocks;
}

int tape_block_of_file(const Tape* tap, int num) {
	if (!tape_numbered(tap)) return (num <= tap->blkCount) ? num : -1;
	if (num > tap->fileBlocks) return -1;
	int i;
	// one that has it: a TZX's calls and jumps play out of order, and a block open over a call
	// spans numbers that are other blocks'
	for (i = 0; i < tap->blkCount; i++)
		if ((tap->blkData[i].fileBlock == num) || (tap->blkData[i].fileLast == num)) return i;
	if ((num >= 0) && (num < tap->fileNexts) && (tap->fileNext[num] >= 0)) return tap->fileNext[num];
	for (i = 0; i < tap->blkCount; i++)
		if ((tap->blkData[i].fileBlock <= num) && (tap->blkData[i].fileLast >= num)) return i;
	for (i = 0; i < tap->blkCount; i++)
		if (tap->blkData[i].fileLast >= num) return i;
	return tap->blkCount;
}

static int blk_pulses(const TapeBlock* blk) {
	int n = 0;
	for (int i = 0; i < blk->sigCount; i++)
		if (!TAP_VOL_PAUSE(blk->data[i].vol)) n++;
	return n;
}

void tape_number_start(Tape* tap, TapeNumber* num) {
	num->first = -1;
	num->last = -1;
	num->pulses = 0;
	num->counted = 0;
	num->was = tap->blkCount;
}

// the pending block's pulses: only what came since the last step is counted
static int pending_pulses(Tape* tap, TapeNumber* num, int fresh) {
	const TapeBlock* blk = &tap->tmpBlock;
	int n = num->pulses;
	if (fresh || (blk->sigCount < num->counted)) {
		n = 0;
		num->counted = 0;
	}
	for (int i = num->counted; i < blk->sigCount; i++)
		if (!TAP_VOL_PAUSE(blk->data[i].vol)) n++;
	num->counted = blk->sigCount;
	return n;
}

// The blocks the step closed are numbered: the first holds what was pending before it
void tape_number_new(Tape* tap, TapeNumber* num, int at) {
	int was = num->was;
	num->was = tap->blkCount;
	for (int i = was; i < tap->blkCount; i++) {
		TapeBlock* blk = &tap->blkData[i];
		if ((i == was) && (num->first >= 0)) {
			blk->fileBlock = num->first;
			// at's pulses went in with it, or only a pause that closed it
			blk->fileLast = (blk_pulses(blk) > num->pulses) ? at : (num->last >= 0) ? num->last : num->first;
		} else {
			blk->fileBlock = at;
			blk->fileLast = at;
		}
	}
	int now = pending_pulses(tap, num, tap->blkCount > was);
	if (tap->tmpBlock.sigCount == 0) {
		tape_number_start(tap, num);
		return;
	}
	if ((tap->blkCount > was) || (num->first < 0)) {
		num->first = at;
		num->last = now ? at : -1;
	} else if (now > num->pulses) {
		num->last = at;
	}
	num->pulses = now;
}

void tape_number_each(Tape* tap) {
	for (int i = 0; i < tap->blkCount; i++) {
		tap->blkData[i].fileBlock = i;
		tap->blkData[i].fileLast = i;
	}
	tap->fileBlocks = tap->blkCount;
	tape_drop_next(tap);
}

void tape_number_flow(Tape* tap, const TapeReach* reach, int cnt) {
	int* next = (cnt > 0) ? (int*)malloc(cnt * sizeof(int)) : NULL;
	tape_drop_next(tap);
	if (!next) return;
	for (int i = 0; i < cnt; i++) {
		int n = reach[i].block;
		// all that was pending had played: the block after the one it went into
		if ((n >= 0) && (n < tap->blkCount) && reach[i].pulses && (tap->blkData[n].pulses <= reach[i].pulses)) n++;
		next[i] = n;
	}
	tap->fileNext = next;
	tap->fileNexts = cnt;
}

// --- the deck as it is (tape_pack) ---
//
// "XTAP", 1, the blocks' count, the last level heard and the label recorded blocks get, a
// table of the commonest pulses, the blocks, the one being recorded. A pulse is a number
// in the table, 255 and the pulse itself for one that is not in it. Little endian.

#define DECK_VER	1
#define DECK_PULSES	255
#define DECK_MAX	(8 << 20)	// bytes packed: some 500K of tape
#define DECK_SIGS_MAX	(1 << 24)	// pulses
#define DECK_HEAD	(2 + 7 * 4 + TAPE_TEXT_LEN + 4)	// a block without its pulses

typedef struct {
	int cnt;			// pulses in the table
	TapeSignal sig[DECK_PULSES];
	short slot[1024];		// ...by hash, -1 free
} deckTab;

typedef struct {
	const unsigned char* data;
	size_t len;
	size_t pos;
	int bad;
	int cnt;
	int sigs;			// pulses so far
	TapeSignal sig[DECK_PULSES];
} deckIn;

// zeros past its end
static void deck_put_text(szxBuf* o, const char* str) {
	char text[TAPE_TEXT_LEN] = "";
	memcpy(text, str, strnlen(str, sizeof(text) - 1));
	sb_put(o, text, sizeof(text));
}

static void deck_put_pulse(szxBuf* o, const TapeSignal* s) {
	sb_dword(o, s->size);
	sb_byte(o, s->vol);
}

// a pulse's number in the table, put there while it has room
static int deck_pulse(deckTab* tab, const TapeSignal* s, int add) {
	unsigned h = ((s->size * 31 + s->vol) * 2654435761u) >> 22;
	while (tab->slot[h] >= 0) {
		const TapeSignal* t = &tab->sig[tab->slot[h]];
		if ((t->size == s->size) && (t->vol == s->vol)) return tab->slot[h];
		h = (h + 1) & 1023;
	}
	if (!add || (tab->cnt >= DECK_PULSES)) return -1;
	tab->slot[h] = tab->cnt;
	tab->sig[tab->cnt] = *s;
	return tab->cnt++;
}

static void deck_put_block(szxBuf* o, deckTab* tab, const TapeBlock* b) {
	const int nums[7] = {b->plen, b->s1len, b->s2len, b->len0, b->len1, b->dataPos, b->time};
	int i;
	sb_byte(o, b->breakPoint | (b->stopMark << 1) | (b->stop48 << 2) | (b->hasBytes << 3) | (b->isHeader << 4) | (b->vol << 5) | (b->textUtf8 << 6));
	sb_byte(o, 0);
	for (i = 0; i < 7; i++) sb_dword(o, nums[i]);
	deck_put_text(o, b->text);
	sb_dword(o, b->sigCount);
	for (i = 0; (i < b->sigCount) && (o->len <= DECK_MAX); i++) {
		int n = deck_pulse(tab, b->data + i, 0);
		sb_byte(o, (n < 0) ? DECK_PULSES : n);
		if (n < 0) deck_put_pulse(o, b->data + i);
	}
}

unsigned char* tape_pack(Tape* tap, size_t* len) {
	deckTab* tab = (deckTab*)calloc(1, sizeof(deckTab));
	szxBuf o = {NULL, 0, 0, 0};
	long long sigs = tap->tmpBlock.sigCount;
	int i, k;
	*len = 0;
	if (!tab) return NULL;
	tape_settle(tap);
	for (i = 0; i < tap->blkCount; i++) sigs += tap->blkData[i].sigCount;
	if (sigs <= DECK_SIGS_MAX) {
		memset(tab->slot, 0xff, sizeof(tab->slot));
		// the first ones met are the commonest: a ROM's block has some eight in all
		for (i = 0; i <= tap->blkCount; i++) {
			const TapeBlock* b = (i < tap->blkCount) ? tap->blkData + i : &tap->tmpBlock;
			for (k = 0; (k < b->sigCount) && (tab->cnt < DECK_PULSES); k++) deck_pulse(tab, b->data + k, 1);
		}
		sb_put(&o, "XTAP", 4);
		sb_byte(&o, DECK_VER);
		sb_byte(&o, tap->rec | (tap->oldRec << 1) | (tap->blkUtf8 ? 4 : 0));
		deck_put_text(&o, tap->blkText);
		sb_byte(&o, tab->cnt);
		for (i = 0; i < tab->cnt; i++) deck_put_pulse(&o, tab->sig + i);
		sb_dword(&o, tap->blkCount);
		for (i = 0; (i < tap->blkCount) && (o.len <= DECK_MAX); i++) deck_put_block(&o, tab, tap->blkData + i);
		deck_put_block(&o, tab, &tap->tmpBlock);
	}
	free(tab);
	if (o.fail || (o.len > DECK_MAX)) sb_free(&o);
	*len = o.len;
	return o.data;
}

static const unsigned char* deck_get(deckIn* in, size_t n) {
	const unsigned char* p = in->data + in->pos;
	if (in->bad || (n > in->len - in->pos)) {
		in->bad = 1;
		return NULL;
	}
	in->pos += n;
	return p;
}

static int deck_get_byte(deckIn* in) {
	const unsigned char* p = deck_get(in, 1);
	return p ? *p : 0;
}

static unsigned deck_get_int(deckIn* in) {
	const unsigned char* p = deck_get(in, 4);
	return p ? rd_dword(p) : 0;
}

static TapeSignal deck_get_pulse(deckIn* in) {
	TapeSignal s;
	s.size = deck_get_int(in);
	s.vol = deck_get_byte(in);
	if (s.size > TAPE_SIG_MAX) in->bad = 1;
	return s;
}

// room: as blkAddPulse() grows a block, for the one it goes on with
static void deck_get_block(deckIn* in, TapeBlock* b, int room) {
	int* nums[7] = {&b->plen, &b->s1len, &b->s2len, &b->len0, &b->len1, &b->dataPos, &b->time};
	const unsigned char* text;
	unsigned cnt;
	int i, f;
	memset(b, 0, sizeof(TapeBlock));
	f = deck_get_byte(in);
	deck_get_byte(in);
	b->breakPoint = f & 1;
	b->stopMark = (f >> 1) & 1;
	b->stop48 = (f >> 2) & 1;
	b->hasBytes = (f >> 3) & 1;
	b->isHeader = (f >> 4) & 1;
	b->vol = (f >> 5) & 1;
	b->textUtf8 = (f >> 6) & 1;
	for (i = 0; i < 7; i++) *nums[i] = (int)deck_get_int(in);
	text = deck_get(in, TAPE_TEXT_LEN);
	if (text) memcpy(b->text, text, TAPE_TEXT_LEN - 1);
	cnt = deck_get_int(in);
	// a byte a pulse at least
	if (in->bad || (cnt > in->len - in->pos) || (in->sigs + (long long)cnt > DECK_SIGS_MAX)
			|| (b->dataPos < -1) || (b->dataPos > (int)cnt) || (!room && !cnt)) {
		in->bad = 1;
		return;
	}
	if (!cnt) return;
	b->data = (TapeSignal*)malloc((room ? tape_room(cnt, TAPE_SIG_STEP) : cnt) * sizeof(TapeSignal));
	if (!b->data) {
		in->bad = 1;
		return;
	}
	in->sigs += cnt;
	for (i = 0; (i < (int)cnt) && !in->bad; i++) {
		int n = deck_get_byte(in);
		if (n == DECK_PULSES) b->data[i] = deck_get_pulse(in);
		else if (n < in->cnt) b->data[i] = in->sig[n];
		else in->bad = 1;
		if (!in->bad) b->ticks += b->data[i].size;
	}
	b->sigCount = i;
}

int tape_unpack(Tape* deck, const unsigned char* data, size_t len) {
	deckIn* in = (deckIn*)calloc(1, sizeof(deckIn));
	Tape* img = tape_create(NULL, NULL);
	const unsigned char* p;
	int flags = 0, i, ok = 0;
	unsigned cnt;
	if (in && img) {
		in->data = data;
		in->len = len;
		p = deck_get(in, 4);
		if (!p || memcmp(p, "XTAP", 4) || (deck_get_byte(in) != DECK_VER)) in->bad = 1;
		flags = deck_get_byte(in);
		p = deck_get(in, TAPE_TEXT_LEN);
		if (p) memcpy(img->blkText, p, TAPE_TEXT_LEN - 1);
		in->cnt = deck_get_byte(in);
		for (i = 0; (i < in->cnt) && !in->bad; i++) in->sig[i] = deck_get_pulse(in);
		cnt = deck_get_int(in);
		if (!in->bad && cnt && (cnt <= (in->len - in->pos) / DECK_HEAD)) img->blkData = (TapeBlock*)calloc(tape_room(cnt, TAPE_BLK_STEP), sizeof(TapeBlock));
		if (cnt && !img->blkData) in->bad = 1;
		for (i = 0; !in->bad && (i < (int)cnt); i++) {
			deck_get_block(in, img->blkData + i, 0);
			img->blkCount++;
		}
		if (!in->bad) deck_get_block(in, &img->tmpBlock, 1);
		ok = !in->bad;
	}
	if (ok) {
		TapeBlock tmp = img->tmpBlock;
		img->isData = deck->isData;
		tap_take_image(deck, img);	// ...and empties the deck's tmpBlock
		img->tmpBlock.data = NULL;
		deck->tmpBlock = tmp;
		deck->rec = flags & 1;
		deck->oldRec = (flags >> 1) & 1;
		deck->blkUtf8 = (flags >> 2) & 1;
	}
	if (img) tape_destroy(img);
	free(in);
	return ok;
}
