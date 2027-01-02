#define _USE_MATH_DEFINES
#include "drivesound.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "dr_flac.h"

namespace dsnd {

static const int RING_CUT = 10;		// samples a ringing step fades out in when a mid cuts it
static const double GAIN_FLOOR = 0.001;	// -60 dB: the quietest a motor's piece comes in at

// --- reading a pack

static std::string trim(const std::string& s) {
	size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos) return "";
	size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

static std::vector<std::string> words(const std::string& s, char sep = 0) {
	std::vector<std::string> res;
	std::string w;
	for (char c : s) {
		bool cut = sep ? (c == sep) : ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\n'));
		if (cut) {
			if (sep || !w.empty()) res.push_back(sep ? trim(w) : w);
			w.clear();
		} else {
			w += c;
		}
	}
	if (!w.empty() || sep) res.push_back(sep ? trim(w) : w);
	return res;
}

static bool to_int(const std::string& s, long* v) {
	if (s.empty()) return false;
	char* e;
	*v = strtol(s.c_str(), &e, 10);
	return *e == 0;
}

static bool to_num(const std::string& s, double* v) {
	if (s.empty()) return false;
	char* e;
	*v = strtod(s.c_str(), &e);
	return (*e == 0) && std::isfinite(*v);
}

static bool in(double v, double lo, double hi) {
	return (v >= lo) && (v <= hi);
}

static int set_of(int dir) {
	return (dir > 0) ? DIR_IN : DIR_OUT;
}

static float db(double v) {
	return (float)pow(10.0, v / 20.0);
}

// what is left of the pack being read, in samples (DSND_PACK_SECONDS)
static thread_local long long packLeft = 0;

// mono FLAC at the pack's rate, DSND_SECONDS at most and what is left of the pack
static bool decode(const std::string& name, const std::vector<unsigned char>& d, int rate, Pcm& out, std::string& err) {
	drflac* f = drflac_open_memory(d.data(), d.size(), NULL);
	if (!f) {
		err = name + ": not a FLAC it can read";
		return false;
	}
	bool ok = (f->channels == 1) && ((int)f->sampleRate == rate);
	if (!ok) err = name + ": not mono at " + std::to_string(rate) + " Hz";
	const drflac_uint64 most = std::min((drflac_uint64)rate * DSND_SECONDS, (drflac_uint64)std::max(packLeft, 0LL));
	if (ok && (f->totalPCMFrameCount <= most)) {
		// the length the stream gives, one more to see it ends there; unknown: the most
		const drflac_uint64 want = ((f->totalPCMFrameCount > 0) ? f->totalPCMFrameCount : most) + 1;
		out.resize(want);
		out.resize(drflac_read_pcm_frames_s16(f, want, out.data()));
		out.shrink_to_fit();
	}
	if (ok && ((f->totalPCMFrameCount > most) || (out.size() > most))) {
		err = name + ": too long (" + std::to_string((int)DSND_SECONDS / 60) + " minutes a recording, "
			+ std::to_string((int)DSND_PACK_SECONDS / 60) + " a pack)";
		ok = false;
	}
	if (ok) packLeft -= (long long)out.size();
	drflac_close(f);
	return ok;
}

static bool read_audio(const FileReader& rd, const std::string& name, int rate, Pcm& out, std::string& err) {
	std::vector<unsigned char> d;
	if (!rd(name, d)) {
		err = name + ": not there";
		return false;
	}
	return decode(name, d, rate, out, err);
}

// the lines of a text file that start with a number, as numbers; '-' for none
static bool read_rows(const FileReader& rd, const std::string& name, std::vector<std::vector<long>>& rows, std::string& err) {
	std::vector<unsigned char> d;
	if (!rd(name, d)) {
		err = name + ": not there";
		return false;
	}
	std::string text(d.begin(), d.end());
	for (const std::string& raw : words(text, '\n')) {
		std::string line = trim(raw);
		if (line.empty() || !isdigit((unsigned char)line[0])) continue;
		std::vector<long> row;
		for (const std::string& w : words(line)) {
			long v;
			if (to_int(w, &v)) row.push_back(v);
			else if (w == "-") row.push_back(0);
			else break;
		}
		if (!row.empty()) rows.push_back(row);		// "1.5 ...": no whole number, no row
	}
	return true;
}

// a step's file and its cue: "step_start step_end window_start window_end" a line, the head
// played up to the window and the tail after it
// "first-last": the lines taken (from 0), the others no steps
static bool read_steps(const FileReader& rd, const std::string& spec, Pack& pk, int set, std::string& err) {
	std::vector<std::string> w = words(spec);
	if ((w.size() != 2) && (w.size() != 3)) {
		err = "steps: a recording, its cue and the lines taken";
		return false;
	}
	Pcm o;
	std::vector<std::vector<long>> rows;
	if (!read_audio(rd, w[0], pk.rate, o, err) || !read_rows(rd, w[1], rows, err)) return false;
	if (rows.empty()) {
		err = w[1] + ": no steps";
		return false;
	}
	for (const std::vector<long>& r : rows) {
		if (r.size() < 4) {
			err = w[1] + ": a line short of four numbers";
			return false;
		}
	}
	long base = rows[0][0];		// where the recording starts: the first line, taken or not
	long lo = 0, hi = (long)rows.size() - 1;
	if (w.size() == 3) {
		size_t dash = w[2].find('-');
		if ((dash == std::string::npos) || !to_int(w[2].substr(0, dash), &lo) || !to_int(w[2].substr(dash + 1), &hi)
				|| (lo < 0) || (lo > hi) || (hi >= (long)rows.size())) {
			err = w[1] + ": no lines " + w[2];
			return false;
		}
	}
	long taken = 0;		// the samples the steps copy: a take's about once, twice at most
	for (long i = lo; i <= hi; i++) {
		const std::vector<long>& r = rows[i];
		long a = r[0] - base, e = r[1] - base, b = r[2] - base, c = r[3] - base;
		if ((a < 0) || (a > b) || (b > c) || (c > e) || (e > (long)o.size())) {
			err = w[1] + ": a step outside " + w[0];
			return false;
		}
		taken += e - a;
		if (taken > 2 * (long)o.size()) {
			err = w[1] + ": steps over each other";
			return false;
		}
		Pcm h(o.begin() + a, o.begin() + b);
		int z = 0;
		while ((z < (int)h.size()) && (h[z] == 0)) z++;
		pk.lead[set].push_back(z);
		pk.head[set].push_back(h);
		pk.win[set].push_back(Pcm(o.begin() + b, o.begin() + c));
		pk.tail[set].push_back(Pcm(o.begin() + c, o.begin() + e));
	}
	return true;
}

// a motor's recordings, one or more
static bool read_list(const FileReader& rd, const std::string& key, const std::string& spec, int rate,
		std::vector<Pcm>& out, std::string& err) {
	out.clear();
	std::vector<std::string> names = words(spec);
	if (names.size() > DSND_PIECES) {
		err = "pack.conf: " + key + " names more than " + std::to_string((int)DSND_PIECES) + " recordings";
		return false;
	}
	for (const std::string& name : names) {
		out.push_back(Pcm());
		if (!read_audio(rd, name, rate, out.back(), err)) return false;
	}
	if (out.empty()) {
		err = "pack.conf: " + key + " names no recording";
		return false;
	}
	return true;
}

int Pack::piece_kind(const Pcm* p) const {
	if (!p) return PIECE_NONE;
	if (p == &motorFirst) return PIECE_START;
	const std::vector<Pcm>* v[3] = {&motorStart, &motorLoop, &motorEnd};
	for (int k = 0; k < 3; k++)
		if (!v[k]->empty() && (p >= v[k]->data()) && (p < v[k]->data() + v[k]->size())) return k;
	return PIECE_NONE;
}

// a seek one way and its cue table: a line a piece boundary, the third number where it was found
static bool read_way(const FileReader& rd, const std::string& spec, int rate, Seek& sk, int set, std::string& err) {
	std::vector<std::string> w = words(spec);
	if (w.size() != 2) {
		err = "a recording and its cue table";
		return false;
	}
	Pcm s;
	std::vector<std::vector<long>> rows;
	if (!read_audio(rd, w[0], rate, s, err) || !read_rows(rd, w[1], rows, err)) return false;
	std::vector<long> at;
	for (const std::vector<long>& r : rows)
		if (r.size() >= 3) at.push_back(r[2]);
	if (at.size() < 2) {
		err = w[1] + ": no pieces";
		return false;
	}
	for (size_t k = 0; k + 1 < at.size(); k++) {
		if ((at[k] < 0) || (at[k] >= at[k+1]) || (at[k+1] > (long)s.size())) {
			err = w[1] + ": a piece outside " + w[0];
			return false;
		}
		sk.mid[set].push_back(Pcm(s.begin() + at[k], s.begin() + at[k+1]));
	}
	return true;
}

// a seek both ways and the steps it takes; pk's steps are read before it
static bool read_seek(const FileReader& rd, const std::string& key, const std::string& in, const std::string& out,
		double ms, const Pack& pk, Seek& sk, std::string& err) {
	if (!read_way(rd, in, pk.rate, sk, DIR_IN, err) || !read_way(rd, out, pk.rate, sk, DIR_OUT, err)) {
		err = key + ".in, .out: " + err;
		return false;
	}
	sk.seekTracks = (int)sk.mid[DIR_IN].size();
	if ((int)sk.mid[DIR_OUT].size() != sk.seekTracks) {
		err = key + ".in, .out: not the same count of tracks";
		return false;
	}
	if (sk.seekTracks < pk.tracks) {
		err = key + ".in, .out: fewer tracks than the steps";
		return false;
	}
	sk.ms = ms;
	// a step of the recorded seek and a little: the steps of a seek at its rate never miss it
	sk.chainIv = (int)(pk.rate * (ms + 0.2) / 1000);
	return true;
}

// pk's steps cut for the seek: the window up to the rising zero crossing nearest to a step at
// its rate, the tail from there on; false: no room left for them in the pack
static bool recut_steps(const Pack& pk, Seek& sk) {
	const int len = (int)(pk.rate * sk.ms / 1000);
	for (int set = 0; set < 2; set++)
		for (size_t k = 0; k < pk.win[set].size(); k++)
			packLeft -= (long long)(pk.win[set][k].size() + pk.tail[set][k].size());
	if (packLeft < 0) return false;
	for (int set = 0; set < 2; set++) {
		for (size_t k = 0; k < pk.win[set].size(); k++) {
			Pcm s = pk.win[set][k];
			s.insert(s.end(), pk.tail[set][k].begin(), pk.tail[set][k].end());
			int cut = (int)s.size();		// no crossing: the step whole
			for (int i = 1, best = -1; i < (int)s.size(); i++) {
				if ((s[i - 1] >= 0) || (s[i] < 0) || ((best >= 0) && (abs(i - len) >= best))) continue;
				best = abs(i - len);
				cut = i;
			}
			sk.win[set].push_back(Pcm(s.begin(), s.begin() + cut));
			sk.tail[set].push_back(Pcm(s.begin() + cut, s.end()));
		}
	}
	return true;
}

// seek.<ms>.in, .out: the seeks at other rates
static bool read_more(const FileReader& rd, std::map<std::string, std::string>& kv, Pack& pk, std::string& err) {
	std::set<long> rates;
	for (const auto& it : kv) {
		std::vector<std::string> w = words(it.first, '.');
		long ms;
		if ((w.size() != 3) || (w[0] != "seek") || !to_int(w[1], &ms)) continue;
		if (!in(ms, 1, 100)) {
			err = "pack.conf: " + it.first + ": a rate of 1 to 100 ms";
			return false;
		}
		rates.insert(ms);
	}
	if (rates.size() > DSND_SEEKS) {
		err = "pack.conf: seeks at more than " + std::to_string((int)DSND_SEEKS) + " other rates";
		return false;
	}
	for (long ms : rates) {
		const std::string key = "seek." + std::to_string(ms);
		Seek sk;
		if (!read_seek(rd, key, kv[key + ".in"], kv[key + ".out"], ms, pk, sk, err)) return false;
		if (!recut_steps(pk, sk)) {
			err = key + ": too long with the rest (" + std::to_string((int)DSND_PACK_SECONDS / 60) + " minutes a pack)";
			return false;
		}
		// its pieces are longer than faster steps are apart: to 11/12 of its rate a seek across
		// the disk still keeps up (one recorded at over some 36 ms lets steps go)
		sk.ivFrom = (int)(pk.rate * ms * 11 / 12000);
		pk.more.push_back(std::move(sk));
	}
	return true;
}

const Seek* Pack::seek_of(long long iv) const {
	const Seek* best = (iv <= chainIv) ? this : nullptr;
	auto off = [&](const Seek& s) {return fabs(iv - rate * s.ms / 1000);};
	for (const Seek& s : more)
		if ((iv >= s.ivFrom) && (iv <= s.chainIv) && (!best || (off(s) < off(*best)))) best = &s;
	return best;
}

bool Pack::load(const FileReader& rd, std::string& err) {
	std::vector<unsigned char> d;
	if (!rd("pack.conf", d)) {
		err = "pack.conf: not there";
		return false;
	}
	std::map<std::string, std::string> kv;
	for (const std::string& raw : words(std::string(d.begin(), d.end()), '\n')) {
		std::string line = trim(raw);
		if (line.empty() || (line[0] == '#')) continue;
		size_t eq = line.find('=');
		if (eq == std::string::npos) continue;
		kv[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
	}
	auto need = [&](const char* key) -> std::string {
		auto it = kv.find(key);
		if ((it == kv.end()) && err.empty()) err = std::string("pack.conf: no ") + key;
		return (it == kv.end()) ? std::string() : it->second;
	};
	auto num = [&](const char* key, double def, double lo, double hi) -> double {
		auto it = kv.find(key);
		double v;
		if (it == kv.end()) return def;
		if (!to_num(it->second, &v) || !in(v, lo, hi)) {
			if (err.empty()) err = std::string("pack.conf: ") + key + " is no number in its range";
			return def;
		}
		return v;
	};
	err.clear();
	name = kv["name"];
	author = kv["author"];
	rate = (int)num("rate", 44100, 8000, 192000);
	std::string sIn = need("steps.in"), sOut = need("steps.out"), mIn = need("seek.in"), mOut = need("seek.out");
	std::string ms = need("motor.start"), ml = need("motor.loop"), me = need("motor.end");
	std::string mf = kv["motor.start.first"];
	std::string di = need("disk.in"), dout = need("disk.out");
	std::string dro = kv["door.open"], drs = kv["door.shut"];	// none: the door is not heard
	double seekMs = num("seek.ms", 6, 1, 100);
	knock = (int)num("seek.knock", 4, 0, 100);
	std::string wh = kv["steps.whole"];
	if ((wh != "") && (wh != "yes") && (wh != "no") && err.empty()) err = "pack.conf: steps.whole is yes or no";
	whole = (wh == "yes");
	gain[PART_HEAD] = db(num("gain.head", 0, -60, 24));
	gain[PART_MOTOR] = db(num("gain.motor", 0, -60, 24));
	gain[PART_DISK] = db(num("gain.disk", 0, -60, 24));
	level = db(num("level", 0, -60, 24));
	if (!err.empty()) return false;
	packLeft = (long long)rate * DSND_PACK_SECONDS;
	if (!read_steps(rd, sIn, *this, DIR_IN, err) || !read_steps(rd, sOut, *this, DIR_OUT, err)) return false;
	tracks = (int)head[DIR_IN].size();
	if ((tracks < 1) || ((int)head[DIR_OUT].size() != tracks)) {
		err = "the two sets of steps do not count the same tracks";
		return false;
	}
	if (!read_seek(rd, "seek", mIn, mOut, seekMs, *this, *this, err) || !read_more(rd, kv, *this, err)
			|| !read_list(rd, "motor.start", ms, rate, motorStart, err)
			|| !read_list(rd, "motor.loop", ml, rate, motorLoop, err)
			|| !read_list(rd, "motor.end", me, rate, motorEnd, err)
			|| (!mf.empty() && !read_audio(rd, mf, rate, motorFirst, err))
			|| !read_audio(rd, di, rate, diskIn, err) || !read_audio(rd, dout, rate, diskOut, err)
			|| (!dro.empty() && !read_audio(rd, dro, rate, doorOpen, err))
			|| (!drs.empty() && !read_audio(rd, drs, rate, doorShut, err)))
		return false;
	for (const Pcm& p : motorLoop) {
		if (p.empty()) {
			err = "pack.conf: motor.loop has an empty recording";
			return false;
		}
	}
	lat = 0;
	for (int s = 0; s < 2; s++)
		for (const Pcm& h : head[s])
			lat = std::max(lat, (int)h.size());
	for (const Seek& s : more) lat = std::max(lat, s.chainIv);
	lagCap = rate / 4;
	const char* ck[PARTS] = {"case.head", "case.motor", "case.disk"};
	for (int i = 0; i < PARTS; i++) {
		chain[i] = Chain();
		auto it = kv.find(ck[i]);
		if ((it != kv.end()) && !chain[i].parse(it->second, rate, err)) {
			err = std::string("pack.conf: ") + ck[i] + ": " + err;
			return false;
		}
	}
	return true;
}

// --- "in a case"

static Biquad bq_lowpass(double fc, double rate, double q) {
	double w = 2 * M_PI * fc / rate, a = sin(w) / (2 * q), c = cos(w), a0 = 1 + a;
	Biquad b = {(1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - a) / a0, 0, 0};
	return b;
}

static Biquad bq_peak(double fc, double rate, double dbGain, double q) {
	double g = pow(10.0, dbGain / 40), w = 2 * M_PI * fc / rate, a = sin(w) / (2 * q), c = cos(w);
	double a0 = 1 + a / g;
	Biquad b = {(1 + a * g) / a0, -2 * c / a0, (1 - a * g) / a0, -2 * c / a0, (1 - a / g) / a0, 0, 0};
	return b;
}

bool Chain::parse(const std::string& spec, int rate, std::string& err) {
	bq.clear();
	echo.clear();
	gain = 1.0f;
	int most = 0;
	for (const std::string& item : words(spec, ',')) {
		std::vector<std::string> w = words(item);
		std::vector<double> v;
		for (size_t i = 1; i < w.size(); i++) {
			double x;
			if (!to_num(w[i], &x)) {
				err = "'" + item + "'";
				return false;
			}
			v.push_back(x);
		}
		if (w.empty()) continue;
		if ((w[0] == "lowpass") && (v.size() == 2) && ((v[1] == 2) || (v[1] == 4)) && (v[0] > 0) && (v[0] < rate / 2)) {
			if (v[1] == 2) {
				bq.push_back(bq_lowpass(v[0], rate, M_SQRT1_2));
			} else {			// Butterworth's two
				bq.push_back(bq_lowpass(v[0], rate, 0.54));
				bq.push_back(bq_lowpass(v[0], rate, 1.31));
			}
		} else if ((w[0] == "peak") && (v.size() == 3) && (v[0] > 0) && (v[0] < rate / 2) && in(v[1], -60, 24)
				&& in(v[2], 0.01, 100)) {
			bq.push_back(bq_peak(v[0], rate, v[1], v[2]));
		} else if ((w[0] == "echo") && (v.size() == 2) && (v[0] > 0) && (v[0] < 50) && in(v[1], -1, 1)) {
			Echo e = {std::max(1, (int)lround(v[0] * rate / 1000)), (float)v[1]};
			most = std::max(most, e.delay);
			echo.push_back(e);
		} else if ((w[0] == "gain") && (v.size() == 1) && in(v[0], -60, 24)) {
			gain = db(v[0]);
		} else {
			err = "'" + item + "'";
			return false;
		}
	}
	int n = 1;
	while (n <= most) n <<= 1;
	hist.assign(n, 0.0f);
	pos = 0;
	return true;
}

void Chain::clear() {
	for (Biquad& b : bq) b.z1 = b.z2 = 0;
	std::fill(hist.begin(), hist.end(), 0.0f);
}

float Chain::run(float x) {
	for (Biquad& b : bq) x = b.run(x);
	if (!echo.empty()) {
		unsigned m = (unsigned)hist.size() - 1;
		hist[pos] = x;
		float y = x;
		for (const Echo& e : echo) y += e.gain * hist[(pos - (unsigned)e.delay) & m];
		pos = (pos + 1) & m;
		x = y;
	}
	return x * gain;
}

// --- the head

// a step from t in a set of n: inwards t, outwards n - t, clamped to the set
static int clamp_idx(int t, int dir, int n) {
	return std::max(0, std::min(n - 1, (dir > 0) ? t : n - t));
}

// a step's head, window and tail, clamped to the steps
int HeadLayer::sidx(int t, int dir) const {
	return clamp_idx(t, dir, pk->tracks);
}

// ...and its piece of a seek, clamped to the seek
int HeadLayer::pidx(int t, int dir, const Seek& sk) const {
	return clamp_idx(t, dir, sk.seekTracks);
}

// the piece for a step from t; chained past the seek, an edge pair by parity
int HeadLayer::mid_idx(int t, int dir, const Seek& sk, bool chained) {
	int S = sk.seekTracks, s = pk->knock, p = pidx(t, dir, sk);
	bool past = (dir > 0) ? (t >= S) : (t > S);
	bool back = (dir < 0) && (S - t < s) && lastPast;	// outwards over S-3..S, from past it
	bool armed = edge && (S >= s + 4);			// a pack too short plays the clamped pieces
	bool again = chained && (set_of(dir) == lastSet);
	if (!armed || !chained || !(past || back)) {
		int m = p;
		if (armed && again && lastPast && (p == lastM)) m = (p + 2 < S) ? p + 2 : p - 1;	// a step let go
		lastPast = past || (m != p);		// out there, or moved: guard the next
		upNext = ((dir < 0) && !p) ? 1 : 0;	// the knock: its run-up next
		return m;
	}
	int m;
	if ((dir < 0) && upNext && (upNext < s)) {
		m = upNext++;				// the run-up as recorded
	} else {
		upNext = 0;
		m = (dir > 0) ? S - 2 + ((t - S) & 1) : s + 1 - ((S - s + 1 - t) & 1);
		if (again && (m == lastM)) m = (dir > 0) ? 2 * S - 3 - m : 2 * s + 1 - m;	// a step let go
	}
	lastPast = true;
	return m;
}

void HeadLayer::step(long long t, int dir) {
	q.push_back({t, dir, t - lastT});
	lastT = t;
}

void HeadLayer::clear() {
	q.clear();
	frontBegun = false;
	state = IDLE;
	cur = Seg();
	ring = Seg();
	ringThen = nullptr;
	ringFade = -1;
	prevLast = 0x7fffffff;
	reset_edge();
}

void HeadLayer::reset_edge() {
	lastM = -1;
	upNext = 0;
	lastPast = false;
}

// the first piece of a join; its first sample against the piece before, for the tests
void HeadLayer::start(const Pcm* p, int from, int kind) {
	if (joins && (prevLast != 0x7fffffff) && (from < (int)p->size()))
		joins->push_back({prevLast, (*p)[from]});
	cur = Seg::whole(p, from);
	state = (decltype(state))kind;
}

const Pcm& HeadLayer::front_head() const {
	int dir = q.front().dir;
	return pk->head[set_of(dir)][sidx(track, dir)];
}

int HeadLayer::front_lead() const {
	int dir = q.front().dir;
	return pk->lead[set_of(dir)][sidx(track, dir)];
}

void HeadLayer::step_track(int dir) {
	track = std::max(0, track + dir);
}

void HeadLayer::take_mid(bool chained) {
	if (q.empty()) {			// its step was let go (place): the head just ends
		state = IDLE;
		return;
	}
	Step s = q.front();
	q.pop_front();
	frontBegun = false;
	const Seek* sk = q.empty() ? nullptr : pk->seek_of(q.front().iv);
	if (!sk) sk = pk->seek_of(s.iv);
	if (!sk) sk = pk;
	int k = sidx(track, s.dir), set = set_of(s.dir), m = mid_idx(track, s.dir, *sk, chained);
	step_track(s.dir);
	lastSet = set;
	lastTail = &sk->tail[set][k];
	lastM = m;
	if (ring.live() && (ringFade < 0)) ringFade = RING_CUT;	// a mid cuts the ring short
	ringThen = nullptr;
	if (mids) mids->push_back({set, m});
	if (midChained) midChained->push_back(chained);
	if (midSeeks) midSeeks->push_back(sk);
	assert((m >= 0) && (m < sk->seekTracks));
	// a step after its own head: its recorded window, with its head and tail the step as recorded
	start((pk->whole && !chained) ? &sk->win[set][k] : &sk->mid[set][m], 0, MID);
	stats.played++;
}

void HeadLayer::after_mid(long long now) {
	// steps too far behind (faster than the seek, a turbo's burst) are let go, all but one
	while ((q.size() > 1) && !frontBegun && (q.front().t + pk->lat < now - pk->lagCap)) {
		step_track(q.front().dir);
		q.pop_front();
		stats.dropped++;
	}
	if (!q.empty() && !frontBegun && (pk->seek_of(q.front().iv) || (q.front().t + pk->lat <= now))) {
		stats.chained++;
		take_mid(true);
		return;
	}
	start(lastTail, 0, TAIL);
}

// the front step's head, when its time comes and the step before does not run into it
void HeadLayer::maybe_head(long long now) {
	if (q.empty() || frontBegun) return;
	long long n = q.front().t + pk->lat;
	long long s = n - (long long)front_head().size();
	if (now < s + front_lead()) return;		// its zeros are not waited through
	if (state == HEAD) return;			// a head for the step before: chained after it
	if ((state == MID) && (pk->seek_of(q.front().iv) || (now + (cur.end - cur.pos) >= n))) return;
	int skip = (int)std::min<long long>(now - s, front_lead());
	if ((state == MID) || (state == TAIL)) {	// the step before rings on under the head
		ring = cur;
		ringFade = -1;
		ringThen = (state == MID) ? lastTail : nullptr;
		stats.separate++;
	}
	frontBegun = true;
	prevLast = 0x7fffffff;				// a head over a ring: summed, no join
	start(&front_head(), skip, HEAD);
}

float HeadLayer::next(long long now) {
	maybe_head(now);
	while (cur.p && !cur.live()) {
		prevLast = cur.end > 0 ? (*cur.p)[cur.end - 1] : 0x7fffffff;
		int was = state;
		cur.p = nullptr;
		if (was == HEAD) {
			take_mid(false);
		} else if (was == MID) {
			after_mid(now);
		} else {
			state = IDLE;
			prevLast = 0x7fffffff;
		}
	}
	float v = 0;
	if (cur.live()) v += (*cur.p)[cur.pos++];
	if (!ring.live() && ringThen && (ringFade < 0)) {	// a ringing mid goes on into its tail
		ring = Seg::whole(ringThen);
		ringThen = nullptr;
	}
	if (ring.live()) {
		float r = (*ring.p)[ring.pos++];
		if (ringFade >= 0) {
			r = (float)(int)(r * (ringFade / (float)RING_CUT));
			if (--ringFade < 0) ring.p = nullptr;
		}
		v += r;
	}
	return v;
}

// --- the motor

void MotorLayer::clear() {
	on = false;
	state = OFF;
	cur = Seg();
	curKind = PIECE_NONE;
	gain = 1.0;
	gainStep = 1.0;
	after = nullptr;
}

const Pcm* MotorLayer::pick(const std::vector<Pcm>& v) {
	if (v.size() < 2) return v.empty() ? nullptr : &v[0];
	rng ^= rng << 13;
	rng ^= rng >> 17;
	rng ^= rng << 5;
	return &v[rng % v.size()];
}

void MotorLayer::pick_on() {
	pStart = (first && !pk->motorFirst.empty()) ? &pk->motorFirst : pick(pk->motorStart);
	// the loop is the disk's own sound: picked again only after a disk is put in
	if (first || !pLoop) pLoop = pick(pk->motorLoop);
	first = false;
}

void MotorLayer::pick_off() {
	pEnd = pick(pk->motorEnd);
}

// the RMS of s[a, b), clipped to it; 0 for nothing
static float rms(const Pcm& s, int a, int b) {
	a = std::max(0, a);
	b = std::min((int)s.size(), b);
	if (b <= a) return 0;
	double sum = 0;
	for (int i = a; i < b; i++) sum += (double)s[i] * s[i];
	return (float)sqrt(sum / (b - a));
}

// how fast the motor turns at sample at of p: the share of a start played, of an end left;
// a start of nothing is full speed, an end of nothing rest
float MotorLayer::speed(const Pcm* p, int at) const {
	int kind = pk->piece_kind(p);
	if ((kind != PIECE_START) && (kind != PIECE_END)) return 1.0f;
	int n = (int)p->size();
	float f = n ? std::max(0, std::min(at, n)) / (float)n : 1.0f;
	return (kind == PIECE_START) ? f : 1.0f - f;
}

// p from sample from, at level g, rising to 1 by its end, the same dB each sample
void MotorLayer::play(const Pcm* p, int kind, int from, float g) {
	cur = Seg::whole(p, from);
	curKind = kind;
	gain = std::max(GAIN_FLOOR, (double)g);
	gainStep = (cur.end > cur.pos) ? pow(1.0 / gain, 1.0 / (cur.end - cur.pos)) : 1.0;
}

// engine3's cut: the first sign change from i, looked for within reach samples, then the
// quietest sample within 50 of it
int MotorLayer::cut_from(const Pcm& s, int i, int reach) const {
	if (i >= (int)s.size()) return i;
	if (abs(s[i]) <= 2) return i;
	int j = -1;
	int last = (int)std::min<long long>((long long)s.size() - 1, (long long)i + reach);
	for (int x = i; x < last; x++) {
		int a = s[x], b = s[x+1];
		if (((a <= 0) && (b >= 0)) || ((a >= 0) && (b <= 0))) {
			j = x - i + 1;
			break;
		}
	}
	if (j < 0) return -1;
	int lo = std::max(0, j - 50), hi = std::min((int)s.size() - 1 - i, j + 50), best = lo;
	for (int x = lo; x <= hi; x++)
		if (abs(s[i + x]) < abs(s[i + best])) best = x;
	return i + best;
}

void MotorLayer::splice(const Pcm* to, int st) {
	int kind = (st == START) ? PIECE_START : PIECE_END;
	if (!cur.live()) {
		play(to, kind);
		state = (decltype(state))st;
		after = nullptr;
		return;
	}
	int c = cut_from(*cur.p, cur.pos);
	cur.end = ((c < 0) ? (int)cur.p->size() - 1 : std::max(cur.pos, c)) + 1;
	// a start cut short, or an end: the other comes in at the same speed, at its crossing
	int n = (int)to->size(), from = 0;
	float g = 1.0f;
	if (curKind != PIECE_LOOP) {
		float sp = speed(cur.p, cur.end);
		from = std::min(n, (int)(((kind == PIECE_START) ? sp : 1.0f - sp) * n));
		// ...as loud as the piece cut, never louder than recorded: 10 ms either side; with no
		// crossing within 10 ms (an offset) it comes in where it is, the level's rise covering it
		int w = std::max(1, pk->rate / 100);
		if (from > 0) {
			int at = cut_from(*to, from, w);
			if (at >= 0) from = at;
		}
		float was = rms(*cur.p, cur.end - w, cur.end) * (float)std::min(1.0, gain * pow(gainStep, (double)(cur.end - cur.pos)));
		float own = rms(*to, from, from + w);
		if (own <= 0) own = rms(*to, from, n);		// silence there: the rest of it
		if (own > 0) g = std::min(1.0f, was / own);
	}
	after = to;
	afterFrom = from;
	afterGain = g;
	afterKind = kind;
	state = (decltype(state))st;
}

float MotorLayer::next() {
	if (((state == START) || (state == RUN)) && !on && !after) {
		pick_off();
		splice(pEnd, END);
	} else if ((state == END) && on && !after) {
		pick_on();
		splice(pStart, START);
	} else if ((state == OFF) && on) {
		pick_on();
		play(pStart, PIECE_START);
		state = START;
	}
	while (!cur.live()) {
		if (after) {
			play(after, afterKind, afterFrom, afterGain);
			after = nullptr;
			continue;
		}
		if ((state == START) || (state == RUN)) {
			if (!on) {			// a start over (or none) and the motor off: it runs down
				pick_off();
				play(pEnd, PIECE_END);
				state = END;
				continue;
			}
			play(pLoop, PIECE_LOOP);
			state = RUN;
			continue;
		}
		state = OFF;
		cur.p = nullptr;
		return 0;
	}
	float v = (*cur.p)[cur.pos++];
	if (gain < 1.0) {
		v *= (float)gain;
		gain = std::min(1.0, gain * gainStep);
	}
	return v;
}

// --- the disk

// those of the same sample stay: a disk swapped is heard going out, then in
void OneShots::add(const Pcm* p, long long now) {
	if (p->empty()) return;		// a pack with no door sounds: the door cuts nothing
	while ((q.size() > 1) && (q.back().at < now)) q.pop_back();
	if (!q.empty() && (q.front().at < now) && q.front().s.live()) {
		Seg& f = q.front().s;
		const Pcm& s = *f.p;
		int end = f.pos;
		for (int i = f.pos; (i + 1 < f.end) && (i < f.pos + 2000); i++) {
			if ((s[i] == 0) || ((s[i] < 0) != (s[i + 1] < 0))) {
				end = i + 1;
				break;
			}
		}
		f.end = end;
	}
	q.push_back({Seg::whole(p), now});
}

float OneShots::next() {
	while (!q.empty() && !q.front().s.live()) q.pop_front();
	if (q.empty()) return 0;
	Seg& f = q.front().s;
	return (*f.p)[f.pos++];
}

// --- the engine

Engine::~Engine() = default;

void Engine::set_group(int g, const Pack* p) {
	Group& G = grp[g];
	G.pk = p;
	G.inCase = (g & 1) != 0;
	G.motor.pk = p;
	G.motor.pLoop = nullptr;		// one of the pack before: picked anew
	for (int i = 0; i < PARTS; i++) G.chain[i] = p->chain[i];
}

Engine* Engine::load(const FileReader& rd, std::string& err) {
	std::unique_ptr<Pack> own(new Pack);
	if (!own->load(rd, err)) return nullptr;
	const Pack* p = own.get();
	Engine* e = new Engine;
	e->pks.push_back(std::move(own));
	for (int g = 0; g < DSND_GROUPS; g++)
		e->set_group(g, p);		// a pack not there: heard as this one
	for (Drive& d : e->drv_)
		d.head.pk = p;
	e->seed(1);
	e->glide = 1.0f / (0.02f * p->rate);
	e->motorHold = p->rate / 100;
	e->set_rate(p->rate);
	return e;
}

bool Engine::add(const FileReader& rd, std::string& err) {
	if ((int)pks.size() >= DSND_PACKS) {
		err = "no room for another pack";
		return false;
	}
	std::unique_ptr<Pack> own(new Pack);
	if (!own->load(rd, err)) return false;
	if (own->rate != pks[0]->rate) {
		err = "not at " + std::to_string(pks[0]->rate) + " Hz, the first pack's rate";
		return false;
	}
	const Pack* p = own.get();
	int n = (int)pks.size();
	pks.push_back(std::move(own));
	set_group(n * 2, p);
	set_group(n * 2 + 1, p);
	seed(seedV);
	return true;
}

void Engine::seed(unsigned s) {
	seedV = s;
	for (int g = 0; g < DSND_GROUPS; g++) {
		// by open or in a case, not by pack: a pack picks alike as the first or the second
		unsigned r = (s + 0x9e3779b9u * (unsigned)((g & 1) + 1)) * 2654435761u;
		grp[g].motor.rng = r ? r : 1;
	}
}

void Engine::set_drive(int drv, int pack, bool inCase) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	if ((pack < 0) || (pack >= (int)pks.size())) pack = 0;
	int g = pack * 2 + (inCase ? 1 : 0);
	Drive& d = drv_[drv];
	if (g == d.g) return;
	bool used = false;		// heard there before: its filters ring on
	for (int i = 0; i < DSND_DRIVES; i++)
		if ((i != drv) && (drv_[i].g == g)) used = true;
	if (!used && grp[g].motor.idle())
		for (Chain& c : grp[g].chain) c.clear();
	if (pks[pack].get() != d.head.pk) {		// another drive: what this one played stops
		int trk = d.head.track;
		d.head.clear();
		d.head.pk = pks[pack].get();
		d.head.track = trk;
		d.disk.clear();
	}
	d.g = g;
	motors_heard();
}

void Engine::step(int drv, int dir, int count) {
	if ((drv < 0) || (drv >= DSND_DRIVES) || !dir) return;
	for (int i = 0; i < count; i++)
		drv_[drv].head.step(now, (dir > 0) ? 1 : -1);
	quiet = 0;
}

// the drives the line turns, counted a group: heard
void Engine::motors_heard() {
	int n[DSND_GROUPS] = {0};
	for (int i = 0; i < DSND_DRIVES; i++)
		if (motorHeard & (1u << i)) n[drv_[i].g]++;
	for (int g = 0; g < DSND_GROUPS; g++) {
		Group& G = grp[g];
		if (n[g]) {
			G.motorTo = sqrtf((float)n[g]);
			if (G.motor.state == MotorLayer::OFF) G.motorAmp = G.motorTo;	// a start comes in at its level
		}
		G.motor.on = (n[g] > 0);
	}
	quiet = 0;
}

// the first mask after the engine is made or silenced: the drives as they stand, at once
void Engine::motors(unsigned mask) {
	motorAsked = mask & ((1u << DSND_DRIVES) - 1);
	if (motorAnew) take_motor();
}

void Engine::motor(int count) {
	count = std::max(0, std::min(count, (int)DSND_DRIVES));
	motors((1u << count) - 1);
}

void Engine::take_motor() {
	motorHeard = motorAsked;
	motorAway = 0;
	motorAnew = false;
	motors_heard();
}

void Engine::one_shot(int drv, const Pcm* pcm) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	drv_[drv].disk.add(pcm, now);
	quiet = 0;
}

