#include "../spectrum.h"
#include "zx_step.h"

#include <string.h>
#include <time.h>

#define flgZ_I	ATM_FLG_Z_I

#define p77hi	reg[16]
#define p77lo	reg[17]

#define memFlag(_n)	reg[0xf0 + (_n)]
#define memPage(_n)	reg[0xf8 + (_n)]

// TODO : fill memMap & set prt1 for reset to separate ROM pages
void atm2Reset(Computer* comp) {
	comp->flgDOS = 1;
	comp->p77hi = 0;
	kbd_set_type(comp->keyb, KBD_SPECTRUM);
	comp->keyb->wcom = 0;
	comp->keyb->warg = 0;
	comp->flgZ_I = 1;
	comp_kbd_release(comp);
}

void atmSetBank(Computer* comp, int bank, int idx) { // memEntry me) {
	idx &= 7;
	unsigned char page = comp->memPage(idx) ^ 0xff;
	if (comp->memFlag(idx) & 0x80) {
		if (comp->memFlag(idx) & 0x40) {
			page = (page & 0x38) | (comp->p7FFD & 7);	// mix with 7FFD bank;
		} else {
			page = (page & 0x3e) | (comp->flgDOS ? 1 : 0);	// mix with dosen
		}
	}
	memSetBank(comp->mem, bank, (comp->memFlag(idx) & 0x40) ? MEM_RAM : MEM_ROM, page, MEM_16K, NULL, NULL, NULL);
}

void atm2MapMem(Computer* comp) {
	if (comp->p77hi & 1) {			// pen = 0: last rom page in every bank && dosen on
		int adr = (comp->flgROM) ? 4 : 0;
		atmSetBank(comp, 0x00, adr); // comp->memMap[adr]);
		atmSetBank(comp, 0x40, adr+1); //comp->memMap[adr+1]);
		atmSetBank(comp, 0x80, adr+2); //comp->memMap[adr+2]);
		atmSetBank(comp, 0xc0, adr+3); //comp->memMap[adr+3]);
	} else {
		comp->flgDOS = 1;
		memSetBank(comp->mem,0x00,MEM_ROM,0xff,MEM_16K, NULL, NULL, NULL);
		memSetBank(comp->mem,0x40,MEM_ROM,0xff,MEM_16K, NULL, NULL, NULL);
		memSetBank(comp->mem,0x80,MEM_ROM,0xff,MEM_16K, NULL, NULL, NULL);
		memSetBank(comp->mem,0xc0,MEM_ROM,0xff,MEM_16K, NULL, NULL, NULL);
	}
}

// out

void atm2OutFE(Computer* comp, int port, int val) {
	xOutFE(comp, port, val);
	if (~port & 0x08) {		// A3 = 0 : bright border
		comp->vid->nextbrd |= 0x08;
		comp->vid->brdcol = comp->vid->nextbrd;
	}
}

void atm2Out77(Computer* comp, int port, int val) {		// dos
	switch (val & 7) {
		case 0: vid_set_mode(comp->vid,VID_ATM_EGA); break;
		case 2: vid_set_mode(comp->vid,VID_ATM_HWM); break;
		case 3: vid_set_mode(comp->vid,VID_NORMAL); break;
		case 6: vid_set_mode(comp->vid,VID_ATM_TEXT); break;
		default: vid_set_mode(comp->vid,VID_UNKNOWN); break;
	}
	compSetHwTurbo(comp,(val & 0x08) ? 2 : 1);
	comp->flgZ_I = (val & 0x20) ? 1 : 0;
	comp->p77lo = val & 0xff;
	comp->p77hi = (port & 0xff00) >> 8;
	atm2MapMem(comp);
}

// Where a snapshot expects to find the machine (see comp_snap_map): the boot
// rom stands in every window until the menu turns the pager on. This is what
// its "SPECTRUM 128" entry leaves behind - rom #26 in window 0 with 7FFD.b4 = 0
// and #24 with it set, which a 64K rom masks down to the 128 and the 48 one
// with TR-DOS and the boot rom in the odd page of each, then ram 5 and 2 and
// the 7FFD page in window 3. The one thing not copied is the speed: the menu
// starts its 128 in turbo, and a snapshot wants the plain 3.5 MHz.
static const unsigned char atm2_snap_flag[8] = {0x80, 0x40, 0x40, 0xc0, 0x80, 0x40, 0x40, 0xc0};
static const unsigned char atm2_snap_page[8] = {0xd9, 0xfa, 0xfd, 0xff, 0xdb, 0xfa, 0xfd, 0xff};

static void atm2_snap_map(Computer* comp) {
	comp->flgDOS = 0;
	comp->flgROM = (comp->p7FFD & 0x10) ? 1 : 0;
	for (int i = 0; i < 8; i++) {
		comp->memFlag(i) = atm2_snap_flag[i];
		comp->memPage(i) = atm2_snap_page[i];
	}
	atm2Out77(comp, 0xff77, 0xa3);		// A8 high: pager on, A14: palette closed; #A3: common video, frame int, 3.5 MHz
}

