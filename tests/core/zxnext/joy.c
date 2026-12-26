// The twelve lines of the Next's two joystick connectors, one at a time: NR B2, ports
// 1F and 37 in each of NR 05's eight modes, the key each presses. What is expected is
// written from the core: zxnext.vhd 3440-3500 (the ports), 6214 (NR B2),
// membrane_stick.vhd 119-147 (which entry of the key map a line takes in a mode),
// ram/init/keyjoy_64_6.coe (the fixed entries). And the same lines through netplay's
// records and the input overlay's view of a program's reads.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "npinput.h"
#include "input/inview.h"

static int failures;

static void check(const char* mac, const char* name, int ok) {
	printf("%s %s: %s\n", mac, name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static void nr_set(Computer* comp, int r, int v) {
	comp->hw->out(comp, 0x243b, r);
	comp->hw->out(comp, 0x253b, v);
}

static int nr_get(Computer* comp, int r) {
	comp->hw->out(comp, 0x243b, r);
	return comp->hw->in(comp, 0x253b) & 0xff;
}

// i_JOY_LEFT, i_JOY_RIGHT(11 downto 0): MODE X Z Y START A C B U D L R
static const struct {int xj; const char* name;} line[12] = {
	{XJ_RIGHT, "R"}, {XJ_LEFT, "L"}, {XJ_DOWN, "D"}, {XJ_UP, "U"}, {XJ_FIRE, "B"}, {XJ_BUT2, "C"},
	{XJ_BUT3, "A"}, {XJ_BUT4, "START"}, {XJ_Y, "Y"}, {XJ_Z, "Z"}, {XJ_X, "X"}, {XJ_MODE, "MODE"}
};

// NR 05's types: the lines ports 1F and 37 give, and the lines the key map takes from first on
static const struct {int p1f, p37, first, last, entry;} type[8] = {
	{0x00, 0x00, 0, 4, 0x05},	// 000 Sinclair 2
	{0x3f, 0x00, 5, 11, 0x15},	// 001 Kempston 1
	{0x00, 0x00, 0, 4, 0x0a},	// 010 Cursor
	{0x00, 0x00, 0, 4, 0x00},	// 011 Sinclair 1
	{0x00, 0x3f, 5, 11, 0x15},	// 100 Kempston 2
	{0xff, 0x00, 8, 11, 0x18},	// 101 MD 1
	{0x00, 0xff, 8, 11, 0x18},	// 110 MD 2
	{0x00, 0x00, 0, 11, 0x10}	// 111 user defined keys
};

// the fixed entries, row << 3 | column: Sinclair 1's R L D U B are 7 6 8 9 0
static const int fixedKey[15] = {
	0x23, 0x24, 0x22, 0x21, 0x20, 0x19, 0x18, 0x1a, 0x1b, 0x1c, 0x22, 0x1c, 0x24, 0x23, 0x20
};

// a user's entry in this test: a key of its own for each, no extended ones
static int user_key(int j, int n) {
	int k = j * 16 + n;
	return ((k % 8) << 3) | (k / 8);
}

// the keys down on port FE, as bit row * 5 + column
static unsigned long long keys_down(Computer* comp) {
	unsigned long long res = 0;
	for (int r = 0; r < 8; r++) {
		int v = comp->hw->in(comp, ((0xff ^ (1 << r)) << 8) | 0xfe);
		res |= (unsigned long long)(~v & 0x1f) << (r * 5);
	}
	return res;
}

static void lines_check(const char* hw, const char* mac) {
	Computer* comp = compCreate();
	compSetHardware(comp, hw);
	compReset(comp, RES_DEFAULT);
	comp->flgBOOT = 0;
	comp->next->configMode = 0;
	kbdReleaseAll(comp->keyb);
	nr_set(comp, 0x82, 0xff);
	for (int j = 0; j < 2; j++) {
		nr_set(comp, 0x28, 0x80);
		nr_set(comp, 0x29, j << 4);
		for (int n = 0; n < 16; n++) nr_set(comp, 0x2b, user_key(j, n));
	}
	Joystick* pad[2] = {comp->joy, comp->joyb};
	int b2 = 1, ports = 1, keys = 1, idle = 1;
	for (int t = 0; t < 8; t++) {
		for (int j = 0; j < 2; j++) {
			// the other connector in a mode of keys alone, with nothing pressed on it
			int tl = j ? 3 : t, tr = j ? t : 3;
			nr_set(comp, 0x05, ((tl & 3) << 6) | ((tr & 3) << 4) | ((tl >> 2) << 3) | ((tr >> 2) << 1) | 1);
			for (int b = 0; b < 12; b++) {
				joyPress(pad[j], line[b].xj);
				static const int inB2[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0x02, 0x04, 0x08, 0x01};
				int v = nr_get(comp, 0xb2);
				if (v != (inB2[b] << (j ? 4 : 0))) {
					b2 = 0;
					printf("  %s mode %i %s: NR B2 %02X\n", j ? "right" : "left", t, line[b].name, v);
				}
				for (int p = 0; p < 2; p++) {
					int mask = p ? type[t].p37 : type[t].p1f;
					if (!mask) continue;		// not decoded: whatever the bus holds
					v = comp->hw->in(comp, p ? 0x37 : 0x1f) & 0xff;
					if (v == ((1 << b) & mask)) continue;
					ports = 0;
					printf("  %s mode %i %s: port %s %02X\n", j ? "right" : "left", t, line[b].name, p ? "37" : "1F", v);
				}
				unsigned long long want = 0;
				if ((b >= type[t].first) && (b <= type[t].last)) {
					int e = type[t].entry + b - type[t].first;
					int k = (e & 0x10) ? user_key(j, e & 15) : fixedKey[e];
					want = 1ULL << ((k >> 3) * 5 + (k & 7));
				}
				unsigned long long got = keys_down(comp);
				if (got != want) {
					keys = 0;
					printf("  %s mode %i %s: keys %010llX, not %010llX\n", j ? "right" : "left", t, line[b].name, got, want);
				}
				joyRelease(pad[j], line[b].xj);
			}
			if (nr_get(comp, 0xb2) || keys_down(comp)) idle = 0;
		}
	}
	check(mac, "NR B2", b2);
	check(mac, "ports 1F and 37", ports);
	check(mac, "key map", keys);
	check(mac, "all let go", idle);

	// a program reading NR B2 and port 1F, as the overlay shows it in a replay
	static InView iv;
	InState st;
	iview_reset(&iv);
	nr_set(comp, 0x05, 0x40);
	int seen = 1;
	for (int b = 0; b < 12; b++) {
		if ((b == 6) || (b == 7)) continue;	// not in Kempston mode
		joyPress(comp->joy, line[b].xj);
		iview_in(&iv, comp, 0x1f, comp->hw->in(comp, 0x1f) & 0xff);
		iview_in(&iv, comp, 0x253b, nr_get(comp, 0xb2));
		iview_state(&iv, comp->frmCount, &st);
		if (!st.joyLive || (st.joy != line[b].xj)) seen = 0;
		joyRelease(comp->joy, line[b].xj);
	}
	check(mac, "what a program read", seen);
	compDestroy(comp);
}

static void netplay_check(void) {
	Computer* comp = compCreate();
	compSetHardware(comp, "ZXNext");
	compReset(comp, RES_DEFAULT);
	npMach m, back;
	npSlotRule table[NP_SLOTS];
	npTrack tr;
	npRec rec = {NULL, 0, 0}, hold = {NULL, 0, 0};
	memset(&m, 0, sizeof(m));
	memset(table, 0, sizeof(table));
	table[1].joy[0] = NPJ_J1;
	table[1].joy[1] = NPJ_J2;
	int applied = 1, held = 1, release = 1, state = 1, old = 1;
	for (int j = 0; j < 2; j++) {
		Joystick* joy = j ? comp->joyb : comp->joy;
		for (int b = 0; b <= 13; b++) {
			int st = (b < 12) ? line[b].xj : (b == 12) ? 0xfff : 0xff;
			const unsigned char* p[NP_SLOTS] = {NULL};
			int len[NP_SLOTS] = {0};
			npr_clear(&rec);
			npr_joy(&rec, j, st);
			p[1] = rec.data;
			len[1] = rec.len;
			// as builds up to 2026.12.1 read it: the kind, bit 0 of `which`, the eight contacts
			// (`old` goes at NP_PROTO's next raise, with its line in expected.txt)
			if ((rec.len != 3) || ((rec.data[1] & 1) != j) || (rec.data[2] != (st & 0xff))) old = 0;
			if (!np_apply(comp, &m, table, p, len) || (joy->state != st)) applied = 0;
			memset(&tr, 0, sizeof(tr));
			npt_feed(&tr, rec.data, rec.len);
			if (tr.joy[j] != st) held = 0;
			// a STATE's hold, into the machine with nothing pressed
			npr_clear(&hold);
			npr_hold(&hold, comp, &m);
			// its version, zigzag: the older builds' 4 unless Y, Z, X or MODE is held; and in 4 the slots
			// at its end, each a byte a joystick and one of the mouse buttons
			if (hold.data[0] != ((st & XJ_NEXT) ? 10 : 8)) old = 0;
			if (!(st & XJ_NEXT)) {
				const unsigned char* sl = hold.data + hold.len - NP_SLOTS * 3;
				for (int i = 0; i < NP_SLOTS * 3; i++)
					if (sl[i] != ((i == 3 + j) ? st : 0)) old = 0;
			}
			memset(&back, 0, sizeof(back));
			joy->state = 0;
			if (!np_hold_read(comp, &back, hold.data, hold.len) || (joy->state != st) || (back.joy[1][j] != st)) state = 0;
			npr_clear(&rec);
			npt_release(&tr, &rec);
			p[1] = rec.data;
			len[1] = rec.len;
			if (!np_apply(comp, &m, table, p, len) || joy->state) release = 0;
		}
	}
	check("netplay", "a record", applied);
	check("netplay", "what a slot holds", held);
	check("netplay", "a STATE", state);
	check("netplay", "a player gone", release);
	check("netplay", "as protocol 6 had it", old);
	npr_free(&rec);
	npr_free(&hold);
	compDestroy(comp);
}

int joy_check(void) {
	printf("== joysticks\n");
	lines_check("ZXNext", "Next");
	lines_check("ZXNextKS3", "KS3");
	netplay_check();
	return failures ? 1 : 0;
}
