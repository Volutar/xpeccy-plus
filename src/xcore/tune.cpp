// A tune over the held machine (tune.h)

#include "tune.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

#include "log.h"

#define TUNE_RING	0x10000		// frames, a power of 2: over a second
#define TUNE_FIRST	0x4000		// ...there before it starts
#define TUNE_FADE_MS	250
#define TUNE_NAP_MS	10
#define TUNE_NO_OUTPUT	100		// naps till a fade that nobody plays is over
#define TUNE_HOLES	200		// damaged places, more is no tune
#define TUNE_TAPS	64		// of the resampler, at the lower rate of the two
#define TUNE_TABLE	(1 << 18)	// numbers in its table; 11025 to 192000 takes 164,000

// One tune at a time. The worker writes at head, the callback reads at tail
enum {
	TS_OFF = 0,	// the callback leaves all alone
	TS_FILL,	// ...still, the worker fills the ring
	TS_ON,
	TS_FADE,	// asked to end: the callback goes to TS_OFF once it is silent
};
static short ring[TUNE_RING * 2];
static std::atomic<unsigned> head{0}, tail{0};
static std::atomic<int> state{TS_OFF};
// the callback's; as here in TS_OFF and TS_FILL
static float gain = 0;		// the tune's: at once all of it, faded at the end
static float held = 1;		// the machine's

void tune_mix(short* out, int frames, int rate, int vol) {
	const int now = state.load(std::memory_order_acquire);
	if ((now == TS_OFF) || (now == TS_FILL)) return;
	const float step = 1000.0f / (TUNE_FADE_MS * std::max(rate, 1000));
	unsigned from = tail.load(std::memory_order_relaxed);
	const unsigned to = head.load(std::memory_order_acquire);
	auto mix = [vol](short was, short tune) {
		const float res = was * held + tune * gain * vol / 100;
		return (short)std::min(std::max(res, -32768.0f), 32767.0f);
	};
	for (int i = 0; i < frames; i++) {
		if (now == TS_ON) {
			gain = 1;
			held = std::max(held - step, 0.0f);
		} else {
			gain = std::max(gain - step, 0.0f);
			held = std::min(held + step, 1.0f);
		}
		const short* smp = &ring[(from & (TUNE_RING - 1)) * 2];
		static const short none[2] = {0, 0};
		if (from == to) smp = none;
		else from++;
		out[i * 2] = mix(out[i * 2], smp[0]);
		out[i * 2 + 1] = mix(out[i * 2 + 1], smp[1]);
	}
	tail.store(from, std::memory_order_release);
	if ((now == TS_FADE) && (gain <= 0) && (held >= 1)) state.store(TS_OFF, std::memory_order_release);
}

static void tune_fade() {
	int was = TS_ON;
	if (!state.compare_exchange_strong(was, TS_FADE) && (was == TS_FILL)) state = TS_OFF;
}

xTune::~xTune() {
	end();
}

void xTune::end() {
	quit = true;
	if (worker.joinable()) worker.join();
	tune_fade();
}

void xTune::stop() {
	end();
	on = bad = false;
	std::string().swap(data);
}

void xTune::play(std::string&& ogg, int rate) {
	end();
	data = std::move(ogg);
	left = data.size();
	quit = bad = false;
	on = true;
	worker = xStdThread(&xTune::run, this, rate);
}

bool xTune::wait() {
	std::this_thread::sleep_for(std::chrono::milliseconds(TUNE_NAP_MS));
	return !quit;
}

// false: told to quit
bool xTune::put(const short* pcm, int frames) {
	while (frames > 0) {
		const unsigned at = head.load(std::memory_order_relaxed);
		const unsigned used = at - tail.load(std::memory_order_acquire);
		if ((state == TS_FILL) && (used >= TUNE_FIRST)) state = TS_ON;
		const int room = int(TUNE_RING - used);
		const int part = std::min({frames, room, int(TUNE_RING - (at & (TUNE_RING - 1)))});
		if (part <= 0) {
			if (!wait()) return false;
			continue;
		}
		std::memcpy(&ring[(at & (TUNE_RING - 1)) * 2], pcm, size_t(part) * 4);
		head.store(at + part, std::memory_order_release);
		pcm += part * 2;
		frames -= part;
	}
	return !quit;
}

