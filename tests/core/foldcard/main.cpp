// A folder as an SD card (vfat_scan.cpp): its lock switch over a machine switch and a Hard Reset,
// which read the folder again, and whether a program's write gets to its files; the card made for
// a program from elsewhere, laid out as now and as before 2027.2
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>
#include <cstring>

#include "../../../src/xcore/xcore.h"
#include "../../../src/xcore/npsync.h"
#include "../../../src/xcore/pacing.h"
#include "../../../src/xcore/szxmount.h"
#include "../../../src/xcore/vfat_scan.h"

extern "C" int sdcWrSector(SDCard*);

xConfig conf;

void emu_lock() {}
void emu_unlock() {}
bool np_sync_on() {return false;}
QStringList szx_net_shares() {return QStringList();}
QString szx_net_share(const QString&) {return QString();}
long long paceClockNs() {return 0;}

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static bool put_file(const QString& path, const QByteArray& data) {
	QFile file(path);
	return file.open(QFile::WriteOnly) && (file.write(data) == data.size());
}

static QByteArray get_file(const QString& path) {
	QFile file(path);
	return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

// the file's first sector on the card, 0 if it is not there
static unsigned find_lba(SDCard* sdc, const QByteArray& data) {
	unsigned char sec[512];
	for (unsigned lba = 1; lba < sdc->maxlba; lba++)
		if (sdc_read_lba(sdc, lba, sec) && !memcmp(sec, data.constData(), 512)) return lba;
	return 0;
}

// the sector written as a program's CMD24 does, the folder then brought up to date
static bool write_sector(SDCard* sdc, unsigned lba, int byte) {
	sdc->addr = lba;
	memset(sdc->buf.data, byte, sizeof(sdc->buf.data));
	const bool res = !sdc_protected(sdc) && sdcWrSector(sdc);
	sdc_remount(sdc);		// what was written goes to the folder first
	return res;
}

// the node at a path on the card, -1 if it is not there
static int find_node(vFat* vf, const QString& path) {
	int at = 0;
	for (const QString& part : path.split('/')) {
		int i = vf->node[at].child;
		while ((i >= 0) && (part != QString::fromUtf8(vf->node[i].name))) i = vf->node[i].next;
		if (i < 0) return -1;
		at = i;
	}
	return at;
}

static unsigned clust_of(SDCard* sdc, const QString& path) {
	const int i = find_node(sdc->vfat, path);
	return (i < 0) ? 0 : sdc->vfat->node[i].clust;
}

static void check_launch(SDCard* sdc) {
	QTemporaryDir base, prog;
	const unsigned day = (20 << 9) | (1 << 5) | 1;		// 2000-01-01
	QDir(base.path()).mkdir("sys");
	put_file(base.path() + "/.gitignore", "x");
	put_file(base.path() + "/readme.txt", QByteArray(5000, 'r'));
	put_file(base.path() + "/sys/.gitkeep", "x");
	put_file(base.path() + "/sys/rom.bin", QByteArray(9000, 'b'));
	put_file(prog.path() + "/game.nex", QByteArray(70000, 'g'));
	put_file(prog.path() + "/.cfg", "x");
	auto now = [&](const char* when) {
		vFat* vf = sdc->vfat;
		const int rom = find_node(vf, "sys/rom.bin"), nex = find_node(vf, "prog/game.nex");
		std::printf("%s: ", when);
		check("System/Next first, dated alike, no name with a dot first", vf->baseFirst && (rom > 0) && (nex > 0)
			&& (vf->node[rom].clust < clust_of(sdc, "prog")) && (clust_of(sdc, "prog") < vf->node[nex].clust)
			&& (vf->node[rom].date == day) && (vf->node[nex].date != day)
			&& (find_node(vf, ".gitignore") < 0) && (find_node(vf, "sys/.gitkeep") < 0));
	};
	auto then = [&](const char* when) {
		vFat* vf = sdc->vfat;
		const int rom = find_node(vf, "sys/rom.bin");
		std::printf("%s: ", when);
		check("as before 2027.2", !vf->baseFirst && (rom > 0) && (clust_of(sdc, "prog/game.nex") < vf->node[rom].clust)
			&& (vf->node[rom].date != day));
#ifdef _WIN32		// hidden elsewhere
		check("...names with a dot first too", (find_node(vf, ".gitignore") > 0) && (find_node(vf, "sys/.gitkeep") > 0));
#endif
	};
	check("a program's card made", sdc_mount_launch(sdc, base.path(), prog.path(), "prog") && sdc_launch_in(sdc));
	now("a program's card");
#ifdef _WIN32
	check("the program's own such names stay", find_node(sdc->vfat, "prog/.cfg") > 0);
#endif
	const unsigned rom = clust_of(sdc, "sys/rom.bin"), text = clust_of(sdc, "readme.txt");
	const unsigned long long print = sdc_dir_print(sdc);
	sdc_remount(sdc);
	now("read again");
	check("...the same print", print == sdc_dir_print(sdc));
	QFile edit(base.path() + "/sys/rom.bin");
	edit.open(QIODevice::ReadWrite);
	edit.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime);
	edit.close();
	sdc_remount(sdc);
	check("a file of System/Next written since, as long: another print", print != sdc_dir_print(sdc));
	check("a program inside System/Next: its files where they were", sdc_mount_launch(sdc, base.path(), QString(), QString())
		&& (clust_of(sdc, "sys/rom.bin") == rom) && (clust_of(sdc, "readme.txt") == text));
	check("made as it was for an old snapshot", sdc_mount_launch(sdc, base.path(), prog.path(), "prog", NULL, NULL, nullptr, false));
	then("an old snapshot's card");
	sdc_remount(sdc);
	then("read again");
	sdc_mount(sdc, base.path());
	check("the folder as the user's card: as it was", sdc->vfat && !sdc->vfat->baseFirst && !sdc_launch_in(sdc));
	check("...with a folder put on it too", sdc_mount_over(sdc, prog.path(), "prog") && !sdc->vfat->baseFirst);
}

