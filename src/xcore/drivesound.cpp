#define _USE_MATH_DEFINES
#include "drivesound.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

#include "dr_flac.h"

namespace dsnd {

static const int RING_CUT = 10;		// samples a ringing step fades out in when a mid cuts it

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
	return *e == 0;
}

static float db(double v) {
	return (float)pow(10.0, v / 20.0);
}

// 16-bit mono PCM in a RIFF WAVE, or FLAC
static bool decode(const std::string& name, const std::vector<unsigned char>& d, int rate, Pcm& out, std::string& err) {
	if ((d.size() >= 4) && !memcmp(d.data(), "fLaC", 4)) {
		unsigned ch = 0, sr = 0;
		drflac_uint64 n = 0;
		drflac_int16* s = drflac_open_memory_and_read_pcm_frames_s16(d.data(), d.size(), &ch, &sr, &n, NULL);
		if (!s) {
			err = name + ": not a FLAC it can read";
			return false;
		}
		bool ok = (ch == 1) && ((int)sr == rate);
		if (ok) out.assign(s, s + n);
		drflac_free(s, NULL);
		if (!ok) err = name + ": not mono at " + std::to_string(rate) + " Hz";
		return ok;
	}
	if ((d.size() >= 12) && !memcmp(d.data(), "RIFF", 4) && !memcmp(d.data() + 8, "WAVE", 4)) {
		bool fmtOk = false;
		for (size_t i = 12; i + 8 <= d.size();) {
			uint32_t len = d[i+4] | (d[i+5] << 8) | (d[i+6] << 16) | ((uint32_t)d[i+7] << 24);
			const unsigned char* c = &d[i+8];
			if (!memcmp(&d[i], "fmt ", 4) && (len >= 16) && (i + 8 + 16 <= d.size())) {
				int fmt = c[0] | (c[1] << 8), ch = c[2] | (c[3] << 8), bits = c[14] | (c[15] << 8);
				int sr = c[4] | (c[5] << 8) | (c[6] << 16) | (c[7] << 24);
				fmtOk = (fmt == 1) && (ch == 1) && (bits == 16) && (sr == rate);
			} else if (!memcmp(&d[i], "data", 4)) {
				if (!fmtOk) break;
				len = (uint32_t)std::min<size_t>(len, d.size() - i - 8);
				out.resize(len / 2);
				for (size_t k = 0; k < out.size(); k++)
					out[k] = (int16_t)(c[k * 2] | (c[k * 2 + 1] << 8));
				return true;
			}
			i += 8 + len + (len & 1);
		}
		err = name + ": not 16-bit mono PCM at " + std::to_string(rate) + " Hz";
		return false;
	}
	err = name + ": neither FLAC nor WAV";
	return false;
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
		rows.push_back(row);
	}
	return true;
}

// a step's file and its cue: "step_start step_end window_start window_end" a line, the head
// played up to the window and the tail after it
static bool read_steps(const FileReader& rd, const std::string& spec, Pack& pk, int set, std::string& err) {
	std::vector<std::string> w = words(spec);
	if (w.size() != 2) {
		err = "steps: a recording and its cue";
		return false;
	}
	Pcm o;
	std::vector<std::vector<long>> rows;
	if (!read_audio(rd, w[0], pk.rate, o, err) || !read_rows(rd, w[1], rows, err)) return false;
	if (rows.empty()) {
		err = w[1] + ": no steps";
		return false;
	}
	long base = rows[0][0];
	for (const std::vector<long>& r : rows) {
		if (r.size() < 4) {
			err = w[1] + ": a line short of four numbers";
			return false;
		}
		long a = r[0] - base, e = r[1] - base, b = r[2] - base, c = r[3] - base;
		if ((a < 0) || (a > b) || (b > c) || (c > e) || (e > (long)o.size())) {
			err = w[1] + ": a step outside " + w[0];
			return false;
		}
		Pcm h(o.begin() + a, o.begin() + b);
		int z = 0;
		while ((z < (int)h.size()) && (h[z] == 0)) z++;
		pk.lead[set].push_back(z);
		pk.head[set].push_back(h);
		pk.tail[set].push_back(Pcm(o.begin() + c, o.begin() + e));
	}
	return true;
}

