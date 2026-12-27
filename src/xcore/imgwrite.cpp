#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define access _access
#define W_OK 2
#else
#include <unistd.h>
#endif

#include "imgwrite.h"

void iwClock::step(unsigned count, long long now) {
	if (on && (count == seen)) return;
	if (!on) first = now;
	on = true;
	seen = count;
	last = now;
}

void iwClock::failed(unsigned count, int res, bool over, long long now) {
	on = false;
	bad = true;
	tried = count;
	// half way through a format it may be none that the file holds, and be one at the end
	again = (res != IW_LOSS) ? now + IW_AGAIN_MS : over ? LLONG_MAX : now;
}

int iw_tape_take(Tape* tap, int from, size_t max, std::vector<unsigned char>* out) {
	const size_t start = out->size();
	while ((from < tap->blkCount) && (out->size() - start < max)) {
		TapeBlock* blk = &tap->blkData[from];
		if (!tap_block_plain(blk)) return -1;
		const size_t at = out->size();
		out->resize(at + 2 + tap_block_bytes(blk));
		out->resize(at + tap_block_image(blk, out->data() + at));
		from++;
	}
	return from;
}

const iwFormat* iw_format(int id) {
	static const iwFormat tab[] = {
		{IW_TRD, "trd", trd_read_from, trd_build},
		{IW_UDI, "udi", udi_read_from, udi_build},
		{IW_DSK, "dsk", dsk_read_from, dsk_build},
		{IW_HFE, "hfe", hfe_read_from, hfe_build},
	};
	for (const iwFormat& f : tab)
		if (f.id == id) return &f;
	return nullptr;
}

// whether the file is still the one it was
static int iw_still(const iwJob* job) {
	const xFileStamp now = x_stamp(job->path.c_str());
	return !now.ok ? IW_GONE : x_stamp_same(now, job->was) ? IW_OK : IW_OTHER;
}

static void iw_no_irq(int, void*) {}

struct iwCheck {
	iwJob* job;
	const std::vector<unsigned char>* img;
};

// the new file as the program will read it, against what it was made from
static int iw_good(FILE* file, void* p) {
	iwCheck* c = (iwCheck*)p;
	iwJob* job = c->job;
	bool same;
	if (job->disk) {
		// a TRD has no IDs: TR-DOS writes head 0 on both sides, the reader the side's own
		Floppy* back = flpCreate(0, iw_no_irq, nullptr);
		flp_set_hd(back, job->disk->trklen > TRKLEN_DD);
		same = (iw_format(job->format)->read(back, file, job->path.c_str()) == ERR_OK) && flp_same_sectors(job->disk, back, job->format != IW_TRD);
		flpDestroy(back);
	} else {
		std::vector<unsigned char> back(c->img->size() + 1);
		same = (fread(back.data(), 1, back.size(), file) == c->img->size())
			&& (c->img->empty() || !memcmp(back.data(), c->img->data(), c->img->size()));
	}
	job->res = same ? iw_still(job) : IW_LOSS;	// again: building took a while
	return job->res == IW_OK;
}

void iw_run(iwJob* job) {
	const char* path = job->path.c_str();
	job->res = iw_still(job);
	if (job->res == IW_OK) {
		std::vector<unsigned char> img;
		if (job->disk) {
			size_t len = 0;
			unsigned char* data = iw_format(job->format)->build(job->disk, &len);
			if (data) img.assign(data, data + len);
			else job->res = IW_LOSS;
			free(data);
		} else {
			img.swap(job->tape);
		}
		iwCheck chk = {job, &img};
		if (job->res == IW_OK) {
			const int err = fout_put_if(path, img.data(), img.size(), FOUT_SYNC, iw_good, &chk);
			if (err == ERR_OK) job->now = x_stamp(path);
			else if (job->res == IW_OK) {		// else iw_good() has said
				const bool shut = access(path, W_OK) && ((errno == EACCES) || (errno == EROFS) || (errno == EPERM));
				job->res = (err == ERR_CANT_SWAP) ? IW_OVER : shut ? IW_RDONLY : IW_FAIL;
			}
		}
	}
	if (job->disk) flpDestroy(job->disk);
	job->disk = nullptr;
}