void atm2OutF7(Computer* comp, int port, int val) {			// dos
	int adr = (comp->flgROM ? 4 : 0) | ((port & 0xc000) >> 14);	// rom2.a15.a14
	comp->memFlag(adr) = val & 0xc0;				// copy b6,7 to flag
	comp->memPage(adr) = (val & 0x3f) | 0xc0;			// set b6,7 for PentEvo capability
	atm2MapMem(comp);
}

void atm2Out7FFD(Computer* comp, int port, int val) {
	if (comp->p7FFD & 0x20) return;
	comp->flgROM = (val & 0x10) ? 1 : 0;
	comp->p7FFD = val & 0xff;
	comp->vid->vidPage = (val & 0x08) ? 7 : 5;
	atm2MapMem(comp);
}

static const unsigned char atm2clev[16] = {0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};

void atm2OutFF(Computer* comp, int port, int val) {		// dos. bdiOut already done
	if (comp->p77hi & 0x40) return;			// pen2 = 1
	val ^= 0xff;	// inverse colors
	int adr = comp->vid->brdcol & 0x0f;
	xColor xcol;
	port ^= 0xff00;
	if (!comp->flgDDP) port = (port & 0xff) | ((val << 8) & 0xff00);
	xcol.b = atm2clev[((val & 0x01) << 3) | ((val & 0x20) >> 3) | ((port & 0x0100) >> 7) | ((port & 0x2000) >> 13)];
	xcol.r = atm2clev[((val & 0x02) << 2) | ((val & 0x40) >> 4) | ((port & 0x0200) >> 8) | ((port & 0x4000) >> 14)];
	xcol.g = atm2clev[((val & 0x10) >> 1) | ((val & 0x80) >> 5) | ((port & 0x1000) >> 11)| ((port & 0x8000) >> 15)];
	vid_set_col(comp->vid, adr, xcol);
}

// in

static int kmodTab2[4] = {KBD_SPECTRUM, KBD_ATM2_CODE, KBD_ATM2_CPM, KBD_ATM2_DIRECT};
static unsigned char kmodVer[4] = {6,0,1,0};

int atm2inFE(Computer* comp, int port) {
	// int res = kbdRead(comp->keyb, port & 0xffff);
	int res = 0xff;
	int hi = (port >> 14) & 3;
	struct tm tmv;
	struct tm* ctime = xhost_tm(&tmv);	// frozen under --bench as the other clocks are
	if (!ctime) {
		memset(&tmv, 0, sizeof(tmv));
		ctime = &tmv;
	}
	if (comp->keyb->wcom) {
		comp->keyb->com = (port >> 8) & 0x3f;
		comp->keyb->wcom = 0;
		switch(comp->keyb->com) {
			case 0x01: res = kmodVer[hi]; break;
			case 0x07: xt_log_clear(comp->keyb); break;
			case 0x00:
			case 0x09:
				switch(hi) {
					case 0:
						res = comp->keyb->keycode;
						comp->keyb->keycode = 0;
						break;
					case 1: res = comp->keyb->lastkey; break;
					case 2: res = comp->keyb->flag1; break;
					case 3: res = comp->keyb->flag2; break;
				}
				break;
			case 0x0a: comp->keyb->flag1 |= KFL_RUS; break;
			case 0x0b: comp->keyb->flag1 &= ~KFL_RUS; break;
			case 0x0c: break;			// TODO: pause
			case 0x0d:
				//comp->keyb->reset = 1;
				break;
			case 0x10:
				switch(hi) {
					case 0: res = ctime->tm_sec & 0xff; break;
					case 1: res = ctime->tm_min & 0xff; break;
					case 2: res = ctime->tm_hour & 0xff; break;
				}
				break;
			case 0x12:
				switch(hi) {
					case 0: res = ctime->tm_mday & 0xff; break;
					case 1: res = ctime->tm_mon & 0xff; break;
					case 2: res = ctime->tm_year & 0xff; break;
				}
				//printf("%i = %i\n",hi,res);
				break;
			case 0x16: break;
			case 0x17: break;
			case 0x11:				// set time
			case 0x13:				// set date
			case 0x14:				// set P1 bits
			case 0x15:				// res P1 bits
			case 0x08:				// set mode
				comp->keyb->warg = 1;
				break;
			default: res = 0xff; break;
		}
	} else if (comp->keyb->warg) {
		comp->keyb->arg = (port >> 8) & 0xff;
		comp->keyb->warg = 0;
		switch (comp->keyb->com) {
			case 0x08:
				kbd_set_type(comp->keyb, kmodTab2[comp->keyb->arg & 3]);
				break;
		}
	} else if ((port & 0xff00) == 0x5500) {
		comp->keyb->wcom = 1;
		comp->keyb->warg = 0;
		res = 0xaa;
	} else {
		res = kbd_rd(comp->keyb, port);
	}

	if ((comp->p77lo & 0x40) || (comp->keyb->core->id == KBD_SPECTRUM)) {
		res |= zx_ear(comp) ? 0x40 : 0x00;
		zx_tape_detect(comp);
	}
	return res;
}