// the seek and its cue table: a line a piece boundary, the third number where it was found
static bool read_seek(const FileReader& rd, const std::string& spec, Pack& pk, int set, std::string& err) {
	std::vector<std::string> w = words(spec);
	if (w.size() != 2) {
		err = "seek: a recording and its cue table";
		return false;
	}
	Pcm s;
	std::vector<std::vector<long>> rows;
	if (!read_audio(rd, w[0], pk.rate, s, err) || !read_rows(rd, w[1], rows, err)) return false;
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
		pk.mid[set].push_back(Pcm(s.begin() + at[k], s.begin() + at[k+1]));
	}
	return true;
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
	auto num = [&](const char* key, double def) -> double {
		auto it = kv.find(key);
		double v;
		if (it == kv.end()) return def;
		if (!to_num(it->second, &v)) {
			if (err.empty()) err = std::string("pack.conf: ") + key + " is no number";
			return def;
		}
		return v;
	};
	err.clear();
	name = kv["name"];
	author = kv["author"];
	rate = (int)num("rate", 44100);
	if ((rate < 8000) || (rate > 192000)) err = "pack.conf: rate";
	std::string sIn = need("steps.in"), sOut = need("steps.out"), mIn = need("seek.in"), mOut = need("seek.out");
	std::string ms = need("motor.start"), ml = need("motor.loop"), me = need("motor.end");
	std::string di = need("disk.in"), dout = need("disk.out");
	double seekMs = num("seek.ms", 6);
	gain[PART_HEAD] = db(num("gain.head", 0));
	gain[PART_MOTOR] = db(num("gain.motor", 0));
	gain[PART_DISK] = db(num("gain.disk", 0));
	level = db(num("level", 0));
	if (!err.empty()) return false;
	if (!read_steps(rd, sIn, *this, DIR_IN, err) || !read_steps(rd, sOut, *this, DIR_OUT, err)
			|| !read_seek(rd, mIn, *this, DIR_IN, err) || !read_seek(rd, mOut, *this, DIR_OUT, err)
			|| !read_audio(rd, ms, rate, motorStart, err) || !read_audio(rd, ml, rate, motorLoop, err)
			|| !read_audio(rd, me, rate, motorEnd, err)
			|| !read_audio(rd, di, rate, diskIn, err) || !read_audio(rd, dout, rate, diskOut, err))
		return false;
	tracks = (int)head[DIR_IN].size();
	if ((tracks < 1) || ((int)head[DIR_OUT].size() != tracks) || ((int)mid[DIR_IN].size() != tracks)
			|| ((int)mid[DIR_OUT].size() != tracks)) {
		err = "the steps and the seek's pieces do not count the same tracks";
		return false;
	}
	if (motorLoop.empty()) {
		err = ml + ": empty";
		return false;
	}
	lat = 0;
	for (int s = 0; s < 2; s++)
		for (const Pcm& h : head[s])
			lat = std::max(lat, (int)h.size());
	// a step of the recorded seek and a little: the steps of a seek at its rate never miss it
	chainIv = (int)(rate * (seekMs + 0.2) / 1000);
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
		} else if ((w[0] == "peak") && (v.size() == 3) && (v[0] > 0) && (v[0] < rate / 2) && (v[2] > 0)) {
			bq.push_back(bq_peak(v[0], rate, v[1], v[2]));
		} else if ((w[0] == "echo") && (v.size() == 2) && (v[0] > 0) && (v[0] < 50)) {
			Echo e = {std::max(1, (int)lround(v[0] * rate / 1000)), (float)v[1]};
			most = std::max(most, e.delay);
			echo.push_back(e);
		} else if ((w[0] == "gain") && (v.size() == 1)) {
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
		int m = (int)hist.size() - 1;
		hist[pos & m] = x;
		float y = x;
		for (const Echo& e : echo) y += e.gain * hist[(pos - e.delay) & m];
		pos++;
		x = y;
	}
	return x * gain;
}

// --- the head

int HeadLayer::sidx(int t, int dir) const {
	int k = (dir > 0) ? t : pk->tracks - t;
	return std::max(0, std::min(pk->tracks - 1, k));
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
}

// the first piece of a join; its first sample against the piece before, for the tests
void HeadLayer::start(const Pcm* p, int from, int kind) {
	if (joins && (prevLast != 0x7fffffff) && (from < (int)p->size()))
		joins->push_back({prevLast, (*p)[from]});
	cur.p = p;
	cur.pos = from;
	cur.end = (int)p->size();
	state = (decltype(state))kind;
}

const Pcm& HeadLayer::front_head() const {
	int dir = q.front().dir;
	return pk->head[(dir > 0) ? DIR_IN : DIR_OUT][sidx(track, dir)];
}

int HeadLayer::front_lead() const {
	int dir = q.front().dir;
	return pk->lead[(dir > 0) ? DIR_IN : DIR_OUT][sidx(track, dir)];
}

void HeadLayer::take_mid() {
	if (q.empty()) {			// its step was let go (place): the head just ends
		state = IDLE;
		return;
	}
	Step s = q.front();
	q.pop_front();
	frontBegun = false;
	int k = sidx(track, s.dir), set = (s.dir > 0) ? DIR_IN : DIR_OUT;
	track += s.dir;
	if (track < 0) track = 0;
	lastSet = set;
	lastK = k;
	if (ring.live() && (ringFade < 0)) ringFade = RING_CUT;	// a mid cuts the ring short
	ringThen = nullptr;
	start(&pk->mid[set][k], 0, MID);
	played++;
}

