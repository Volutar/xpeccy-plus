// The floppy drives' sound in the app: the drives read on the emulation thread, the engine
// (drivesound.cpp) run on the sound thread, the pack loaded on the GUI thread.
//
// Nothing of the machine is touched: at every output sample the emulation thread looks at
// each drive (its track, its motor as heard, the disk in it) and hands what changed to the
// sound thread with snd_q_call(), which lands it at its place among the sub-samples. The
// sound is mixed after the machine's (snd_sub), so the scope, rewind's history and the
// bench's hashes never have it; what is heard, the wav and the video do.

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
static std::atomic<dsnd::Engine*> dsPending(nullptr);	// ...waiting for the sound thread
static std::atomic<int> dsBench(0);
static std::atomic<int> dsWantRetake(1);

static bool ds_on() {
	return conf.snd.drive.on && !dsBench.load(std::memory_order_relaxed);
}

void ds_apply() {
	if (!conf.snd.drive.on || dsBench.load() || (conf.snd.drive.pack == dsLoaded)) return;
	// a name is one built in; anything with a separator, a folder of the user's
	QString name = QString::fromStdString(conf.snd.drive.pack);
	QString dir = (name.contains('/') || name.contains('\\')) ? QDir::fromNativeSeparators(name)
		: QString(":/res/drives/") + name;
	dsnd::FileReader rd = [dir](const std::string& file, std::vector<unsigned char>& data) {
		QFile f(dir + "/" + QString::fromStdString(file));
		if (!f.open(QIODevice::ReadOnly)) return false;
		QByteArray b = f.readAll();
		data.assign(b.begin(), b.end());
		return true;
	};
	std::string err;
	dsnd::Engine* e = dsnd::Engine::load(rd, err);
	dsLoaded = conf.snd.drive.pack;		// a pack that will not load is not tried again and again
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

enum {DS_STEP, DS_MOTOR, DS_DISK, DS_PLACE};

static struct {
	Computer* comp;		// the machine the drives below are of; NULL: take them anew
	struct {
		int trk;
		int motor;
		int insert;
		unsigned gen;
	} d[DSND_DRIVES];
} dp = {NULL, {}};

static void ds_event(long long arg);

static void ds_send(int kind, int drv, int val) {
	snd_q_call(ds_event, ((long long)kind << 40) | ((long long)drv << 32) | (unsigned)val);
}

void ds_retake() {
	dp.comp = NULL;
}

// The motor as it is heard: a drive with a disk while its motor is on; an empty one only
// while a command runs on it. The WD1793's core keeps an empty drive's motor on for good -
// no disk, no index pulses to count down its 15 revolutions - and the +3's one motor line
// would have its empty drive B double drive A's motor all the time
static int ds_motor_heard(DiskIF* dif, Floppy* f) {
	if (!f->motor) return 0;
	FDC* fdc = dif->fdc;
	bool sel = (fdc->flp == f);
	if (dif->type == DIF_P3DOS)			// one motor line for all; the uPD765 busy while not idle
		return f->insert || (sel && !fdc->idle);
	// the WD1793 counts its 15 revolutions down on the selected drive alone: one left
	// for another keeps its motor flag, and the drive select stops it
	if (!sel) return 0;
	return f->insert || (fdc->plan != NULL);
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
	for (int i = 0; i < DSND_DRIVES; i++) {
		Floppy* f = dif->flp[i];
		bool there = (dif->type != DIF_NONE) && f && f->fitted;
		int trk = f ? f->trk : 0;
		int motor = there ? ds_motor_heard(dif, f) : 0;
		int insert = there ? f->insert : 0;
		unsigned gen = f ? f->gen : 0;
		auto& was = dp.d[i];
		if (anew) {
			ds_send(DS_PLACE, i, trk);
			ds_send(DS_MOTOR, i, motor);
		} else {
			if (there && (trk != was.trk)) ds_send(DS_STEP, i, trk - was.trk);
			if (motor != was.motor) ds_send(DS_MOTOR, i, motor);
			// another disk: gen is new and the door open (a save or a rename only renames)
			bool swap = insert && (gen != was.gen) && !f->door;
			if (there && ((insert != was.insert) || swap)) {
				if (was.insert) ds_send(DS_DISK, i, 0);		// the door opened, the disk out
				if (insert) ds_send(DS_DISK, i, 1);		// a disk in, the door shut
			}
		}
		was.trk = trk;
		was.motor = motor;
		was.insert = insert;
		was.gen = gen;
	}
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
		case DS_MOTOR: dsEng->motor(drv, val != 0); break;
		case DS_DISK: dsEng->disk(drv, val != 0); break;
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

int ds_out_sample() {
	if (!ds_ready()) return 0;
	return (int)(dsEng->next() * conf.snd.drive.vol / 100);
}

void ds_out_skip(long long n) {
	if (ds_ready()) dsEng->skip(n);
}
