#include <stdio.h>
#include <string.h>

#include "fdc.h"

int fdcFlag = 0;

// dummy (none)

void dumReset(DiskIF* dif) {}
int dumIn(DiskIF* dif, int port, int* res,int dos) {return 0;}
int dumOut(DiskIF* dif, int port, int val,int dos) {return 0;}
void dumSync(DiskIF* dif, int ns) {}

// overall

// The time comes in pieces of any size (dif_quiet: a WD's idle spin takes a HALT's in one
// go), and a step runs `late` ns into the piece it falls in. The step that ends the plan
// stops the clock there: what came after it is given back, so wait and tns end the same
// however the time was cut - a netplay rollback cuts it otherwise than the live frame
void fdcSync(FDC* fdc, int ns) {
	if (fdc->plan == NULL) return;	// fdc does nothing
	fdc->wait -= ns;
	fdc->tns += ns;
	while ((fdc->wait < 0) && (fdc->plan != NULL)) {
		int late = -fdc->wait;
		if (fdc->plan[fdc->pos] != NULL) {
			fdc->plan[fdc->pos](fdc);
		} else {
			fdc->plan = NULL;
		}
		if (fdc->plan == NULL) {
			fdc->wait += late;
			fdc->tns -= late;
		}
	}
	// a parked uPD765 counts on for good; capped once the piece is in, the same however cut
	if (fdc->tns > FDC_TNS_MOST) fdc->tns = FDC_TNS_MOST;
}

void dhwSync(DiskIF* dif, int ns) {
	fdcSync(dif->fdc, ns);
}

// xcnt counted down to 0 (the WD's index pulse of #FF bit 3, the uPD765's head load)
static void xcnt_down(FDC* fdc, int ns) {
	if (fdc->xcnt > 0) fdc->xcnt = (fdc->xcnt > ns) ? (fdc->xcnt - ns) : 0;
}

static void bdiSync(DiskIF* dif, int ns) {
	fdcSync(dif->fdc, ns);
	xcnt_down(dif->fdc, ns);	// an index pulse of #FF bit 3 no step waited for is gone
}

void dhw_irq(int id, void* p) {
	DiskIF* dif = p; // (DiskIF*)p;
	if (id == IRQ_FDD_RDY) dif->doors = 1;	// a disk went in or out
}

void fdc_set_hd(FDC* fdc, int hd) {
	fdc->hd = !!hd;
	fdc->bytedelay = hd ? 16000 : 32000;
	flp_set_hd(fdc->flop[0], hd);
	flp_set_hd(fdc->flop[1], hd);
	flp_set_hd(fdc->flop[2], hd);
	flp_set_hd(fdc->flop[3], hd);
}

// BDI (WD1793)

void vgReset(FDC*);
unsigned char vgRead(FDC*, int);
void vgWrite(FDC*, int, unsigned char);
void vgSetMR(FDC*, int);
void vg_index_pulse(FDC*);
void vg_idle_turn(FDC*);
int vg_idle_spin(FDC*);

int bdiGetPort(int port) {
	int res = 0;
	if ((port & 0x9f) == 0x9f) {			// 1xxxxx11 : bdi system port
		res = BDI_SYS;
	} else {
		switch (port & 0xff) {			// 0xxxxx11 : wd1793 registers
			case 0x1f: res = FDC_COM; break;	// 000xxx11
			case 0x3f: res = FDC_TRK; break;	// 001xxx11
			case 0x5f: res = FDC_SEC; break;	// 010xxx11
			case 0x7f: res = FDC_DATA; break;	// 011xxx11
		}
	}
	return res;
}

int bdiIn(DiskIF* dif, int port, int* res, int dos) {
	if (!dos) return 0;
	port = bdiGetPort(port);
//	printf("in BDI port %.2X\n",port);
	if (port == 0) {
		return 0;
	} else if (port == BDI_SYS) {
		*res = (dif->fdc->irq ? 0x80 : 0x00) | (dif->fdc->drq ? 0x40 : 0x00);
	} else {
		*res = vgRead(dif->fdc, port);
	}
	return 1;
}

