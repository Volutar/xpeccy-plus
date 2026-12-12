// The drives' sound in the app: read on the emulation thread, handed to the engine on the
// sound thread with snd_q_call(); the machine itself is never touched.

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <atomic>
#include <cstdlib>

#include "drivesound.h"
#include "sound.h"
#include "xcore.h"

// --- the GUI thread's: the pack

static std::string dsLoaded;			// the pack in the engine handed over, "" for none
static QString dsStamp;				// ...and, for a folder, its files as they were then
static std::atomic<dsnd::Engine*> dsPending(nullptr);	// ...waiting for the sound thread
static std::atomic<int> dsBench(0);
static std::atomic<int> dsWantRetake(1);

static bool ds_on() {
	return conf.snd.drive.on && !dsBench.load(std::memory_order_relaxed);
}

// a folder's files: names, sizes and times, to tell an edit
static QString ds_stamp(const QString& dir) {
	QString st;
	for (const QFileInfo& fi : QDir(dir).entryInfoList(QDir::Files, QDir::Name))
		st += QString("%1 %2 %3\n").arg(fi.fileName()).arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch());
	return st;
}

// A folder of the user's is read again when its files changed (Options applied, Drive Sound
// switched on): an edited pack.conf is heard without a restart
void ds_apply() {
	if (!conf.snd.drive.on || dsBench.load()) return;
	// a name is one built in; anything with a separator, a folder of the user's
	QString name = QString::fromStdString(conf.snd.drive.pack);
	bool folder = name.contains('/') || name.contains('\\');
	QString dir = folder ? QDir::fromNativeSeparators(name) : QString(":/res/drives/") + name;
	QString stamp = folder ? ds_stamp(dir) : QString();
	if ((conf.snd.drive.pack == dsLoaded) && (stamp == dsStamp)) return;
	dsnd::FileReader rd = [dir](const std::string& file, std::vector<unsigned char>& data) {
		QFile f(dir + "/" + QString::fromStdString(file));
		if (!f.open(QIODevice::ReadOnly)) return false;
		QByteArray b = f.readAll();
		data.assign(b.begin(), b.end());
		return true;
	};
	std::string err;
	dsnd::Engine* e = dsnd::Engine::load(rd, err);
	dsLoaded = conf.snd.drive.pack;		// a pack that will not load is tried again once it changes
	dsStamp = stamp;
	if (!e) {
		xlog(XLG_SOUND, XLL_WARN, "drive sound %s: %s", conf.snd.drive.pack.c_str(), err.c_str());
		return;
	}
	xlog(XLG_SOUND, XLL_INFO, "drive sound: %s by %s", e->pack().name.c_str(), e->pack().author.c_str());
	delete dsPending.exchange(e);		// one the sound thread has not taken yet goes
	dsWantRetake.store(1);			// the new engine knows nothing of the drives
}

void ds_bench_hold() {
	dsBench.store(1);
}

// --- the emulation thread's: what the drives do

enum {DS_STEP, DS_MOTOR, DS_DISK, DS_DOOR, DS_PLACE};

static struct {
	Computer* comp;		// the machine the drives below are of; NULL: take them anew
	int motors;		// the drives turning a disk on the motor line
	struct {
		int trk;
		int insert;
		int open;	// the door, opened by hand on the disk in
		unsigned gen;
	} d[dsnd::DSND_DRIVES];
} dp = {NULL, 0, {}};

static void ds_event(long long arg);

static void ds_send(int kind, int drv, int val) {
	snd_q_call(ds_event, ((long long)kind << 40) | ((long long)drv << 32) | (unsigned)val);
}

void ds_retake() {
	dp.comp = NULL;
}

void ds_poll(Computer* comp) {
	if (!ds_on()) {
		dp.comp = NULL;			// taken anew when it is back
		return;
	}
	if (dsWantRetake.load(std::memory_order_relaxed) && dsWantRetake.exchange(0)) dp.comp = NULL;
	DiskIF* dif = comp->dif;
	bool anew = (dp.comp != comp);
	dp.comp = comp;
	int motors = 0;
	for (int i = 0; i < dsnd::DSND_DRIVES; i++) {
		Floppy* f = dif->flp[i];
		bool there = (dif->type != DIF_NONE) && f && f->fitted;
		int trk = f ? f->trk : 0;
		int insert = there ? f->insert : 0;
		int open = there ? flp_door_open(f) : 0;
		// the line turns every drive; an empty one, or one with its door open, is not heard
		if (there && f->motor && insert && !open) motors++;
		unsigned gen = f ? f->gen : 0;
		auto& was = dp.d[i];
		if (anew) {
			ds_send(DS_PLACE, i, trk);
		} else {
			if (there && (trk != was.trk)) ds_send(DS_STEP, i, trk - was.trk);
			// another disk: gen is new and the door not yet shut on it (a save or a rename
			// only renames)
			bool swap = insert && (gen != was.gen) && (f->dwait > 0);
			if (there && ((insert != was.insert) || swap)) {
				if (was.insert) ds_send(DS_DISK, i, 0);		// the door opened, the disk out
				if (insert) ds_send(DS_DISK, i, 1);		// a disk in, the door shut
			} else if (there && (open != was.open)) {
				ds_send(DS_DOOR, i, open);			// the door alone
			}
		}
		was.trk = trk;
		was.insert = insert;
		was.open = open;
		was.gen = gen;
	}
	if (anew || (motors != dp.motors)) ds_send(DS_MOTOR, 0, motors);
	dp.motors = motors;
}

// --- the sound thread's: the engine

static dsnd::Engine* dsEng = nullptr;
static bool dsSilent = true;

static void ds_take_pending() {
	if (!dsPending.load(std::memory_order_relaxed)) return;
	dsnd::Engine* e = dsPending.exchange(nullptr);
	if (!e) return;
	delete dsEng;
	dsEng = e;
	dsSilent = true;
}

static void ds_event(long long arg) {
	ds_take_pending();
	if (!dsEng) return;
	int kind = (int)(arg >> 40), drv = (int)((arg >> 32) & 0xff), val = (int)(unsigned)arg;
	switch (kind) {
		case DS_STEP: dsEng->step(drv, (val > 0) ? 1 : -1, abs(val)); break;
		case DS_MOTOR: dsEng->motor(val); break;
		case DS_DISK: dsEng->disk(drv, val != 0); break;
		case DS_DOOR: dsEng->door(drv, val != 0); break;
		case DS_PLACE: dsEng->place(drv, val); break;
	}
}

// the engine set as the settings stand; false: nothing to hear
static bool ds_ready() {
	ds_take_pending();
	if (!dsEng) return false;
	if (!ds_on()) {
		if (!dsSilent) dsEng->silence();	// heard again from where the drives stand
		dsSilent = true;
		return false;
	}
	dsSilent = false;
	if (dsEng->rate() != conf.snd.rate) dsEng->set_rate(conf.snd.rate);
	dsEng->set_case(conf.snd.drive.inCase != 0);
	return true;
}

float ds_out_sample() {
	return ds_ready() ? dsEng->next() : 0.0f;
}

void ds_out_skip(long long n) {
	if (ds_ready()) dsEng->skip(n);
}
