#include "fdc.h"

#include <stdio.h>

// NOTE: cdb4 = crc for A1,A1,A1
// init value of crc must be FFFF, accumulation starting from 1st A1

// Times in ns, for the 1 MHz clock of the Beta disk interface. Turbo shortens the
// steps but keeps a command busy for a moment: code that waits for BUSY to rise
// after a command (the Profi's BIOS) must get to see it.
static const int pauses[4] = {6000000,12000000,20000000,30000000};	// step rate, type I r bits
#define VG_START	24000		// TDIR at 1 MHz: a type I command shows nothing before its first step
#define VG_SETTLE	15000000	// head settling: verify, and the E flag of type II/III
#define VG_TURBO_STEP	20000
#define VG_TURBO_BYTE	500	// ns a byte takes with fast disk access

static int vg_step_time(FDC* fdc) {
	return fdc_turbo(fdc) ? VG_TURBO_STEP : pauses[fdc->com & 3];
}

// A disk turning under the head: in, the door shut, the motor (HLD on the Beta) on.
// Else the WD gets no bytes and no index pulses of the disk's
static int vg_turns(FDC* fdc) {
	return fdc->flp->insert && fdc->flp->door && fdc->flp->motor;
}

// An index pulse #FF bit 3 made, not yet seen by the command (bdiOut, bdiSync)
static int vg_forced_index(FDC* fdc) {
	if (fdc->xcnt <= 0) return 0;
	fdc->xcnt = 0;
	return 1;
}

// The disk on a byte, and whether /IP pulsed: the disk's index hole or #FF bit 3
static int vg_index(FDC* fdc) {
	int disk = vg_turns(fdc) ? flpNext(fdc->flp, fdc->side) : 0;
	return vg_forced_index(fdc) || disk;
}

// A data byte off the disk, and on to the next: with no disk turning no flux comes, and the
// separator's free-running clock still makes bytes - zeros - for the command to count
static int vg_rd(FDC* fdc) {
	if (!vg_turns(fdc)) return 0x00;
	int v = flpRd(fdc->flp, fdc->side);
	flpNext(fdc->flp, fdc->side);
	return v;
}

// A byte written: onto no disk while none turns under the head
static void vg_wr(FDC* fdc, int v) {
	if (!vg_turns(fdc)) return;
	flpWr(fdc->flp, fdc->side, v);
	flpNext(fdc->flp, fdc->side);
}

// WD1793 (KR1818VG93 on the Soviet clones)

// HLD is one line on the Beta boards: every drive's motor, and READY (Evo, Profi,
// Pentagon sheets)
void vg_hld(FDC* fdc, int on) {
	for (int i = 0; i < 4; i++)
		if (fdc->flop[i]) fdc->flop[i]->motor = on ? 1 : 0;
}

// An index pulse, the disk's or #FF bit 3's: idle, the 15th unloads the head (FD179X)
void vg_index_pulse(FDC* fdc) {
	if (!fdc->idle) {
		fdc->xcnt = fdc->bytedelay;	// a command's: the step that waits for one sees it
		return;
	}
	if (!fdc->flp->motor) return;
	if (--fdc->cnt > 0) return;
	vg_hld(fdc, 0);
	fdc->plan = NULL;
}

// add byte to CRC
void add_crc_16(FDC* fdc, unsigned char val) {
	unsigned int tkk = fdc->crc;
	int i;
	tkk ^= val << 8;
	for (i = 8; i; i--) {
		if ((tkk *= 2) & 0x10000) tkk ^= 0x1021;
	}
	fdc->crc = tkk & 0xffff;
}

// read FCRC from disk (hi-low)
void rdFCRC(FDC* fdc) {
	fdc->fcrc = (flpRd(fdc->flp, fdc->side) << 8);
	flpNext(fdc->flp, fdc->side);
	fdc->fcrc |= flpRd(fdc->flp, fdc->side);
	flpNext(fdc->flp, fdc->side);
}

// save CRC to disk (hi-low)
void wrCRC(FDC* fdc) {
	vg_wr(fdc, (fdc->crc >> 8) & 0xff);
	vg_wr(fdc, fdc->crc & 0xff);
}

