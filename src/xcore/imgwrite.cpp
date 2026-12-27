#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "imgwrite.h"
#include "../libxpeccy/fileout.h"
#include "../libxpeccy/filetypes/filetypes.h"

iwStamp iw_stamp(const char* path) {
	iwStamp res;
#ifdef _WIN32
	WIN32_FILE_ATTRIBUTE_DATA inf;
	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &inf) || (inf.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return res;
	res.size = ((long long)inf.nFileSizeHigh << 32) | inf.nFileSizeLow;
	res.time = ((long long)inf.ftLastWriteTime.dwHighDateTime << 32) | inf.ftLastWriteTime.dwLowDateTime;
#else
	struct stat st;
	if (stat(path, &st) || !S_ISREG(st.st_mode)) return res;
	res.size = st.st_size;
#ifdef __APPLE__
	res.time = st.st_mtimespec.tv_sec * 1000000000LL + st.st_mtimespec.tv_nsec;
#else
	res.time = st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
#endif
#endif
	return res;
}

void iwClock::step(unsigned count, long long now) {
	if (on && (count == seen)) return;
	if (!on) first = now;
	on = true;
	seen = count;
	last = now;
}

int iw_tape_take(Tape* tap, int from, size_t max, std::vector<unsigned char>* out) {
	const size_t start = out->size();
	while ((from < tap->blkCount) && (out->size() - start < max)) {
		TapeBlock* blk = &tap->blkData[from];
		if (!tap_block_plain(blk)) return -1;
		const int cnt = tap_block_bytes(blk);
		out->push_back(cnt & 0xff);
		out->push_back((cnt >> 8) & 0xff);
		for (int i = 0; i < cnt; i++) out->push_back(tapGetBlockByte(blk, i));
		from++;
	}
	return from;
}

static diskReader iw_reader(int format) {
	switch (format) {
		case IW_TRD: return trd_read_from;
		case IW_UDI: return udi_read_from;
		case IW_DSK: return dsk_read_from;
		case IW_HFE: return hfe_read_from;
	}
	return nullptr;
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
		same = (iw_reader(job->format)(back, file, job->path.c_str()) == ERR_OK) && flp_same_sectors(job->disk, back, job->format != IW_TRD);
		flpDestroy(back);
	} else {
		std::vector<unsigned char> back(c->img->size() + 1);
		same = (fread(back.data(), 1, back.size(), file) == c->img->size())
			&& (c->img->empty() || !memcmp(back.data(), c->img->data(), c->img->size()));
	}
	if (!same) job->res = IW_LOSS;
	else if (iw_stamp(job->path.c_str()) != job->was) job->res = IW_OTHER;	// again: building took a while
	return job->res == IW_OK;
}

void iw_run(iwJob* job) {
	job->res = IW_OK;
	if (iw_stamp(job->path.c_str()) != job->was) {
		job->res = IW_OTHER;
	} else {
		std::vector<unsigned char> img;
		if (job->disk) {
			size_t len = 0;
			unsigned char* data = nullptr;
			switch (job->format) {
				case IW_TRD: data = trd_build(job->disk, &len); break;
				case IW_UDI: data = udi_build(job->disk, &len); break;
				case IW_DSK: data = dsk_build(job->disk, &len); break;
				case IW_HFE: data = hfe_build(job->disk, &len); break;
			}
			if (data) img.assign(data, data + len);
			else job->res = IW_LOSS;
			free(data);
		} else {
			img.swap(job->tape);
		}
		iwCheck chk = {job, &img};
		if ((job->res == IW_OK) && (fout_put_if(job->path.c_str(), img.data(), img.size(), FOUT_SYNC, iw_good, &chk) != ERR_OK)
				&& (job->res == IW_OK))
			job->res = IW_FAIL;
		if (job->res == IW_OK) job->now = iw_stamp(job->path.c_str());
	}
	if (job->disk) flpDestroy(job->disk);
	job->disk = nullptr;
}
