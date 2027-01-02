// Headless tape bench: reads the images mktape.py writes through libxpeccy's own
// TAP, TZX and PZX readers and prints, a section each:
//
//	<img>_blocks	every block as built: pulse lengths, counts, a hash of all pulses
//	<img>_levels	PZX: the level of each block's first pulse, its syncs and first bit
//	<img>_bytes	the bytes decoded back from each block against what mktape wrote
//	<img>_replay	the pulse lengths a loader polling every 16 T at 3.5 MHz measures
//			through tapSync(), block by block
//	tap_wav		test.tap -> saveWAV -> loadWAV -> saveTAP gives the same file; the
//			wav's 5 s pieces as its blocks' numbers
//	tap_long	saveTAP refuses a block a .tap has no room for, the file as it was
//	<img>_numbers	the file's block each of ours starts at (an .szx's tape number), and
//			ours for every number of the file's
//	tapsave_numbers test.pzx saved as a .tap: numbered one to one, and changed, by our count
//	szx_tape	num.tzx in an .szx at each block: the number written and the block a
//			load puts it at: ours, on another core, older ones, another's
//	played		every image played to its end: the time shown for each block against its
//			pulses, and the time played in it against the time that went by, going
//			on, asked anew, and after a stop
//	long_levels	levels held longer than one signal may be: every signal, what a netplay guest
//			gets, how long it plays
//	flow_numbers	flow-*.tzx, played out of the file's order: our block for each of the file's
//	port_reads	the code around an IN from #FE: what it is taken for, and if such a loop
//			starts a stopped tape and keeps a playing one
//	tape_end	auto stop with nothing but a pause left, and with more: where the tape stands,
//			and what the next loader's reads and a block added do there
//	wav_bounds	a wav of too many pulses read in part, a tape too long for a wav refused
//	bounds		mkbounds.py's images: each crafted one as read, the random ones folded
//			into a line; any that took over 2 s named
//
//	tape-bench <folder>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "spectrum.h"
#include "filetypes/filetypes.h"
#include "filetypes/szx.h"
#include "cpu/Z80/z80.h"
#include "hardware/hardware.h"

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
		{".tzx", loadTZX}, {".pzx", loadPZX}, {".wav", loadWAV}};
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

static void print_numbers(Tape* tap) {
	printf("file blocks %d, ours %d\n", tap->fileBlocks, tap->blkCount);
	printf("ours -> file:");
	for (int i = 0; i <= tap->blkCount; i++) printf(" %d", tape_file_block(tap, i));
	printf("\nfile -> ours:");
	for (int n = 0; n <= tap->fileBlocks + 1; n++) printf(" %d", tape_block_of_file(tap, n));
	printf("\n");
}

