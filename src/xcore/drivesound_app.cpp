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

// --- what a drive is heard as

static const char* const dsKindName[DS_KINDS] = {"5.25", "3.5"};

static std::string ds_kind_word(const xDriveSnd& d) {
	return std::string(dsKindName[d.kind]) + (d.inCase ? "-case" : "");
}

// a word that is none of the four: the drive as the one before it
void ds_kinds_read(const std::string& text, xDriveSnd* drv) {
	xDriveSnd cur = {DS_KIND_525, 1};
	int n = 0;
	std::string w;
	for (size_t i = 0; i <= text.size(); i++) {
		char c = (i < text.size()) ? text[i] : ' ';
		if ((c != ' ') && (c != '\t')) {
			w += c;
			continue;
		}
		if (w.empty()) continue;
		bool inCase = (w.size() > 5) && (w.compare(w.size() - 5, 5, "-case") == 0);
		std::string k = inCase ? w.substr(0, w.size() - 5) : w;
		for (int j = 0; j < DS_KINDS; j++) {
			if (k == dsKindName[j]) {
				cur.kind = j;
				cur.inCase = inCase;
			}
		}
		if (n < 4) drv[n++] = cur;
		w.clear();
	}
	for (; n < 4; n++) drv[n] = cur;
}

std::string ds_kinds_text(const xDriveSnd* drv) {
	int n = 4;
	while ((n > 1) && (drv[n - 1].kind == drv[n - 2].kind) && (drv[n - 1].inCase == drv[n - 2].inCase)) n--;
	std::string res;
	for (int i = 0; i < n; i++) res += (i ? " " : "") + ds_kind_word(drv[i]);
	return res;
}

// --- the GUI thread's: the packs

static std::string dsLoaded;			// the packs in the engine handed over, "" for none
static QString dsStamp;				// ...and, for folders, their files as they were then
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

// a pack's folder: a name is one built in; anything with a separator, a folder of the user's
static QString ds_dir(const std::string& pack) {
	QString name = QString::fromStdString(pack);
	bool folder = name.contains('/') || name.contains('\\');
	return folder ? QDir::fromNativeSeparators(name) : QString(":/res/drives/") + name;
}

static dsnd::FileReader ds_reader(const QString& dir) {
	return [dir](const std::string& file, std::vector<unsigned char>& data) {
		QFile f(dir + "/" + QString::fromStdString(file));
		if (!f.open(QIODevice::ReadOnly)) return false;
		QByteArray b = f.readAll();
		data.assign(b.begin(), b.end());
		return true;
	};
}

// A folder of the user's is read again when its files changed (Options applied, Drive Sound
// switched on): an edited pack.conf is heard without a restart
// pack 0 the 5.25"; a 3.5" that will not load leaves its drives heard as the 5.25"
void ds_apply() {
	if (!conf.snd.drive.on || dsBench.load()) return;
	std::string names;
	QString stamp;
	for (int k = 0; k < DS_KINDS; k++) {
		const std::string& p = conf.snd.drive.pack[k];
		names += p + "\n";
		QString dir = ds_dir(p);
		if (!dir.startsWith(':')) stamp += ds_stamp(dir) + "\n";
	}
	if ((names == dsLoaded) && (stamp == dsStamp)) return;
	dsLoaded = names;		// packs that will not load are tried again once they change
	dsStamp = stamp;
	std::string err;
	dsnd::Engine* e = dsnd::Engine::load(ds_reader(ds_dir(conf.snd.drive.pack[DS_KIND_525])), err);
	if (!e) {
		xlog(XLG_SOUND, XLL_WARN, "drive sound %s: %s", conf.snd.drive.pack[DS_KIND_525].c_str(), err.c_str());
		return;
	}
	if (!e->add(ds_reader(ds_dir(conf.snd.drive.pack[DS_KIND_35])), err))
		xlog(XLG_SOUND, XLL_WARN, "drive sound %s: %s", conf.snd.drive.pack[DS_KIND_35].c_str(), err.c_str());
	e->seed((unsigned)QDateTime::currentMSecsSinceEpoch());
	for (int i = 0; i < e->packs(); i++)
		xlog(XLG_SOUND, XLL_INFO, "drive sound: %s by %s", e->pack(i).name.c_str(), e->pack(i).author.c_str());
	delete dsPending.exchange(e);		// one the sound thread has not taken yet goes
	dsWantRetake.store(1);			// the new engine knows nothing of the drives
}

void ds_bench_hold() {
	dsBench.store(1);
}

// --- the emulation thread's: what the drives do

enum {DS_STEP, DS_MOTOR, DS_DISK, DS_DOOR, DS_PLACE, DS_KIND, DS_FRESH};

static struct {
	Computer* comp;		// the machine the drives below are of; NULL: take them anew
	unsigned motors;	// the drives the motor line turns, bit n drive n
	struct {
		int trk;
		int insert;
		int open;	// the door, opened by hand on the disk in
		unsigned gen;
		int kind;	// heard as: pack * 2 + in a case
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
	unsigned motors = 0;
	for (int i = 0; i < dsnd::DSND_DRIVES; i++) {
		Floppy* f = dif->flp[i];
		bool there = (dif->type != DIF_NONE) && f && f->fitted;
		int trk = f ? f->trk : 0;
		int insert = there ? f->insert : 0;
		int open = there ? flp_door_open(f) : 0;
		// the line turns every drive fitted, with a disk or not: one motor heard a group, louder for each
		if (there && f->motor) motors |= 1u << i;
		unsigned gen = f ? f->gen : 0;
		int kind = ds_code(conf.snd.drive.drv[i]);
		auto& was = dp.d[i];
		// before the drive is placed; another pack drops the steps it played: placed anew
		bool packMoved = !anew && (ds_of_code(kind).kind != ds_of_code(was.kind).kind);
		if (anew || (kind != was.kind)) ds_send(DS_KIND, i, kind);
		if (packMoved) ds_send(DS_PLACE, i, trk);
		was.kind = kind;
		if (anew) {
			ds_send(DS_PLACE, i, trk);
			// another disk than the one last seen (a snapshot, another machine): its own loop
			if (insert && (gen != was.gen)) ds_send(DS_FRESH, i, 0);
		} else {
			if (there && !packMoved && (trk != was.trk)) ds_send(DS_STEP, i, trk - was.trk);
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
		case DS_MOTOR: dsEng->motors((unsigned)val); break;
		case DS_DISK: dsEng->disk(drv, val != 0); break;
		case DS_DOOR: dsEng->door(drv, val != 0); break;
		case DS_PLACE: dsEng->place(drv, val); break;
		case DS_KIND: {
			const xDriveSnd k = ds_of_code(val);
			dsEng->set_drive(drv, k.kind, k.inCase != 0);
			break;
		}
		case DS_FRESH: dsEng->fresh(drv); break;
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
	return true;
}

float ds_out_sample() {
	return ds_ready() ? dsEng->next() : 0.0f;
}

void ds_out_skip(long long n) {
	if (ds_ready()) dsEng->skip(n);
}
