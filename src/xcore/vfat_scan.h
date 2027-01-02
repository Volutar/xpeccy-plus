#pragma once

#include <QList>
#include <QString>
#include <functional>

#include "../libxpeccy/vfat.h"
#include "../libxpeccy/spectrum.h"	// sdcard.h has no extern "C" of its own

// one of a host folder as a volume takes it
struct vfatEntry {
	QString name;
	bool dir;
	long long size;
	long long mtime;	// seconds
};
class PathWays;
// Folders first, then by name. Links and hidden ones are left out, as is a junction (Windows) that
// leads to a computer the user does not go to; a Windows shortcut is the file it is, and nothing
// asks where it leads. sorted false: as the folder has them
QList<vfatEntry> vfat_list(const QString& dir, PathWays* ways, bool sorted = true);
// what a volume made of the folder would take, folder by folder, until take says false
void vfat_walk(const QString& root, const std::function<bool(const vfatEntry&)>& take);
// build a volume from a host folder (and another as a folder of its root, only: with that one
// file of it alone, none if empty), NULL if it can't be read
vFat* vfat_scan(const QString&, bool writable = false, const QString& sub = QString(), const QString& subName = QString(), const QString* only = NULL);
vFat* vfat_scan_sized(const QString&, unsigned int sectors);	// a volume of that many sectors, for an image
void vfat_scan_notify(void (*hook)(const QString& path, bool on));	// told of a read over a second: on, then off
void sdc_mount(SDCard*, const QString&);	// mount an image file or a host folder, whichever the path is
void sdc_remount(SDCard*);		// re-read what is mounted (a folder may have changed)
void sdc_mount_later(SDCard*, const QString&);	// as sdc_mount, but a folder is not read yet (sdcSetUnread)
// a folder card read again with another folder in its root (only: as vfat_scan); *entries: what
// that folder brought, itself left out
bool sdc_mount_over(SDCard*, const QString& sub, const QString& subName, const QString* only = NULL, int* entries = NULL);
// the Next's card for a program from elsewhere: System/Next's folder base, never written, with the
// program's folder sub in its root as subName, written beside the program (only: its file alone,
// in memory); read again as it was made. ok: asked of the card made before it goes in; false
// leaves the card in as it is. baseFirst false: laid out as before 2027.2, for a snapshot of then
bool sdc_mount_launch(SDCard*, const QString& base, const QString& sub, const QString& subName, const QString* only = NULL, int* entries = NULL,
	std::function<bool(vFat*)> ok = nullptr, bool baseFirst = true);
bool sdc_launch_in(SDCard*);		// the card in is the one sdc_mount_launch made
// ...its volume with no program on it, to read from and not to mount: a netplay guest looks in it for
// parts of the host's (npc_own_find). On any thread; stop: asked as it goes, true ends it with NULL
vFat* vfat_scan_base(const QString& base, unsigned int sectors, const std::function<bool()>& stop);
QString vfat_real_dir(const QString&);	// where a folder really is, junctions followed, to compare

void ide_mount(IDE*, int, const QString&);	// same for one IDE device (IDE_MASTER / IDE_SLAVE)
void ide_remount(IDE*);			// as ide_mount_later, each device's path again
void ide_mount_later(IDE*, int, const QString&);	// a folder not read yet on a machine with no IDE (ideSetUnread)
void ide_read_pending(IDE*);		// an interface set: what was kept unread is read now

// a folder changed on the host goes into the volume serving it, the machine running on: empty
// when done (*r says what changed), else why not, for the user
QString fold_refresh(vFat*, vfRefresh* r);
QString sdc_refresh(SDCard*, vfRefresh* r);
QString ide_refresh(IDE*, int dev, vfRefresh* r);

vFat* fold_waiting(Computer*);			// a volume on hold the guest has written to, NULL if none
void fold_release(Computer*);			// the user's yes on every volume on hold
void fold_read_only(Computer*, const char* why);	// R/O: every volume in use but the Next's own card
QString fold_news(Computer*);			// what a volume has to tell the user, once; empty when nothing new