// wait ADR; wd: the WD's /IP (vg_index), no ID with no disk turning; else the disk's index
// return: 0 : not ADR, 1 : ADR, 2 : IDX
static int wait_adr(FDC* fdc, int wd) {
	fdc->wait += fdc_turbo(fdc) ? VG_TURBO_BYTE : fdc->bytedelay;
	if (wd ? vg_index(fdc) : flpNext(fdc->flp, fdc->side)) return 2;	// 2:IDX
	if ((wd && !vg_turns(fdc)) || (fdc->flp->field != 1)) return 0;	// 0:not ADR
	return 1;
}

// wait ADR mark & read to BUF[4] and FCRC
// return: 0 : not ADR, 1 : ADR readed in buf + fcrc, 2 : IDX
static int seek_adr(FDC* fdc, int wd) {
	int res = wait_adr(fdc, wd);
	if (res != 1) return res;
	fdc->crc = 0xcdb4;
	add_crc_16(fdc,0xfe);
	for (int i = 0; i < 4; i++) {
		fdc->buf[i] = flpRd(fdc->flp, fdc->side);
		add_crc_16(fdc, fdc->buf[i]);
		flpNext(fdc->flp, fdc->side);
	}
	rdFCRC(fdc);
	fdc->wait += fdc_turbo(fdc) ? 1 : (6 * fdc->bytedelay);	// delay : 6 byte reading
	return 1;					// 1:ADR
}

int seekADR(FDC* fdc) {
	return seek_adr(fdc, 0);
}

// send byte FDC->Floppy (wr commands)
int vgSendByte(FDC* fdc) {
	int res = 0;
	if (fdc_turbo(fdc)) {
		if (fdc->drq) {
			if (fdc->tns > fdc->bytedelay) {	// not loaded: a zero written, Lost Data
				fdc->state |= 0x04;
				add_crc_16(fdc, 0x00);
				vg_wr(fdc, 0x00);
				fdc->tns = 0;
				res = 1;
			}
		} else {
			add_crc_16(fdc, fdc->data);
			vg_wr(fdc, fdc->data);
			fdc->drq = 1;
			fdc->tns = 1;
			res = 1;
		}
		fdc->wait = 1;
	} else {
		unsigned char v = fdc->data;
		if (fdc->drq) {			// time to write byte, but isn't get it from CPU: a zero
			fdc->state |= 0x04;
			v = 0x00;
		}
		add_crc_16(fdc, v);
		vg_wr(fdc, v);
		fdc->drq = 1;
		fdc->wait += fdc->bytedelay;
		fdc->tns = 0;
		res = 1;
	}
	return res;
}

// get byte Floppy->FDC (rd commands)
int vgGetByte(FDC* fdc) {
	int res = 0;
	if (fdc_turbo(fdc) && vg_turns(fdc)) {
		// The disk spins far faster than a loader expects, so one that comes for the
		// data after playing its music would miss every byte: a byte waits for the cpu,
		// out of a budget of one real revolution per command (Unreal's fast mode does
		// the same). A program that never takes the data loses it at the normal pace.
		if (fdc->drq) {
			if (fdc->tns > fdc->bytedelay + fdc->hold) {
				fdc->hold = 0;
				fdc->state |= 0x04;
				fdc->data = vg_rd(fdc);		// the next byte overwrites it, and goes into the CRC
				fdc->tns = 0;
				res = 1;
			}
		} else {
			if (fdc->tns > fdc->bytedelay) {
				fdc->hold -= fdc->tns - fdc->bytedelay;
				if (fdc->hold < 0) fdc->hold = 0;
			}
			fdc->data = vg_rd(fdc);
			fdc->drq = 1;
			fdc->tns = 0;
			res = 1;
		}
		fdc->wait = 1;				// check every time (no delay)
	} else {
		if (fdc->drq) {
			fdc->state |= 0x04;		// data lost - time to read next byte, but previous is not transfered
		}
		fdc->data = vg_rd(fdc);		// no disk turning: zeros, at the real pace
		fdc->drq = 1;
		fdc->wait += fdc->bytedelay;
		fdc->tns = 0;
		res = 1;
	}
	return res;
}

// idle: the head unloads after 15 index pulses, the disk's or #FF bit 3's

