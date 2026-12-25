// Headless bench of saving to a place that takes no bytes: a full disk, a stick pulled out,
// a share that went. The file each saver writes is swapped for a pipe nobody reads, so the
// writes fail as they would there: most of them only when the buffer goes out.
//
//	<saver>		an old file is there: the error comes back, the old file is whole, nothing
//			is left beside it, a disk or a tape is still changed and keeps its name;
//			then a save elsewhere, and one over the old file: whole, the medium saved
//	file/*		the file itself: a name taken beside it, a read-only one, a link
//	sector/*	a sector of an HDD and of an SD card image not taken: the machine is told
//
//	savefail-bench TMPDIR

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#define dup2 _dup2
#define fileno _fileno
#define chmod _chmod
#else
#include <unistd.h>
#endif

#include "spectrum.h"
#include "cpu/Z80/z80.h"
#include "filetypes/filetypes.h"
#include "filetypes/szx.h"

int sdcWrSector(SDCard*);		// sdcard.c

static int failures;
static const char* dir;
static Computer* comp;

static void check(const char* name, int ok) {
	printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

// the file's writes fail from now on
static void break_file(FILE* file) {
	int fd[2];
#ifdef _WIN32
	if (_pipe(fd, 512, _O_BINARY)) exit(1);
	_close(fd[0]);
	_dup2(fd[1], _fileno(file));
	_close(fd[1]);
#else
	if (pipe(fd)) exit(1);
	close(fd[0]);
	dup2(fd[1], fileno(file));
	close(fd[1]);
#endif
}

static char* in_dir(const char* name) {
	static char buf[4][4096];
	static int n = 0;
	n = (n + 1) & 3;
	snprintf(buf[n], sizeof(buf[n]), "%s/%s", dir, name);
	return buf[n];
}

static void put(const char* path, const char* text) {
	FILE* f = fopen(path, "wb");
	fputs(text, f);
	fclose(f);
}

static unsigned char* get(const char* path, long* len) {
	*len = -1;
	return file_load(path, 0, 1 << 28, len);
}

static int holds(const char* path, const char* text) {
	long len;
	unsigned char* buf = get(path, &len);
	int ok = buf && (len == (long)strlen(text)) && !memcmp(buf, text, len);
	free(buf);
	return ok;
}

static int same(const char* a, const char* b) {
	long la, lb;
	unsigned char* pa = get(a, &la);
	unsigned char* pb = get(b, &lb);
	int ok = pa && pb && (la == lb) && (la > 0) && !memcmp(pa, pb, la);
	free(pa);
	free(pb);
	return ok;
}

static int there(const char* path) {
	struct stat st;
	return !stat(path, &st);
}

#define OLD	"the old file"

enum {M_NONE, M_DISK, M_TAPE};

static void saver(const char* name, int (*save)(Computer*, const char*, int), int medium) {
	char a[4096], b[4096], part[4110];
	snprintf(a, sizeof(a), "%s/old.%s", dir, name);
	snprintf(b, sizeof(b), "%s/other.%s", dir, name);
	snprintf(part, sizeof(part), "%s.part", a);
	Floppy* flp = comp->dif->flp[0];
	Tape* tap = comp->tape;
	flp_set_path(flp, "was");
	tape_set_path(tap, "was");
	flp->changed = 1;
	tap->changed = 1;
	printf("== %s\n", name);
	put(a, OLD);
	fout_hook = break_file;
	int err = save(comp, a, 0);
	fout_hook = NULL;
	check("an error", err == ERR_CANT_WRITE);
	check("the old file whole", holds(a, OLD));
	check("nothing beside it", !there(part));
	if (medium == M_DISK) check("the disk still changed, its name kept", flp->changed && !strcmp(flp->path, "was"));
	if (medium == M_TAPE) check("the tape still changed, its name kept", tap->changed && !strcmp(tap->path, "was"));
	err = save(comp, b, 0);
	check("saved elsewhere", err == ERR_OK);
	if (medium == M_DISK) check("the disk saved, the new name its own", !flp->changed && !strcmp(flp->path, b));
	if (medium == M_TAPE) check("the tape saved, the new name its own", !tap->changed && !strcmp(tap->path, b));
	err = save(comp, a, 0);
	check("saved over the old file, the same", (err == ERR_OK) && same(a, b) && !there(part));
}

static int save_szx(Computer* comp, const char* name, int drv) {
	szxBuf b;
	if (szx_build(comp, &b) != ERR_OK) return ERR_SZX_DATA;
	return szx_write(&b, name);
}

static int save_hobeta(Computer* comp, const char* name, int drv) {
	static char data[0x300];
	TRFile dsc = diskMakeDescriptor("FILE", 'C', 0x8000, sizeof(data));
	return saveHobeta(dsc, data, name);
}

static int save_heat(Computer* comp, const char* name, int drv) {
	return comp_heat_save(comp, name) ? ERR_CANT_WRITE : ERR_OK;
}

static int save_eeprom(Computer* comp, const char* name, int drv) {
	return div_save_eeprom(comp->div, name) ? ERR_OK : ERR_CANT_WRITE;
}

static void set_up(const char* hw, int ram) {
	comp = compCreate();
	if (!compSetHardware(comp, hw)) {
		fprintf(stderr, "no hardware '%s'\n", hw);
		exit(1);
	}
	memSetSize(comp->mem, ram, MEM_64K);
	difSetHW(comp->dif, DIF_BDI);
	compSetBaseFrq(comp, 3.5);
	comp_power_on(comp);
	compReset(comp, RES_DEFAULT);
	for (int i = 0; i < ram; i++) comp->mem->ramData[i] = (i * 7 + (i >> 9) * 13) & 0xff;	// packs badly
	comp->cpu->regSP = 0x8000;
}

static void media(void) {
	unsigned char data[0x900];
	for (int i = 0; i < (int)sizeof(data); i++) data[i] = (i * 5 + (i >> 8)) & 0xff;
	Floppy* flp = comp->dif->flp[0];
	unsigned char* img = calloc(160, 0x1000);
	unsigned char* sys = img + 8 * 256;
	sys[0xe2] = 1;
	sys[0xe3] = 0x16;		// 80 DS
	sys[0xe5] = 2544 & 0xff;
	sys[0xe6] = 2544 >> 8;
	sys[0xe7] = 0x10;		// TR-DOS
	FILE* f = fopen(in_dir("src.trd"), "wb");
	fwrite(img, 0x1000, 160, f);
	fclose(f);
	free(img);
	loadTRD(comp, in_dir("src.trd"), 0);
	diskCreateFile(flp, diskMakeDescriptor("DATA", 'C', 0x8000, sizeof(data)), data, sizeof(data));
	tapAddFile(comp->tape, "DATA", 3, sizeof(data), 0x8000, 0x8000, data, 1);
	comp->tape->isData = 1;
}

static void disk_files(void) {
	printf("== files off a disk\n");
	Floppy* flp = comp->dif->flp[0];
	put(in_dir("DATA.C"), OLD);
	put(in_dir("DATA.$C"), OLD);
	fout_hook = break_file;
	int raw = saveRawFile(flp, 0, dir);
	int hob = saveHobetaFile(flp, 0, dir);
	fout_hook = NULL;
	check("raw: an error, the old file whole", (raw == ERR_CANT_WRITE) && holds(in_dir("DATA.C"), OLD));
	check("Hobeta: an error, the old file whole", (hob == ERR_CANT_WRITE) && holds(in_dir("DATA.$C"), OLD));
	check("both saved", (saveRawFile(flp, 0, dir) == ERR_OK) && (saveHobetaFile(flp, 0, dir) == ERR_OK)
		&& !holds(in_dir("DATA.C"), OLD) && !holds(in_dir("DATA.$C"), OLD));
}

static void files(void) {
	printf("== file/names\n");
	char a[4096], part[4110];
	snprintf(a, sizeof(a), "%s/name.bin", dir);
	snprintf(part, sizeof(part), "%s.part", a);
	put(part, "somebody's");
	put(a, OLD);
	check("a name taken beside it: saved", fout_put(a, "new", 3, FOUT_SYNC) == ERR_OK && holds(a, "new"));
	check("...and that file left alone", holds(part, "somebody's"));
	remove(part);
	check("a folder that is not there: an error", fout_put(in_dir("no/such.bin"), "new", 3, 0) == ERR_CANT_OPEN);
	xFileOut out;
	fout_open(&out, a, 0);
	fputs("half", out.file);
	fout_drop(&out);
	check("given up: the old file whole, nothing beside", holds(a, "new") && !there(part));
	// another program reads it: on Windows such a file is not swapped
	FILE* held = fopen(a, "rb");
	int err = fout_put(a, "a longer one", 12, 0);
	check("open in another program: saved", (err == ERR_OK) && holds(a, "a longer one") && !there(part));
	err = fout_put(a, "new", 3, FOUT_SYNC);
	check("...and a shorter one", (err == ERR_OK) && holds(a, "new") && !there(part));
	fclose(held);
	int ro = 1;
	chmod(a, 0444);
#ifndef _WIN32
	if (geteuid() == 0) ro = 0;		// root writes to it all the same
#endif
	if (ro) ro = (fout_put(a, "newer", 5, 0) != ERR_CANT_OPEN) || !holds(a, "new") || there(part);
	check("a read-only file: an error, as it was", !ro);
	chmod(a, 0644);
	int bad = 0;
#ifndef _WIN32
	// a link stays one, the file it names is replaced and keeps its mode
	char lnk[4096];
	struct stat st;
	snprintf(lnk, sizeof(lnk), "%s/link.bin", dir);
	chmod(a, 0640);
	if (symlink("name.bin", lnk) || (fout_put(lnk, "through", 7, 0) != ERR_OK) || !holds(a, "through")) bad = 1;
	if (lstat(lnk, &st) || !S_ISLNK(st.st_mode)) bad = 1;
	if (stat(a, &st) || ((st.st_mode & 0777) != 0640)) bad = 1;
#endif
	check("a link: its file saved, the link and the mode kept", !bad);
	bad = 0;
#ifndef _WIN32
	// a folder that takes no new files: written in place, an error told all the same
	if (geteuid() != 0) {
		char sub[4096], in[4200];
		snprintf(sub, sizeof(sub), "%s/closed", dir);
		snprintf(in, sizeof(in), "%s/in.bin", sub);
		mkdir(sub, 0755);
		put(in, OLD);
		chmod(sub, 0555);
		if ((fout_put(in, "new", 3, FOUT_SYNC) != ERR_OK) || !holds(in, "new")) bad = 1;
		fout_hook = break_file;
		if (fout_put(in, "newer", 5, 0) != ERR_CANT_WRITE || !holds(in, "new")) bad = 1;
		fout_hook = NULL;
		chmod(sub, 0755);
	}
#endif
	check("a folder that takes no new files: written in place", !bad);
	char two[4096];
	snprintf(two, sizeof(two), "%s/two.bin", dir);
	put(a, OLD);
#ifdef _WIN32
	bad = !CreateHardLinkA(two, a, NULL);
#else
	bad = link(a, two);
#endif
	if ((fout_put(two, "both", 4, 0) != ERR_OK) || !holds(a, "both") || !holds(two, "both")) bad = 1;
	check("a file with two names: still one", !bad);
}

static void sectors(void) {
	char img[4096];
	unsigned char* zero = calloc(1, 1 << 20);
	snprintf(img, sizeof(img), "%s/hdd.img", dir);
	fout_put(img, zero, 1 << 20, 0);
	printf("== sector/hdd\n");
	comp->ide->master->type = IDE_ATA;
	ideSetImage(comp->ide, IDE_MASTER, img);
	ATADev* dev = comp->ide->master;
	for (int bad = 0; bad < 2; bad++) {
		if (bad) break_file(dev->file);
		x_media_failed = 0;
		ataWr(dev, HDD_COUNT, 1);
		ataWr(dev, HDD_SECTOR, 1);
		ataWr(dev, HDD_CYL_LOW, 0);
		ataWr(dev, HDD_CYL_HI, 0);
		ataWr(dev, HDD_HEAD, 0xe0);
		ataWr(dev, HDD_COM, 0x30);
		for (int i = 0; i < 256; i++) ataWr(dev, HDD_DATA, 0x1234);
		int err = dev->reg.state & HDF_ERR;
		if (bad) check("not taken: the drive says so", err && (dev->reg.err & HDF_ABRT) && (x_media_failed == XMF_HDD));
		else check("taken: no error", !err && !x_media_failed);
	}
	printf("== sector/sd\n");
	snprintf(img, sizeof(img), "%s/sd.img", dir);
	fout_put(img, zero, 1 << 20, 0);
	free(zero);
	SDCard* sdc = comp->sdc;
	sdcSetImage(sdc, img);
	sdc->addr = 5;
	memset(sdc->buf.data, 0x55, sizeof(sdc->buf.data));
	x_media_failed = 0;
	check("taken: no error", sdcWrSector(sdc) && !x_media_failed);
	break_file(sdc->file);
	check("not taken: the card says so", !sdcWrSector(sdc) && (x_media_failed == XMF_SDC));
}

int main(int ac, char** av) {
	if (ac < 2) {
		fprintf(stderr, "savefail-bench TMPDIR\n");
		return 2;
	}
	dir = av[1];
#ifndef _WIN32
	signal(SIGPIPE, SIG_IGN);
#endif
	set_up("Pentagon", MEM_128K);
	media();
	saver("trd", saveTRD, M_DISK);
	saver("scl", saveSCL, M_DISK);
	saver("udi", saveUDI, M_DISK);
	saver("dsk", saveDSK, M_DISK);
	saver("hfe", saveHFE, M_DISK);
	saver("tap", saveTAP, M_TAPE);
	saver("wav", saveWAV, M_NONE);
	saver("sna", saveSNA, M_NONE);
	saver("z80", saveZ80, M_NONE);
	saver("szx", save_szx, M_NONE);
	saver("hobeta", save_hobeta, M_NONE);
	saver("heatmap", save_heat, M_NONE);
	saver("eeprom", save_eeprom, M_NONE);
	disk_files();
	files();
	sectors();
	set_up("ZX48", MEM_64K);
	saver("sna48", saveSNA, M_NONE);
	return failures ? 1 : 0;
}
