#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>

#include <atomic>
#include <thread>

#include "xcore.h"
#include "rzxrecord.h"
#include "arcpath.h"
#include "pathlinks.h"
#include "pacing.h"
#include "rewind.h"
#include "../filer.h"
#include "../libxpeccy/filetypes/filetypes.h"
#include "../libxpeccy/filetypes/szx.h"
#include "version.h"

#define RR_SAVE_NS	30000000000LL	// the file is brought up to date this often

static QString rr_path;
static int rr_rollbacks = 0;
static int rr_slowFrames = 0;
static int rr_lastFrames = 0;		// to see a rollback: the log got shorter
static long long rr_savedAt = 0;
static QString rr_msg;
static QString rr_msgFull;		// the Console's, with the path
static QMutex rr_msgLock;
static std::thread rr_writer;		// the autosave, written while the machine runs on
static std::atomic<bool> rr_writing(false);

static void rr_say(const QString& msg, const QString& full = QString()) {
	QMutexLocker lock(&rr_msgLock);
	rr_msg = msg;
	rr_msgFull = full;
}

QString rzxr_message(QString* full) {
	QMutexLocker lock(&rr_msgLock);
	*full = rr_msgFull;
	QString res = rr_msg;
	rr_msg.clear();
	return res;
}

bool rzxr_on() {
	return rzx_recording != 0;
}

QString rzxr_path() {
	return rr_path;
}

int rzxr_rollbacks() {
	return rr_rollbacks;
}

static double rzxr_slow_secs() {
	return conf.zx ? rr_slowFrames / comp_fps(conf.zx) : 0;
}

// what the creator block says besides the name, in lines other players skip
static QByteArray rr_custom() {
	QString res = QString("%0 %1\nrollbacks: %2\nslow motion: %3 s\n")
		.arg(XPRODUCT, XVERSION).arg(rr_rollbacks).arg(rzxr_slow_secs(), 0, 'f', 1);
	return res.toUtf8();
}

// the version in the creator block: year and number
static int rr_version(int part) {
	return QString(XVERSION_BASE).split('.').value(part).toInt();
}

// Written to a file of its own and then put in place, so an autosave cut short
// leaves the last one whole.
static int rr_write(rzxRecImage* img, const QString& path, const QByteArray& custom, bool finalize = false) {
	QString part = path + ".part";
	QFile::remove(part);		// a link of that name would be written through
	int err = ERR_CANT_OPEN;
	if (!path_taken(part)) {
		err = rzx_rec_image_write(img, part.toLocal8Bit().constData(), XPRODUCT,
			rr_version(0), rr_version(1), custom.constData(), finalize ? 1 : 0);
	}
	rzx_rec_image_free(img);
	if (err == ERR_OK) {
		QFile::remove(path);
		if (!QFile::rename(part, path)) err = ERR_CANT_OPEN;
	} else {
		QFile::remove(part);
	}
	return err;
}

static void rr_join_writer() {
	if (rr_writer.joinable()) rr_writer.join();
}

QString rzxr_suggest() {
	QString img = media_current();
	if (img.isEmpty()) img = media_last_open().path;
	if (img.isEmpty())
		return QDir(QString::fromLocal8Bit(conf.lastDir.c_str())).filePath(QString::fromStdString(conf.macId) + ".rzx");
	return arc_beside(img, ".rzx");		// an archive's: beside the archive
}

int rzxr_start(Computer* comp, const QString& path) {
	if (rzxr_on()) return ERR_OK;
	rr_join_writer();
	szx_set_machine(conf.macId.c_str());
	int err;
	if (comp->rzx.play) {			// what was played is kept, and the recording goes on
		err = rzx_rec_take_over(comp);
		if (err == ERR_OK) rzxStop(comp);
	} else {
		err = rzx_rec_start(comp);
	}
	if (err != ERR_OK) return err;
	rr_path = path;
	rr_rollbacks = 0;
	rr_slowFrames = 0;
	rr_lastFrames = 0;
	rr_savedAt = paceClockNs();
	xlog(XLG_FILE, XLL_INFO, "rzx recording into %s", rr_path.toLocal8Bit().constData());
	return ERR_OK;
}

// joins the autosave even when not recording: a joinable thread left to the
// static destructors ends the app in std::terminate()
int rzxr_stop(Computer* comp, bool finalize) {
	rr_join_writer();
	if (!rzxr_on()) return ERR_OK;
	rzxRecImage* img = rzx_rec_take(comp);
	int frames = rzx_rec_image_frames(img);
	rzx_rec_stop(comp);
	int err = img ? rr_write(img, rr_path, rr_custom(), finalize) : ERR_RZX_REC;
	xlog(XLG_FILE, (err == ERR_OK) ? XLL_INFO : XLL_WARN, "rzx recording stopped: %i frames, %i rollbacks, %s",
		frames, rr_rollbacks, (err == ERR_OK) ? "written" : "not written");
	if (err == ERR_OK) rr_say(QString(" RZX saved: %0 ").arg(QFileInfo(rr_path).fileName()),
			QString("RZX saved: %0").arg(QDir::toNativeSeparators(rr_path)));
	else rr_say(" RZX not saved ");
	return err;
}

// made where the frame under way ends, so a paused machine makes it later
void rzxr_bookmark() {
	if (!rzxr_on()) return;
	rzx_rec_bookmark();
	rr_say(conf.emu.pause ? " RZX bookmark on resume " : " RZX bookmark ");
}

// what the recording holds so far, for the player to show
void rzxr_info(Computer* comp, rzxInfo* inf) {
	QByteArray custom = rr_custom();
	emu_lock();		// the log grows on the emulation thread
	rzx_rec_info(comp, inf, XPRODUCT, rr_version(0), rr_version(1), custom.constData());
	emu_unlock();
}

// The machine is put back as it was at the bookmark, and the rewind history -
// all of it after that - goes.
bool rzxr_rollback(Computer* comp) {
	if (!rzxr_on()) return false;
	int back = rzx_rec_rollback(comp);
	if (back < 0) return false;
	rewind_clear();
	rr_rollbacks++;
	rr_lastFrames = rzx_rec_frames(comp);
	rr_say(QString(" RZX back %0 s ").arg(back / comp_fps(comp), 0, 'f', 1));
	return true;
}

int rzxr_finalize_file(const QString& path) {
	int err = ERR_OK;
	rzxRecImage* img = rzx_rec_image_read(path.toLocal8Bit().constData(), &err);
	if (!img) return err;
	return rr_write(img, path, QByteArray(), true);
}

void rzxr_frame(Computer* comp) {
	if (!comp->rzx.rec.on) return;
	int frames = rzx_rec_frames(comp);
	if (frames < rr_lastFrames) rr_rollbacks++;	// a rewind or a quick load took it back
	rr_lastFrames = frames;
	if ((conf.emu.tmode == XTM_SLOW) || (conf.emu.speed < 1.0))
		rr_slowFrames++;
}

void rzxr_tick(Computer* comp) {
	if (!rzxr_on() || (paceClockNs() - rr_savedAt < RR_SAVE_NS)) return;
	if (rr_writing) return;			// the last one is still being written
	rr_join_writer();
	rr_savedAt = paceClockNs();
	emu_lock();
	rzxRecImage* img = rzx_rec_take(comp);
	emu_unlock();
	if (!img) return;
	QString path = rr_path;
	QByteArray custom = rr_custom();
	rr_writing = true;
	rr_writer = std::thread([img, path, custom]() {
		if (rr_write(img, path, custom) != ERR_OK)
			rr_say(" RZX autosave failed ");
		rr_writing = false;
	});
}