void vgstp00(FDC* fdc) {
//	printf("stop\n");
	// a command's end raises INTRQ; a Force Interrupt's was set by vgExec
	if ((fdc->com & 0xf0) != 0xd0) fdc->irq = 1;
	if (((fdc->com & 0xe0) == 0xa0) || ((fdc->com & 0xf0) == 0xf0)) fdc->drq = 0;	// a write's end: no byte asked for
	fdc->idle = 1;
	fdc->xcnt = 0;			// a pulse of #FF bit 3 the command did not wait for
	if (fdc->flp->motor) fdc->cnt = 15;	// the head loaded: 15 pulses to unload it
	if (vg_turns(fdc)) {
		fdc->pos++;		// the disk turns, giving its pulses
	} else {
		fdc->plan = NULL;	// pulses only from #FF bit 3 (bdiOut)
	}
}

// at the real speed, fast disk access too: the head unloads 15 revolutions on, as READY
// (HLD) drops with it
void vgstp01(FDC* fdc) {
	if (!vg_turns(fdc)) {		// taken out, the door opened: pulses only from #FF bit 3
		fdc->plan = NULL;
		return;
	}
	fdc->wait += fdc->bytedelay;	// the disk's own pace: summed time (dif_quiet) the same
	if (flpNext(fdc->flp, fdc->side))	// turn floppy to next byte, check IDX
		vg_index_pulse(fdc);
}

static fdcCall vgStop[] = {&vgstp00, &vgstp01, NULL};

// idle, the disk turning to unload the head: its time may come in any pieces (dif_quiet),
// the unload too (fdcSync)
int vg_idle_spin(FDC* fdc) {
	return fdc->idle && (fdc->plan == vgStop) && (fdc->pos == 1);
}

// The head loaded and idle with no disk turning under it: the drive selected since, a disk
// put in or a door shut gives the pulses again
void vg_idle_turn(FDC* fdc) {
	if (fdc->plan || !fdc->idle || !vg_turns(fdc)) return;
	fdc->plan = vgStop;
	fdc->pos = 1;
	fdc->wait = 0;
}

void vgstp(FDC* fdc) {
	fdc->plan = vgStop;
	fdc->pos = 0;
}

// ================================
// check head pos (h=1, v=1, motor)

// prepare : check if check is on, set IDX count to 9; with no disk turning it waits for
// an ID or index pulses that do not come (FD179X, Type I verify)
void vgchk00(FDC* fdc) {
	if ((fdc->com & 0x0c) != 0x0c) {	// if (h=0 || v=0), stops
		vgstp(fdc);
	} else {
		fdc->cnt = 9;		// try seek ADR in 9 spins
		if (!fdc_turbo(fdc)) fdc->wait += VG_SETTLE;
		fdc->pos++;
	}
}

// read ADR mark in cnt spins, read ADR to buf. The side stays: the 1793 has no side
// output, and the 1795/7's SSO is not affected by Type I commands (FD179X, p.3, p.9);
// on the Beta it is #FF bit 4's
void vgchk01(FDC* fdc) {
	int res = seek_adr(fdc, 1);
	if (res == 2) {
		fdc->cnt--;
		if (fdc->cnt < 1) {
			fdc->state |= 0x10;		// SEEK error
			vgstp(fdc);
		}
	} else if ((res == 1) && (fdc->buf[0] == fdc->trk)) {
		fdc->pos++;
	}
}

// check CRC
void vgchk02(FDC* fdc) {
	if (fdc->crc != fdc->fcrc)
		fdc->state |= 0x08;		// crc error
	fdc->pos++;
}

static fdcCall vgCheck[] = {&vgchk00,&vgchk01,&vgchk02,&vgstp};	// prepare, seek/read ADR, check CRC, stop

void vgchk(FDC* fdc) {
	fdc->plan = vgCheck;
	fdc->pos = 0;
}

// =======
// restore

void vgseek00(FDC*);

// after the start: a seek down from track 255 that stops at TRK0
void vgres00(FDC* fdc) {
	fdc->trk = 0xff;
	fdc->pos++;
}