void Engine::disk(int drv, bool in) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	const Pack& p = *drv_[drv].head.pk;
	if (in) fresh(drv);
	one_shot(drv, in ? &p.diskIn : &p.diskOut);
}

// its motor's next start, the first one, and a loop picked for this disk
void Engine::fresh(int drv) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	grp[drv_[drv].g].motor.first = true;
}

void Engine::door(int drv, bool open) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	const Pack& p = *drv_[drv].head.pk;
	one_shot(drv, open ? &p.doorOpen : &p.doorShut);
}

void Engine::place(int drv, int trk) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	HeadLayer& h = drv_[drv].head;
	h.q.clear();
	h.frontBegun = false;
	if (h.state == HeadLayer::HEAD) h.state = HeadLayer::TAIL;	// a head sounding plays out, its step gone
	h.track = std::max(0, trk);
	h.reset_edge();			// put there: no seek came from past the pack
}

void Engine::silence() {
	for (Drive& d : drv_) {
		d.head.clear();
		d.disk.clear();
	}
	for (Group& G : grp) {
		bool on = G.motor.on;
		G.motor.clear();
		G.motor.on = on;	// what the drives do stays: heard again from its start
		G.motorAmp = G.motorTo;
		for (Chain& c : G.chain) c.clear();
	}
	motorAsked = motorHeard;	// a change pending is dropped...
	motorAway = 0;
	motorAnew = true;	// ...and the drives taken anew come in at once
	memset(hist, 0, sizeof(hist));
	quiet = QUIET_AFTER + 1;
}