int bdiOut(DiskIF* dif, int port, int val, int dos) {
	if (!dos) return 0;
	port = bdiGetPort(port);
	if (port == 0) {
		return 0;
	} else if (port == BDI_SYS) {
		dif->sys = val & 0xff;
		dif->fdc->flp = dif->fdc->flop[val & 3];	// select floppy
		vgSetMR(dif->fdc,(val & 0x04) ? 1 : 0);		// master reset
		int hlt = (val & 0x08) ? 1 : 0;			// HLT, and /IP held low while 0
		if (dif->fdc->block && !hlt) vg_index_pulse(dif->fdc);
		dif->fdc->block = hlt;
		dif->fdc->side = (val & 0x10) ? 0 : 1;		// side
		dif->fdc->mfm = (val & 0x40) ? 1 : 0;
		vg_idle_turn(dif->fdc);				// another drive's disk under the head
	} else {
		vgWrite(dif->fdc, port, val);
	}
	return 1;
}

void bdiReset(DiskIF* dif) {
	vgReset(dif->fdc);
	bdiOut(dif, 0xff, 0x00, 1);
}

// +3DOS (uPD765)

void uReset(FDC*);
int uParked(FDC*);
unsigned char uRead(FDC*, int);
void uWrite(FDC*, int, unsigned char);

int pdosGetPort(int p) {
	int port = -1;
	if ((p & 0xf002) == 0x2000) port = 0;		// A0 input of upd765
	if ((p & 0xf002) == 0x3000) port = 1;		// 0:status(r), 1:data(rw)
	return port;
}

int pdosIn(DiskIF* dif, int port, int* res, int dos) {
	port = pdosGetPort(port);
	if (port < 0) return 0;
//	printf("in %.4X\n",port);
	*res = uRead(dif->fdc, port);
	return 1;
}

int pdosOut(DiskIF* dif, int port, int val, int dos) {
	port = pdosGetPort(port);
	if (port < 0) return 0;
	dif->fdc->ram = (dos == DIF_FROM_RAM);
	uWrite(dif->fdc, port, val);
	return 1;
}

void pdosReset(DiskIF* dif) {
	uReset(dif->fdc);
}

// TODO: interrupt on flp ready signal changed (on a disk change)
void pdosSync(DiskIF* dif, int ns) {
	FDC* fdc = dif->fdc;
	// the head unloads HUT after a command (u_head_load)
	if (!fdc->plan || uParked(fdc)) xcnt_down(fdc, ns);
	dhwSync(dif, ns);
}


// common

static DiskHW dhwTab[] = {
	{DIF_NONE,dumReset,dumIn,dumOut,dumSync},
	{DIF_BDI,bdiReset,bdiIn,bdiOut,bdiSync},
	{DIF_P3DOS,pdosReset,pdosIn,pdosOut,pdosSync},		// upd765 (+3dos)
	{DIF_END,NULL,NULL,NULL,NULL}
};

DiskHW* findDHW(int id) {
	DiskHW* itm = dhwTab;
	while ((itm->id != id) && (itm->id != DIF_END))
		itm++;
	return (itm->id == DIF_END) ? NULL : itm;
}

void difSetDrives(DiskIF* dif, int cnt) {
	for (int i = 0; i < 4; i++) {
		Floppy* flp = dif->flp[i];
		flp->fitted = (i < cnt) ? 1 : 0;
		if (!flp->fitted && flp->insert) flp_eject(flp);
	}
}

