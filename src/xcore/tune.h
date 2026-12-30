#pragma once

// A tune over the held machine: Ogg Vorbis from memory, decoded on a thread of its own and mixed
// into the output after the machine's sound (tune_mix), so that neither rewind nor a recording has
// it. While it plays the machine's level fades away, and comes back as it ends.

#include <atomic>
#include <memory>
#include <string>

#include "xthread.h"

class xTune {
	public:
		~xTune();
		void play(std::string&& ogg, int rate);	// in place of the one that plays; rate: the output's
		void stop();
		bool plays() const {return on;}		// till its last sample is heard
		bool failed() const {return bad;}	// it was no tune, or none that we can play
		size_t rest() const {return left;}	// bytes not decoded yet
	private:
		std::string data;
		xStdThread worker;
		std::atomic<bool> quit{false};
		std::atomic<bool> on{false};
		std::atomic<bool> bad{false};
		std::atomic<size_t> left{0};
		void end();
		void run(int rate);
		bool wait();
		bool put(const short* pcm, int frames);
};

// The sound callback's: frames of 16-bit stereo, the machine's sound there already; vol in percent
void tune_mix(short* out, int frames, int rate, int vol);