namespace {

struct tuneFile {
	const std::string* data;
	size_t at;
	const std::atomic<bool>* quit;		// the end for libvorbisfile, which may read on and on
	static size_t read(void* to, size_t size, size_t count, void* user) {
		tuneFile* f = static_cast<tuneFile*>(user);
		if (!size || *f->quit) return 0;
		const size_t len = std::min(size * count, f->data->size() - f->at);
		std::memcpy(to, f->data->data() + f->at, len);
		f->at += len;
		return len / size;
	}
};

// A stream's sound at the output's rate, in stereo. SDL2's own (SDL_AudioStream) loses a part of a
// frame at the end of each piece it is given, heard as a buzz; here the place runs on over them
class tuneFit {
	public:
		tuneFit(int from, int to, int chans) : wide(chans > 1 ? 2 : 1) {
			int div = from;
			for (int rest = to; rest;) {
				const int was = div % rest;
				div = rest;
				rest = was;
			}
			step = from / div;
			phases = to / div;
			if (step == phases) return;
			const double low = std::min(1.0, double(to) / from);
			taps = int(std::ceil(TUNE_TAPS / low / 2)) * 2;
			good = phases <= TUNE_TABLE / taps;
			if (!good) return;
			tab.resize(size_t(phases) * taps);
			const double pi = 3.14159265358979323846, cut = low * 0.93, beta = 8, top = bessel(beta);
			for (int p = 0; p < phases; p++) {
				float* row = &tab[size_t(p) * taps];
				double sum = 0;
				for (int t = 0; t < taps; t++) {
					const double x = t - (taps / 2 - 1) - double(p) / phases;
					const double in = 2 * x / taps;
					const double win = (std::fabs(in) < 1) ? bessel(beta * std::sqrt(1 - in * in)) / top : 0;
					const double val = win * ((x == 0) ? cut : std::sin(pi * cut * x) / (pi * x));
					row[t] = float(val);
					sum += val;
				}
				for (int t = 0; t < taps; t++) row[t] = float(row[t] / sum);
			}
			past.assign(size_t(taps / 2 - 1) * 2, 0);	// the first frame out is the first one in
		}
		bool fits() const {return good;}	// else these rates have too large a table
		// what the piece makes; in: null for the silence that brings out the last of it
		const std::vector<short>& put(const short* in, int frames) {
			out.clear();
			if (!in) frames = taps / 2;
			for (int i = 0; i < frames; i++) {
				past.push_back(in ? in[i * wide] : 0);
				past.push_back(in ? in[i * wide + wide - 1] : 0);
			}
			if (!taps) {
				out.swap(past);
				past.clear();
				return out;
			}
			const int have = int(past.size() / 2);
			for (; at + taps <= have; at += (phase + step) / phases, phase = (phase + step) % phases) {
				const float* row = &tab[size_t(phase) * taps];
				const short* src = &past[size_t(at) * 2];
				float l = 0, r = 0;
				for (int t = 0; t < taps; t++) {
					l += row[t] * src[t * 2];
					r += row[t] * src[t * 2 + 1];
				}
				out.push_back(clip(l));
				out.push_back(clip(r));
			}
			const int done = std::min(at, have);
			past.erase(past.begin(), past.begin() + done * 2);
			at -= done;
			return out;
		}
	private:
		int wide;
		int step, phases;		// from / to, in lowest terms
		int taps = 0;			// 0: the same rate
		bool good = true;
		int at = 0, phase = 0;		// the next frame out: a frame of past, and a part of one
		std::vector<float> tab;
		std::vector<short> past, out;
		static short clip(float val) {
			return (short)std::lround(std::min(std::max(val, -32768.0f), 32767.0f));
		}
		static double bessel(double x) {
			double sum = 1, term = 1;
			for (int i = 1; term > sum * 1e-9; i++) {
				term *= (x / 2 / i) * (x / 2 / i);
				sum += term;
			}
			return sum;
		}
};

}	// namespace

void xTune::run(int rate) {
	// the one before is still fading; no callback at all: no output
	for (int i = 0; (state != TS_OFF) && (i < TUNE_NO_OUTPUT); i++)
		if (!wait()) return;
	head = 0;
	tail = 0;
	state = TS_FILL;
	tuneFile file = {&data, 0, &quit};
	const ov_callbacks calls = {&tuneFile::read, nullptr, nullptr, nullptr};	// a stream: nothing seeks in it
	OggVorbis_File ogg;
	bool heard = false;
	if (ov_open_callbacks(&file, &ogg, nullptr, 0, calls) == 0) {
		std::unique_ptr<tuneFit> fit;
		short in[4096];
		int part = -1, was = -1, holes = 0, chans = 0;
		auto pass = [&](const short* pcm, int frames) {
			const std::vector<short>& got = fit->put(pcm, frames);
			if (!got.empty()) heard = true;
			return put(got.data(), int(got.size() / 2));
		};
		while (!quit) {
			const long got = ov_read(&ogg, (char*)in, sizeof(in), 0, 2, 1, &part);
			left = data.size() - file.at;
			if (got == 0) break;
			if (got < 0) {
				if ((got != OV_HOLE) || (++holes > TUNE_HOLES)) break;
				continue;
			}
			if (part != was) {		// the first one, or another joined to it
				was = part;
				if (fit && !pass(nullptr, 0)) break;
				const vorbis_info* about = ov_info(&ogg, -1);
				if (!about || (about->channels < 1) || (about->channels > 2) || (about->rate < 8000) || (about->rate > 96000)) break;
				chans = about->channels;
				fit.reset(new tuneFit(int(about->rate), rate, chans));
				if (!fit->fits()) {
					fit.reset();
					break;
				}
			}
			if (!pass(in, int(got / 2 / chans))) break;
		}
		if (fit && !quit) pass(nullptr, 0);
		ov_clear(&ogg);
	}
	left = 0;
	if (!heard && !quit) {
		xlog(XLG_SOUND, XLL_WARN, "the tune cannot be played: %i bytes", (int)data.size());
		bad = true;
	}
	int filled = TS_FILL;
	if (heard) state.compare_exchange_strong(filled, TS_ON);	// a short one
	while (!quit && heard && (head != tail)) wait();
	if (quit) return;
	tune_fade();
	on = false;
}
