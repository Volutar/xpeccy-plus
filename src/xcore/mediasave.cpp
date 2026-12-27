#include <QFileInfo>

#include <atomic>
#include <mutex>
#include <vector>

#include "xcore.h"
#include "mediasave.h"
#include "imgwrite.h"
#include "arcpath.h"
#include "pacing.h"
#include "szxmount.h"
#include "xthread.h"
#include "../filer.h"
#include "../ethread.h"
#include "../libxpeccy/fileout.h"
#include "../libxpeccy/xstate.h"

#define MS_RETRY_MS	30000	// after a write the host did not take, or a refusal
#define MS_STILL_MS	100	// the machine ran on and wrote nothing: no sector is half written
#define MS_TAPE_PART	0x4000	// a tape's bytes taken in one hold of the machine

struct msSlot {
	unsigned gen = 0;		// the medium all of this is about
	unsigned saved = 0;		// its count when its file last had it all
	unsigned tried = 0;		// ...and when a save last failed
	bool failed = false;
	bool lossy = false;		// ...because the format cannot hold it: no use until it changes
	bool other = false;		// the file is another program's now
	bool packed = false;		// in an archive
	bool told = false;
	long long retryAt = 0;
	unsigned still = 0;
	long long stillAt = 0;
	iwClock clk;
};

static msSlot ms_slots[5];

static iwJob ms_job;
static int ms_jobSlot = -1;
static unsigned ms_jobGen = 0;
static unsigned ms_jobCount = 0;
static bool ms_jobQuiet = false;	// nothing was being written as the copy was taken
static long long ms_jobHeld = 0;	// ns the machine was held for it, at most at once
static long long ms_jobNs = 0;		// ...and the write took
static xStdThread ms_writer;
static std::atomic<bool> ms_writing(false);
static QStringList ms_say;		// for the next tick to give

static long long ms_now() {
	return paceClockNs() / 1000000;
}

static void ms_run() {
	const long long from = paceClockNs();
	iw_run(&ms_job);
	ms_jobNs = paceClockNs() - from;
}

static void ms_held_for(long long from) {
	ms_jobHeld = qMax(ms_jobHeld, paceClockNs() - from);
}

static unsigned ms_count(Computer* comp, int slot) {
	return (slot == 4) ? comp->tape->edits : comp->dif->flp[slot]->writes;
}

static bool ms_changed(Computer* comp, int slot) {
	return (slot == 4) ? comp->tape->changed : comp->dif->flp[slot]->changed;
}

static xFileStamp* ms_file(Computer* comp, int slot) {
	return (slot == 4) ? &comp->tape->file : &comp->dif->flp[slot]->file;
}

static QString ms_name(int slot) {
	return (slot == 4) ? QString("tape") : QString("disk %0").arg(QChar('A' + slot));
}

static int ms_format(Computer* comp, const QString& path) {
	const xFileTypeInfo* inf = file_find_hw_ext(comp->hw->id, path);
	switch (inf ? inf->id : FL_NONE) {
		case FL_TRD: return IW_TRD;
		case FL_UDI: return IW_UDI;
		case FL_DSK: return IW_DSK;
		case FL_HFE: return IW_HFE;
		case FL_TAP: return IW_TAP;
	}
	return IW_NONE;		// an SCL is a pack of files, without what is outside them
}

// what keeps the slot's medium from its file, "" for nothing. quiet: not to be said. No file is
// asked about: on a share that went off that takes a while, and iw_run() does it on its thread
static QString ms_why(Computer* comp, int slot, bool* quiet) {
	*quiet = media_session(comp, slot);
	if (*quiet) return "it is the host's";
	const char* raw = media_path(comp, slot);
	if (!raw || !*raw) return "it has no file yet";
	const QString path = QString::fromLocal8Bit(raw);
	if (media_not_ours(comp, slot) || media_foreign(comp, slot)) return "it is from a snapshot";
	if (media_held(comp, slot)) return "it is from a quick save";
	if (ms_slots[slot].packed) return "it is in an archive";
	const int fmt = ms_format(comp, path);
	if ((fmt == IW_NONE) || ((fmt == IW_TAP) != (slot == 4))) {
		const QString ext = QFileInfo(path).suffix().toUpper();
		return (ext == "SCL") ? QString("an SCL keeps only part of a disk") : QString("Xpeccy+ can't write %0 files").arg(ext);
	}
	if (!ms_file(comp, slot)->ok) return "its file was not read whole";
	if (ms_slots[slot].other) return "its file was changed by another program";
	return QString();
}