// do step in until TRK0 or Rtrk=0
void vgres01(FDC* fdc) {
	if (flp_trk0(fdc->flp) || (fdc->trk == 0)) {
		if (!flp_trk0(fdc->flp))
			fdc->state |= 0x10;
		fdc->trk = 0;
		fdc->pos++;
	} else {
		fdc->wait += vg_step_time(fdc);
		fdc->trk--;
		flpStep(fdc->flp, FLP_BACK);
	}
}

static fdcCall vgRest[] = {&vgseek00, &vgres00, &vgres01, &vgchk};

// MR's RESTORE: a real step time (Fast Disk Access too) before the first step, then TR follows
// the head; a command written meanwhile takes its place (vgExec)
void vgmr00(FDC* fdc) {
	fdc->cnt = 255;			// steps before it gives up (seek error)
	fdc->wait += flp_trk0(fdc->flp) ? 0 : pauses[fdc->com & 3];
	fdc->pos++;
}

void vgmr01(FDC* fdc) {
	if (flp_trk0(fdc->flp)) {
		fdc->trk = 0;
		fdc->pos++;
	} else if (--fdc->cnt < 0) {
		fdc->state |= 0x10;
		fdc->pos++;
	} else {
		flpStep(fdc->flp, FLP_BACK);
		if (fdc->trk > 0) fdc->trk--;
		fdc->wait += vg_step_time(fdc);
	}
}

static fdcCall vgMrRest[] = {&vgseek00, &vgmr00, &vgmr01, &vgchk};

// ====
// seek

void vgseek00(FDC* fdc) {
	fdc->fmode = 0;
	if (fdc->com & 8)
		vg_hld(fdc, 1);
	else if (!(fdc->com & 4))	// h=0, V=0 unloads the head (FD179X)
		vg_hld(fdc, 0);
	fdc->wait += VG_START;
	fdc->pos++;
}

void vgseek01(FDC* fdc) {
	if (fdc->trk == fdc->data) {
		fdc->pos++;
	} else if (fdc->trk < fdc->data) {
		flpStep(fdc->flp, FLP_FORWARD);
		fdc->trk++;
		fdc->wait += vg_step_time(fdc);
	} else {
		flpStep(fdc->flp, FLP_BACK);
		fdc->trk--;
		fdc->wait += vg_step_time(fdc);
	}
}

static fdcCall vgSeek[] = {&vgseek00, &vgseek01, &vgchk};

// ===========================
// step/step forward/step back

void vgstpf(FDC* fdc) {
	fdc->step = 1;
	fdc->pos++;
}

void vgstpb(FDC* fdc) {
	fdc->step = 0;
	fdc->pos++;
}

void vgstep(FDC* fdc) {
	flpStep(fdc->flp, fdc->step ? FLP_FORWARD : FLP_BACK);
	fdc->wait += vg_step_time(fdc);
	if (fdc->com & 0x10) {
		if (fdc->step)
			fdc->trk++;
		else
			fdc->trk--;
	}
	fdc->pos++;
}

static fdcCall vgStepF[] = {&vgseek00,&vgstpf,&vgstep,&vgchk};
static fdcCall vgStepB[] = {&vgseek00,&vgstpb,&vgstep,&vgchk};
static fdcCall vgStep[] = {&vgseek00,&vgstep,&vgchk};

// ============
// read sectors

// prepare
void vgrds00(FDC* fdc) {
//	if ((fdc->com & 0xe1) == 0x80) printf("RDSec(%.2X)...T:%.2X S:%.2X H:%i (FT:%.2X)\n",fdc->com, fdc->trk, fdc->sec, fdc->side, fdc->flp->trk);
	//printf("fdc com %.2X\n",fdc->com);
	fdc->fmode = 1;
	if (!fdc->flp->motor) {		// READY is HLD on the Beta, asked before HLD is set (FD179X)
		vgstp(fdc);
	} else {
		vg_hld(fdc, 1);
		if (fdc->com & 4) fdc->wait += VG_SETTLE;	// e=1, turbo too: loaders use the time
		fdc->cnt = 5;				// seek sector in 5 spins
		fdc->pos++;
	}
}