// the tape's place in another's .szx, on a tape that plays out of the file's order
static void flow_numbers(const char* dir) {
	static const char* name[] = {"jumps", "calls", "loop", "nested", "again", "past", "tone"};
	printf("== flow_numbers\n");
	for (size_t i = 0; i < sizeof(name) / sizeof(name[0]); i++) {
		char file[64];
		snprintf(file, sizeof(file), "flow-%s.tzx", name[i]);
		Computer* comp = load(dir, file);
		if (!comp) return;
		printf("%s: ", name[i]);
		print_numbers(comp->tape);
		if (!i) {			// read into another tape, then put in the deck, as the program does
			Tape* deck = tape_create(NULL, NULL);
			tap_take_image(deck, comp->tape);
			printf("put in the deck: ");
			print_numbers(deck);
			tape_destroy(deck);
		}
		compDestroy(comp);
	}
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
	print_numbers(c2->tape);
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

// A recording of more pulses than the tape may take: read up to there, and marked. A tape of
// more samples than a wav file holds: nothing written, the file that was there left as it is
static void wav_bounds(const char* dir) {
	char wav[4096];
	printf("== wav_bounds\n");
	snprintf(wav, sizeof(wav), "%s/test.wav", dir);
	FILE* f = fopen(wav, "rb");
	const long long size = f ? fgetSize(f) : 0;
	if (f) fclose(f);
	for (int cut = 0; cut < 2; cut++) {
		Tape* tap = tape_create(NULL, NULL);
		if (cut) tape_set_caps(5000 - tape_sigs_max(size) + TAPE_SIGS_BASE, TAPE_BLOCK_SIGS);
		const int err = wav_read(tap, wav);
		tape_set_caps(TAPE_SIGS_BASE, TAPE_BLOCK_SIGS);
		long long sigs = 0;
		for (int i = 0; i < tap->blkCount; i++) sigs += tap->blkData[i].sigCount;
		printf("%s: error %d, %d blocks, %lld signals, full %d\n", cut ? "5000 pulses at most" : "whole", err, tap->blkCount, sigs, tap->full);
		tape_destroy(tap);
	}
	Computer* comp = compCreate();
	TapeBlock blk;
	memset(&blk, 0, sizeof(blk));
	blkClear(&blk);
	for (int i = 0; i < 400; i++) blkAddPulse(&blk, TAPE_SIG_MAX, TAP_PAUSE_VOL(0));		// 34 hours
	tap_take_block(comp->tape, &blk);
	blkClear(&blk);
	wavExport o = wav_export_default();
	o.rate = 192000;
	const int err = saveWAVopt(comp, wav, &o);
	f = fopen(wav, "rb");
	const long long now = f ? fgetSize(f) : 0;
	if (f) fclose(f);
	printf("34 hours at 192000: %s, the old file %s\n", (err == ERR_CANT_WRITE) ? "refused" : "NOT refused", (now == size) ? "as it was" : "CHANGED");
	compDestroy(comp);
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
		tap_take_block(comp->tape, &blk);
		blkClear(&blk);
		blk = tapDataToBlock(data, len[i], NULL);
		tap_take_block(comp->tape, &blk);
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

static void tap_numbers(const char* dir) {
	char tap[4096];
	snprintf(tap, sizeof(tap), "%s/numbers.tap", dir);
	printf("== tapsave_numbers\n");
	Computer* comp = load(dir, "test.pzx");
	if (!comp) return;
	if (saveTAP(comp, tap, 0) != ERR_OK) {
		printf("saveTAP failed\n");
		return;
	}
	print_numbers(comp->tape);
	tapDelBlock(comp->tape, 0);
	printf("a block taken out: changed %d\n", comp->tape->changed);
	print_numbers(comp->tape);
	compDestroy(comp);
}

static unsigned get32(const unsigned char* p) {
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

// a block of a built .szx, NULL: none
static unsigned char* szx_chunk(szxBuf* b, const char* id, unsigned* n) {
	for (size_t i = 8; i + 8 <= b->len; i += 8 + get32(b->data + i + 4)) {
		if (memcmp(b->data + i, id, 4)) continue;
		*n = get32(b->data + i + 4);
		return b->data + i + 8;
	}
	return NULL;
}

// a file of another's: the creator block without our records
static void szx_foreign(szxBuf* b) {
	unsigned n;
	unsigned char* p = szx_chunk(b, "CRTR", &n);
	if (!p) return;
	memset(p, 0, n);
	memcpy(p, "Spectaculator", 13);
}

// a file of ours older than its tape record: the record's id changed, so it is passed over
static int szx_no_tape_record(szxBuf* b) {
	unsigned n;
	unsigned char* p = szx_chunk(b, "CRTR", &n);
	size_t len;
	unsigned char* ext = p ? (unsigned char*)szx_ext_find(p + 36, n - 36, &len) : NULL;
	for (size_t i = 0; ext && (i + 8 <= len); i += 8 + get32(ext + i + 4)) {
		if (memcmp(ext + i, "TAPE", 4)) continue;
		ext[i] = 'X';
		return 1;
	}
	return 0;
}

// the tape where a load of the file puts it on the machine hw: as the file says, then by our
// record if it is taken (the core the file was taken on)
static void szx_load_at(const char* dir, szxBuf* b, const char* hw, int* byPut, int* byRec) {
	Computer* comp = load(dir, "num.tzx");
	*byPut = *byRec = -2;
	if (!comp || !compSetHardware(comp, hw)) return;
	if (loadSZX_buf(comp, b->data, b->len) == ERR_OK) {
		const szxMedia* med;
		int cnt = szx_media(&med);
		for (int i = 0; i < cnt; i++)
			if (med[i].kind == SZX_MED_TAPE) szx_tape_put(comp->tape, &med[i]);
		*byPut = comp->tape->block;
		szx_ext_media(comp, 0, SZX_TAPE_IN);
		*byRec = comp->tape->block;
	}
	compDestroy(comp);
}

static void szx_tape(const char* dir) {
	char path[4096];
	snprintf(path, sizeof(path), "%s/num.tzx", dir);
	printf("== szx_tape\n");
	Computer* comp = load(dir, "num.tzx");
	if (!comp || !compSetHardware(comp, "ZX48")) {
		printf("no machine\n");
		return;
	}
	szx_set_links(path, NULL);
	for (int k = 0; k <= comp->tape->blkCount; k++) {
		if (k < comp->tape->blkCount) {
			tapRewind(comp->tape, k);
		} else {
			tapRewind(comp->tape, k - 1);
			tapNextBlock(comp->tape);
		}
		szxBuf b;
		unsigned char* t;
		unsigned n;
		if ((szx_build(comp, &b) != ERR_OK) || b.fail || !(t = szx_chunk(&b, "TAPE", &n))) {
			printf("block %d: no .szx\n", k);
			continue;
		}
		int num = t[0] | (t[1] << 8);
		int ours, rec, other, old, oldest, theirs, dummy;
		szx_load_at(dir, &b, "ZX48", &ours, &rec);
		szx_load_at(dir, &b, "ZX128", &other, &dummy);
		t[0] = k & 0xff;		// as an older build of ours wrote it
		t[1] = k >> 8;
		szx_load_at(dir, &b, "ZX128", &old, &dummy);
		oldest = -3;
		if (szx_no_tape_record(&b)) szx_load_at(dir, &b, "ZX48", &oldest, &dummy);
		t[0] = num & 0xff;
		t[1] = num >> 8;
		szx_foreign(&b);
		szx_load_at(dir, &b, "ZX48", &theirs, &dummy);
		printf("block %d: number %d, put %d, by our record %d, on another core %d; old file %d, older than the record %d; another's %d\n",
			k, num, ours, rec, other, old, oldest, theirs);
		free(b.data);
	}
	szx_set_links(NULL, NULL);
	compDestroy(comp);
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

static void played(const char* dir) {
	static const char* file[] = {"test.tap", "test.tzx", "test.pzx", "test2.pzx", "test3.pzx", "num.tzx", "call.tzx", "call2.tzx"};
	printf("== played\n");
	for (size_t i = 0; i < sizeof(file) / sizeof(file[0]); i++) {
		Computer* comp = load(dir, file[i]);
		if (!comp) return;
		Tape* tap = comp->tape;
		long long sum = 0, off = 0;
		int wrong = 0, asked = 0, differ = 0, stops = 0;
		for (int k = 0; k < tap->blkCount; k++) {
			long long own = 0;
			for (int j = 0; j < tap->blkData[k].sigCount; j++) own += tap->blkData[k].data[j].size;
			if (own != tap->blkData[k].ticks) wrong++;
			sum += own;
		}
		TapeCount cnt = {0};
		tapRewind(tap, 0);
		tapPlay(tap);
		long long gone = -(long long)tape_sig_len(tap);	// the lead-in is before the tape's beginning
		long long before = 0;
		int blk = 0;
		while (tap->on && (tap->block < tap->blkCount)) {
			tapSync(tap, 1000000);
			if (!tap->tail) gone += TAPTPS / 1000;	// the run-out is past the tape's end
			while ((blk < tap->block) && (blk < tap->blkCount)) before += tap->blkData[blk++].ticks;
			if (tap->block >= tap->blkCount) break;
			long long at = before + tape_played(tap, &cnt);
			TapeCount anew = {0};
			if (before + tape_played(tap, &anew) != at) differ++;
			long long d = at - ((gone > 0) ? gone : 0);
			if (d < 0) d = -d;
			if (d > off) off = d;
			if (!(++asked % 997)) {		// a stop and Play again: the same place
				tapStop(tap);
				tapSync(tap, 3000000);
				if (before + tape_played(tap, &cnt) != at) stops++;
				tapPlay(tap);
			}
		}
		printf("%s: %d blocks, %lld ticks, %d wrong; off by %lld at most, %d asked anew differ, %d stops move it\n",
			file[i], tap->blkCount, sum, wrong, off, differ, stops);
		compDestroy(comp);
	}
}

// Levels held for longer than one signal may be: as several, played for as long as they are, and
// a guest takes them
static void long_levels(const char* dir) {
	static const char* file[] = {"long15.tzx", "long18.tzx", "most18.tzx", "long19.tzx", "long.wav"};
	printf("== long_levels\n");
	for (size_t i = 0; i < sizeof(file) / sizeof(file[0]); i++) {
		Computer* comp = load(dir, file[i]);
		if (!comp) return;
		Tape* tap = comp->tape;
		long long all = 0;
		int over = 0;
		printf("%s:", file[i]);
		for (int k = 0; k < tap->blkCount; k++) {
			const TapeBlock* b = tap->blkData + k;
			printf("%s", k ? " |" : "");
			for (int j = 0; j < b->sigCount; j++) {
				printf(" %c%u%s", TAP_VOL_LEV(b->data[j].vol) ? 'H' : 'L', b->data[j].size, TAP_VOL_PAUSE(b->data[j].vol) ? "p" : "");
				all += b->data[j].size;
				over += (b->data[j].size > TAPE_SIG_MAX);
			}
		}
		size_t len;
		unsigned char* raw = tape_pack(tap, &len);
		Tape* to = tape_create(NULL, NULL);
		int same = raw && tape_unpack(to, raw, len) && (to->blkCount == tap->blkCount);
		for (int k = 0; same && (k < tap->blkCount); k++) same = same_block(to->blkData + k, tap->blkData + k);
		int ms = 0;
		tapPlay(tap);
		while (tap->on && (ms < 3600000)) {
			tapSync(tap, 10000000);
			ms += 10;
		}
		printf("\n  %d too long, a guest has %s, %d s, played %d s\n", over, same ? "the same" : "NOT", (int)(all / TAPTPS), ms / 1000);
		free(raw);
		tape_destroy(to);
		compDestroy(comp);
	}
}

// Every image mkbounds.py wrote, at a small base but those it marks "full", and a small block
// cap for those marked "block": a tape within the caps, one step past them at most, and no
// data past a block's signals. A file slower than BOUNDS_SLOW is named on stderr, which the
// expected output leaves out: the time is the machine's.
#define BOUNDS_BASE	(1 << 20)
#define BOUNDS_BLOCK	(1 << 19)	// under the tape's cap at that base
#define BOUNDS_STEP	(1 << 21)	// signals a step may add past a cap: a TAP block of 64K bytes
#define BOUNDS_SLOW	1.0

static void bounds(const char* dir) {
	char path[4096];
	char name[256];
	printf("== bounds\n");
	snprintf(path, sizeof(path), "%s/bounds/list.txt", dir);
	FILE* lst = fopen(path, "r");
	if (!lst) {
		printf("no list.txt\n");
		return;
	}
	int files = 0;
	int over = 0;
	long long blocks = 0;
	long long sigs = 0;
	unsigned all = FNV_START;
	while (fgets(name, sizeof(name), lst)) {
		name[strcspn(name, "\r\n")] = 0;
		char* mark = strchr(name, ' ');
		int full = mark && !strcmp(mark + 1, "full");
		int block = mark && !strcmp(mark + 1, "block");
		if (mark) *mark = 0;
		const char* ext = strrchr(name, '.');
		if (!ext) continue;
		int crafted = !strncmp(name, "c-", 2);
		snprintf(path, sizeof(path), "%s/bounds/%s", dir, name);
		FILE* f = fopen(path, "rb");
		long long size = f ? fgetSize(f) : 0;
		if (f) fclose(f);
		tape_set_caps((crafted && !full) ? BOUNDS_BASE : TAPE_SIGS_BASE, block ? BOUNDS_BLOCK : TAPE_BLOCK_SIGS);
		Tape* tap = tape_create(NULL, NULL);
		clock_t t0 = clock();
		int err = !strcmp(ext, ".tzx") ? tzx_read(tap, path) : !strcmp(ext, ".pzx") ? pzx_read(tap, path)
			: !strcmp(ext, ".tap") ? tap_read(tap, path) : wav_read(tap, path);
		double sec = (double)(clock() - t0) / CLOCKS_PER_SEC;
		long long n = 0;
		unsigned h = FNV_START;
		for (int i = 0; i < tap->blkCount; i++) {
			TapeBlock* b = &tap->blkData[i];
			n += b->sigCount;
			for (int j = 0; j < b->sigCount; j++)		// a word at a time: there are millions
				h = ((h ^ b->data[j].size) * 16777619u ^ b->data[j].vol) * 16777619u;
		}
		int past = 0;			// data said to start past a block's signals; at its end is an empty data
						// part (a #10 of no bytes), which tap_block_bytes counts 0 as well
		for (int i = 0; i < tap->blkCount; i++)
			past += (tap->blkData[i].dataPos > tap->blkData[i].sigCount);
		if ((n > tape_sigs_max(size) + BOUNDS_STEP) || (tap->blkCount > TAPE_BLOCKS_MAX) || past) {
			printf("%s: over the caps\n", name);
			over++;
		}
		if (sec > BOUNDS_SLOW)
			fprintf(stderr, "slow: %s %.1f s\n", name, sec);
		if (crafted) {
			printf("%s: error %d, %d blocks, %lld signals, pulses %08X\n", name + 2, err, tap->blkCount, n, h);
		} else {
			unsigned char r[12] = {err & 0xff, tap->blkCount & 0xff, (tap->blkCount >> 8) & 0xff, (tap->blkCount >> 16) & 0xff,
				n & 0xff, (n >> 8) & 0xff, (n >> 16) & 0xff, (n >> 24) & 0xff, h & 0xff, (h >> 8) & 0xff, (h >> 16) & 0xff, h >> 24};
			all = fnv_add(all, r, 12);
			files++;
			blocks += tap->blkCount;
			sigs += n;
		}
		tape_destroy(tap);
	}
	fclose(lst);
	tape_set_caps(TAPE_SIGS_BASE, TAPE_BLOCK_SIGS);
	printf("random: %d files, %lld blocks, %lld signals, all %08X\n", files, blocks, sigs, all);
	printf("files over the caps: %d\n", over);
}

// The IN and what follows it at #8000, read every 134 T with the registers as given
static void port_reads(const char* dir) {
	static const struct {
		const char* what;
		unsigned char code[12];	// the IN, 2 bytes, and the rest: zx_in_use() reads 9 after it
		unsigned char regs[7];	// A B C D E H L as the IN reads the port, before it writes one
	} rows[] = {
		// keys, the mask in A and the byte in the register read into
		{"IN C,(C) / AND C, A #02 (High Steel's fire)", {0xed, 0x48, 0xa1, 0xfe, 0x01, 0xc9}, {0x02, 0xbf, 0xfe, 0x01, 0x00, 0x6b, 0xcd}},
		{"IN C,(C) / AND C / CP D, A #04 (High Steel, Jaws)", {0xed, 0x48, 0xa1, 0xba, 0xcb, 0x13}, {0x04, 0xbf, 0xfe, 0x01, 0x00, 0x66, 0x34}},
		{"IN C,(C) / CPL / AND C, A #FD", {0xed, 0x48, 0x2f, 0xa1, 0xc9}, {0xfd, 0xbf, 0xfe, 0x00, 0x00, 0x00, 0x00}},
		{"IN D,(C) / BIT 0,D (Starquake)", {0xed, 0x50, 0xcb, 0x42, 0x20, 0x02}, {0x00, 0xfe, 0xfe, 0xff, 0x00, 0x00, 0x00}},
		// the ear the same way
		{"IN C,(C) / AND C, A #40", {0xed, 0x48, 0xa1, 0xb8, 0x28, 0xfa}, {0x40, 0x7f, 0xfe, 0x00, 0x00, 0x00, 0x00}},
		{"IN C,(C) / CPL / AND C, A #BF", {0xed, 0x48, 0x2f, 0xa1, 0xc9}, {0xbf, 0x7f, 0xfe, 0x00, 0x00, 0x00, 0x00}},
		{"IN E,(C) / BIT 6,E", {0xed, 0x58, 0xcb, 0x73, 0x28, 0xfa}, {0x00, 0x7f, 0xfe, 0x00, 0xbf, 0x00, 0x00}},
		// no test of the byte
		{"IN C,(C) / AND D, D #40", {0xed, 0x48, 0xa2, 0xc9}, {0x02, 0xbf, 0xfe, 0x40, 0x00, 0x00, 0x00}},
		{"IN D,(C) / AND D, A #FF (Joe Blade's half-rows ANDed)", {0xed, 0x50, 0xa2, 0x01, 0xfe, 0x7f}, {0xff, 0xdf, 0xfe, 0xff, 0x00, 0x00, 0x00}},
		{"IN E,(C) / LD D,A / BIT 6,D", {0xed, 0x58, 0x57, 0xcb, 0x72, 0x28}, {0x00, 0x7f, 0xfe, 0x00, 0xbf, 0x00, 0x00}},
		{"IN F,(C) / AND C", {0xed, 0x70, 0xa1, 0xc9}, {0x02, 0xbf, 0xfe, 0x00, 0x00, 0x00, 0x00}},
		{"IN F,(C) / BIT 0,(HL)", {0xed, 0x70, 0xcb, 0x46, 0x20, 0x02}, {0x00, 0xfe, 0xfe, 0x00, 0x00, 0x00, 0x00}},
		// A tested after an IN that wrote no register: as after an IN to A
		{"IN F,(C) / BIT 0,A", {0xed, 0x70, 0xcb, 0x47, 0x20, 0x02}, {0x00, 0xfe, 0xfe, 0x00, 0x00, 0x00, 0x00}},
		// IN A: the mask in the register, the byte in A or its copy
		{"IN A,(#FE) / AND L, L #01 (Joe Blade 2)", {0xdb, 0xfe, 0xa5, 0xc9}, {0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01}},
		{"IN A,(#FE) / CPL / AND E, E #10 (The Last Mission)", {0xdb, 0xfe, 0x2f, 0xa3, 0xc9}, {0xff, 0x00, 0x00, 0xfe, 0x10, 0x00, 0x00}},
		{"IN A,(C) / AND D, D #40", {0xed, 0x78, 0xa2, 0xc9}, {0xff, 0x7f, 0xfe, 0x40, 0x00, 0x00, 0x00}},
		{"IN A,(#FE) / LD C,A / BIT 3,C (Fred)", {0xdb, 0xfe, 0x4f, 0xcb, 0x59}, {0xff, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00}},
		{"IN A,(#FE) / AND #3F (St. Dragon)", {0xdb, 0xfe, 0xe6, 0x3f, 0xfe, 0x3f}, {0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
		{"IN A,(#FE) / BIT 6,A", {0xdb, 0xfe, 0xcb, 0x77, 0x28, 0xfa}, {0xbf, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
	};
	static const char* kinds[] = {"other", "ear", "keys"};
	printf("== port_reads\n");
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		Computer* comp = load(dir, "test.tap");
		if (!comp) return;
		CPU* cpu = comp->cpu;
		const unsigned char* r = rows[i].regs;
		for (int n = 0; n < 12; n++) memWr(comp->mem, 0x8000 + n, rows[i].code[n]);
		int pc = 0x8000 + 2;
		cpu->regPC = pc;
		cpu->regA = r[0];
		cpu->regB = r[1];
		cpu->regC = r[2];
		cpu->regD = r[3];
		cpu->regE = r[4];
		cpu->regH = r[5];
		cpu->regL = r[6];
		comp->tape->detectOn = 1;
		int started = 0, kept = 0;
		for (int on = 0; on < 2; on++) {
			if (on) {
				tapPlay(comp->tape);
				comp->tape->volPlay = 0xff;	// a pulse: a key scan does not stop a pause
			} else {
				tapStop(comp->tape);
			}
			for (int n = 0; n < 1100; n++) {	// two frames
				comp->tickCount += 134;
				zx_tape_detect(comp);
				if (!on) started |= comp->tape->on;
			}
			if (on) kept = comp->tape->on;
		}
		printf("%s: %s, %s, %s\n", rows[i].what, kinds[zx_in_use(comp, pc)], started ? "starts" : "does not start", kept ? "keeps" : "stops");
		compDestroy(comp);
	}
}

static void end_irq(int t, void* p) {
}

// Two data blocks, 1 s of pause after the first and ms after the second, then a block of nothing
// but a pause (alone, ms). Played on to the pause of block blk, or to its last pulse (not inPause)
static Tape* end_tape(int ms, int alone, int blk, int inPause) {
	Tape* tap = tape_create(end_irq, NULL);
	unsigned char data[4] = {1, 2, 3, 4};
	tap->detectOn = 1;
	for (int i = 0; i < 2 + !!alone; i++) {
		TapeBlock b;
		memset(&b, 0, sizeof(b));
		if (i < 2) b = makeTapeBlock(data, 4, 0);
		int pause = (i == 0) ? 1000 : (i == 1) ? ms : alone;
		if (pause) blkAddPause(&b, pause * TAPE_MS_TICKS);
		tap_take_block(tap, &b);
		blkClear(&b);
	}
	tap->changed = 0;
	tapPlay(tap);
	int last = tap->blkData[blk].sigCount - (inPause ? 0 : 1);
	for (int i = 0; (i < 10000000) && ((tap->block < blk) || (tap->pos < last)); i++)
		tapSync(tap, 100000);
	return tap;
}

// Reads of the port for so many frames, one every step T: 2000 is too far apart for a loader's
static void end_reads(Tape* tap, int kind, int step, int frames) {
	static int tick = 0;
	unsigned char regs[7] = {0};
	for (int t = 0; t < frames * 69888; t += step) {
		tick += step;
		regs[1]++;
		tapDetectLoader(tap, tick, 0x8000, regs, -1, kind, 1);
	}
}

static void end_say(const char* what, Tape* tap) {
	TapePos p = tape_pos(tap);
	printf("%s: %s, block %d of %d%s%s\n", what, tap->on ? "plays" : "stands", p.block, tap->blkCount,
		p.pos ? ", inside it" : "", tap->wantNext ? ", the next tape asked for" : "");
}

static void tape_end(void) {
	static const struct {const char* what; int alone, blk, inPause, kind;} rows[] = {
		{"the last pause, keys", 0, 1, 1, TAPE_RD_KEYS},
		{"the last pause, other reads", 0, 1, 1, TAPE_RD_OTHER},
		{"the last pause and a pause block, keys", 500, 1, 1, TAPE_RD_KEYS},
		{"in the pause block, keys", 500, 2, 1, TAPE_RD_KEYS},
		{"a pause with pulses after it, keys", 0, 0, 1, TAPE_RD_KEYS},
		{"a pause with pulses after it, other reads", 0, 0, 1, TAPE_RD_OTHER},
		{"the last pulse, other reads", 0, 1, 0, TAPE_RD_OTHER},
		{"the last pause, a loader", 0, 1, 1, TAPE_RD_EAR},
	};
	printf("== tape_end\n");
	for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		Tape* tap = end_tape(1000, rows[i].alone, rows[i].blk, rows[i].inPause);
		TapePos was = tape_pos(tap);
		tap->blkChange = 0;
		end_reads(tap, rows[i].kind, 2000, 3);
		end_say(rows[i].what, tap);
		if (tap->blkChange) printf("  taken for a tape in use\n");
		if (!tap->on && (tap->block < tap->blkCount)) {
			tapPlay(tap);
			TapePos now = tape_pos(tap);
			printf("  goes on %s\n", ((now.block == was.block) && (now.pos == was.pos) && (now.sigLen == was.sigLen)) ? "from there" : "ELSEWHERE");
		}
		tape_destroy(tap);
	}
	Tape* tap = end_tape(0, 0, 1, 0);		// no pause: the run-out after the last pulse
	while (!tap->tail) tapSync(tap, 100000);
	end_reads(tap, TAPE_RD_KEYS, 2000, 3);
	end_say("the run-out, keys", tap);
	tape_destroy(tap);
	tap = end_tape(1000, 0, 1, 1);
	tapUserStop(tap);
	end_reads(tap, TAPE_RD_KEYS, 2000, 3);
	end_say("Stop by hand in the last pause", tap);
	tape_destroy(tap);
	// what comes after the auto stop
	for (int i = 0; i < 4; i++) {
		static const char* what[] = {"then a loader", "then a loader, one of a set", "then a loader, no rewind", "then a block added and Play"};
		tap = end_tape(1000, 0, 1, 1);
		tap->inSet = (i == 1);
		tap->autorew = (i != 2);
		end_reads(tap, TAPE_RD_KEYS, 2000, 3);
		if (i < 3) {
			end_reads(tap, TAPE_RD_EAR, 100, 1);
		} else {
			TapeBlock b = makeTapeBlock((unsigned char*)"abc", 3, 0);
			tap_take_block(tap, &b);
			blkClear(&b);
			tapUserPlay(tap);
		}
		end_say(what[i], tap);
		if (i == 3) printf("  %d ms of lead-in\n", tape_pos(tap).sigLen / TAPE_MS_TICKS);
		tape_destroy(tap);
	}
}

int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: tape-bench <folder written by mktape.py>\n");
		return 2;
	}
	const char* dir = argv[1];
	static const struct {const char* file; const char* tag; int levels;} imgs[] = {{"test.tap", "tap", 0},
		{"test.tzx", "tzx", 0}, {"test.pzx", "pzx", 1}, {"test2.pzx", "pzx2", 1}, {"test3.pzx", "pzx3", 1},
		{"num.tzx", "num", 0}, {"call.tzx", "call", 0},
		{"call2.tzx", "call2", 0}};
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
	wav_bounds(dir);
	rec_unstore();
	tap_long(dir);
	deck_pack(dir);
	played(dir);
	long_levels(dir);
	for (size_t i = 0; i < sizeof(imgs) / sizeof(imgs[0]); i++) {
		Computer* comp = load(dir, imgs[i].file);
		if (!comp) return 1;
		printf("== %s_numbers\n", imgs[i].tag);
		print_numbers(comp->tape);
		compDestroy(comp);
	}
	flow_numbers(dir);
	tap_numbers(dir);
	szx_tape(dir);
	port_reads(dir);
	tape_end();
	bounds(dir);
	fflush(stdout);
	return 0;
}
