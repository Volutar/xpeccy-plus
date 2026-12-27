#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include <stdbool.h>

#include "defines.h"
#include "nvram.h"
#include "cmos.h"
#include "vfat.h"

// IDE interface type
enum {
	IDE_NONE = 0,
	IDE_NEMO,
	IDE_NEMOA8,
	IDE_SMUC,
	IDE_ATM,
	IDE_NEMO_EVO,	// with hi/low trigger
	IDE_PROFI,
	IDE_SMUC2	// SMUC 2.x: the same board, its ports open outside TR-DOS
};

#define IDE_HELD	2	// ideOut(): taken by a card that holds IORQGE

static inline int ide_is_smuc(int id) {return (id == IDE_SMUC) || (id == IDE_SMUC2);}
// device select (+ IDE_NONE)
enum {
	IDE_MASTER = 1,
	IDE_SLAVE
};

// device type (+ IDE_NONE)
enum {
	IDE_ATA = 1,
	IDE_ATAPI
};

#define HDD_BUFSIZE	512

// hdd port = 0.0.0.0.0.0.CS1.CS0.1.1.1.1.1.HS2.HS1.HS0
#define HDD_DATA	0x00		// 16 bit (!)
#define HDD_ERROR	0x01		// in
#define HDD_FEAT	HDD_ERROR	// out
#define HDD_COUNT	0x02
#define HDD_SECTOR	0x03
#define HDD_CYL_LOW	0x04
#define HDD_CYL_HI	0x05
#define HDD_HEAD	0x06
#define	HDD_STATE	0x07		// in
#define	HDD_COM		HDD_STATE	// out
#define HDD_ASTATE	0x16
#define HDD_CTRL	HDD_ASTATE
#define HDD_ADDR	0x17
// state flags
#define	HDF_BSY		(1 << 7)
#define	HDF_DRDY	(1 << 6)
#define	HDF_WFT		(1 << 5)
#define	HDF_DSC		(1 << 4)
#define HDF_DRQ		(1 << 3)
#define	HDF_CORR	(1 << 2)
#define	HDF_IDX		(1 << 1)
#define HDF_ERR		1
// error flags
#define	HDF_BBK		(1 << 7)
#define HDF_UNC		(1 << 6)
#define	HDF_IDNF	(1 << 4)
#define HDF_ABRT	(1 << 2)
#define	HDF_T0NF	(1 << 1)
#define HDF_AMNF	1
// head register flag
#define HDF_DRV		(1<<4)
#define HDF_LBA		(1<<6)

// bufer mode
enum {
	HDB_IDLE = 0,
	HDB_READ,
	HDB_WRITE
};

typedef struct {
	unsigned short word;
	unsigned short cyls;	// cylinders
	unsigned short resrv;
	unsigned short hds;	// heads
	unsigned short bpt;	// bytes per track
	unsigned short bps;	// bytes per sector		512
	unsigned short spt;	// sectors per track
	char serial[20];	// serial
	unsigned short type;	// buffer type
	unsigned short vol;	// buffer volume / 512		1
	char mcver[8];		// firmware version
	char model[40];		// model
} ATAPassport;

typedef struct {
	unsigned idle:1;
	unsigned standby:1;
	unsigned sleep:1;
	unsigned hasLBA:1;
	unsigned hasDMA:1;
	unsigned dma:1;		// rd/wr in dma mode
	unsigned inten:1;	// interrupt enabled
	unsigned intrq:1;	// interrupt pending

	int xid;
	cbirq xirq;
	void* xptr;

	int type;		// none / ata / atapi
	int lba;
	int maxlba;

	char* image;		// image file name, or the mounted host folder
	FILE* file;
	vFat* vfat;		// synthetic volume, when a folder is mounted
	int offset;		// for future: data offset inside image (0 by default)
	unsigned puts;		// sectors written into the image file since it was opened

	struct {
		unsigned char data[HDD_BUFSIZE];
		unsigned int pos;
		unsigned char mode;
	} buf;
	struct {
		unsigned char err;
		unsigned char state;
		unsigned char count;
		unsigned char sec;
		unsigned short cyl;
		unsigned char head;
		unsigned char com;
	} reg;				// registers
	ATAPassport pass;
} ATADev;

typedef struct {
	unsigned iorq:1;
	unsigned high:1;
	unsigned hdd:1;
	int port;
} ataAddr;

typedef struct IDE IDE;

typedef struct {
	int id;
	ataAddr(*decode)(int, int, int);
	int(*read)(IDE*, ataAddr);
	void(*write)(IDE*, ataAddr, int);
	int iorqge;		// holds IORQGE on its ports: the machine's own decoders stay off
} IDECore;

struct IDE {
	int type;		// the interface the machine has now: none while out
	int cfg;		// the one it is set to have, out or not
	unsigned out:1;		// taken out of the machine for now (ide_set_out)
	ATADev* master;
	ATADev* slave;
	ATADev* curDev;
	IDECore* core;
	unsigned short bus;
	int hiTrig;
	struct {
		unsigned char sys;
		unsigned char fdd;
		CMOS* cmos;		// pointer to ZXComp::CMOS
		nvRam* nv;		// NVRAM
	} smuc;
	bool flag[16];
	int reg[16];
};

IDE* ideCreate(int, cbirq, void*);
void ideDestroy(IDE*);
int ideIn(IDE*, int, int*, int);
int ideOut(IDE*, int, int, int);
void ideReset(IDE*);
void ide_power_on(IDE*);	// SMUC's latches, its NVRAM's bus
void ideCloseFiles(IDE*);

void ide_set_type(IDE*, int);
void ide_set_out(IDE*, int);	// out of the machine and back; the images stay
void ideSetImage(IDE*,int,const char*);
void ideSetFolder(IDE*,int,const char*,vFat*);
void ideSetUnread(IDE*,int,const char*);	// a folder's path kept, nothing read
int ide_unread(IDE*,int);			// ...and is one such
ATAPassport ideGetPassport(IDE*,int);

unsigned short ataRd(ATADev*, int);
void ataWr(ATADev*, int, unsigned short);

#ifdef __cplusplus
}
#endif