// seek right sector ADR
// with no disk turning no ID comes, and only #FF bit 3 gives index pulses: the command
// waits, as for a door open
void vgrds01(FDC* fdc) {
	int res = seek_adr(fdc, 1);
	if (res == 2) {
		fdc->cnt--;
		if (fdc->cnt < 1) {
			fdc->state |= 0x10;							// sector not found
			vgstp(fdc);
		}
	} else if (res == 1) {
		if ((fdc->buf[0] == fdc->trk) && (fdc->buf[2] == fdc->sec)) {			// check TRK,SEC
			if ((~fdc->com & 2) || (fdc->buf[1] == ((fdc->com & 8) ? 1 : 0))) {	// check HEAD (s, if c=1)
				if (fdc->crc != fdc->fcrc) {					// check CRC
					fdc->state |= 0x08;					// ADR crc error
					vgstp(fdc);
				} else {
					fdc->cnt = WD_DAM_WINDOW;				// the data mark must come within these bytes
					fdc->pos++;						// ADR found, next step
				}
			}
		}
	}
}

// seek sector DATA in next CNT bytes, else - array not found
void vgrds02(FDC* fdc) {
	if (fdc->cnt > 0) {
		int turns = vg_turns(fdc);	// the door opened under it: no mark comes in the window
		fdc->tmp = vg_rd(fdc);
		fdc->wait += fdc_turbo(fdc) ? VG_TURBO_BYTE : fdc->bytedelay;
		if (turns && ((fdc->flp->field == 2) || (fdc->flp->field == 3))) {
			fdc->buf[4] = fdc->tmp;
			fdc->pos++;
			fdc->wait = 0;
		}
		fdc->cnt--;
	} else {
		fdc->state |= 0x10;		// sector not found (array not found)
		vgstp(fdc);
	}
}

// init crc, set sector size
void vgrds03(FDC* fdc) {
	if (fdc->buf[4] == 0xf8) fdc->state |= 0x20;
	fdc->crc = 0xcdb4;
	add_crc_16(fdc, fdc->buf[4]);			// add DATA mark (F8 | FB)
	fdc->cnt = (0x80 << (fdc->buf[3] & 3));		// sector size (128,256,512,1024)
	fdc->drq = 0;
	fdc->dir = 1;					// dir: FDC to CPU
	fdc->wait = fdc->bytedelay;
	fdc->pos++;
	fdc->tns = 0;
//	printf("vgrds03: %i.%i.%i\n",fdc->trk,fdc->sec,fdc->cnt);
}

// transfer CNT bytes flp->cpu
void vgrds04(FDC* fdc) {
	if (!vgGetByte(fdc)) return;
	add_crc_16(fdc, fdc->data);
	fdc->cnt--;
	if (fdc->cnt < 1) {
		fdc->wait = fdc->bytedelay;
		fdc->pos++;
	}
}

// end: read, compare CRC, check multisector, stop
void vgrds05(FDC* fdc) {
	fdc->fcrc = vg_rd(fdc) << 8;	// not rdFCRC: the door may have opened in the data
	fdc->fcrc |= vg_rd(fdc);
	fdc->wait += fdc_turbo(fdc) ? 1 : (2 * fdc->bytedelay);
	if (fdc->crc != fdc->fcrc) {
		// printf("crc error\n");
		fdc->state |= 0x08;
		fdc->pos++;
	} else if (fdc->com & 0x10) {
		fdc->sec++;
		// printf("sec %i\n", fdc->sec);
		fdc->pos = 1;
		fdc->cnt = 5;
	} else {
		fdc->pos++;
	}
}

static fdcCall vgRdSec[] = {&vgrds00,&vgrds01,&vgrds02,&vgrds03,&vgrds04,&vgrds05,&vgstp};

// =============
// write sectors

// check write protect
void vgwrs00(FDC* fdc) {
	if (fdc->flp->protect) {
		fdc->state |= 0x40;
		vgstp(fdc);
	} else {
		fdc->drq = 1;
		fdc->dir = 0;
		fdc->pos++;
	}
}

