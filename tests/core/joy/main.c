// Headless bench of the second Kempston, on #37 (000FUDLR as #1F's, Fire 2..4 on d5..d7 of the
// 8-bit one): each contact through the machine's own port decode, two at once, none; #1F beside
// it; the port as it was with none fitted; TR-DOS's hold on the port. And of the Fuller
// joystick, on #7F (F111RLDU, 0 for a contact made), alone and beside the first Kempston, and
// the Fuller Box's AY, on #3F and #5F: its ports, its clock,
// its snapshots.
//
//	joy-bench [temporary folder]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spectrum.h"
#include "filetypes/filetypes.h"
#include "filetypes/szx.h"

static int failures;

static void check(const char* hw, const char* name, int ok) {
	printf("%s: %s: %s\n", hw, name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

// the i/o wrapper's part: the Beta Disk ports follow TR-DOS
static int pin(Computer* comp, int port) {
	comp->flgBDI = (comp->flgDOS && (comp->dif->type == DIF_BDI)) ? 1 : 0;
	return comp->hw->in(comp, port) & 0xff;
}

static Computer* machine(const char* hw, int ram, int disk) {
	Computer* comp = compCreate();
	if (!compSetHardware(comp, hw)) {
		fprintf(stderr, "no %s core\n", hw);
		exit(1);
	}
	vLayout lay = {{448, 312}, {72, 56}, {64, 16}, {256, 192}, {128, 16}, 64};
	comp_set_layout(comp, &lay);
	bytesPerLine = comp->vid->full.x * 8;
	memSetSize(comp->mem, ram, ram);
	difSetHW(comp->dif, disk);
	comp->fbus = FBUS_NONE;
	compSetBaseFrq(comp, 3.5);
	compReset(comp, RES_128);
	comp_kbd_release(comp);
	comp->flgDOS = 0;
	// the disk's ports shut outside TR-DOS, as the firmware leaves them: #xx77's A9
	if (!strcmp(hw, "ATM2")) comp->reg[16] |= 2;
	if (!strcmp(hw, "Baseconf")) comp->prt2 |= 0x40;
	comp->joy->type = XJ_NONE;
	return comp;
}

static const struct {int xj, val, val8;} contact[] = {		// 5-bit, 8-bit
	{0, 0x00, 0x00},
	{XJ_UP, 0x08, 0x08},
	{XJ_DOWN, 0x04, 0x04},
	{XJ_LEFT, 0x02, 0x02},
	{XJ_RIGHT, 0x01, 0x01},
	{XJ_FIRE, 0x10, 0x10},
	{XJ_UP | XJ_RIGHT, 0x09, 0x09},
	{XJ_DOWN | XJ_LEFT | XJ_FIRE, 0x16, 0x16},
	{XJ_BUT2, 0x00, 0x20},
	{XJ_BUT3, 0x00, 0x40},
	{XJ_BUT4, 0x00, 0x80},
	{XJ_LEFT | XJ_FIRE | XJ_BUT2, 0x12, 0x32},
};

// every contact as the port gives it; the high byte is not decoded
static int reads(Computer* comp) {
	int ok = 1;
	for (size_t i = 0; i < sizeof(contact) / sizeof(contact[0]); i++) {
		comp->joyb->state = contact[i].xj;
		int val = comp->joyb->extbuttons ? contact[i].val8 : contact[i].val;
		if ((pin(comp, 0x0037) != val) || (pin(comp, 0xff37) != val)) ok = 0;
	}
	comp->joyb->state = 0;
	return ok;
}

static void fitted(const char* hw, int ram, int disk) {
	Computer* comp = machine(hw, ram, disk);
	check(hw, "takes a second one", hw_takes_joy2(comp->hw));
	int was = pin(comp, 0x37);
	comp->joyb->state = XJ_UP | XJ_FIRE;
	check(hw, "not fitted, a contact held: #37 as it was", pin(comp, 0x37) == was);
	comp->joyb->state = 0;
	comp->joyb->type = XJ_KEMPSTON2;
	check(hw, "#37 reads every contact", reads(comp));
	comp->joyb->extbuttons = 1;
	check(hw, "8-bit: Fire 2..4 on d5..d7", reads(comp));
	comp->joyb->extbuttons = 0;
	comp->joy->type = XJ_KEMPSTON;
	comp->joy->state = XJ_LEFT;
	comp->joyb->state = XJ_RIGHT;
	check(hw, "#1F and #37 apart", ((pin(comp, 0x1f) & 0x1f) == XJ_LEFT) && (pin(comp, 0x37) == XJ_RIGHT));
	if (disk == DIF_BDI) {
		comp->joyb->state = 0;
		comp->flgDOS = 1;
		comp->hw->mapMem(comp);
		int idle = pin(comp, 0x37);
		comp->joyb->state = 0x1f;
		check(hw, "TR-DOS: #37 is not the joystick's", pin(comp, 0x37) == idle);
	}
	compDestroy(comp);
}

static const struct {int xj, val;} fuller[] = {
	{0, 0xff},
	{XJ_UP, 0xfe},
	{XJ_DOWN, 0xfd},
	{XJ_LEFT, 0xfb},
	{XJ_RIGHT, 0xf7},
	{XJ_FIRE, 0x7f},
	{XJ_UP | XJ_RIGHT, 0xf6},
	{XJ_DOWN | XJ_LEFT | XJ_FIRE, 0x79},
	{XJ_BUT2 | XJ_BUT3 | XJ_BUT4, 0xff},
};

static int fuller_reads(Computer* comp) {
	int ok = 1;
	for (size_t i = 0; i < sizeof(fuller) / sizeof(fuller[0]); i++) {
		comp->joyb->state = fuller[i].xj;
		if ((pin(comp, 0x007f) != fuller[i].val) || (pin(comp, 0xff7f) != fuller[i].val)) ok = 0;
		if (joy_fuller(fuller[i].val) != (fuller[i].xj & 0x1f)) ok = 0;
	}
	comp->joyb->state = 0;
	return ok;
}

static void fuller_on(const char* hw, int ram, int disk) {
	Computer* comp = machine(hw, ram, disk);
	check(hw, "takes a Fuller", hw_takes_fuller(comp->hw));
	int was7f = pin(comp, 0x7f);
	int was1f = pin(comp, 0x1f);
	int was37 = pin(comp, 0x37);
	comp->joyb->state = XJ_UP | XJ_FIRE;
	check(hw, "not fitted, a contact held: #7F as it was", pin(comp, 0x7f) == was7f);
	comp->joyb->state = 0;
	comp->joyb->type = XJ_FULLER;
	check(hw, "#7F reads every contact", fuller_reads(comp));
	comp->joyb->state = XJ_UP | XJ_FIRE;
	check(hw, "the Fuller alone: #1F and #37 as they were", (pin(comp, 0x1f) == was1f) && (pin(comp, 0x37) == was37));
	comp->joy->type = XJ_KEMPSTON;
	comp->joy->state = XJ_LEFT;
	comp->joyb->state = XJ_RIGHT;
	check(hw, "#1F and #7F apart", ((pin(comp, 0x1f) & 0x1f) == XJ_LEFT) && (pin(comp, 0x7f) == 0xf7));
	if (disk == DIF_BDI) {
		comp->joyb->state = 0;
		comp->flgDOS = 1;
		comp->hw->mapMem(comp);
		int idle = pin(comp, 0x7f);
		comp->joyb->state = 0x1f;
		check(hw, "TR-DOS: #7F is not the joystick's", pin(comp, 0x7f) == idle);
	}
	compDestroy(comp);
}

static void pout(Computer* comp, int port, int val) {
	comp->flgBDI = (comp->flgDOS && (comp->dif->type == DIF_BDI)) ? 1 : 0;
	comp->hw->out(comp, port, val);
}

static int near_mhz(double a, double b) {
	return (a - b < 1e-6) && (b - a < 1e-6);
}

static void fuller_box(void) {
	const char* hw = "ZX48";
	Computer* comp = machine(hw, MEM_48K, DIF_BDI);
	aymChip* ay = comp->ts->chipA;
	check(hw, "takes the Box", hw_takes_fuller_box(comp->hw));
	int was3f = pin(comp, 0x3f);
	pout(comp, 0x3f, 1);
	pout(comp, 0x5f, 5);
	check(hw, "x1 AY: #3F and #5F are not its ports", (ay->reg[1] == 0) && (pin(comp, 0x3f) == was3f));
	pout(comp, 0xfffd, 1);
	int wasay = pin(comp, 0xfffd);
	pout(comp, 0xbffd, 9);
	check(hw, "x1 AY: #FFFD and #BFFD are", (wasay == 0) && (pin(comp, 0xfffd) == 9));
	check(hw, "x1 AY: half the CPU's clock", near_mhz(ay->frq, 1.75));
	comp->ts->type = TS_FULLER;
	ts_set_frq(comp->ts, 0, comp->cpuFrq);
	compReset(comp, RES_128);
	comp->flgDOS = 0;
	int ok = 1;
	for (int i = 0; i < 14; i++) {
		pout(comp, 0x3f, i);
		pout(comp, 0xaa5f, i + 1);		// OUT (n),A leaves A in the high byte
	}
	for (int i = 0; i < 14; i++) {
		pout(comp, 0xff3f, i);
		if ((pin(comp, 0x3f) != i + 1) || (ay->reg[i] != i + 1)) ok = 0;
	}
	check(hw, "the Box: every register through #3F and #5F", ok);
	int idle = pin(comp, 0xbffd);
	pout(comp, 0x3f, 2);
	pout(comp, 0xfffd, 4);
	pout(comp, 0xbffd, 0x77);
	check(hw, "the Box: nothing on #FFFD and #BFFD", (pin(comp, 0xfffd) == idle) && (pin(comp, 0x3f) == 3) && (ay->reg[2] == 3) && (ay->reg[4] == 5));
	pout(comp, 0x3f, 0x10);
	check(hw, "the Box: no such register, #3F as with none", pin(comp, 0x3f) == was3f);
	check(hw, "the Box: its own clock", near_mhz(ay->frq, FULLER_AY_MHZ));
	compSetBaseFrq(comp, 4.0);
	check(hw, "the Box: ...whatever the CPU's", near_mhz(ay->frq, FULLER_AY_MHZ));
	ts_set_frq(comp->ts, 1.773447, comp->cpuFrq);
	check(hw, "the Box: ...unless one is set", near_mhz(ay->frq, 1.773447));
	comp->joyb->type = XJ_FULLER;
	comp->joyb->state = XJ_FIRE;
	pout(comp, 0x3f, 6);
	check(hw, "the Box: its joystick beside it", (pin(comp, 0x7f) == 0x7f) && (pin(comp, 0x3f) == 7));
	comp->flgDOS = 1;
	comp->hw->mapMem(comp);
	pout(comp, 0x5f, 0x1f);
	comp->flgDOS = 0;
	comp->hw->mapMem(comp);
	check(hw, "TR-DOS: #5F is not the Box's", ay->reg[6] == 7);
	compDestroy(comp);
	comp = machine("ZX128", MEM_128K, DIF_NONE);
	check("ZX128", "takes no Box", !hw_takes_fuller_box(comp->hw));
	compDestroy(comp);
}

// a tone in a snapshot of one kind of AY, opened on the other and on its own
static void fuller_snap(const char* dir) {
	static const char* kind[2] = {"x1 AY", "the Box"};
	char path[4096];
	snprintf(path, sizeof(path), "%s/joy.z80", dir);
	for (int from = 0; from < 2; from++) for (int to = 0; to < 2; to++) {
		int vol[2];
		Computer* comp = machine("ZX48", MEM_48K, DIF_NONE);
		comp->ts->type = from ? TS_FULLER : TS_NONE;
		pout(comp, from ? 0x3f : 0xfffd, 8);
		pout(comp, from ? 0x5f : 0xbffd, 15);
		szxBuf b;
		int err = (szx_build(comp, &b) != ERR_OK) || b.fail || saveZ80(comp, path, 0);
		compDestroy(comp);
		for (int i = 0; i < 2; i++) {
			comp = machine("ZX48", MEM_48K, DIF_NONE);
			comp->ts->type = to ? TS_FULLER : TS_NONE;
			err |= i ? loadZ80(comp, path, 0) : loadSZX_buf(comp, b.data, b.len);
			vol[i] = comp->ts->chipA->reg[8];
			compDestroy(comp);
		}
		sb_free(&b);
		remove(path);
		char what[96];
		snprintf(what, sizeof(what), "%s's tone, .szx and .z80, on %s: %s", kind[from], kind[to], (from == to) ? "plays on" : "silent");
		check("ZX48", what, !err && (vol[0] == vol[1]) && (vol[0] == ((from == to) ? 15 : 0)));
	}
}

static void fuller_refused(const char* hw, int ram) {
	Computer* comp = machine(hw, ram, DIF_NONE);
	check(hw, "takes no Fuller", !hw_takes_fuller(comp->hw));
	compDestroy(comp);
}

static void refused(const char* hw, int ram) {
	Computer* comp = machine(hw, ram, DIF_NONE);
	check(hw, "has no place for it", !hw_takes_joy2(comp->hw));
	compDestroy(comp);
}

int main(int argc, char** argv) {
	printf("== ports\n");
	fitted("ZX48", MEM_48K, DIF_BDI);
	fitted("ZX128", MEM_128K, DIF_BDI);
	fitted("Plus2A", MEM_128K, DIF_NONE);
	fitted("Plus3", MEM_128K, DIF_P3DOS);
	fitted("Pentagon", MEM_128K, DIF_BDI);
	fitted("Pentagon1024SL", MEM_1M, DIF_BDI);
	fitted("Scorpion", MEM_256K, DIF_BDI);
	fitted("ScorpionTP", MEM_256K, DIF_BDI);
	fitted("ATM2", MEM_512K, DIF_BDI);
	fitted("Baseconf", MEM_4M, DIF_BDI);
	fitted("TSConf", MEM_4M, DIF_BDI);
	fitted("Robik", MEM_48K, DIF_NONE);
	refused("Phoenix", MEM_1M);
	refused("Profi3", MEM_512K);
	refused("Profi", MEM_1M);
	refused("ALF", MEM_128K);
	refused("ZXNext", MEM_2M);
	printf("== fuller\n");
	fuller_on("ZX48", MEM_48K, DIF_BDI);
	fuller_on("ZX128", MEM_128K, DIF_BDI);
	fuller_on("Plus2A", MEM_128K, DIF_NONE);
	fuller_on("Plus3", MEM_128K, DIF_P3DOS);
	fuller_refused("Pentagon", MEM_128K);
	fuller_refused("Scorpion", MEM_256K);
	fuller_refused("Phoenix", MEM_1M);
	fuller_refused("Profi", MEM_1M);
	fuller_refused("Robik", MEM_48K);
	fuller_refused("ALF", MEM_128K);
	fuller_refused("ZXNext", MEM_2M);
	printf("== fuller box\n");
	fuller_box();
	fuller_snap((argc > 1) ? argv[1] : ".");
	return failures ? 1 : 0;
}