static void ms_tell(int slot, const QString& why) {
	msSlot& s = ms_slots[slot];
	if (s.told) return;
	s.told = true;
	ms_say << QString(" %0 not saved automatically: %1 ").arg(ms_name(slot), why);	// the Console has it from there
}

// a medium put in, or saved by hand, since: its file is as it is now
static void ms_look(Computer* comp, int slot) {
	msSlot& s = ms_slots[slot];
	const unsigned gen = media_gen(comp, slot);
	if (s.gen == gen) return;
	s = msSlot();
	s.gen = gen;
	s.saved = ms_count(comp, slot);
	const char* path = media_path(comp, slot);
	s.packed = path && *path && !media_not_ours(comp, slot) && arc_split(QString::fromLocal8Bit(path));
}

static bool ms_dirty(Computer* comp, int slot) {
	if ((slot == 4) ? (comp->tape->blkCount < 1) : !comp->dif->flp[slot]->insert) return false;
	// the count too: a state loaded puts an old `changed` back, not the disk
	return ms_changed(comp, slot) || (ms_count(comp, slot) != ms_slots[slot].saved);
}

// not now: again in a while, or a second or five after the next write
static void ms_later(int slot, unsigned count) {
	msSlot& s = ms_slots[slot];
	s.clk.clear();
	s.failed = true;
	s.lossy = false;
	s.tried = count;
	s.retryAt = ms_now() + MS_RETRY_MS;
}

// the copy; false: not now, or not a medium the format holds (told by res)
static bool ms_take(Computer* comp, int slot) {
	ms_job = iwJob();
	ms_jobHeld = ms_jobNs = 0;
	const char* path = media_path(comp, slot);
	ms_job.path = path ? path : "";
	ms_job.format = ms_format(comp, QString::fromLocal8Bit(ms_job.path.c_str()));
	ms_job.was = *ms_file(comp, slot);
	ms_jobSlot = slot;
	ms_jobGen = media_gen(comp, slot);
	if (slot < 4) {
		Floppy* disk = flp_spare();
		emu_lock();
		const long long from = paceClockNs();
		ms_jobCount = ms_count(comp, slot);
		const bool ok = disk && flp_copy_to(disk, comp->dif->flp[slot]);
		ms_held_for(from);
		emu_unlock();
		if (ok) {
			ms_job.disk = disk;
			return true;
		}
		if (disk) flpDestroy(disk);
		ms_job.res = IW_FAIL;
		return false;
	}
	ms_jobCount = comp->tape->edits;
	for (int blk = 0; blk >= 0;) {
		emu_lock();
		const long long from = paceClockNs();
		const bool same = (comp->tape->edits == ms_jobCount) && (comp->tape->gen == ms_jobGen);
		const bool end = same && (blk >= comp->tape->blkCount);
		if (same && !end) blk = iw_tape_take(comp->tape, blk, MS_TAPE_PART, &ms_job.tape);
		ms_held_for(from);
		emu_unlock();
		if (end) return true;
		if (!same) {			// recorded on meanwhile: again at the next tick
			ms_jobSlot = -1;
			return false;
		}
	}
	ms_job.res = IW_LOSS;
	return false;
}