int main(int ac, char** av) {
	QCoreApplication app(ac, av);
	QTemporaryDir tmp, other;
	const QString path = tmp.path() + "/save.bin";
	const QByteArray data(512, 'x');
	put_file(path, data);
	put_file(other.path() + "/a.bin", data);
	conf.fold.rw = 1;
	conf.fold.asked = 1;
	SDCard* sdc = sdc_create_spec();

	sdcSetLock(sdc, 1);
	sdc_mount(sdc, tmp.path());
	check("a folder the user puts in: unlocked, takes writes", sdc->vfat && sdc->vfat->writable && !sdc->lock);
	sdcSetLock(sdc, 1);
	sdc_remount(sdc);
	check("read again: locked as it was", sdc->vfat && sdc->lock);
	sdcCloseFile(sdc);
	check("a machine switch lets go of it", sdc_unread(sdc));
	sdc_remount(sdc);
	check("...and has it again, locked", sdc->vfat && sdc->lock);

	unsigned lba = find_lba(sdc, data);
	check("its file is on the card", lba > 0);
	check("a program's write: refused", !write_sector(sdc, lba, 'a'));
	check("the file as it was", get_file(path) == data);
	// a netplay guest's: the host's switch off, its own on
	sdc->sealed = sdc->lock;
	sdcSetLock(sdc, 0);
	check("under a host's lock: accepted", write_sector(sdc, lba, 'b'));
	check("the file still as it was", get_file(path) == data);
	sdc->sealed = 0;
	check("the user's lock off: written", write_sector(sdc, lba, 'c') && (get_file(path) == QByteArray(512, 'c')));
	check("read again: unlocked as it was", sdc->vfat && !sdc->lock);

	sdcSetLock(sdc, 1);
	check("a program put on the card: locked as it was", sdc_mount_over(sdc, other.path(), "prog") && sdc->lock);
	sdc_mount(sdc, other.path());
	check("another folder: unlocked", sdc->vfat && !sdc->lock);
	check_launch(sdc);
	sdcDestroy(sdc);
	return failures ? 1 : 0;
}
