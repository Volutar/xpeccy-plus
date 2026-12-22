#include <string.h>
#include "../xlog.h"
#include "../vfat.h"
#include "filetypes.h"

static int (*hostAway)(const char* dir, const char* path) = NULL;

void disk_set_host_check(int (*away)(const char* dir, const char* path)) {
	hostAway = away;
}

char* disk_host_path(const char* dir, const char* name, const char* ext) {
	char full[16];
	int n = (int)strnlen(name, 8);
	int e = (int)strnlen(ext, 3);
	while ((n > 0) && (name[n - 1] == ' ')) n--;
	while ((e > 0) && (ext[e - 1] == ' ')) e--;
	if (!n) {
		name = "_";
		n = 1;
	}
	snprintf(full, sizeof(full), "%.*s%s%.*s", n, name, e ? "." : "", e, ext);
	char* host = vfat_host_name(full);
	if (!host) return NULL;
	size_t len = strlen(dir) + strlen(host) + 2;
	char* path = (char*)malloc(len);
	if (path) snprintf(path, len, "%s%s%s", dir, SLASH, host);
	free(host);
	if (path && hostAway && hostAway(dir, path)) {
		free(path);
		path = NULL;
	}
	return path;
}

static char hexnum[16] = "0123456789ABCDEF";

int loadRaw(Computer* comp, const char* name, int drv) {
	Floppy* flp = comp->dif->flp[drv & 3];
	FILE* file = fopen(name, "rb");
	if (!file) return ERR_CANT_OPEN;
	int err = ERR_OK;

	fseek(file, 0, SEEK_END);
	int len = ftell(file);
	rewind(file);

//	if (len > 0xff00) {
//		err = ERR_RAW_LONG;
//	} else {
		if (!flp->insert) {
			flp_insert(flp, NULL);
			trd_format(flp);
		}
		if (diskGetType(flp) != DISK_TYPE_TRD) {
			err = ERR_NOTRD;
		} else {
			char fpath[1024];
			char fnam[1024];
			char fext[1024];
			memset(fnam,' ',1024);
			memset(fext,' ',1024);
			const char* nptr = strrchr(name, '/');		// slash here
			snprintf(fpath, sizeof(fpath), "%s", nptr ? nptr + 1 : name);
			char* ptr = strrchr(fpath, '\\');		// slash there
			if (ptr) memmove(fpath, ptr + 1, strlen(ptr + 1) + 1);
			xlog(XLG_FILE, XLL_DEBUG, "%s",fpath);
			ptr = strrchr(fpath, '.');
			if (ptr) {
				memcpy(fnam, fpath, ptr - fpath);			// it doesn't put 0x00 at end, so unused fillnam will be filled with ' '
				memcpy(fext, ptr + 1, strlen(ptr + 1));
			} else {
				memcpy(fnam, fpath, strlen(fpath));
				fext[0] = 0x00;
			}
			fnam[8] = 0x00;			// the name is 8 characters, space-padded
			TRFile nfle;
			int num = 0;
			int flen;
			unsigned char buf[0x10000];
			while ((len > 0) && (err == ERR_OK)) {
				flen = (len > 0xff00) ? 0xff00 : len;		// part size
				len -= flen;
				nfle = diskMakeDescriptor(fnam, fext[0], 0, flen);
				nfle.lst = fext[1];
				nfle.hst = fext[2];
				if (num) {
					nfle.ext = hexnum[num & 0x0f];
				}
				num++;
				if (fread((char*)buf, flen, 1, file) != 1) {
					err = ERR_CANT_OPEN;
				} else if (diskCreateFile(flp, nfle, buf, flen) != ERR_OK) {
					err = ERR_HOB_CANT;
				}
			}
			if (err == ERR_OK)
				for (int i = 0; i < 256; i++) flpFillFields(flp, i, 1);
		}
//	}
	fclose(file);
	return err;
}

int saveRawFile(Floppy* flp, int num, const char* dir) {
	TRFile dsc = diskGetCatalogEntry(flp,num);
	if (dsc.name[0] == 0x00) return ERR_TRD_SNF;
	unsigned char buf[0x10000];
	if (!diskGetSectorsData(flp,dsc.trk, dsc.sec+1, buf, dsc.slen)) return ERR_TRD_SNF;
	const char ext[2] = {(char)dsc.ext, 0};
	char* path = disk_host_path(dir, (const char*)dsc.name, ext);
	FILE* file = path ? fopen(path, "wb") : NULL;
	free(path);
	if (!file) return ERR_CANT_OPEN;
	int len = trd_file_len(&dsc, buf, NULL);
	if (len < 0) len = dsc.slen << 8;		// joined: all of its sectors
	fwrite((char*)buf, len, 1, file);
	fclose(file);

	return ERR_OK;
}
