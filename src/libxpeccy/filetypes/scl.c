#include "filetypes.h"
#include <string.h>

#pragma pack (push, 1)

typedef struct {
	char sign[8];	// SINCLAIR
	unsigned char files;
} sclHead;

#pragma pack(pop)

int scl_read(Floppy* flp, const char* name) {
	FILE* file = fopen(name, "rb");
	if (!file) return ERR_CANT_OPEN;
	int err = ERR_OK;

	unsigned char buf[0x1000];		// track image
	unsigned char* bptr;
	int tmpa;
	int scnt;
	int i;

	sclHead hd;
	if (fread((char*)&hd, sizeof(sclHead), 1, file) != 1) memset(&hd, 0, sizeof(hd));	// no sign then
	if (strncmp(hd.sign, "SINCLAIR", 8) != 0) {
		err = ERR_SCL_SIGN;
	} else if (hd.files > 128) {
		err = ERR_SCL_MANY;
	} else {
		memset(buf,0x00,0x1000);
		scnt = 0x10;
		bptr = buf;					// start of TRK0
		for (i = 0; i < hd.files; i++) {		// make catalog
			if (fread((char*)bptr, 14, 1, file) != 1)	// file dsc
				memset(bptr, 0, 14);			// the file ends in the catalog
			bptr[14] = scnt & 0x0f;			// sector
			bptr[15] = ((scnt & 0xff0) >> 4);	// track
			scnt += bptr[13];			// +sectors size
			bptr += 16;				// next file
		}
		bptr[0] = 0;				// mark last file
		buf[0x800] = 0;
		buf[0x8e1] = scnt & 0x0f;		// free sector
		buf[0x8e2] = ((scnt & 0xff0) >> 4);	// free track
		buf[0x8e3] = 0x16;			// 80DS
		buf[0x8e4] = hd.files;			// files total
		tmpa = 0x9f0 - scnt;			// sectors free (0x9f0)	// FIXED: not 0xa00!
		if (tmpa < 0) tmpa = 0x20 - (scnt & 0x1f);
		buf[0x8e5] = (tmpa & 0xff);
		buf[0x8e6] = ((tmpa & 0xff00) >> 8);
		buf[0x8e7] = 0x10;			// trdos code
		memset(buf + 0x8ea, 0x20, 9);		// blank9
		memset(buf + 0x8f5, 0x20, 8);		// disk label
		flp_format_trk(flp, 0, 16, 256, (char*)buf);
		i = 1;
		while (!feof(file) && (i < 256)) {
			// as in loadTRD: a part track padded with zeros, a read of nothing keeps buf
			size_t got = fread((char*)buf, 1, 0x1000, file);
			if ((got > 0) && (got < 0x1000)) memset(buf + got, 0, 0x1000 - got);
			flp_format_trk(flp, i, 16, 256, (char*)buf);
			i++;
		}
		memset(buf, 0, 0x1000);
		while (i < 256) {
			flp_format_trk(flp, i, 16, 256, (char*)buf);
			i++;
		}
		// to the end of the cylinder its files end in, as the free count above has it
		flp->cyls = (scnt + 31) / 32;
		if (flp->cyls < 80) flp->cyls = 80;
		flp_insert(flp, name);
	}
	fclose(file);
	return err;
}

int loadSCL(Computer* comp, const char* name, int drv) {
	return scl_read(comp->dif->flp[drv & 3], name);
}

// the files of a TR-DOS disk; refused before the file is touched
int saveSCL(Computer* comp, const char* name, int drv) {
	Floppy* flp = comp->dif->flp[drv & 3];
	unsigned char cat[8 * 256];
	const unsigned char* fls[128];
	int files = 0;
	int secs = 0;
	if (diskGetType(flp) != DISK_TYPE_TRD) return ERR_NOTRD;
	if (!diskGetSectorsData(flp, 0, 1, cat, 8)) return ERR_SCL_CAT;
	for (int i = 0; (i < 128) && cat[i * 16]; i++) {
		if (cat[i * 16] == 1) continue;		// erased
		fls[files++] = cat + i * 16;
		secs += cat[i * 16 + 13];
	}
	// whatever the catalog says: entries may name the same sectors over and over
	if (secs > 255 * 16) return ERR_SCL_CAT;	// what scl_read() takes back
	unsigned char* img = malloc(9 + files * 14 + secs * 256 + 4);
	if (!img) return ERR_CANT_WRITE;
	memcpy(img, "SINCLAIR", 8);
	img[8] = files;
	unsigned char* dptr = img + 9;
	for (int i = 0; i < files; i++) {
		memcpy(dptr, fls[i], 14);
		dptr += 14;
	}
	for (int i = 0; i < files; i++) {
		int at = fls[i][15] * 16 + fls[i][14];		// its first sector on the disk
		int end = at + fls[i][13];
		int ok = (fls[i][14] < 16) && (end <= 256 * 16);
		for (; ok && (at < end); at++) {
			ok = diskGetSectorData(flp, at >> 4, (at & 15) + 1, dptr, 256);
			dptr += 256;
		}
		if (!ok) {
			free(img);
			return ERR_SCL_CAT;
		}
	}
	int sum = 0;
	for (int i = 0; i < dptr - img; i++) sum += img[i];
	putint(dptr, sum);
	dptr += 4;
	return disk_save_img(flp, name, img, dptr - img);
}