// init crc, set F8/F9 (need roll flp back), prepare to write data
void vgwrs01(FDC* fdc) {
	if (fdc->drq) {				// no first byte: nothing written, Lost Data (FD179X, Write Sector)
		if (fdc_turbo(fdc) && (fdc->hold > 0)) {	// fast access: the cpu has a revolution, as in reads
			fdc->hold -= fdc->bytedelay;
			fdc->wait = fdc->bytedelay;
			return;
		}
		fdc->state |= 0x04;
		vgstp(fdc);
		return;
	}
	if (vg_turns(fdc)) flpPrev(fdc->flp, fdc->side);	// back to DATA mark
	fdc->crc = 0xcdb4;
	fdc->tmp = (fdc->com & 1) ? 0xf8 : 0xfb;
	add_crc_16(fdc, fdc->tmp);
	vg_wr(fdc, fdc->tmp);
	fdc->cnt = 0x80 << (fdc->buf[3] & 3);	// sector size
	fdc->wait = fdc->bytedelay;
	fdc->tns = 0;
	fdc->pos++;
}

// write CNT bytes
void vgwrs02(FDC* fdc) {
	if (!vgSendByte(fdc)) return;
	fdc->cnt--;
	if (fdc->cnt < 1) {
		fdc->drq = 0;
		fdc->pos++;
	}
}

// write crc, check multisector, end
void vgwrs03(FDC* fdc) {
	wrCRC(fdc);
	fdc->wait += fdc_turbo(fdc) ? 1 : (2 * fdc->bytedelay);
	if (fdc->com & 0x10) {
		fdc->sec++;
		fdc->pos = 2;
		fdc->cnt = 5;
		fdc->drq = 1;			// the next sector's first byte
	} else {
		fdc->pos++;
	}
}

static fdcCall vgWrSec[] = {&vgrds00,&vgwrs00,&vgrds01,&vgrds02,&vgwrs01,&vgwrs02,&vgwrs03,&vgstp};

// ============
// read address

void vgrda00(FDC* fdc) {
	int res = wait_adr(fdc, 1);
	if (res == 2) {
		fdc->cnt--;
		if (fdc->cnt < 1) {
			fdc->state |= 0x10;							// sector not found
			vgstp(fdc);
		}
	} else if (res == 1) {
		fdc->fcrc = 0;
		fdc->crc = 0xcdb4;
		add_crc_16(fdc,0xfe);				// add ADR mark
		fdc->cnt = 6;					// send 6 bytes FDC->CPU
		fdc->drq = 0;
		fdc->dir = 1;
		fdc->wait = fdc->bytedelay;
		fdc->tns = 0;					// the first byte's wait for the cpu starts here, as vgrds03's
		fdc->pos++;
	}
}

// read CNT bytes, last 2 bytes is CRC
void vgrda01(FDC* fdc) {
	if (!vgGetByte(fdc)) return;
	fdc->cnt--;
	switch (fdc->cnt) {
		case 0: fdc->fcrc |= (fdc->data & 0xff);
			fdc->wait = fdc->bytedelay;
			fdc->pos++;
			break;
		case 1: fdc->fcrc = (fdc->data << 8) & 0xff00;
			break;
		case 5: fdc->sec = fdc->data;
		default: add_crc_16(fdc, fdc->data);
			break;

	}
}

static fdcCall vgRdAdr[] = {&vgrds00,&vgrda00,&vgrda01,&vgchk02,&vgstp};

// ==========
// read track

// wait IDX
void vgrdt00(FDC* fdc) {
	fdc->wait += fdc_turbo(fdc) ? VG_TURBO_BYTE : fdc->bytedelay;
	if (vg_index(fdc)) {
		fdc->drq = 0;
		fdc->dir = 1;
		fdc->tns = 0;		// the first byte's wait for the cpu starts here, as vgrds03's
		fdc->pos++;
	}
}

void vgrdt01(FDC* fdc) {
	if (vg_forced_index(fdc)) {			// the next index ends it, the disk's or #FF's
		fdc->pos++;
		return;
	}
	if (!vgGetByte(fdc)) return;
	if (fdc->flp->pos == 0) fdc->pos++;		// end of trk (same as IDX)
}

static fdcCall vgRdTrk[] = {&vgrds00,&vgrdt00,&vgrdt01,&vgstp};

// write track

void vgwrt00(FDC* fdc) {
	fdc->wait += fdc_turbo(fdc) ? VG_TURBO_BYTE : fdc->bytedelay;
	if (fdc_turbo(fdc) && fdc->drq) fdc->hold -= VG_TURBO_BYTE;	// fast access: a real revolution's time
	if (vg_index(fdc)) {
		if (fdc->drq) {				// no first byte by the index: Lost Data, nothing written (FD179X)
			if (fdc_turbo(fdc) && (fdc->hold > 0)) return;	// the next index
			fdc->state |= 0x04;
			vgstp(fdc);
			return;
		}
		fdc->pos++;
		fdc->wait = fdc->bytedelay;
	}
}