// what is live: the interface set, or none while it is out
static void dif_apply(DiskIF* dif) {
	int was = dif->type;
	dif->hw = findDHW(dif->out ? DIF_NONE : dif->cfg);
	if (!dif->hw)
		dif->hw = findDHW(DIF_NONE);
	dif->type = dif->hw->id;
	if (dif->type == was) return;
	dif->fdc->slow = 0;	// the +3's real time is not the next controller's
	dif->fdc->xcnt = 0;	// the WD's index pulse, the uPD765's head: neither the other's
	// the Beta's HLD line, the drives' motor: gone with it, and down as it comes (the
	// +3's motor line is not its)
	if ((was == DIF_BDI) || (dif->type == DIF_BDI))
		vg_hld(dif->fdc, 0);
	if (dif->type != DIF_BDI) {	// no door to shut there: shut now
		for (int i = 0; i < 4; i++)
			if (flp_door_open(dif->flp[i])) flp_door(dif->flp[i], 0);
	}
}

// A command no time will finish (its interface gone, or out) ends as the chip ends one.
static void dif_end_command(DiskIF* dif, int chip) {
	FDC* fdc = dif->fdc;
	if (!fdc->plan) return;
	if (chip == DIF_P3DOS) {	// uPD765: out of exec, then as its reset leaves it
		fdc->irq = 0;
		uReset(fdc);
	} else {			// wd1793: a command, or the spin-down after one
		fdc->plan = NULL;
		fdc->idle = 1;
		fdc->irq = 1;
		fdc->drq = 0;
		vg_hld(fdc, 0);
	}
}

void difSetHW(DiskIF* dif, int type) {
	int was = dif->cfg;
	dif->cfg = findDHW(type) ? type : DIF_NONE;
	dif_apply(dif);
	if (dif->cfg != was) dif_end_command(dif, was);
}

void dif_set_out(DiskIF* dif, int out) {
	dif->out = out ? 1 : 0;
	dif_apply(dif);
}

FDC* fdc_create(cbirq cb, void* p) {
	FDC* fdc = malloc(sizeof(FDC));
	memset(fdc, 0x00, sizeof(FDC));
	fdc->wait = -1;
	fdc->plan = NULL;
	fdc->xptr = p;
	fdc->xirq = cb;
	fdc->debug = 0;
	fdc_set_hd(fdc, 0);
	return fdc;
}

void fdc_destroy(FDC* fdc) {
	fdc->flp = NULL;
	free(fdc);
}

void fdc_set_irqn(FDC* fdc, int in, int irn, int iwn) {
	fdc->irqn = in;
	fdc->irqrn = irn;
	fdc->irqwn = iwn;
}

void dif_align_flps(DiskIF* dif, FDC* fdc, int n0, int n1, int n2, int n3) {
	fdc->flop[0] = dif->flp[n0 & 3];
	fdc->flop[1] = dif->flp[n1 & 3];
	fdc->flop[2] = dif->flp[n2 & 3];
	fdc->flop[3] = dif->flp[n3 & 3];
	fdc->flp = fdc->flop[0];
}

DiskIF* difCreate(int type, cbirq cb, void* p) {
	DiskIF* dif = (DiskIF*)calloc(1, sizeof(DiskIF));
	dif->fdc = fdc_create(cb, p);
	fdc_set_irqn(dif->fdc, IRQ_FDC, IRQ_FDC_RD, IRQ_FDC_WR);
	for (int i = 0; i < 4; i++) {
		dif->flp[i] = flpCreate(i, dhw_irq, dif);
		dif->fdc->flop[i] = dif->flp[i];
	}
	dif->fdc->flp = dif->fdc->flop[0];
	difSetHW(dif, type);
	return dif;
}

extern const fdcPlan vgPlans[];		// wd1793.c
extern const fdcPlan uPlans[];		// upd765.c

static const fdcPlan* dif_plans(DiskIF* dif) {
	switch (dif->type) {
		case DIF_BDI: return vgPlans;
		case DIF_P3DOS: return uPlans;
	}
	return NULL;
}

