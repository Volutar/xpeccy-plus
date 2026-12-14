#pragma once

// The floppy drives' sound: a pack's recordings joined by engine3's rules, free of Qt and
// of the machine. A pack is a folder; res/drives/fdd525/pack.conf tells its keys.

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

enum {DSND_DRIVES = 4};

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
	unsigned pos = 0;		// in hist, wrapping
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
	Pcm doorOpen, doorShut;		// the door alone, the disk left in; may be empty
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
	static Seg whole(const Pcm* p, int from = 0) {
		Seg s;
		s.p = p;
		s.pos = from;
		s.end = (int)p->size();
		return s;
	}
};

// The head: a step's mid lat samples after it; one within chainIv follows the mid before
// (the recorded seek), a later one has its own head, the step before ringing under it.
// Past the last track T (outwards also back over T-3..T) a chained mid alternates two edge pieces.
struct HeadLayer {
	static constexpr int OUT_START = 4;	// fdd525's outward start: the knock, its run-up
	const Pack* pk = nullptr;
	bool edge = true;		// the edge pieces past the pack; false: clamped (tests)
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
	int lastM = -1;			// ...the piece it played
	int upNext = 0;			// after a knock, the run-up's next piece; 0: none
	bool lastPast = false;		// the last mid was past the pack or an edge piece
	// for tests: every join's two samples (null: not kept), every mid's set and piece, and
	// what became of the steps
	std::vector<std::pair<int, int>>* joins = nullptr;
	std::vector<std::pair<int, int>>* mids = nullptr;
	std::vector<char>* midChained = nullptr;	// ...and whether it followed the mid before
	int prevLast = 0x7fffffff;
	struct Stats {int played = 0, dropped = 0, chained = 0, separate = 0;} stats;

	int sidx(int t, int dir) const;
	void step(long long t, int dir);
	void clear();
	void reset_edge();
	float next(long long now);
	bool idle() const {return !cur.p && !ring.live() && !ringThen && q.empty();}
private:
	void start(const Pcm* p, int from, int kind);
	const Pcm& front_head() const;
	int front_lead() const;
	int mid_idx(int t, int dir, int k, bool chained);
	void take_mid(bool chained);
	void after_mid(long long now);
	void maybe_head(long long now);
	void step_track(int dir);
};

// The motor: start, its loop, end. A change cuts what plays at its next zero crossing
// (the quietest sample near it) and the other piece follows on, entered where the motor's
// speed is the same (the share of a start played, of an end left) at the level the cut one
// had, rising to its own by its end in even dB.
struct MotorLayer {
	const Pack* pk = nullptr;
	bool on = false;
	enum {OFF, START, RUN, END} state = OFF;
	Seg cur;
	double gain = 1.0;		// cur's level against its recording's, and its factor a sample
	double gainStep = 1.0;		// (doubles: a float's step drifts over a long recording)
	const Pcm* after = nullptr;	// the piece to follow cur, entered at that sample, at that level
	int afterFrom = 0;
	float afterGain = 1.0f;
	void clear();
	float next();
	bool idle() const {return (state == OFF) && !on;}
	float speed(const Pcm* p, int at) const;	// 0 at rest .. 1 at full speed
private:
	int cut_from(const Pcm& s, int i, int reach = 0x7fffffff) const;	// -1: no crossing within reach
	void splice(const Pcm* to, int st);
	void play(const Pcm* p, int from = 0, float g = 1.0f);
};

// the disk and the door: a new one cuts what plays or waits from before it (a zero crossing)
struct OneShots {
	struct Shot {Seg s; long long at;};	// at: the sample it came at
	std::deque<Shot> q;
	void add(const Pcm* p, long long now);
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
	// the drives the motor line turns: one recording, 10 log10 n dB up; a change heard once it
	// has held 10 ms (a program pulsing HLD for 0.15 ms a frame turns no motor)
	void motor(int count);
	void disk(int drv, bool in);			// put in (door shut) or taken out (door opened)
	void door(int drv, bool open);			// the door alone, the disk staying in
	void place(int drv, int trk);			// the head is there, nothing heard of it
	void silence();					// whatever plays stops now

	void set_rate(int rate);			// the output's
	int rate() const {return outRate;}
	void set_case(bool on);
	float next();					// one output sample, int16 scale
	void skip(long long n);				// n of them, not heard

	HeadLayer& head(int drv) {return drv_[drv].head;}	// for tests
private:
	Engine() {}
	float src();					// one sample at the pack's rate
	void one_shot(int drv, const Pcm* pcm);		// a disk's or a door's sound on a drive
	void take_motor();				// the count asked, now heard
	Pack pk;
	struct Drive {
		HeadLayer head;
		OneShots disk;
	} drv_[DSND_DRIVES];
	MotorLayer motor_;
	float motorAmp = 1.0f;		// the motor's level now, and where it is going
	float motorTo = 1.0f;
	float glide = 0;		// its step a sample: 1.0 in 20 ms
	int motorAsked = 0, motorHeard = 0;	// the drives the line turns, and those heard
	int motorAway = 0;		// samples the line stood apart from what is heard, less those back
	int motorHold = 0;		// ...at which it is heard: 10 ms
	bool motorAnew = true;		// the next count is taken at once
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
