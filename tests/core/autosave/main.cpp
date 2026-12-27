// Headless bench of a changed disk or tape going into its file by itself (src/xcore/imgwrite.cpp):
//
//	<format>	a sector the machine wrote is in the file after; one written once the copy is
//			taken is not, and nothing is left beside
//	refused/*	what the format cannot hold, or a file another program has written since: the
//			file stays as it is
//	boot-shown	a boot file being shown to the controller is not in the file
//	link		a file under two names is left alone; one opened by a link is its target
//	saveas/*	a disk of one format saved by hand as another goes on into that file
//	whole/*		a file the reader leaves something of is not taken for the disk's; nor is
//			the last one's, when the next fails to read
//	fail/*		a write the host does not take: the old file is whole
//	tape/*		a recording at the ROM's speed is a TAP byte for byte, any other is none
//	clock		a second after the last write, five after the first; after a save that failed
//	state		a state from before a write put back: the disk is unsaved as it was; gone back to
//			before a disk went in or out: it is in or out as now, its door shuts
//	flush		an image written to and closed: its last sectors by the handle taken before,
//			and who closes it says so first
//	image/*		real images, when given: the file built is the disk as read
//
//	autosave-bench ROMDIR TMPDIR [IMAGE...]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#define chmod _chmod
#else
#include <signal.h>
#include <unistd.h>
#endif

#include <functional>
#include <string>
#include <vector>

#include "../../../src/xcore/imgwrite.h"
#include "../../../src/libxpeccy/filetypes/filetypes.h"
#include "../../../src/libxpeccy/fileout.h"
#include "../../../src/libxpeccy/xstate.h"
#include "../../../src/libxpeccy/cpu/Z80/z80.h"

typedef std::vector<unsigned char> bytes;

static std::string dir;
static int failures;