static xPort atm2PortMap[] = {
	{0x00ff,0x001f,0,2,2,xIn1F,	NULL},		// joystick
	{0x0007,0x00fe,2,2,2,atm2inFE,	atm2OutFE},
	{0x0007,0x00fa,2,2,2,NULL,	NULL},		// fa
//	{0x0007,0x00fb,2,2,2,NULL,	atm2OutFB},	// fb (covox)
	{0x8202,0x7ffd,2,2,2,NULL,	atm2Out7FFD},
	{0x8202,0x7dfd,2,2,2,NULL,	NULL},		// 7DFD
	{0xc202,0xbffd,2,2,2,NULL,	xOutBFFD},	// ay
	{0xc202,0xfffd,2,2,2,xInFFFD,	xOutFFFD},
	// !dos
	{0xffff,0xfadf,0,2,2,xInFADF,	NULL},		// k-mouse
	{0xffff,0xfbdf,0,2,2,xInFBDF,	NULL},
	{0xffff,0xffdf,0,2,2,xInFFDF,	NULL},
	// dos
	{0x009f,0x00ff,1,2,2,NULL,	atm2OutFF},	// palette (dos)
	{0x009f,0x00f7,1,2,2,NULL,	atm2OutF7},
	{0x009f,0x0077,1,2,2,NULL,	atm2Out77},
	{0x0000,0x0000,2,2,2,zx_in_float,	NULL}
};

void atm2Out(Computer* comp, int port, int val) {
	if (~comp->p77hi & 2) comp->flgBDI = 1;
	int held = (zx_dev_wr(comp, port, val) == IDE_HELD);
	difOut(comp->dif, port, val, comp->flgBDI);
	if (!held) hwOut(atm2PortMap, comp, port, val, 1);
}

int atm2In(Computer* comp, int port) {
	int res = -1;
	if (~comp->p77hi & 2) comp->flgBDI = 1;
	if (zx_dev_rd(comp, port, &res)) return res;
	if (difIn(comp->dif, port, &res, comp->flgBDI)) return res;
	res = hwIn(atm2PortMap, comp, port);
	return res;
}

void atm2_sync(Computer* comp, int ns) {
	atm2_step_in(comp);
	zx_sync_in(comp, ns);
}

static void atm2_step(Computer* comp) {
	atm2_step_in(comp);
}

// Z_I is the per-step part of its sync
static const hwQuiet atm2_quiet = {HWQ_ACK_ZX, NULL, atm2_step, zx_devs_sync, zx_fetch_quiet, 0};

void atm2_keyp(Computer* comp, keyEntry* kent) {
	switch(kent->key) {
		case XKEY_LSHIFT: comp->keyb->flag1 |= KFL_SHIFT; break;
		case XKEY_RSHIFT: comp->keyb->flag2 |= KFL_RSHIFT; break;
		case XKEY_RCTRL:
		case XKEY_LCTRL: comp->keyb->flag1 |= KFL_CTRL; break;
		case XKEY_RALT:
		case XKEY_LALT: comp->keyb->flag1 |= KFL_ALT; break;
		case XKEY_CAPS: comp->keyb->flag1 ^= KFL_CAPS; break;
	}
	kbd_press(comp->keyb, kent);
}

void atm2_keyr(Computer* comp, keyEntry* kent) {
	//kbdRelease(comp->keyb, kent);
	switch(kent->key) {
		case XKEY_LSHIFT: comp->keyb->flag1 &= ~KFL_SHIFT; break;
		case XKEY_RSHIFT: comp->keyb->flag2 &= ~KFL_RSHIFT; break;
		case XKEY_RCTRL:
		case XKEY_LCTRL: comp->keyb->flag1 &= ~KFL_CTRL; break;
		case XKEY_RALT:
		case XKEY_LALT: comp->keyb->flag1 &= ~KFL_ALT; break;
	}
	kbd_release(comp->keyb, kent);
}

xPortDsc atm_port_tab[] = {
	{0x7ffd, REG_BYTE, offsetof(Computer, p7FFD)},
	{0xeff7, REG_BYTE, offsetof(Computer, pEFF7)},
	{-1, 0, 0}
};

HardWare atm_hw_core = {HW_ATM2,"ATM2","ATM Turbo 2+ (v7.10)",MEM_128K | MEM_256K | MEM_512K | MEM_1M,1.0,NULL,atm_port_tab,
			zx_init,atm2MapMem,atm2Out,atm2In,stdMRd,stdMWr,zx_irq,zx_ack,atm2Reset,atm2_sync,atm2_keyp,atm2_keyr,zx_vol,
			atm2_snap_map,NULL,&atm2_quiet, .sndtake = zx_snd_take, .sndmix = zx_mix};

#undef USE_NEW_KBD