// what the write came to
static void ms_done(Computer* comp) {
	const int slot = ms_jobSlot;
	if (slot < 0) return;
	ms_jobSlot = -1;
	msSlot& s = ms_slots[slot];
	s.clk.clear();		// written on meanwhile: a second or five from now
	if ((s.gen != ms_jobGen) || (media_gen(comp, slot) != ms_jobGen)) return;	// that one is out
	if (ms_job.res == IW_OK) {
		xlog(XLG_FILE, XLL_DEBUG, "%s saved automatically: the machine held %i us, written in %i us",
			ms_name(slot).toLocal8Bit().constData(), (int)(ms_jobHeld / 1000), (int)(ms_jobNs / 1000));
		*ms_file(comp, slot) = ms_job.now;
		s.saved = ms_jobCount;
		s.failed = s.lossy = s.told = false;
		emu_lock();
		if (ms_count(comp, slot) == ms_jobCount) {
			if (slot == 4) {
				comp->tape->changed = 0;
				tape_number_each(comp->tape);		// the file's blocks now
			} else {
				comp->dif->flp[slot]->changed = 0;
			}
		}
		emu_unlock();
		return;
	}
	ms_later(slot, ms_jobCount);
	s.lossy = (ms_job.res == IW_LOSS);
	s.other = (ms_job.res == IW_OTHER);
	bool quiet;
	switch (ms_job.res) {
		case IW_OTHER: ms_tell(slot, ms_why(comp, slot, &quiet)); break;
		case IW_GONE: ms_tell(slot, "its file is gone"); break;
		case IW_RDONLY: ms_tell(slot, "its file is read-only"); break;
		case IW_OVER: ms_tell(slot, "its file can't be replaced safely"); break;
		case IW_LOSS:
			// half way through a format it may be none that TRD holds, and be one at the end
			if (ms_jobQuiet) ms_tell(slot, (slot == 4) ? QString("TAP cannot hold a block of it")
				: QString("%0 cannot hold all of it").arg(QString(iw_format(ms_job.format)->ext).toUpper()));
			break;
		default: ms_tell(slot, "can't write the file"); break;
	}
}

void mediasave_wait(Computer* comp) {
	if (ms_writer.joinable()) ms_writer.join();
	ms_done(comp);
}

// no sector is half written: the machine has run on and written nothing, or the controller
// waits for a command
static bool ms_settled(Computer* comp, int slot, long long now) {
	if ((slot == 4) || (now - ms_slots[slot].stillAt >= MS_STILL_MS)) return true;
	emu_lock();
	const bool idle = xstate_safe_tape_aside(comp);
	emu_unlock();
	return idle;
}

bool mediasave_now(Computer* comp, int slot) {
	mediasave_wait(comp);
	if (!conf.mediaSave) return false;
	ms_look(comp, slot);
	if (!ms_dirty(comp, slot)) return true;
	bool quiet;
	if (!ms_why(comp, slot, &quiet).isEmpty()) return false;
	ms_jobQuiet = true;
	if (ms_take(comp, slot)) ms_run();
	ms_done(comp);
	return !ms_dirty(comp, slot);
}

// --- HDD and SD card images: their sectors are the system's at once, but not on the disk yet

struct msFile {
	FILE* file = nullptr;
	unsigned puts = 0;
	long long hnd = -1;
	iwClock clk;
};

static msFile ms_files[5];		// the IDE disks, the slot's card, the divMMC's two
static std::vector<long long> ms_flush;	// for the next run of the thread
static std::mutex ms_filesLock;		// both of these: any thread may close an image
static xStdThread ms_flusher;
static std::atomic<bool> ms_flushing(false);

static void ms_files_now(Computer* comp, FILE** file, unsigned* puts) {
	ATADev* ata[2] = {comp->ide->master, comp->ide->slave};
	SDCard* sdc[3] = {comp->sdc, comp->div->card[0], comp->div->card[1]};
	for (int i = 0; i < 2; i++) {
		file[i] = ata[i]->file;
		puts[i] = ata[i]->puts;
	}
	for (int i = 0; i < 3; i++) {
		file[i + 2] = sdc[i] ? sdc[i]->file : nullptr;
		puts[i + 2] = sdc[i] ? sdc[i]->puts : 0;
	}
}