static void check(const char* name, bool ok) {
	printf("  %s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static bytes get(const std::string& path) {
	long len = 0;
	unsigned char* p = file_load(path.c_str(), 1, 1 << 28, &len);
	bytes res(p, p + (p ? len : 0));
	free(p);
	return res;
}

static void put(const std::string& path, const bytes& data) {
	FILE* f = fopen(path.c_str(), "wb");
	fwrite(data.data(), 1, data.size(), f);
	fclose(f);
}

static bool there(const std::string& path) {
	struct stat st;
	return !stat(path.c_str(), &st);
}

static void no_irq(int, void*) {}

static const iwFormat& fmt(int f) {
	return *iw_format(IW_TRD + f);
}

static int read_in(int f, Floppy* d, const std::string& path) {
	return disk_read_by(fmt(f).read, d, path.c_str());
}

// a TR-DOS disk's image in one of the formats, built once
static const bytes& image_of(int f) {
	static bytes made[4];
	if (!made[f].empty()) return made[f];
	Floppy* d = flpCreate(0, no_irq, nullptr);
	flp_insert(d, nullptr);
	trd_format(d);
	unsigned char buf[256];
	for (int tr = 0; tr < 160; tr++) {
		for (int s = 1; s < 17; s++) {
			if (!tr && (s == 9)) continue;
			for (int i = 0; i < 256; i++) buf[i] = tr * 7 + s * 13 + i;
			diskPutSectorData(d, tr, s, buf, 256);
		}
	}
	size_t len = 0;
	unsigned char* img = fmt(f).build(d, &len);
	made[f].assign(img, img + len);
	free(img);
	flpDestroy(d);
	return made[f];
}

// its file, and the drive with it in
static Floppy* disk_in(int f, std::string* path, Floppy* d = nullptr) {
	if (!d) d = flpCreate(0, no_irq, nullptr);
	*path = dir + "/disk." + fmt(f).ext;
	put(*path, image_of(f));
	read_in(f, d, *path);
	d->door = 1;
	return d;
}

static Floppy* copy_of(const Floppy* d) {
	Floppy* res = flp_spare();
	if (!res || !flp_copy_to(res, d)) exit(1);
	return res;
}

// a sector as the controller writes it, byte by byte; cut: its first bytes only
static void machine_writes(Floppy* d, int tr, int sec, int val, int cut = 258) {
	unsigned char crc[4 + 256] = {0xa1, 0xa1, 0xa1, 0xfb};
	for (int i = 0; i < 256; i++) crc[4 + i] = val + i;
	const unsigned short c = getCrc(crc, 260);
	d->trk = tr >> 1;
	d->pos = d->data[tr].map[sec];
	for (int i = 0; i < cut; i++) {
		flpWr(d, tr & 1, (i < 256) ? crc[4 + i] : (i == 256) ? (c >> 8) : (c & 0xff));
		d->pos++;
	}
}

static bool holds(const std::string& path, int f, int tr, int sec, int val) {
	Floppy* d = flpCreate(0, no_irq, nullptr);
	unsigned char buf[256];
	bool ok = (read_in(f, d, path) == ERR_OK) && diskGetSectorData(d, tr, sec, buf, 256);
	for (int i = 0; ok && (i < 256); i++) ok = (buf[i] == ((val + i) & 0xff));
	flpDestroy(d);
	return ok;
}

static iwJob job_of(Floppy* d, int f, const std::string& path) {
	iwJob job;
	job.format = fmt(f).id;
	job.path = path;
	job.disk = copy_of(d);
	job.was = d->file;
	return job;
}

static void format_case(int f) {
	std::string path;
	Floppy* d = disk_in(f, &path);
	printf("== %s\n", fmt(f).ext);
	const unsigned count = d->writes;
	machine_writes(d, 27, 5, 100);
	check("the write counted", d->changed && (d->writes != count));
	iwJob job = job_of(d, f, path);
	machine_writes(d, 27, 6, 50);
	iw_run(&job);
	check("saved", (job.res == IW_OK) && !job.disk && x_stamp_same(job.now, x_stamp(path.c_str())));
	check("the write is in the file", holds(path, f, 27, 5, 100));
	check("one after the copy is not", !holds(path, f, 27, 6, 50));
	d->file = job.now;
	job = job_of(d, f, path);
	iw_run(&job);
	check("...and is the next time", (job.res == IW_OK) && holds(path, f, 27, 5, 100) && holds(path, f, 27, 6, 50));
	check("nothing beside", !there(path + ".part"));
	flpDestroy(d);
	remove(path.c_str());
}

// what is done to the disk or its file, and what the save is to say; the file stays
static void refused(const char* name, int f, int want, std::function<void(Floppy*, iwJob*, const std::string&)> spoil, bool stays = true) {
	std::string path;
	Floppy* d = disk_in(f, &path);
	machine_writes(d, 27, 5, 100);
	bytes old = get(path);
	iwJob job = job_of(d, f, path);
	spoil(d, &job, path);
	iw_run(&job);
	fout_hook = nullptr;
	printf("  %s, %s: result %d, %s\n", name, fmt(f).ext, job.res, (job.res == want) ? "ok" : "FAIL");
	if (job.res != want) failures++;
	if (stays) check("...the file as it was, nothing beside", (get(path) == old) && !there(path + ".part"));
	flpDestroy(d);
	chmod(path.c_str(), 0600);
	remove(path.c_str());
}

static void copy_again(Floppy* d, iwJob* job) {
	flpDestroy(job->disk);
	job->disk = copy_of(d);
}

static void nine_sectors(Floppy* d, iwJob* job, const std::string&) {
	std::vector<char> data(9 * 512, 0x33);
	flp_format_trk(d, 40, 9, 512, data.data());
	copy_again(d, job);
}

// as TR-DOS's FORMAT leaves it: head 0 in the IDs of side 1 too
static void heads_zero(Floppy* d, iwJob* job, const std::string&) {
	for (int tr = 1; tr < 160; tr += 2) {
		flpTrack* t = &d->data[tr];
		flp_track_written(d, tr);
		for (int i = 4; i + 6 < d->trklen; i++) {
			if ((t->field[i] != 1) || (t->field[i - 1] == 1)) continue;
			t->byte[i + 1] = 0;
			const unsigned short c = getCrc(t->byte + i - 4, 8);
			t->byte[i + 4] = c >> 8;
			t->byte[i + 5] = c & 0xff;
		}
		flpFillFields(d, tr, 0);	// as the controller leaves it
	}
	copy_again(d, job);
}

static void deleted(Floppy* d, iwJob* job, const std::string&) {
	flpTrack* t = &d->data[27];
	const int at = t->map[8];
	d->trk = 13;
	d->pos = at - 1;
	flpWr(d, 1, 0xf8);
	const unsigned short c = getCrc(t->byte + at - 4, 260);
	for (int i = 0; i < 2; i++) {
		d->pos = at + 256 + i;
		flpWr(d, 1, i ? (c & 0xff) : (c >> 8));
	}
	copy_again(d, job);
}

// empty tracks to the drive's last cylinder, as another format's reader leaves
static void more_tracks(Floppy* d, iwJob* job, const std::string&) {
	std::vector<char> data(16 * 256, 0);
	for (int tr = 160; tr < 256; tr++) flp_format_trk(d, tr, 16, 256, data.data());
	copy_again(d, job);
}

static std::string spoiled;

static void other_writes(FILE*) {
	put(spoiled, bytes(1000, 0x77));
}

static void break_file(FILE* file) {
#ifdef _WIN32
	int fd[2];
	if (_pipe(fd, 512, _O_BINARY)) exit(1);
	_close(fd[0]);
	_dup2(fd[1], _fileno(file));
	_close(fd[1]);
#else
	int fd[2];
	if (pipe(fd)) exit(1);
	close(fd[0]);
	dup2(fd[1], fileno(file));
	close(fd[1]);
#endif
}

// a boot file shown to the controller as the disk is saved: the file has the disk's own sectors, and
// the boot is shown on. On track 0, or past the image: 20 sectors, and any of an HFE
static void boot_shown() {
	printf("== boot-shown\n");
	const bytes boot(20 * 256, 0xb0);
	for (int f = 0; f < 4; f++) {
		for (int secs : {3, 20}) {
			std::string path;
			Floppy* d = disk_in(f, &path);
			machine_writes(d, 27, 5, 100);
			size_t len = 0;
			unsigned char* img = fmt(f).build(d, &len);	// with none shown
			const bytes want(img, img + len);
			free(img);
			const int at = flp_boot_show(d, boot.data(), secs, -1, 1);
			const unsigned left = d->bootLeft;
			d->trk = d->bootCyl;
			d->pos = d->bootTrk->map[(at & 0xff) + 1];
			const bool shown = (at >= 0) && left && (flpRd(d, 0) == 0xb0);
			iwJob job = job_of(d, f, path);
			const bool out = !job.disk->bootTrk && !job.disk->bootLeft;
			iw_run(&job);
			const bool ok = shown && out && (job.res == IW_OK) && (get(path) == want) && (d->bootLeft == left) && (flpRd(d, 0) == 0xb0);
			printf("  %s, %d sectors: %s\n", fmt(f).ext, secs, ok ? "ok" : "FAIL");
			if (!ok) failures++;
			flpDestroy(d);
			remove(path.c_str());
		}
	}
}

// one file under two names, and one opened by a link to it
static void links() {
	printf("== link\n");
	std::string path;
	Floppy* d = disk_in(0, &path);
	const std::string other = dir + "/other.trd";
#ifdef _WIN32
	const bool two = CreateHardLinkA(other.c_str(), path.c_str(), nullptr);
#else
	const bool two = !link(path.c_str(), other.c_str());
#endif
	machine_writes(d, 27, 5, 100);
	const bytes old = get(path);
	iwJob job = job_of(d, 0, path);
	iw_run(&job);
	check("two names: only written over, so not", two && (job.res == IW_OVER) && (get(path) == old) && (get(other) == old) && !there(path + ".part"));
	remove(other.c_str());
#ifdef _WIN32
	const bool to = CreateSymbolicLinkA(other.c_str(), "disk.trd", 2);	// 2: allowed in the developer mode
#else
	const bool to = !symlink("disk.trd", other.c_str());
#endif
	if (!to) fprintf(stderr, "note: not checked here: a symbolic link\n");
	bool saved = true, seen = true;
	if (to) {
		read_in(0, d, other);
		d->door = 1;
		machine_writes(d, 27, 5, 100);
		job = job_of(d, 0, other);
		iw_run(&job);
		saved = (job.res == IW_OK) && holds(path, 0, 27, 5, 100);
		d->file = job.now;
		put(path, bytes(1000, 0x77));
		job = job_of(d, 0, other);
		iw_run(&job);
		seen = (job.res == IW_OTHER) && (get(path) == bytes(1000, 0x77));
	}
	check("by a link: its target saved", saved);
	check("...and another program's write to it seen", seen);
	flpDestroy(d);
	remove(other.c_str());
	remove(path.c_str());
}

// a disk whose reader fails: the next write is not to go into the file of the one before it
static void failed_reads() {
	for (int f = 0; f < 4; f++) {
		std::string path;
		Floppy* d = disk_in(f, &path);
		const std::string next = dir + "/next." + fmt(f).ext;
		put(next, get(path));
		FILE* file = fopen(next.c_str(), "ab");		// a size, but no byte of it is read
		const bool err = fmt(f).read(d, file, next.c_str()) != ERR_OK;
		fclose(file);
		bytes old = get(path);
		size_t len = 0;
		unsigned char* img = fmt(f).build(d, &len);
		const bool same = img && (bytes(img, img + len) == old);
		free(img);
		printf("  %s, after one that did not read: %s\n", fmt(f).ext, (err && (same || !d->file.ok)) ? "ok" : "FAIL");
		if (!err || (!same && d->file.ok)) failures++;
		flpDestroy(d);
		remove(path.c_str());
		remove(next.c_str());
	}
}

static Computer* zx;		// a 48K with its ROM

static void frames(int n) {
	const int end = zx->vid->fcnt + n;
	while (zx->vid->fcnt < end) compExec(zx);
}

static bool machine(const std::string& roms) {
	zx = compCreate();
	if (!compSetHardware(zx, "ZX48")) return false;
	memSetSize(zx->mem, MEM_48K, MEM_16K);
	FILE* f = fopen((roms + "/48.rom").c_str(), "rb");
	if (!f || (fread(zx->mem->romData, 1, 0x4000, f) != 0x4000)) return false;
	fclose(f);
	compSetBaseFrq(zx, 3.5);
	comp_power_on(zx);
	compReset(zx, RES_DEFAULT);
	comp_kbd_release(zx);		// BREAK ends a save
	zx->vid->nodraw = 1;
	frames(5);
	return true;
}

// the block saved by the ROM's SA-BYTES from memory, the machine then left alone for a second.
// fast: its delays shortened, as a turbo saver's
static void record(const bytes& b, bool fast, int from = 0x9000) {
	const int len = (int)b.size() - 2;
	unsigned char prog[] = {0xdd, 0x21, 0x00, (unsigned char)(from >> 8), 0x11, (unsigned char)(len & 0xff), (unsigned char)(len >> 8),
		0x3e, b[0], 0xcd, 0xc2, 0x04, 0x18, 0xfe};
	for (int i = 0; i < len; i++) memWr(zx->mem, from + i, b[i + 1]);
	for (size_t i = 0; i < sizeof(prog); i++) memWr(zx->mem, 0x8000 + (int)i, prog[i]);
	unsigned char* rom = zx->mem->romData;
	static const struct {int adr, val;} turbo[] = {{0x519, 0x21}, {0x51f, 0x1c}, {0x52d, 0x0f}};
	const bytes was(rom, rom + 0x4000);
	for (auto& t : turbo)
		if (fast) rom[t.adr] = t.val;
	zx->cpu->regPC = 0x8000;
	zx->cpu->regSP = 0x7f00;
	for (int i = 0; (i < 3000) && (zx->cpu->regPC != 0x800c); i++) frames(1);
	memcpy(rom, was.data(), was.size());
	frames(50);
}

static bytes block(int flag, int len) {
	bytes res = {(unsigned char)flag};
	for (int i = 0; i < len; i++) res.push_back(i * 31 + 7);
	unsigned char x = 0;
	for (unsigned char b : res) x ^= b;
	res.push_back(x);
	return res;
}

static void add_block(bytes* tap, const bytes& b) {
	tap->push_back(b.size() & 0xff);
	tap->push_back(b.size() >> 8);
	tap->insert(tap->end(), b.begin(), b.end());
}

// a disk read from one format, saved by hand as another, then written on
static void save_as() {
	printf("== saveas\n");
	for (int f = 0; f < 4; f++) {
		for (int g = 0; g < 4; g++) {
			if (f == g) continue;
			std::string path;
			Floppy* d = disk_in(f, &path);
			size_t len = 0;
			unsigned char* img = fmt(g).build(d, &len);
			const std::string to = dir + "/as." + fmt(g).ext;
			const bool put_in = img && (disk_save_img(d, to.c_str(), img, len) == ERR_OK) && d->file.ok;
			machine_writes(d, 27, 5, 100);
			iwJob job = job_of(d, g, to);
			iw_run(&job);
			const bool ok = put_in && (job.res == IW_OK) && holds(to, g, 27, 5, 100);
			printf("  %s as %s: result %d, %s\n", fmt(f).ext, fmt(g).ext, job.res, ok ? "ok" : "FAIL");
			if (!ok) failures++;
			flpDestroy(d);
			remove(path.c_str());
			remove(to.c_str());
		}
	}
}

// a standard DSK of one cylinder and side, its header's counts as given
static bool dsk_whole(int secs, int trks, int sides, int more = 0, const std::string& tail = "") {
	const std::string path = dir + "/head.dsk";
	const int tlen = 0x100 + secs * 512;
	bytes img(0x100 + tlen * (1 + more), 0);
	memcpy(img.data(), "MV - CPCEMU Disk-File\r\nDisk-Info\r\n", 34);
	img[0x30] = trks;
	img[0x31] = sides;
	img[0x32] = tlen & 0xff;
	img[0x33] = tlen >> 8;
	for (int k = 0; k <= more; k++) {
		unsigned char* t = &img[0x100 + k * tlen];
		memcpy(t, "Track-Info\r\n", 12);
		t[0x10] = k;
		t[0x14] = 2;
		t[0x15] = secs;
		t[0x16] = 0x4e;
		for (int s = 0; s < secs; s++) {
			t[0x18 + s * 8] = k;
			t[0x18 + s * 8 + 2] = s + 1;
			t[0x18 + s * 8 + 3] = 2;
		}
	}
	img.insert(img.end(), tail.begin(), tail.end());
	put(path, img);
	Floppy* d = flpCreate(0, no_irq, nullptr);
	const bool res = (dsk_read(d, path.c_str()) == ERR_OK) && d->file.ok;
	flpDestroy(d);
	remove(path.c_str());
	return res;
}

static void wholes() {
	printf("== whole\n");
	check("dsk of 9 sectors a track", dsk_whole(9, 1, 1));
	check("...of 18: not on the track", !dsk_whole(18, 1, 1));
	check("...no tracks, no sides in its header", !dsk_whole(9, 0, 1) && !dsk_whole(9, 1, 0));
	check("...more tracks than it says", !dsk_whole(9, 1, 1, 1));
	check("...SAMdisk's Offset-Info after them", !dsk_whole(9, 1, 1, 0, "Offset-Info\r\n"));
	check("...zeros after them", dsk_whole(9, 1, 1, 0, std::string(100, 0)));
	for (int f = 1; f < 4; f++) {		// what a TRD lacks is zeros
		std::string path;
		Floppy* d = disk_in(f, &path);
		const bool was = d->file.ok != 0;
		bytes img = get(path);
		if (f == 1) img[16] = 1;		// a track of another kind
		else img.resize(img.size() / 2);
		put(path, img);
		read_in(f, d, path);
		const bool cut = d->file.ok != 0;
		printf("  %s: whole %d, spoiled %d: %s\n", fmt(f).ext, was, cut, (was && !cut) ? "ok" : "FAIL");
		if (!was || cut) failures++;
		flpDestroy(d);
		remove(path.c_str());
	}
	const std::string path = dir + "/cut.tap";
	Tape* t = zx->tape;
	bytes tap;
	add_block(&tap, block(0, 17));
	put(path, tap);
	tap_read(t, path.c_str());
	const bool was = t->file.ok != 0;
	tap.push_back(5);
	put(path, tap);
	tap_read(t, path.c_str());
	check("tap", was && !t->file.ok);
	tapEject(t);
	check("none in", !t->file.ok);
	remove(path.c_str());
}

static void tapes() {
	printf("== tape\n");
	const std::string path = dir + "/tape.tap";
	bytes want;
	add_block(&want, block(0, 17));
	put(path, want);
	Tape* t = zx->tape;
	tap_read(t, path.c_str());
	const unsigned count = t->edits;
	tapRec(t);
	record(block(0, 17), false);
	record(block(0xff, 300), false, 0x6000);	// contended
	add_block(&want, block(0, 17));
	add_block(&want, block(0xff, 300));
	check("two blocks recorded after the file's one", (t->blkCount == 3) && t->changed && (t->edits != count));
	iwJob job;
	job.format = IW_TAP;
	job.path = path;
	job.was = x_stamp(path.c_str());
	int next = 0, parts = 0;
	while ((next >= 0) && (next < t->blkCount)) {
		next = iw_tape_take(t, next, 16, &job.tape);
		parts++;
	}
	check("taken a block at a time", (next == 3) && (parts == 3));
	iw_run(&job);
	check("saved", (job.res == IW_OK) && (get(path) == want));
	const std::string hand = dir + "/hand.tap";
	check("the same as a save by hand", (saveTAP(zx, hand.c_str(), 0) == ERR_OK) && (get(hand) == want));
	remove(hand.c_str());
	bytes none(260, 0);
	add_block(&want, none);
	record(none, false);
	check("a block of zero bits alone", (iw_tape_take(t, 3, 16, &(job.tape = bytes())) == 4) && (job.tape == bytes(want.end() - 262, want.end())));
	tapDelBlock(t, 3);
	bytes some;
	record(block(0xff, 100), true);
	check("a faster block: not a TAP's", (t->blkCount == 4) && iw_tape_take(t, 3, 16, &some) == -1);
	tapDelBlock(t, 3);
	for (int i = 0; i < 400; i++) {
		t->levRec = !t->levRec;
		tapSync(t, 1000);
		tapSync(t, 100000 + (i * 37) % 300 * 1000);
	}
	frames(50);
	check("noise: not a TAP's", (t->blkCount == 4) && (iw_tape_take(t, 3, 16, &some) == -1));
	tapEject(t);
	remove(path.c_str());
}

static void clocks() {
	printf("== clock\n");
	iwClock c;
	c.step(1, 0);
	check("not before a second", !c.due(999) && c.due(1000) && c.quiet(1000));
	c.clear();
	long long at = -1;
	for (long long now = 0; (now < 20000) && (at < 0); now += 100) {
		c.step(now / 100, now);
		if (c.due(now)) at = now;
	}
	printf("  written on and on: due at %lld ms, quiet %d\n", at, c.quiet(at));
	c.step(999, 20000);
	check("the same count: no write", (c.step(999, 20900), c.quiet(21000)));
	// from its due time on, no write or one; when it is due next
	auto next = [](iwClock k, long long from, unsigned count) {
		for (long long now = from; now < from + 100000; now += 100) {
			k.step(count, now);
			if (k.due(now)) return now - from;
		}
		return -1LL;
	};
	c = iwClock();
	c.step(5, 0);
	c.failed(5, IW_LOSS, false, 5000);
	check("the format can't hold it, half way: again with the writes over", next(c, 5000, 5) == 1000);
	c.failed(5, IW_LOSS, true, 6000);
	check("...and then not till a write", (next(c, 6000, 5) == -1) && (next(c, 6000, 6) == 1000));
	c.failed(5, IW_FAIL, true, 6000);
	check("not taken: again in 30 s, or after a write", (next(c, 6000, 5) == 30000) && (next(c, 6000, 6) == 1000));
}

static void states() {
	printf("== state\n");
	std::string path;
	Floppy* d = disk_in(0, &path, zx->dif->flp[0]);
	xState* st = xstate_create();
	bool ok = xstate_save(st, zx) != 0;
	machine_writes(d, 27, 5, 100);
	ok = ok && d->changed && xstate_load(st, zx);
	check("written since: unsaved still", ok && d->changed);
	d->changed = 1;
	ok = xstate_save(st, zx) != 0;
	d->changed = 0;
	check("saved since: saved still", ok && xstate_load(st, zx) && !d->changed);
	flp_eject(d);
	d->protect = 0;
	ok = xstate_save(st, zx) != 0;
	disk_in(0, &path, d);
	flp_touch(d);
	d->protect = 1;
	ok = ok && xstate_go_back(st, zx) && d->insert && d->door && d->changed && d->protect;
	d->trk = 13;
	d->pos = d->data[27].map[5];
	check("put in since: in, unsaved, protected", ok && (flpRd(d, 1) == ((27 * 7 + 5 * 13) & 0xff)));
	disk_in(0, &path, d);
	ok = xstate_save(st, zx) != 0;
	flp_eject(d);
	check("taken out since: out", ok && xstate_go_back(st, zx) && !d->insert && !d->door);
	frames(50);
	ok = !zx->dif->doors && !d->dwait && xstate_save(st, zx);
	disk_in(0, &path, d);
	d->door = 0;
	ok = ok && (d->dwait > 0) && xstate_go_back(st, zx) && d->insert && !d->door;
	frames(50);
	check("put in since, its door closing: it shuts", ok && d->insert && d->door);
	xstate_destroy(st);
	d->protect = 0;
	remove(path.c_str());
}

extern "C" int sdcWrSector(SDCard*);	// sdcard.c

static std::string closed;

static void closing(FILE* file, unsigned puts) {
	const long long h = x_flush_take(file);
	closed += (h != -1) && x_flush_end(h) ? std::to_string(puts) + " " : "? ";
}

static void flushes() {
	printf("== flush\n");
	const std::string path = dir + "/hdd.img";
	put(path, bytes(4096, 0));
	FILE* f = fopen(path.c_str(), "r+b");
	bytes sec(512, 0x5a);
	check("a sector in", x_sector_put(f, 1024, sec.data(), 512, XMF_HDD, path.c_str()) != 0);
	long long h = x_flush_take(f);
	check("the image read on beside", !fseek(f, 0, SEEK_SET) && (fread(sec.data(), 1, 512, f) == 512));
	fclose(f);
	check("flushed after it is closed", (h != -1) && x_flush_end(h));
	check("the file is free", !remove(path.c_str()));
	put(path, bytes(1 << 20, 0));
	x_image_closing = closing;
	SDCard* card = sdcCreate();
	for (int i = 0; i < 2; i++) {
		sdcSetImage(card, path.c_str());
		card->addr = 1;
		sdcWrSector(card);
	}
	sdcCloseFile(card);
	x_image_closing = nullptr;
	check("a card's image closed: told before, each with its own count", (closed == "1 1 ") && !remove(path.c_str()));
	sdcDestroy(card);
}

static void images(int argc, char** argv) {
	for (int i = 3; i < argc; i++) {
		const std::string name = argv[i];
		const size_t dot = name.rfind('.');
		for (int f = 0; f < 4; f++) {
			if ((dot == std::string::npos) || (name.substr(dot + 1) != fmt(f).ext)) continue;
			const std::string path = dir + "/image." + fmt(f).ext;
			put(path, get(name));
			Floppy* d = flpCreate(0, no_irq, nullptr);
			const int err = read_in(f, d, path);
			iwJob job = job_of(d, f, path);
			if (!err) iw_run(&job);
			printf("== image/%s\n  read %d, whole %d, saved %d\n", name.substr(name.find_last_of("/\\") + 1).c_str(), err, d->file.ok != 0, job.res);
			if (err) flpDestroy(job.disk);
			flpDestroy(d);
			remove(path.c_str());
		}
	}
}

int main(int argc, char** argv) {
	if (argc < 3) return 1;
#ifndef _WIN32
	signal(SIGPIPE, SIG_IGN);	// break_file()
#endif
	dir = argv[2];
	if (!machine(argv[1])) {
		fprintf(stderr, "no 48K\n");
		return 1;
	}
	for (int f = 0; f < 4; f++) format_case(f);
	printf("== refused\n");
	refused("a sector half written", 0, IW_LOSS, [](Floppy* d, iwJob* job, const std::string&) {
		machine_writes(d, 27, 7, 9, 100);
		copy_again(d, job);
	});
	refused("a track of nine sectors", 0, IW_LOSS, nine_sectors);
	refused("a track of nine sectors", 1, IW_OK, nine_sectors, false);
	refused("a track in another order", 0, IW_OK, [](Floppy* d, iwJob* job, const std::string&) {
		std::vector<char> data(16 * 256, 0x44);
		const int was = flp_get_interleave();
		flp_set_interleave((was == 8) ? 1 : 8);
		flp_format_trk(d, 40, 16, 256, data.data());
		flp_set_interleave(was);
		copy_again(d, job);
	}, false);
	for (int f = 0; f < 4; f++) refused("formatted by TR-DOS", f, IW_OK, heads_zero, false);
	for (int f = 0; f < 4; f++) refused("a deleted data mark", f, f ? IW_OK : IW_LOSS, deleted, !f);
	for (int f = 0; f < 4; f++) refused("empty tracks past its end", f, IW_OK, more_tracks, false);
	refused("another program's file", 0, IW_OTHER, [](Floppy*, iwJob* job, const std::string&) {job->was.time -= 1;});
	refused("written by another once this one was read", 0, IW_OTHER, [](Floppy*, iwJob*, const std::string& path) {
		put(path, bytes(1000, 0x77));
	}, false);
	refused("written by another as this one is built", 0, IW_OTHER, [](Floppy*, iwJob*, const std::string& path) {
		spoiled = path;
		fout_hook = other_writes;
	}, false);
	refused("the file gone", 0, IW_GONE, [](Floppy*, iwJob*, const std::string& path) {remove(path.c_str());}, false);
	printf("== fail\n");
	refused("no bytes taken", 0, IW_FAIL, [](Floppy*, iwJob*, const std::string&) {fout_hook = break_file;});
	if (
#ifndef _WIN32
		geteuid() &&
#endif
		true)
		refused("read-only", 0, IW_RDONLY, [](Floppy*, iwJob*, const std::string& path) {chmod(path.c_str(), 0400);});
	else
		fprintf(stderr, "note: not checked here: a read-only file, as root\n");
	boot_shown();
	links();
	save_as();
	wholes();
	failed_reads();
	tapes();
	clocks();
	states();
	flushes();
	images(argc, argv);
	return failures ? 1 : 0;
}
