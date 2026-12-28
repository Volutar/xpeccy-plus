#include "filetypes.h"

#define TRD_MAX 0x100000

int trd_read(Floppy* flp, const char* name) {
	return disk_read_by(trd_read_from, flp, name);
}

int trd_read_from(Floppy* flp, FILE* file, const char* name) {
	int err = ERR_OK;
	const xFileStamp was = x_stamp_of(file);
	size_t len = fgetSize(file);
	// 1 MB is 128 cylinders: TR-DOS keeps a side-track in a byte
	if (((len & 0xff) != 0) || (len == 0) || (len > TRD_MAX)) {
		err = ERR_TRD_LEN;
	} else {
		// what the file lacks reads as zeros
		char* img = calloc(TRD_MAX, 1);
		if (!img || (fread(img, 1, len, file) != len)) {	// the disk in the drive stays
			free(img);
			return ERR_CANT_OPEN;
		}
		// the disk is as big as the file or its system sector says, in whole cylinders
		int secs = (int)(len >> 8);
		unsigned char* sys = (unsigned char*)img + 8 * 0x100;
		int cap = sys[0xe1] + sys[0xe2] * 16 + sys[0xe5] + sys[0xe6] * 256;
		if ((sys[0xe7] == 0x10) && (cap > secs)) secs = (cap > TRD_MAX / 0x100) ? TRD_MAX / 0x100 : cap;
		int cyls = (secs + 31) / 32;
		int trk;
		for (trk = 0; (trk < cyls * 2) || (trk < 168); trk++)
			flp_format_trk(flp, trk, 16, 256, img + trk * 0x1000);
		while (trk < 256)		// read into the drive itself: nothing of a wider disk left
			flpClearTrack(flp, trk++);
		free(img);
		flp->cyls = cyls;
		flp_insert(flp, name);
		flp->file = was;
	}
	return err;
}

int loadTRD(Computer* comp, const char* name, int drv) {
	return trd_read(comp->dif->flp[drv & 3], name);
}

unsigned char* trd_build(Floppy* flp, size_t* len) {
	unsigned char syssec[0x100];
	if (!diskGetSectorData(flp, 0, 9, syssec, 256)) memset(syssec, 0, sizeof(syssec));
	int disksize;
	if (syssec[0xe7] == 0x10)
		disksize = syssec[0xe1] + syssec[0xe2]*16 + syssec[0xe5] + syssec[0xe6]*256;
	else
		disksize = 0;
	if (disksize < 2560) disksize = 2560;		// 80*2*16
	// a disk past 86 cylinders whole, whatever its system sector says
	if (disksize < flp_wide(flp) * 32) disksize = flp_wide(flp) * 32;
	if (disksize > TRD_MAX / 0x100) disksize = TRD_MAX / 0x100;	// what loadTRD takes back
	int tracks = (disksize + 15) / 16;
	// cylinders past what the system sector says, while they are TR-DOS's: the file had them, or they were written since
	int whole = 1;
	for (int cyl = tracks / 2; whole && (cyl < flp_save_cyls(flp)); cyl++) {
		for (int j = 1; whole && (j < 17); j++)
			whole = diskGetSectorDataPtr(flp, cyl * 2, j) && diskGetSectorDataPtr(flp, cyl * 2 + 1, j);
		if (whole) {
			tracks = (cyl + 1) * 2;
			disksize = tracks * 16;
		}
	}

	// whole tracks, up to a megabyte: on the heap
	unsigned char* img = malloc(tracks * 16 * 0x100);
	unsigned char* dptr = img;
	for (int i = 0; i < tracks; i++) {
		for (int j = 1; j < 17; j++) {
			if (!diskGetSectorData(flp, i, j, dptr, 256)) {
				free(img);
				return NULL;
			}
			dptr += 256;
		}
	}

	*len = disksize * 0x100;
	return img;
}

int trd_write(Floppy* flp, const char* name) {
	size_t len = 0;
	unsigned char* img = trd_build(flp, &len);
	return img ? disk_save_img(flp, name, img, len) : ERR_TRD_SNF;
}

// TR-DOS keeps 8 bytes for the name, but prints the 3 after them as well, and some disks use all 11
void trd_label(const unsigned char* sys, char* dst) {
	int n = 0;
	for (int i = 0xf5; (i < 0x100) && sys[i]; i++) {
		if (!n && (sys[i] == ' ')) continue;
		dst[n++] = ((sys[i] > 0x1f) && (sys[i] < 0x7f)) ? sys[i] : '?';
	}
	while (n && (dst[n - 1] == ' ')) n--;
	dst[n] = 0;
}

int saveTRD(Computer* comp, const char* name, int drv) {
	return trd_write(comp->dif->flp[drv & 3], name);
}