static void ms_flush_all(std::vector<long long> list) {
	for (long long h : list) {
		const long long from = paceClockNs();
		if (x_flush_end(h)) xlog(XLG_DISK, XLL_DEBUG, "an HDD or SD card image flushed in %i us", (int)((paceClockNs() - from) / 1000));
		else xlog(XLG_DISK, XLL_WARN, "an HDD or SD card image is not flushed to the disk");
	}
	ms_flushing = false;
}

// An image is about to be closed: what the last tick has not seen goes too, and a new one the
// library opens at the same address is not taken for it
static void ms_closing(FILE* file, unsigned puts) {
	std::lock_guard<std::mutex> lock(ms_filesLock);
	msFile gone;
	for (msFile& f : ms_files) {
		if (f.file != file) continue;
		gone = f;
		f = msFile();
	}
	if ((gone.hnd < 0) && conf.mediaSave && (puts != gone.puts)) gone.hnd = x_flush_take(file);
	if (gone.hnd >= 0) ms_flush.push_back(gone.hnd);
}

static void ms_flush_tick(Computer* comp, long long now, bool all) {
	std::lock_guard<std::mutex> lock(ms_filesLock);
	x_image_closing = ms_closing;
	FILE* file[5];
	unsigned puts[5];
	ms_files_now(comp, file, puts);
	for (int i = 0; i < 5; i++) {
		msFile& f = ms_files[i];
		if (file[i] != f.file) {
			f = msFile();
			f.file = file[i];
		}
		if (file[i] && conf.mediaSave && (puts[i] != f.puts)) {
			if (f.hnd < 0) f.hnd = x_flush_take(file[i]);
			f.clk.step(puts[i], now);
		}
		if ((f.hnd >= 0) && (all || f.clk.due(now))) {
			ms_flush.push_back(f.hnd);
			f.hnd = -1;
			f.clk.clear();
		}
		f.puts = puts[i];
	}
	if (ms_flush.empty() || ms_flushing) return;
	if (ms_flusher.joinable()) ms_flusher.join();
	ms_flushing = true;
	ms_flusher = xStdThread(ms_flush_all, ms_flush);
	ms_flush.clear();
}

void mediasave_finish(Computer* comp) {
	mediasave_wait(comp);
	if (ms_flusher.joinable()) ms_flusher.join();
	ms_flush_tick(comp, ms_now(), true);
	if (ms_flusher.joinable()) ms_flusher.join();
}

QStringList mediasave_tick(Computer* comp, bool running) {
	const long long now = ms_now();
	ms_flush_tick(comp, now, false);
	if ((ms_jobSlot >= 0) && !ms_writing) mediasave_wait(comp);
	for (int slot = 0; slot < 5; slot++) {
		ms_look(comp, slot);
		msSlot& s = ms_slots[slot];
		if (!conf.mediaSave || !ms_dirty(comp, slot)) {
			s.clk.clear();
			continue;
		}
		const unsigned cnt = ms_count(comp, slot);
		s.clk.step(cnt, now);
		if (!running || (cnt != s.still)) {
			s.still = cnt;
			s.stillAt = now;
		}
		if ((ms_jobSlot >= 0) || !s.clk.due(now)) continue;
		if (s.failed && (cnt == s.tried) && (s.lossy || (now < s.retryAt))) continue;
		bool quiet;
		const QString why = ms_why(comp, slot, &quiet);
		if (!why.isEmpty()) {
			if (!quiet) ms_tell(slot, why);
			ms_later(slot, cnt);
			continue;
		}
		if (!ms_settled(comp, slot, now)) continue;
		ms_jobQuiet = s.clk.quiet(now);
		if (!ms_take(comp, slot)) {
			ms_done(comp);
			continue;
		}
		ms_writing = true;
		ms_writer = xStdThread([]() {
			ms_run();
			ms_writing = false;
		});
	}
	QStringList say;
	say.swap(ms_say);
	return say;
}