void HeadLayer::after_mid(long long now) {
	// steps too far behind (faster than the seek, a turbo's burst) are let go, all but one
	while ((q.size() > 1) && !frontBegun && (q.front().t + pk->lat < now - pk->lagCap)) {
		track += q.front().dir;
		if (track < 0) track = 0;
		q.pop_front();
		dropped++;
	}
	if (!q.empty() && !frontBegun && ((q.front().iv <= pk->chainIv) || (q.front().t + pk->lat <= now))) {
		chained++;
		take_mid();
		return;
	}
	start(&pk->tail[lastSet][lastK], 0, TAIL);
}

// the front step's head, when its time comes and the step before does not run into it
void HeadLayer::maybe_head(long long now) {
	if (q.empty() || frontBegun) return;
	long long n = q.front().t + pk->lat;
	long long s = n - (long long)front_head().size();
	if (now < s + front_lead()) return;		// its zeros are not waited through
	if (state == HEAD) return;			// a head for the step before: chained after it
	if ((state == MID) && ((q.front().iv <= pk->chainIv) || (now + (cur.end - cur.pos) >= n))) return;
	int skip = (int)std::min<long long>(now - s, front_lead());
	if ((state == MID) || (state == TAIL)) {	// the step before rings on under the head
		ring = cur;
		ringFade = -1;
		ringThen = (state == MID) ? &pk->tail[lastSet][lastK] : nullptr;
		separate++;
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
			take_mid();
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
		ring.p = ringThen;
		ring.pos = 0;
		ring.end = (int)ringThen->size();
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
	after = nullptr;
	late = 0;
	loopFrom = 0;
}

// where in the loop the start's end goes on best, near a point: the last samples of the
// start against those before each place, the closest
int MotorLayer::loop_entry(int near) const {
	const Pcm& st = pk->motorStart;
	const Pcm& lp = pk->motorLoop;
	enum {CTX = 24, SPAN = 2000};
	int n = (int)lp.size();
	if ((n < 2 * SPAN) || ((int)st.size() < CTX)) return 0;
	int best = 0;
	double bestErr = -1;
	for (int p = near - SPAN; p < near + SPAN; p++) {
		int at = ((p % n) + n) % n;
		if (at < CTX) continue;
		double e = 0;
		for (int k = 1; k <= CTX; k++) {
			double d = (double)st[st.size() - k] - lp[at - k];
			e += d * d;
		}
		if ((bestErr < 0) || (e < bestErr)) {
			bestErr = e;
			best = at;
		}
	}
	return best;
}

// engine3's cut: the first sign change from i, then the quietest sample within 50 of it
int MotorLayer::cut_from(const Pcm& s, int i) const {
	if (i >= (int)s.size()) return i;
	if (abs(s[i]) <= 2) return i;
	int j = -1;
	for (int x = i; x + 1 < (int)s.size(); x++) {
		int a = s[x], b = s[x+1];
		if (((a <= 0) && (b >= 0)) || ((a >= 0) && (b <= 0))) {
			j = x - i + 1;
			break;
		}
	}
	if (j < 0) return (int)s.size() - 1;
	int lo = std::max(0, j - 50), hi = std::min((int)s.size() - 1 - i, j + 50), best = lo;
	for (int x = lo; x <= hi; x++)
		if (abs(s[i + x]) < abs(s[i + best])) best = x;
	return i + best;
}

void MotorLayer::splice(const Pcm* to, int st) {
	if (!cur.live()) {
		cur.p = to;
		cur.pos = 0;
		cur.end = (int)to->size();
		state = (decltype(state))st;
		after = nullptr;
		return;
	}
	cur.end = std::max(cur.pos, cut_from(*cur.p, cur.pos)) + 1;
	after = to;
	afterState = st;
	state = (decltype(state))st;
}

float MotorLayer::next() {
	if (((state == START) || (state == RUN)) && !on && !after) {
		splice(&pk->motorEnd, END);
	} else if ((state == END) && on && !after) {
		splice(&pk->motorStart, START);
	} else if ((state == OFF) && on) {
		if (late > 0) {			// a second drive spins up a little after the first
			late--;
			return 0;
		}
		cur.p = &pk->motorStart;
		cur.pos = 0;
		cur.end = (int)pk->motorStart.size();
		state = START;
	}
	while (!cur.live()) {
		if (after) {
			cur.p = after;
			cur.pos = 0;
			cur.end = (int)after->size();
			after = nullptr;
			continue;
		}
		if ((state == START) || (state == RUN)) {
			if (!on) {
				state = OFF;
				return 0;
			}
			cur.p = &pk->motorLoop;
			cur.pos = (state == START) ? loopFrom : 0;	// the first pass, after the start
			cur.end = (int)pk->motorLoop.size();
			state = RUN;
			continue;
		}
		state = OFF;
		cur.p = nullptr;
		return 0;
	}
	return (*cur.p)[cur.pos++];
}

// --- the disk

void OneShots::add(const Pcm* p) {
	Seg s;
	s.p = p;
	s.end = (int)p->size();
	q.push_back(s);
}

float OneShots::next() {
	while (!q.empty() && !q.front().live()) q.pop_front();
	if (q.empty()) return 0;
	return (*q.front().p)[q.front().pos++];
}

// --- the engine

Engine* Engine::load(const FileReader& rd, std::string& err) {
	Engine* e = new Engine;
	if (!e->pk.load(rd, err)) {
		delete e;
		return nullptr;
	}
	for (Drive& d : e->drv_) {
		d.head.pk = &e->pk;
		d.motor.pk = &e->pk;
	}
	e->set_rate(e->pk.rate);
	return e;
}

void Engine::step(int drv, int dir, int count) {
	if ((drv < 0) || (drv >= DSND_DRIVES) || !dir) return;
	for (int i = 0; i < count; i++)
		drv_[drv].head.step(now, (dir > 0) ? 1 : -1);
	quiet = 0;
}

void Engine::motor(int drv, bool on) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	MotorLayer& m = drv_[drv].motor;
	if (on && !m.on) {
		// others already on: this one is heard as a drive of its own, its start a little
		// late and its loop at another point - the same recording on the same sample
		// would be one drive twice as loud
		int others = 0;
		for (int i = 0; i < DSND_DRIVES; i++)
			if ((i != drv) && drv_[i].motor.on) others++;
		// 52.5 ms puts the second's hum (about 80 Hz in fdd525's loop) out of step with
		// the first's, neither with it nor against it: two drives sum to +3 dB, as two
		// real ones; 55 ms, against it, gave +1 dB in a case and 50 ms, with it, +4.4
		static const int lateTenthMs[DSND_DRIVES] = {0, 525, 900, 1250};
		static const double loopAt[DSND_DRIVES] = {0, 0.5, 0.25, 0.75};
		m.late = others ? pk.rate * lateTenthMs[others] / 10000 : 0;
		m.loopFrom = others ? m.loop_entry((int)(pk.motorLoop.size() * loopAt[others])) : 0;
	}
	m.on = on;
	quiet = 0;
}

