// A folder as an SD card (vfat_scan.cpp): its lock switch over a machine switch and a Hard Reset,
// which read the folder again, and whether a program's write gets to its files
#include <QCoreApplication>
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
	sdcDestroy(sdc);
	return failures ? 1 : 0;
}