void Engine::set_case(bool on) {
	for (int i = 0; i < DSND_DRIVES; i++)
		set_drive(i, drv_[i].g >> 1, on);
}

void Engine::set_rate(int rate) {
	const Pack& pk = *pks[0];
	if (rate == outRate) return;
	outRate = rate;
	resample = (rate != pk.rate);
	memset(hist, 0, sizeof(hist));
	have = 0;
	pos = 0;
	stepSrc = pk.rate / (double)rate;
	if (!resample) return;
	// the cutoff a little under the lower of the two Nyquists
	double fc = 0.5 * 0.92 * std::min(1.0, rate / (double)pk.rate);
	tab.assign((PHASES + 1) * TAPS, 0.0f);
	for (int p = 0; p <= PHASES; p++) {
		double fr = p / (double)PHASES;
		for (int t = 0; t < TAPS; t++) {
			double x = (t - TAPS / 2 + 1) - fr;
			double sinc = (x == 0) ? 1 : sin(M_PI * 2 * fc * x) / (M_PI * 2 * fc * x);
			double w = 0.5 + 0.5 * cos(M_PI * x / (TAPS / 2));
			tab[p * TAPS + t] = (float)(2 * fc * sinc * w);
		}
	}
}

float Engine::src() {
	float part[DSND_GROUPS][PARTS] = {};
	bool live[DSND_GROUPS] = {false};	// a drive heard there, or its motor running down
	bool any = false;
	if (motorAsked != motorHeard) {
		if (++motorAway > motorHold) take_motor();
	} else if (motorAway > 0) {
		motorAway--;
	}
	for (Drive& d : drv_) {
		live[d.g] = true;
		if (!d.head.idle()) {
			part[d.g][PART_HEAD] += d.head.next(now);
			any = true;
		}
		if (!d.disk.idle()) {
			part[d.g][PART_DISK] += d.disk.next();
			any = true;
		}
	}
	for (int g = 0; g < DSND_GROUPS; g++) {
		Group& G = grp[g];
		if (G.motor.idle()) continue;
		// a drive more or fewer: the level glides there, no step heard
		if (G.motorAmp < G.motorTo) G.motorAmp = std::min(G.motorTo, G.motorAmp + glide);
		else if (G.motorAmp > G.motorTo) G.motorAmp = std::max(G.motorTo, G.motorAmp - glide);
		part[g][PART_MOTOR] = G.motor.next() * G.motorAmp;
		live[g] = true;
		any = true;
	}
	now++;
	if (!any) {
		// the filters ring out, then rest: nothing to make until something sounds again
		if (quiet < (1 << 30)) quiet++;
		if (quiet == QUIET_AFTER + 1)
			for (Group& G : grp)
				for (Chain& c : G.chain) c.clear();
		if (quiet > QUIET_AFTER) return 0;
	} else {
		quiet = 0;
	}
	float v = 0;
	for (int g = 0; g < DSND_GROUPS; g++) {
		if (!live[g]) continue;
		Group& G = grp[g];
		float vg = 0;
		for (int i = 0; i < PARTS; i++) {
			float x = part[g][i] * G.pk->gain[i];
			vg += G.inCase ? G.chain[i].run(x) : x;
		}
		v += vg * G.pk->level;
	}
	return v;
}

float Engine::next() {
	if (!resample) return src();
	long long last = (long long)pos + TAPS / 2;	// the newest sample the window takes
	while (have <= last) {
		hist[have & (HIST - 1)] = src();
		have++;
	}
	if (quiet > QUIET_AFTER + HIST) {	// at rest: the window holds nothing but silence
		pos += stepSrc;
		return 0;
	}
	long long i = (long long)pos;
	double fr = pos - (double)i;
	const float* k = &tab[(int)(fr * PHASES + 0.5) * TAPS];
	float acc = 0;
	for (int t = 0; t < TAPS; t++)
		acc += hist[(i + t - TAPS / 2 + 1) & (HIST - 1)] * k[t];
	pos += stepSrc;
	return acc;
}

void Engine::skip(long long n) {
	if (!resample) {
		for (long long i = 0; i < n; i++) src();
		return;
	}
	// the source runs on and fills the window; no output sample is worked out
	pos += n * stepSrc;
	long long last = (long long)pos + TAPS / 2;
	while (have <= last) {
		hist[have & (HIST - 1)] = src();
		have++;
	}
}

}
