// Headless tape bench: reads the images mktape.py writes through libxpeccy's own
// TAP, TZX and PZX readers and prints, a section each:
//
//	<img>_blocks	every block as built: pulse lengths, counts, a hash of all pulses
//	<img>_levels	PZX: the level of each block's first pulse, its syncs and first bit
//	<img>_bytes	the bytes decoded back from each block against what mktape wrote
//	<img>_replay	the pulse lengths a loader polling every 16 T at 3.5 MHz measures
//			through tapSync(), block by block
//	tap_wav		test.tap -> saveWAV -> loadWAV -> saveTAP gives the same file
//	tap_long	saveTAP refuses a block a .tap has no room for, the file as it was
//
//	tape-bench <folder>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "filetypes/filetypes.h"

#define CPU_HZ	3500000.0
#define POLL_T	16

#define FNV_START	2166136261u

static unsigned fnv_add(unsigned h, const unsigned char* p, int n) {
	for (int i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
	return h;
}

static Computer* load(const char* dir, const char* name) {
	char path[4096];
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	Computer* comp = compCreate();
	static const struct {const char* ext; int (*read)(Computer*, const char*, int);} readers[] = {
		{".tzx", loadTZX}, {".pzx", loadPZX}};
	const char* ext = strrchr(name, '.');
	int (*read)(Computer*, const char*, int) = loadTAP;
	for (size_t i = 0; ext && (i < sizeof(readers) / sizeof(readers[0])); i++)
		if (!strcmp(ext, readers[i].ext)) read = readers[i].read;
	int err = read(comp, path, 0);
	if (err != ERR_OK) {
		printf("%s: load error %d\n", name, err);
		return NULL;
	}
	return comp;
}

static void print_blocks(Tape* tape) {
	printf("blocks: %d\n", tape->blkCount);
	for (int i = 0; i < tape->blkCount; i++) {
		TapeBlock* b = &tape->blkData[i];
		TapeBlockInfo inf = tapGetBlockInfo(tape, i);
		unsigned h = FNV_START;
		for (int j = 0; j < b->sigCount; j++) {
			unsigned char s[5] = {b->data[j].size & 0xff, (b->data[j].size >> 8) & 0xff,
				(b->data[j].size >> 16) & 0xff, b->data[j].size >> 24, b->data[j].vol};
			h = fnv_add(h, s, 5);
		}
		printf("%2d: sig=%d pilot=%d s1=%d s2=%d l0=%d l1=%d data@%d time=%d hdr=%d bytes=%d stop=%d stop48=%d size=%d",
			i, b->sigCount, b->plen, b->s1len, b->s2len, b->len0, b->len1, b->dataPos, b->time,
			b->isHeader, b->hasBytes, b->stopMark, b->stop48, inf.size);
		if (inf.type == TAPE_HEAD)
			printf(" head=%d '%.10s' dlen=%d par1=%d", inf.htype, (const char*)inf.name, inf.dlen, inf.par1);
		if (inf.text[0]) printf(" text='%s'%s", inf.text, inf.textUtf8 ? " utf8" : "");
		printf(" pulses=%08X\n", h);
		// run-length view of the first pulses
		printf("    head:");
		int j = 0, shown = 0;
		while ((j < b->sigCount) && (shown < 8)) {
			int sz = b->data[j].size, cnt = 1;
			while ((j + cnt < b->sigCount) && (b->data[j + cnt].size == sz)) cnt++;
			printf(" %dx%d", sz, cnt);
			j += cnt;
			shown++;
		}
		printf("%s\n", (j < b->sigCount) ? " ..." : "");
	}
}

// Levels as the image gives them, H or L: the first pulse, and in a data block the
// two before its data (the syncs) and the first of its data. A rom block is L.. H L H.
static void print_levels(Tape* tape) {
	for (int i = 0; i < tape->blkCount; i++) {
		TapeBlock* b = &tape->blkData[i];
		printf("%2d:", i);
		for (int j = 0; j < b->sigCount && j < 4; j++)
			printf(" %c%s", TAP_VOL_LEV(b->data[j].vol) ? 'H' : 'L', TAP_VOL_PAUSE(b->data[j].vol) ? "p" : "");
		if (b->dataPos >= 2)
			printf(" | sync %c %c data %c", TAP_VOL_LEV(b->data[b->dataPos - 2].vol) ? 'H' : 'L',
				TAP_VOL_LEV(b->data[b->dataPos - 1].vol) ? 'H' : 'L', TAP_VOL_LEV(b->data[b->dataPos].vol) ? 'H' : 'L');
		TapeSignal* e = &b->data[b->sigCount - 1];
		printf(" | last %c%s %d\n", TAP_VOL_LEV(e->vol) ? 'H' : 'L', TAP_VOL_PAUSE(e->vol) ? "p" : "", e->size);
	}
	printf("isData=%d\n", tape->isData);
}

// the blocks that carry bytes, in order, against "<len> <fnv>" lines of <img>.bytes
static void check_bytes(Tape* tape, const char* dir, const char* name) {
	char path[4096];
	snprintf(path, sizeof(path), "%s/%s.bytes", dir, name);
	FILE* f = fopen(path, "r");
	if (!f) {
		printf("no %s.bytes\n", name);
		return;
	}
	static unsigned char buf[0x10000];
	for (int i = 0; i < tape->blkCount; i++) {
		TapeBlock* b = &tape->blkData[i];
		if (!b->hasBytes) continue;
		// size counts the bytes between the flag and the checksum
		int n = tapGetBlockData(tape, i, buf, tapGetBlockInfo(tape, i).size + 2);
		unsigned h = fnv_add(FNV_START, buf, n);
		int wlen;
		unsigned wfnv;
		if (fscanf(f, "%d %x", &wlen, &wfnv) != 2) {
			printf("%2d: %d bytes %08X, not written by mktape\n", i, n, h);
			continue;
		}
		printf("%2d: %d bytes %08X %s\n", i, n, h, ((n == wlen) && (h == wfnv)) ? "as written" : "DIFFERS from what was written");
	}
	int wlen;
	unsigned wfnv;
	while (fscanf(f, "%d %x", &wlen, &wfnv) == 2)
		printf("written but not decoded: %d bytes %08X\n", wlen, wfnv);
	fclose(f);
}

// Each block from its start until the tape moves to the next one, the ear sampled
// every POLL_T; lengths within 8 T of each other count as one.
static void replay(Tape* tape) {
	double nsPerT = 1e9 / CPU_HZ;
	for (int blk = 0; blk < tape->blkCount; blk++) {
		tapRewind(tape, blk);
		tape->on = 0;
		tapPlay(tape);
		long long tick = 0, lastT = 0;
		double acc = 0;
		int lastLev = tape->volPlay & 0x80;
		int edges = 0;
		#define NH 32
		long long hv[NH];
		int hc[NH], hn = 0;
		while (tape->on && (tape->block == blk) && (tick < 200000000LL)) {
			acc += POLL_T * nsPerT;
			int ns = (int)acc;
			acc -= ns;
			tapSync(tape, ns);
			tick += POLL_T;
			int lev = tape->volPlay & 0x80;
			if (lev == lastLev) continue;
			long long d = tick - lastT;
			lastT = tick;
			lastLev = lev;
			edges++;
			int k = 0;
			while ((k < hn) && ((hv[k] > d + 8) || (hv[k] < d - 8))) k++;
			if ((k == hn) && (hn < NH)) {
				hv[hn] = d;
				hc[hn++] = 0;
			}
			if (k < hn) hc[k]++;
		}
		printf("%2d: %d edges:", blk, edges);
		for (int k = 0; k < hn; k++) printf(" %lldTx%d", hv[k], hc[k]);
		printf("\n");
	}
}

// the whole file, -1 when it cannot be read
static long read_file(const char* path, unsigned char** data) {
	FILE* f = fopen(path, "rb");
	if (!f) return -1;
	long n = (long)fgetSize(f);
	*data = malloc(n ? n : 1);
	n = (long)fread(*data, 1, n, f);
	fclose(f);
	return n;
}

static void wav_round_trip(Computer* comp, const char* dir) {
	char tap[4096], wav[4096], back[4096];
	snprintf(tap, sizeof(tap), "%s/test.tap", dir);
	snprintf(wav, sizeof(wav), "%s/test.wav", dir);
	snprintf(back, sizeof(back), "%s/back.tap", dir);
	if (saveWAV(comp, wav, 0) != ERR_OK) {
		printf("saveWAV failed\n");
		return;
	}
	Computer* c2 = compCreate();
	if (loadWAV(c2, wav, 0) != ERR_OK) {
		printf("loadWAV failed\n");
		return;
	}
	printf("wav: %d blocks\n", c2->tape->blkCount);
	if (saveTAP(c2, back, 0) != ERR_OK) {
		printf("saveTAP failed\n");
		return;
	}
	unsigned char *a, *b;
	long na = read_file(tap, &a), nb = read_file(back, &b);
	long i = 0;
	while ((i < na) && (i < nb) && (a[i] == b[i])) i++;
	if ((na == nb) && (i == na))
		printf("tap -> wav -> tap: identical, %ld bytes\n", na);
	else
		printf("tap -> wav -> tap: DIFFERS at byte %ld (%ld vs %ld bytes)\n", i, na, nb);
	compDestroy(c2);
}

static void print_tmp(const char* what, Tape* tap) {
	printf("%s: blocks %d wait %d rec", what, tap->blkCount, tap->wait);
	for (int i = 0; i < tap->tmpBlock.sigCount; i++)
		printf(" %d", tap->tmpBlock.data[i].size);
	printf("\n");
}

// A recording's part stored for a save and taken back when there is no save: the
// tape as it was, the part the recording's again, with what came in since after it
static void rec_unstore(void) {
	printf("== rec_unstore\n");
	Tape* tap = tape_create(NULL, NULL);
	tap->rec = 1;
	tap->on = 1;
	for (int i = 0; i < 5; i++)
		blkAddPulse(&tap->tmpBlock, 100 + i, -1);
	tapStoreBlock(tap);
	print_tmp("stored", tap);
	blkAddPulse(&tap->tmpBlock, 0, -1);		// edges the recording took meanwhile
	blkAddPulse(&tap->tmpBlock, 200, -1);
	tapUnstoreBlock(tap);
	print_tmp("back", tap);
	tapStoreBlock(tap);
	tapUnstoreBlock(tap);
	print_tmp("nothing since", tap);
	// it grows on as blkAddPulse grows it
	for (int i = 0; i < 0x10000; i++)
		blkAddPulse(&tap->tmpBlock, 1, -1);
	printf("grown %d\n", tap->tmpBlock.sigCount);
	tape_destroy(tap);
}

// a block of len bytes after a short one, saved over a file that is there: past 16 bits of
// length nothing is written
static void tap_long(const char* dir) {
	static const int len[] = {65535, 65536, 70000, 1100000};
	char path[4096];
	snprintf(path, sizeof(path), "%s/long.tap", dir);
	printf("== tap_long\n");
	for (int i = 0; i < 4; i++) {
		Computer* comp = compCreate();
		char* data = (char*)malloc(len[i]);
		for (int j = 0; j < len[i]; j++) data[j] = (char)(0xff ^ (j * 7));
		FILE* f = fopen(path, "wb");
		if (f) {
			fputs("old", f);
			fclose(f);
		}
		TapeBlock blk = tapDataToBlock(data, 19, NULL);
		tap_add_block(comp->tape, blk);
		blkClear(&blk);
		blk = tapDataToBlock(data, len[i], NULL);
		tap_add_block(comp->tape, blk);
		blkClear(&blk);
		comp->tape->isData = 1;
		int err = saveTAP(comp, path, 0);
		unsigned char* back = NULL;
		long n = read_file(path, &back);
		printf("%d bytes: %s, the file %ld bytes%s\n", len[i], (err == ERR_OK) ? "saved" : (err == ERR_TAP_DATA) ? "refused" : "another error",
			n, ((err == ERR_OK) && (n == len[i] + 23) && !memcmp(back + 23, data, len[i])) ? ", as it was" : "");
		free(back);
		free(data);
		compDestroy(comp);
	}
	remove(path);
}

static int same_block(const TapeBlock* a, const TapeBlock* b) {
	if ((a->sigCount != b->sigCount) || (a->dataPos != b->dataPos) || (a->hasBytes != b->hasBytes) || (a->isHeader != b->isHeader)
		|| (a->vol != b->vol) || (a->breakPoint != b->breakPoint) || (a->stopMark != b->stopMark) || (a->stop48 != b->stop48)
		|| (a->textUtf8 != b->textUtf8) || (a->time != b->time) || (a->len0 != b->len0) || (a->len1 != b->len1)
		|| (a->plen != b->plen) || (a->s1len != b->s1len) || (a->s2len != b->s2len) || strcmp(a->text, b->text)) return 0;
	for (int i = 0; i < a->sigCount; i++)
		if ((a->data[i].size != b->data[i].size) || (a->data[i].vol != b->data[i].vol)) return 0;
	return 1;
}

// the deck as a netplay guest gets it: the same tape and recording, and a damaged one never taken half
static void deck_pack(const char* dir) {
	static const char* file[] = {"test.tap", "test.tzx", "test.pzx", "test3.pzx", NULL};
	printf("== deck_pack\n");
	for (int i = 0; i < 5; i++) {
		Tape* tap = NULL;
		Computer* comp = file[i] ? load(dir, file[i]) : NULL;
		Tape* to = tape_create(NULL, NULL);
		tap = comp ? comp->tape : tape_create(NULL, NULL);
		tap->rec = 1;
		tap->oldRec = 1;
		tap_set_text(tap, "label");
		// more kinds of pulse than the table holds
		for (int j = 0; j < 0x10010; j++) blkAddPulse(&tap->tmpBlock, 100 + j % 700, -1);
		size_t len = 0, was = 0;
		unsigned char* raw = tape_pack(tap, &len);
		int ok = raw && tape_unpack(to, raw, len);
		int same = ok && (to->blkCount == tap->blkCount) && same_block(&to->tmpBlock, &tap->tmpBlock) && to->rec && to->oldRec && !strcmp(to->blkText, "label");
		for (int j = 0; same && (j < tap->blkCount); j++) same = same_block(to->blkData + j, tap->blkData + j);
		unsigned char* again = ok ? tape_pack(to, &was) : NULL;
		same = same && again && (was == len) && !memcmp(again, raw, len);
		blkAddPulse(&to->tmpBlock, 1, -1);		// it grows on
		for (int j = 0; j < 0x10000; j++) blkAddPulse(&to->tmpBlock, 1, -1);
		// cut short: refused, the deck as it was
		int taken = 0;
		int cnt = to->tmpBlock.sigCount;
		for (size_t n = 0; n < len; n += 1 + ((n > 4000) ? len / 50 : 0)) taken += tape_unpack(to, raw, n);
		int kept = (to->tmpBlock.sigCount == cnt) && (to->blkCount == tap->blkCount);
		// damaged anywhere: taken or not, what is in the deck can be read
		unsigned rnd = 1;
		unsigned char* bad = (unsigned char*)malloc(len ? len : 1);
		for (int j = 0; raw && (j < 300); j++) {
			memcpy(bad, raw, len);
			for (int k = 0; k < 3; k++) {
				rnd = rnd * 1103515245 + 12345;
				bad[(rnd >> 8) % ((j & 1) ? len : (len < 1500) ? len : 1500)] = rnd >> 24;
			}
			if (!tape_unpack(to, bad, len)) continue;
			for (int k = 0; k < to->blkCount; k++) tapGetBlockInfo(to, k);
		}
		printf("%s: %s, cut short %s, the deck %s\n", file[i] ? file[i] : "no tape", same ? "the same" : "DIFFERS", taken ? "TAKEN" : "refused",
			kept ? "kept" : "LOST");
		free(bad);
		free(again);
		free(raw);
		tape_destroy(to);
		if (comp) compDestroy(comp);
		else tape_destroy(tap);
	}
	// a block said to have bytes, and nowhere
	TapeBlock odd = makeTapeBlock((unsigned char*)"abc", 3, 0);
	odd.dataPos = -1;
	printf("no data place: byte %d\n", tapGetBlockByte(&odd, 0));
	blkClear(&odd);
	// too long to send
	Tape* tap = tape_create(NULL, NULL);
	size_t len = 1;
	for (int j = 0; j < (9 << 20); j++) blkAddPulse(&tap->tmpBlock, 855, -1);
	unsigned char* raw = tape_pack(tap, &len);
	printf("9M pulses: %s\n", (raw || len) ? "PACKED" : "refused");
	free(raw);
	tape_destroy(tap);
}

int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: tape-bench <folder written by mktape.py>\n");
		return 2;
	}
	const char* dir = argv[1];
	static const struct {const char* file; const char* tag; int levels;} imgs[] = {{"test.tap", "tap", 0},
		{"test.tzx", "tzx", 0}, {"test.pzx", "pzx", 1}, {"test2.pzx", "pzx2", 1}, {"test3.pzx", "pzx3", 1}};
	for (size_t i = 0; i < sizeof(imgs) / sizeof(imgs[0]); i++) {
		Computer* comp = load(dir, imgs[i].file);
		if (!comp) return 1;
		const char* tag = imgs[i].tag;
		printf("== %s_blocks\n", tag);
		print_blocks(comp->tape);
		if (imgs[i].levels) {
			printf("== %s_levels\n", tag);
			print_levels(comp->tape);
		}
		printf("== %s_bytes\n", tag);
		check_bytes(comp->tape, dir, imgs[i].file);
		printf("== %s_replay\n", tag);
		replay(comp->tape);
		compDestroy(comp);
	}
	printf("== tap_wav\n");
	Computer* tapComp = load(dir, imgs[0].file);
	if (tapComp) wav_round_trip(tapComp, dir);
	rec_unstore();
	tap_long(dir);
	deck_pack(dir);
	fflush(stdout);
	return 0;
}