void vgwrt01(FDC* fdc) {
	if (!vgSendByte(fdc)) return;
	if ((fdc->flp->pos == 0) || vg_forced_index(fdc)) {
		fdc->drq = 0;
		fdc->pos++;
	}
}

void vgwrt02(FDC* fdc) {
	flpFillFields(fdc->flp, (fdc->flp->trk << 1) | fdc->side, 1);
	fdc->pos++;
}

static fdcCall vgWrTrk[] = {&vgrds00,&vgwrs00,&vgwrt00,&vgwrt01,&vgwrt02,&vgstp};

// ROM traps: a Read Sector's byte with more to come, or a Write Sector's wanted byte not its last
int vg_trap_more(FDC* fdc, int wr) {
	if (!fdc->plan || !fdc->drq || !fdc_turbo(fdc) || !vg_turns(fdc)) return 0;
	if (wr) return (fdc->plan == vgWrSec) && (fdc->plan[fdc->pos] == vgwrs02) && (fdc->cnt > 1);
	return (fdc->plan == vgRdSec) && (fdc->plan[fdc->pos] == vgrds04) && (fdc->cnt > 0);
}

typedef struct {
	int mask;
	int val;
	fdcCall* plan;
} vgComItem;

static vgComItem vgComTab[] = {
	{0xf0, 0x00, vgRest},		// 0000xxxx - restore
	{0xf0, 0x10, vgSeek},		// 0001xxxx - seek
	{0xe0, 0x20, vgStep},		// 001xxxxx - step
	{0xe0, 0x40, vgStepF},		// 010xxxxx - step forward
	{0xe0, 0x60, vgStepB},		// 011xxxxx - step back
	{0xe1, 0x80, vgRdSec},		// 100xxxx0 - read sectors
	{0xe0, 0xa0, vgWrSec},		// 101xxxxx - write sectors
	{0xfb, 0xc0, vgRdAdr},		// 11000x00 - read address
	{0xfb, 0xe0, vgRdTrk},		// 11100x00 - read track
	{0xfb, 0xf0, vgWrTrk},		// 11110x00 - write track
	{0x00, 0x00, vgStop}		// othercom - do nothing
};

// Every plan a command can run, so a snapshot can name the one in progress
// (dif_plan_id())
fdcCall* const vgPlans[] = {vgStop, vgCheck, vgRest, vgSeek, vgStepF, vgStepB, vgStep,
	vgRdSec, vgWrSec, vgRdAdr, vgRdTrk, vgWrTrk, vgMrRest, NULL};
// each plan's steps, in vgPlans' order: a plan ends in a step that goes on to another,
// not in NULL, so a snapshot's step is checked against these (dif_plan_steps)
#define VG_LEN(p) ((int)(sizeof(p) / sizeof((p)[0])))
const int vgPlanLen[] = {VG_LEN(vgStop), VG_LEN(vgCheck), VG_LEN(vgRest), VG_LEN(vgSeek),
	VG_LEN(vgStepF), VG_LEN(vgStepB), VG_LEN(vgStep), VG_LEN(vgRdSec), VG_LEN(vgWrSec),
	VG_LEN(vgRdAdr), VG_LEN(vgRdTrk), VG_LEN(vgWrTrk), VG_LEN(vgMrRest)};

// Layout 0 had no start step at the head of RESTORE
void vg_plan_v0(FDC* fdc) {
	if ((fdc->plan == vgRest) && (fdc->pos >= 1)) fdc->pos++;
}

