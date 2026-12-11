#pragma once

// The floppy drives' sound: Volutar's recordings of a 5.25" drive, joined by the rules of
// his own engine (engine3), driven by what the drives do. Free of Qt and of the machine:
// sound.cpp feeds it the drives' events and takes its samples on the sound thread;
// tests/core/drivesound runs it on its own.
//
// A pack is a folder: pack.conf says which recording is what and how loud it plays
// (res/drives/fdd525/pack.conf tells the keys).

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace dsnd {

typedef std::vector<int16_t> Pcm;

// a pack's file by the name pack.conf gives it; false: there is none
typedef std::function<bool(const std::string& name, std::vector<unsigned char>& data)> FileReader;

enum {PART_HEAD, PART_MOTOR, PART_DISK, PARTS};
enum {DIR_IN, DIR_OUT};		// a recording's set: towards the centre (track up), back out

#define DSND_DRIVES	4

struct Biquad {
	double b0, b1, b2, a1, a2;
	double z1, z2;
	float run(float x) {
		double y = b0 * x + z1;
		z1 = b1 * x - a1 * y + z2;
		z2 = b2 * x - a2 * y;
		return (float)y;
	}
};

// one part's "in a case": low-passes and resonances, then echoes off the walls, then a level
struct Chain {
	std::vector<Biquad> bq;
	struct Echo {int delay; float gain;};
	std::vector<Echo> echo;
	float gain = 1.0f;
	std::vector<float> hist;	// what came out of the filters, for the echoes
	int pos = 0;
	float run(float x);
	void clear();
	bool parse(const std::string& spec, int rate, std::string& err);
};

struct Pack {
	std::string name;
	std::string author;
	int rate = 44100;
	int tracks = 0;			// steps a set holds
	// one per track of each set: a step's head and tail, and the seek's piece for it (the mid)
	std::vector<Pcm> head[2], mid[2], tail[2];
	std::vector<int> lead[2];	// the zero samples a head starts with
	Pcm motorStart, motorLoop, motorEnd;
	Pcm diskIn, diskOut;
	int lat = 0;			// samples from a step to its mid: the longest head fits before it
	int chainIv = 0;		// steps this close chain their mids, as the recorded seek did
	int lagCap = 0;			// steps due further back than this are let go
	float gain[PARTS] = {1.0f, 1.0f, 1.0f};
	float level = 1.0f;
	Chain chain[PARTS];		// "in a case", as the pack describes it
	bool load(const FileReader& rd, std::string& err);
};

// a piece of a recording, played from pos up to end
struct Seg {
	const Pcm* p = nullptr;
	int pos = 0;
	int end = 0;
	bool live() const {return p && (pos < end);}
};

// The head: each step's sound at its time. A step's mid is due lat samples after it; a step
// within chainIv of the one before follows its mid at once (the recorded seek); a later one
// starts its own head, and what the step before is still playing - the rest of its mid, then
// its tail - rings on under it until the new mid cuts it short.
struct HeadLayer {
	const Pack* pk = nullptr;
	int track = 0;			// where the sound has the head
	struct Step {long long t; int dir; long long iv;};
	std::deque<Step> q;		// steps heard of, not played yet
	long long lastT = -(1LL << 40);
	bool frontBegun = false;	// the front step's head is playing
	enum {IDLE, HEAD, MID, TAIL} state = IDLE;
	Seg cur;
	Seg ring;			// the step before, under a new head
	const Pcm* ringThen = nullptr;	// ...and its tail, to ring after its mid
	int ringFade = -1;
	int lastSet = 0, lastK = 0;	// the mid last taken: its tail follows
	// for tests: every join's two samples (null: not kept), and what became of the steps
	std::vector<std::pair<int, int>>* joins = nullptr;
	int prevLast = 0x7fffffff;
	int played = 0, dropped = 0, chained = 0, separate = 0;

	int sidx(int t, int dir) const;
	void step(long long t, int dir);
	void clear();
	float next(long long now);
	bool idle() const {return !cur.p && !ring.live() && !ringThen && q.empty();}
private:
	void start(const Pcm* p, int from, int kind);
	const Pcm& front_head() const;
	int front_lead() const;
	void take_mid();
	void after_mid(long long now);
	void maybe_head(long long now);
};

// The motor: start, its loop, end. A change cuts what plays at its next zero crossing
// (the quietest sample near it) and the other piece follows on.
struct MotorLayer {
	const Pack* pk = nullptr;
	bool on = false;
	enum {OFF, START, RUN, END} state = OFF;
	Seg cur;
	const Pcm* after = nullptr;
	int afterState = OFF;
	// a motor switched on with another one running (the +3's one motor line): its start
	// waits this long and its first loop goes in at about loopFrom, so that two drives
	// are heard and not one twice as loud
	int late = 0;
	int loopFrom = 0;
	void clear();
	float next();
	bool idle() const {return (state == OFF) && !on;}
	int loop_entry(int near) const;
private:
	int cut_from(const Pcm& s, int i) const;
	void splice(const Pcm* to, int st);
};

// the disk and the door: whole recordings, one after another
struct OneShots {
	std::deque<Seg> q;
	void add(const Pcm* p);
	void clear() {q.clear();}
	float next();
	bool idle() const {return q.empty();}
};

class Engine {
public:
	// the pack read and checked; null and why when it will not do
	static Engine* load(const FileReader& rd, std::string& err);
	const Pack& pack() const {return pk;}

	// What the drives do (drv 0..3), from the sound thread in order with the samples
	void step(int drv, int dir, int count);		// dir: +1 a track in, -1 out
	void motor(int drv, bool on);
	void disk(int drv, bool in);			// put in (door shut) or taken out (door opened)
	void place(int drv, int trk);			// the head is there, nothing heard of it
	void silence();					// whatever plays stops now

	void set_rate(int rate);			// the output's
	int rate() const {return outRate;}
	void set_case(bool on);
	bool in_case() const {return caseOn;}
	float next();					// one output sample, int16 scale
	void skip(long long n);				// n of them, not heard

	// the parts, for tests
	HeadLayer& head(int drv) {return drv_[drv].head;}
	float src();					// one sample at the pack's rate
private:
	Engine() {}
	Pack pk;
	struct Drive {
		HeadLayer head;
		MotorLayer motor;
		OneShots disk;
	} drv_[DSND_DRIVES];
	long long now = 0;		// samples made at the pack's rate
	bool caseOn = false;
	int quiet = 0;			// samples in a row with every part silent
	enum {QUIET_AFTER = 8192};	// ...past which the filters have rung out
	// to the output's rate: a windowed sinc
	enum {TAPS = 32, PHASES = 256, HIST = 64};
	int outRate = 0;
	bool resample = false;
	std::vector<float> tab;
	float hist[HIST] = {0};
	long long have = 0;		// samples of the pack's rate taken in
	double pos = 0;			// where the next output sample stands among them
	double stepSrc = 1.0;
};

}
