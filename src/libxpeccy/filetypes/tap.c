#include <stdlib.h>
#include "../xlog.h"
#include "filetypes.h"

static int zx_std_siglens[] = {PILOTLEN,SYNC1LEN,SYNC2LEN,SIGN0LEN,SIGN1LEN,0,-1};		// 0->SYNC3LEN

TapeBlock tapDataToBlock(char* data,int len,int* sigLens) {
	TapeBlock blk;
	blk.data = NULL;
	blkClear(&blk);
	int i;
	char* ptr = data;
	char tmp = data[0] & 0x80;	// block type (00:head, 80:data)
	if (sigLens == NULL)
		sigLens = zx_std_siglens;
	blk.plen = sigLens[0];
	blk.s1len = sigLens[1];
	blk.s2len = sigLens[2];
	blk.len0 = sigLens[3];
	blk.len1 = sigLens[4];
	blk.pdur = (sigLens[6] == -1) ? ((tmp == 0) ? 8063 : 3223) : sigLens[6];
	blk.breakPoint = 0;
	blk.hasBytes = 1;
	blk.isHeader = (tmp == 0) ? 1 : 0;
	blk.vol = 1;				// initial volume
	for (i = 0; i < (int)blk.pdur; i++)
		blkAddPulse(&blk, blk.plen,-1);
	if (blk.s1len)
		blkAddPulse(&blk, blk.s1len,-1);
	if (blk.s2len)
		blkAddPulse(&blk, blk.s2len,-1);
	blk.dataPos = blk.sigCount;
	for (i = 0; i < len; i++) {
		blkAddByte(&blk,*ptr,0,0);
		ptr++;
	}
	return blk;
}

int tap_read(Tape* tape, const char* name) {
	FILE* file = fopen(name, "rb");
	if (!file) return ERR_CANT_OPEN;

	unsigned short len;
	char blockBuf[0x10000];
	TapeBlock block;
	const long long size = fgetSize(file);
	long long max = tape_sigs_max(size);
	long long sigs = 0;
	long long got = 0;
	blockBuf[0] = 0;	// an empty entry takes the flag of the one before: a header's for the first
	tapEject(tape);

	while (!feof(file) && (sigs < max) && (tape->blkCount < TAPE_BLOCKS_MAX) && !tape->full) {
		len = fgetw(file);
		if (!feof(file)) {
			int want = len;
			len = (int)fread(blockBuf, 1, len, file);		// a file cut short: what there is
			if (len == want) got += len + 2;
			block = tapDataToBlock(blockBuf, len, NULL);
			blkAddPause(&block, TAPTPS);
			sigs += block.sigCount;
			tap_take_block(tape, &block);
			blkClear(&block);
		}
	}
	if (!feof(file)) {
		const char* why = "many blocks";
		if (sigs >= max) why = "many pulses";
		else if (tape->full) why = "big to hold";
		xlog(XLG_TAPE, XLL_WARN, "tap: too %s, read up to %i blocks", why, tape->blkCount);
	}
	tape_number_each(tape);
	fclose(file);

	tape->isData = 1;
	tape_set_path(tape, name);
	if (got == size) tape->fileGen = tape->gen;

	return ERR_OK;
}

int loadTAP(Computer* comp, const char* name, int drv) {
	return tap_read(comp->tape, name);
}

int saveTAP(Computer* comp, const char* name, int drv) {
	Tape* tape = comp->tape;
	if (!tape->isData) return ERR_TAP_DATA;
	for (int i = 0; i < tape->blkCount; i++) {		// a block's length is 16 bits
		if (tapGetBlockInfo(tape, i).size + 2 > 0xffff) return ERR_TAP_DATA;
	}
	xFileOut out;
	FILE* file = fout_open(&out, name, FOUT_SYNC);
	if (!file) return ERR_CANT_WRITE;

	TapeBlockInfo inf;
	unsigned char blockData[0x10000];

	for (int i = 0; i < tape->blkCount; i++) {
		inf = tapGetBlockInfo(tape, i);
		inf.size += 2;	// +flag +crc
		tapGetBlockData(tape, i, blockData,inf.size);
		fputwLE(file, inf.size);
		fwrite((char*)blockData, inf.size, 1, file);
	}
	int err = fout_close(&out);
	if (err != ERR_OK) return err;

	tape_set_path(tape, name);
	tape->fileGen = tape->gen;
	tape_number_each(tape);		// the file's blocks now

	return ERR_OK;
}
