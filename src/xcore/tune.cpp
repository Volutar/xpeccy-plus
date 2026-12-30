// A tune over the held machine (tune.h)

#include "tune.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#include <SDL.h>
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

#include "log.h"

#define TUNE_RING	0x10000		// frames, a power of 2: over a second
#define TUNE_FIRST	0x4000		// ...there before it starts
#define TUNE_FADE_MS	250
#define TUNE_NAP_MS	10
#define TUNE_NO_OUTPUT	100		// naps till a fade that nobody plays is over
#define TUNE_HOLES	200		// damaged places, more is no tune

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
	on = false;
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
	static size_t read(void* to, size_t size, size_t count, void* user) {
		tuneFile* f = static_cast<tuneFile*>(user);
		if (!size) return 0;
		const size_t len = std::min(size * count, f->data->size() - f->at);
		std::memcpy(to, f->data->data() + f->at, len);
		f->at += len;
		return len / size;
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
	tuneFile file = {&data, 0};
	const ov_callbacks calls = {&tuneFile::read, nullptr, nullptr, nullptr};	// a stream: nothing seeks in it
	OggVorbis_File ogg;
	bool heard = false;
	if (ov_open_callbacks(&file, &ogg, nullptr, 0, calls) == 0) {
		SDL_AudioStream* fit = nullptr;
		short in[4096], pcm[4096];
		int part = -1, was = -1, holes = 0;
		// what the stream has made of it so far, into the ring
		auto pass = [&]() {
			int got;
			while ((got = SDL_AudioStreamGet(fit, pcm, sizeof(pcm))) > 0) {
				heard = true;
				if (!put(pcm, got / 4)) return false;
			}
			return true;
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
				if (fit) {
					SDL_AudioStreamFlush(fit);
					if (!pass()) break;
					SDL_FreeAudioStream(fit);
					fit = nullptr;
				}
				const vorbis_info* about = ov_info(&ogg, -1);
				if (!about || (about->channels < 1) || (about->channels > 2) || (about->rate < 8000) || (about->rate > 192000)) break;
				fit = SDL_NewAudioStream(AUDIO_S16SYS, (Uint8)about->channels, (int)about->rate, AUDIO_S16SYS, 2, rate);
				if (!fit) break;
			}
			if ((SDL_AudioStreamPut(fit, in, (int)got) < 0) || !pass()) break;
		}
		if (fit) {
			SDL_AudioStreamFlush(fit);
			if (!quit) pass();
			SDL_FreeAudioStream(fit);
		}
		ov_clear(&ogg);
	}
	left = 0;
	if (!heard) {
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