void vgExec(FDC* fdc, unsigned char com) {
	int idx;
	// printf("com:%.2X trk:%.2X sec:%.2X dat:%.2X\n",com,fdc->trk,fdc->sec,fdc->data);
	if ((com & 0xf0) == 0xd0) {	// interrupt (doesn't mind about FDC is idle)
		// printf("INT:%.2X\n",com);
		fdc->wait = 0;
		fdc->com = com;		// vgRead: I3 holds INTRQ past a status read
		fdc->irq = (com & 0x0f) ? 1 : 0;	// the write resets INTRQ, a condition raises it (I0-I2 not modelled: at once, as I3)
		vgstp(fdc);
	} else if (fdc->idle || (fdc->plan == vgMrRest)) {	// idle, or MR's RESTORE, which gives way
		fdc->com = com;
		idx = 0;
		while (1) {		// vgComTab[idx].mask != 0
			if ((com & vgComTab[idx].mask) == vgComTab[idx].val) {
				fdc->plan = vgComTab[idx].plan;
				fdc->wait = 0;
				fdc->pos = 0;
				fdc->idle = 0;
				fdc->state = 0;
				fdc->irq = 0;
				fdc->drq = 0;		// every command's start (FD179X flowcharts)
				fdc->hold = fdc->bytedelay * fdc->flp->trklen;	// one revolution
				break;
			}
			idx++;
		}
	}
}

void vgWrite(FDC* fdc, int adr, unsigned char val) {
	switch (adr) {
		case FDC_COM:
			if (!fdc->mr) break;		// no commands during master reset
			vgExec(fdc, val);
			break;
		case FDC_TRK:
			fdc->trk = val;
			break;
		case FDC_SEC:
			fdc->sec = val;
			break;
		case FDC_DATA:
			fdc->data = val;
			fdc->drq = 0;
			break;
	}
}

unsigned char vgRead(FDC* fdc, int adr) {
	unsigned char res = 0xff;
	switch (adr) {
		case FDC_COM:
			//fdc->state &= ~0x08;		// debug: reset crc error
			fdc->state &= 0x7e;
			// NOT READY: READY is HLD on the Beta, not the drive's; 0 while MR is low (FD179X)
			if (fdc->mr && !fdc->flp->motor) fdc->state |= 0x80;
			if (!fdc->idle) fdc->state |= 0x01;
			if (fdc->fmode == 0) {
				fdc->state &= 0x99;
				if (fdc->flp->protect) fdc->state |= 0x40;
				if (fdc->flp->motor && fdc->block) fdc->state |= 0x20;	// HLD and HLT
				if (flp_trk0(fdc->flp)) fdc->state |= 0x04;
				// /IP: the disk's index, held low by #FF bit 3 low
				if ((vg_turns(fdc) && fdc->flp->index) || !fdc->block)
					fdc->state |= 0x02;
			} else if (fdc->fmode == 1) {
				fdc->state &= 0xfd;
				if (fdc->drq) fdc->state |= 0x02;
			}
			res = fdc->state;
			// a status read resets INTRQ (179x datasheet), but not the one an
			// immediate Force Interrupt (I3) holds
			if ((fdc->com & 0xf8) != 0xd8) fdc->irq = 0;
//			printf("in 1F = %.2X\n",res);
			break;
		case FDC_TRK:
			res = fdc->trk;
			break;
		case FDC_SEC:
			res = fdc->sec;
			break;
		case FDC_DATA:
			res = fdc->data;
			fdc->drq = 0;
//			printf("%.2X ",res);
			break;
	}
	return res;
}

void vgReset(FDC* fdc) {
	fdc->trk = 0;
	fdc->sec = 0;
	fdc->data = 0;
	fdc->state = 0;
	fdc->idle = 0;
	fdc->irq = 1;
	fdc->drq = 0;
	fdc->side = 0;
	fdc->plan = NULL;
	fdc->pos = 0;
	fdc->wait = -1;
}

// MR low resets the chip: the command stopped, #03 in the command register, and (a reset)
// the head unloaded. Its RESTORE runs when MR goes high, READY or not, and the sector
// register gets 1 (FD179X, pin 19)
void vgSetMR(FDC* fdc, int z) {
	int was = fdc->mr;
	fdc->mr = z;
	if (!z) {
		fdc->plan = NULL;
		fdc->idle = 1;
		fdc->drq = 0;
		fdc->xcnt = 0;
		fdc->com = 0x03;
		vg_hld(fdc, 0);
	} else if (!was) {
		vgExec(fdc, 0x03);
		if (fdc->plan == vgRest) fdc->plan = vgMrRest;
		fdc->sec = 1;
	}
}