void Engine::disk(int drv, bool in) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	drv_[drv].disk.add(in ? &pk.diskIn : &pk.diskOut);
	quiet = 0;
}

void Engine::place(int drv, int trk) {
	if ((drv < 0) || (drv >= DSND_DRIVES)) return;
	HeadLayer& h = drv_[drv].head;
	h.q.clear();
	h.frontBegun = false;
	if (h.state == HeadLayer::HEAD) h.state = HeadLayer::TAIL;	// a head sounding plays out, its step gone
	h.track = std::max(0, trk);
}

void Engine::silence() {
	for (Drive& d : drv_) {
		d.head.clear();
		bool on = d.motor.on;
		d.motor.clear();
		d.motor.on = on;	// what the drive does stays: heard again from its start
		d.disk.clear();
	}
	for (Chain& c : pk.chain) c.clear();
	memset(hist, 0, sizeof(hist));
	quiet = QUIET_AFTER + 1;
}

void Engine::set_case(bool on) {
	if (on == caseOn) return;
	caseOn = on;
	for (Chain& c : pk.chain) c.clear();
}

void Engine::set_rate(int rate) {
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
	float part[PARTS] = {0, 0, 0};
	bool any = false;
	for (Drive& d : drv_) {
		if (!d.head.idle()) {
			part[PART_HEAD] += d.head.next(now);
			any = true;
		}
		if (!d.motor.idle()) {
			part[PART_MOTOR] += d.motor.next();
			any = true;
		}
		if (!d.disk.idle()) {
			part[PART_DISK] += d.disk.next();
			any = true;
		}
	}
	now++;
	if (!any) {
		// the filters ring out, then rest: nothing to make until something sounds again
		if (quiet < (1 << 30)) quiet++;
		if (quiet == QUIET_AFTER + 1)
			for (Chain& c : pk.chain) c.clear();
		if (quiet > QUIET_AFTER) return 0;
	} else {
		quiet = 0;
	}
	float v = 0;
	for (int i = 0; i < PARTS; i++) {
		float x = part[i] * pk.gain[i];
		v += caseOn ? pk.chain[i].run(x) : x;
	}
	return v * pk.level;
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
	for (long long i = 0; i < n; i++)
		next();
}

}
