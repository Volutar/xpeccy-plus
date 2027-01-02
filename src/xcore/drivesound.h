#pragma once

// The floppy drives' sound: a pack's recordings joined by engine3's rules, free of Qt and
// of the machine. A pack is a folder; res/drives/fdd35/pack.conf tells its keys.

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dsnd {

typedef std::vector<int16_t> Pcm;

// a pack's file by the name pack.conf gives it; false: there is none
typedef std::function<bool(const std::string& name, std::vector<unsigned char>& data)> FileReader;

enum {PART_HEAD, PART_MOTOR, PART_DISK, PARTS};
enum {DIR_IN, DIR_OUT};		// a recording's set: towards the centre (track up), back out
enum {PIECE_NONE = -1, PIECE_START, PIECE_LOOP, PIECE_END};	// a motor's recording

enum {DSND_DRIVES = 4};
enum {DSND_PIECES = 16};			// the most recordings in a motor's list
enum {DSND_SECONDS = 120};			// the longest recording (a drive's are seconds)
enum {DSND_SEEKS = 3};			// the seeks at other rates a pack may have
enum {DSND_PACK_SECONDS = 600};		// a pack's recordings together
enum {DSND_PACKS = 2};			// the packs an engine holds, a drive heard as one of them
enum {DSND_GROUPS = DSND_PACKS * 2};	// a pack open and in a case: a motor and filters each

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

// A seek recorded at one rate: a piece a track each way (the mid), as many as the steps or more
struct Seek {
	std::vector<Pcm> mid[2];
	// where in its piece a seek's first step goes on after its head, past the end: in the next
	// piece; 0: it plays its own window
	std::vector<int> into[2];
	int seekTracks = 0;		// the pieces a set holds
	double ms = 0;			// the rate it was recorded at
	int ivFrom = 0;			// steps ivFrom..chainIv samples apart can chain its mids
	int chainIv = 0;
};

struct Pack : Seek {			// its first seek, which takes its own rate and any faster
	std::vector<Seek> more;		// seeks at other rates, each taking those next to its own
	// the seek for steps iv apart, the nearest in rate that takes them; null: each step on its own
	const Seek* seek_of(long long iv) const;
	std::string name;
	std::string author;
	int rate = 44100;
	int tracks = 0;			// steps a set holds
	// a step's, one per track of each set: its head and tail, and win, its recording between them
	std::vector<Pcm> head[2], win[2], tail[2];
	std::vector<int> lead[2];	// the zero samples a head starts with
	bool whole = false;		// a step on its own played as recorded, the seek's pieces from the second on
	int knock = 4;			// the outward seek's first pieces, its knock and run-up: only where a seek starts
	// the motor's recordings, one of each picked for a run; first, the start after a disk is
	// put in (empty: one of the starts)
	std::vector<Pcm> motorStart, motorLoop, motorEnd;
	Pcm motorFirst;
	int piece_kind(const Pcm* p) const;	// PIECE_*
	Pcm diskIn, diskOut;
	Pcm doorOpen, doorShut;		// the door alone, the disk left in; may be empty
	// samples from a step to its mid: the longest head fits before it, and the next step of a
	// seek in more is known by then
	int lat = 0;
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

// The head: a step's mid lat samples after it; one at a recorded seek's rate follows the mid
// before, another has its own head, the step before ringing under it. The seek a mid is of
// goes by the time to the next step, after the last one by the time from the step before.
// Past the seek's last track S (outwards also back over S-3..S) a chained mid alternates two
// edge pieces (outwards the two after the knock).
struct HeadLayer {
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
	int lastSet = 0;		// the mid last taken
	const Pcm* lastTail = nullptr;	// ...the tail to follow it
	int lastM = -1;			// ...the piece it played
	Seg late;			// a seek's second piece, where its first step's head ran into it
	int upNext = 0;			// after a knock, the run-up's next piece; 0: none
	bool lastPast = false;		// the last mid was past the pack or an edge piece
	// for tests: every join's two samples (null: not kept), every mid's set and piece, and
	// what became of the steps
	std::vector<std::pair<int, int>>* joins = nullptr;
	std::vector<std::pair<int, int>>* mids = nullptr;
	std::vector<char>* midChained = nullptr;	// ...and whether it followed the mid before
	std::vector<const Seek*>* midSeeks = nullptr;	// ...and its seek
	int prevLast = 0x7fffffff;
	struct Stats {int played = 0, dropped = 0, chained = 0, separate = 0;} stats;

	int sidx(int t, int dir) const;
	int pidx(int t, int dir, const Seek& sk) const;
	void step(long long t, int dir);
	void clear();
	void reset_edge();
	float next(long long now);
	bool idle() const {return !cur.p && !ring.live() && !ringThen && q.empty();}
private:
	void start(const Pcm* p, int from, int kind);
	const Pcm& front_head() const;
	int front_lead() const;
	int mid_idx(int t, int dir, const Seek& sk, bool chained);
	void take_mid(bool chained);
	void after_mid(long long now);
	void maybe_head(long long now);
	void step_track(int dir);
};

// The motor: start, its loop, end. A change cuts what plays at its next zero crossing
// (the quietest sample near it) and the other piece follows on, entered where the motor's
// speed is the same (the share of a start played, of an end left) at the level the cut one
// had, rising to its own by its end in even dB.
// Starts and ends picked at random; the loop at the first start after a disk is put in, kept.
struct MotorLayer {
	const Pack* pk = nullptr;
	bool on = false;
	enum {OFF, START, RUN, END} state = OFF;
	Seg cur;
	int curKind = PIECE_NONE;
	double gain = 1.0;		// cur's level against its recording's, and its factor a sample
	double gainStep = 1.0;		// (doubles: a float's step drifts over a long recording)
	const Pcm* after = nullptr;	// the piece to follow cur, entered at that sample, at that level
	int afterFrom = 0;
	float afterGain = 1.0f;
	int afterKind = PIECE_NONE;
	const Pcm* pStart = nullptr;	// this run's pieces
	const Pcm* pLoop = nullptr;
	const Pcm* pEnd = nullptr;
	bool first = true;		// the next start is the one after a disk put in
	unsigned rng = 1;		// xorshift, never 0
	void clear();
	float next();
	bool idle() const {return (state == OFF) && !on;}
	float speed(const Pcm* p, int at) const;	// 0 at rest .. 1 at full speed
private:
	int cut_from(const Pcm& s, int i, int reach = 0x7fffffff) const;	// -1: no crossing within reach
	void splice(const Pcm* to, int st);
	void play(const Pcm* p, int kind, int from = 0, float g = 1.0f);
	const Pcm* pick(const std::vector<Pcm>& v);
	void pick_on();
	void pick_off();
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
	// the pack read and checked (pack 0, every drive's); null and why when it will not do
	static Engine* load(const FileReader& rd, std::string& err);
	// another pack, the next number, at the first one's rate; false and why when it will not do
	bool add(const FileReader& rd, std::string& err);
	~Engine();
	int packs() const {return (int)pks.size();}
	const Pack& pack(int i = 0) const {return *pks[i];}
	void seed(unsigned s);				// the motor's picks

	// What the drives do (drv 0..3), from the sound thread in order with the samples
	void set_drive(int drv, int pack, bool inCase);	// heard as that pack (none: 0), open or in a case
	void step(int drv, int dir, int count);		// dir: +1 a track in, -1 out
	// the drives the motor line turns: one recording, 10 log10 n dB up; a change of the line
	// is heard once it has stood 10 ms more than it stood back
	// mask: bit n, drive n, a recording a group; motor(count), the first count drives
	void motors(unsigned mask);
	void motor(int count);
	void disk(int drv, bool in);			// put in (door shut) or taken out (door opened)
	void fresh(int drv);				// a disk there unheard (a snapshot): as if put in, silent
	void door(int drv, bool open);			// the door alone, the disk staying in
	void place(int drv, int trk);			// the head is there, nothing heard of it
	void silence();					// whatever plays stops now

	void set_rate(int rate);			// the output's
	int rate() const {return outRate;}
	void set_case(bool on);				// every drive's
	float next();					// one output sample, int16 scale
	void skip(long long n);				// n of them, not heard

	HeadLayer& head(int drv) {return drv_[drv].head;}	// for tests
	MotorLayer& motor_of(int drv) {return grp[drv_[drv].g].motor;}
private:
	Engine() {}
	Engine(const Engine&) = delete;
	Engine& operator=(const Engine&) = delete;
	float src();					// one sample at the pack's rate
	void one_shot(int drv, const Pcm* pcm);		// a disk's or a door's sound on a drive
	void set_group(int g, const Pack* p);
	void take_motor();				// the drives asked, now heard
	void motors_heard();				// the motor line's drives, counted a group
	std::vector<std::unique_ptr<Pack>> pks;
	// a pack open or in a case: the drives heard so share a motor and the filters
	struct Group {
		const Pack* pk = nullptr;
		bool inCase = false;
		MotorLayer motor;
		float motorAmp = 1.0f;		// the motor's level now, and where it is going
		float motorTo = 1.0f;
		Chain chain[PARTS];		// "in a case", as the pack describes it
	} grp[DSND_GROUPS];
	struct Drive {
		HeadLayer head;
		OneShots disk;
		int g = 0;			// its group: pack * 2 + in a case
	} drv_[DSND_DRIVES];
	unsigned motorAsked = 0, motorHeard = 0;	// the drives the line turns, and those heard
	int motorAway = 0;		// samples the line stood apart from what is heard, less those back
	int motorHold = 0;		// ...at which it is heard: 10 ms
	bool motorAnew = true;		// the next mask is taken at once
	unsigned seedV = 1;
	float glide = 0;		// the motor's level step a sample: 1.0 in 20 ms
	long long now = 0;		// samples made at the pack's rate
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