// The controller's command in progress, as a number a snapshot can keep: 0 is
// none, n the plan at n - 1 in the controller's table, -1 one not in it
int dif_plan_id(DiskIF* dif) {
	const fdcPlan* tab = dif_plans(dif);
	int i;
	if (!tab || !dif->fdc->plan) return 0;
	for (i = 0; tab[i].plan; i++)
		if (dif->fdc->plan == tab[i].plan) return i + 1;
	return -1;
}

// the steps of the command in progress, -1 for a plan not in the controller's table
int dif_plan_steps(DiskIF* dif) {
	int id = dif_plan_id(dif);
	return (id > 0) ? dif_plans(dif)[id - 1].len : -1;
}

void dif_plan_set(DiskIF* dif, int id) {
	const fdcPlan* tab = dif_plans(dif);
	int i;
	if (!tab) return;
	for (i = 0; tab[i].plan && (i + 1 < id); i++);
	dif->fdc->plan = (id > 0) ? tab[i].plan : NULL;
}

// The controller takes its time in any pieces alike, so a run of steps can hand
// it over at once: no command and no door closing, the upd765 parked, or the WD idle
// with its disk turning
int dif_quiet(DiskIF* dif) {
	if (dif->doors) return 0;
	if (!dif->fdc->plan) return 1;
	if (dif->type == DIF_BDI) return vg_idle_spin(dif->fdc);
	return (dif->type == DIF_P3DOS) && uParked(dif->fdc);
}

int vg_trap_more(FDC*, int);
int u_trap_more(FDC*);

// ROM traps (disktrap.c): a sector's byte for the CPU, or wanted, and more of it to follow
int dif_trap_more(DiskIF* dif, int wr) {
	if (dif->type == DIF_BDI) return vg_trap_more(dif->fdc, wr);
	if ((dif->type == DIF_P3DOS) && !wr) return u_trap_more(dif->fdc);
	return 0;
}

// A snapshot with no Beta state of its own (Fuse's SZX, .sna, .z80): the WD out of reset
// with no RESTORE to come, idle. One taken in TR-DOS (dos) as a machine that has just read
// leaves it: the head loaded and 15 index pulses to unload it (READY being HLD, a loader's
// next read reads). Any other: HLD down, no drive turning.
void bdi_snap_settle(DiskIF* dif, int dos) {
	FDC* fdc = dif->fdc;
	if ((dif->type != DIF_BDI) || fdc->plan) return;
	dif->sys |= 0x04;
	fdc->mr = 1;
	fdc->idle = 1;
	if (!dos) return;
	fdc->cnt = 15;
	vg_hld(fdc, 1);
	vg_idle_turn(fdc);
}

void difDestroy(DiskIF* dif) {
	flpDestroy(dif->flp[0]);
	flpDestroy(dif->flp[1]);
	flpDestroy(dif->flp[2]);
	flpDestroy(dif->flp[3]);
	fdc_destroy(dif->fdc);
	free(dif);
}

void difReset(DiskIF* dif) {
	dif->bootAsk = 0;
	for (int i = 0; i < 4; i++)
		dif->flp[i]->bootLeft = 0;
	dif->hw->reset(dif);
	if (dif->out) dif_end_command(dif, dif->cfg);	// the reset reaches one out for a divMMC
}

// Every drive's door closes in its own time, not only the selected one's: a disk
// put in B at start was not there when TR-DOS first turned to it.
void difSync(DiskIF* dif, int ns) {
	dif->hw->sync(dif, ns);
	if (!dif->doors) return;
	int wait = 0;
	for (int i = 0; i < 4; i++) {
		flp_sync(dif->flp[i], ns);
		wait |= (dif->flp[i]->dwait > 0);
	}
	dif->doors = wait;
	if (dif->type == DIF_BDI) vg_idle_turn(dif->fdc);	// a door shut on a loaded head
}

int difOut(DiskIF* dif, int port, int val, int dos) {
	return dif->hw->out(dif,port,val,dos);
}

int difIn(DiskIF* dif, int port, int* res, int dos) {
	return dif->hw->in(dif,port,res,dos);
}
