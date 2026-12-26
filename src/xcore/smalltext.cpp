#include "smalltext.h"

#include <stdlib.h>
#include <string.h>
#include <algorithm>

#ifndef STXT_LAB
#include <QFile>
#include "xcore.h"
#include "../libxpeccy/xlog.h"
#endif

#define STXT_W		256
#define STXT_H		192
#define STXT_COLS	(STXT_W / 8)
#define STXT_ROWS	(STXT_H / 8)
#define STXT_BANDS	(STXT_H - 7)	// 8-line bands, one from every line
#define STXT_PHASES	8		// room for every phase of the widest font

static uint64_t stxt_hash(const uint8_t* k) {
	uint64_t h = 0xcbf29ce484222325ULL;
	for (int i = 0; i < 8; i++) {
		h ^= k[i];
		h *= 0x100000001b3ULL;
	}
	return h;
}

static uint32_t rd32(const unsigned char* p) {
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const unsigned char* p) {
	return rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

#define STXT_TWIN	16		// a twin in a file: 8 rows of two bytes

// a twin's 8 rows as the file has them: 16-bit rows, the half-dots from bit 15
static const unsigned char* rd_rows(const unsigned char* p, uint16_t* rows) {
	for (int i = 0; i < 8; i++, p += 2)
		rows[i] = (uint16_t)(p[0] | (p[1] << 8));
	return p;
}

static bool by_key(const stxtGlyph& a, const stxtGlyph& b) {
	return a.key < b.key;
}

static bool by_shared_key(const stxtShared& a, const stxtShared& b) {
	return a.key < b.key;
}

// in a sorted list (rules' replacements, alts)
static const stxtGlyph* find_sorted(const std::vector<stxtGlyph>& v, uint64_t key) {
	stxtGlyph probe;
	probe.key = key;
	std::vector<stxtGlyph>::const_iterator it = std::lower_bound(v.begin(), v.end(), probe, by_key);
	return ((it != v.end()) && (it->key == key)) ? &*it : NULL;
}

static uint32_t index_slot(uint64_t key, uint32_t mask) {
	return (uint32_t)(key ^ (key >> 29)) & mask;
}

static void build_index(stxtFont& f) {
	uint32_t size = 16;
	while (size < 2 * f.glyphs.size()) size <<= 1;
	f.index.assign(size, 0);
	for (size_t i = 0; i < f.glyphs.size(); i++) {
		uint32_t s = index_slot(f.glyphs[i].key, size - 1);
		while (f.index[s]) s = (s + 1) & (size - 1);
		f.index[s] = (uint32_t)i + 1;
	}
}

// a font's glyph by its key (the reader asks for every cell of every phase: a hash, not a search)
static const stxtGlyph* find_glyph(const stxtFont& f, uint64_t key) {
	if (f.index.empty()) return NULL;
	const uint32_t mask = (uint32_t)f.index.size() - 1;
	for (uint32_t s = index_slot(key, mask); f.index[s]; s = (s + 1) & mask) {
		const stxtGlyph* g = &f.glyphs[f.index[s] - 1];
		if (g->key == key) return g;
	}
	return NULL;
}

bool xSmallText::loaded() const {
	for (int i = 0; i < STXT_FONTS; i++)
		if (fonts[i].pitch) return true;
	return false;
}

bool xSmallText::load(const unsigned char* data, size_t size) {
	const unsigned char* end = data + size;
	if ((size < 16) || memcmp(data, "XPST", 4) || (data[4] < 1) || (data[4] > 4)) return false;
	int pitch = data[5];
	if ((pitch < 4) || (pitch > 6)) return false;
	if ((pitch == 4) && (data[4] < 4)) return false;	// 4 dots before version 4: a row one byte, the letter a half-dot early
	uint32_t nglyph = rd32(data + 8);
	uint32_t nrule = rd32(data + 12);
	const unsigned char* p = data + 16;
	stxtFont fnt;
	fnt.pitch = pitch;
	if ((size_t)(end - p) < (size_t)nglyph * (8 + STXT_TWIN)) return false;
	fnt.glyphs.resize(nglyph);
	for (uint32_t i = 0; i < nglyph; i++) {
		fnt.glyphs[i].key = rd64(p);
		fnt.glyphs[i].script = 0;
		fnt.glyphs[i].wide = false;
		p = rd_rows(p + 8, fnt.glyphs[i].rows);
	}
	std::sort(fnt.glyphs.begin(), fnt.glyphs.end(), by_key);
	for (uint32_t i = 0; i < nrule; i++) {
		if (end - p < 16 + STXT_TWIN) return false;
		stxtRule r;
		r.after = rd64(p);
		r.mask = p[8];
		r.keep = p[9];
		int nexc = p[10] | (p[11] << 8);
		uint32_t nrep = rd32(p + 12);
		p = rd_rows(p + 16, r.rows);
		if ((size_t)(end - p) < (size_t)nexc * 8 + (size_t)nrep * (8 + STXT_TWIN)) return false;
		for (int k = 0; k < nexc; k++, p += 8)
			r.except.push_back(rd64(p));
		r.repl.resize(nrep);
		for (uint32_t k = 0; k < nrep; k++) {
			r.repl[k].key = rd64(p);
			p = rd_rows(p + 8, r.repl[k].rows);
		}
		std::sort(r.repl.begin(), r.repl.end(), by_key);
		fnt.rules.push_back(r);
	}
	if (data[4] >= 2) {
		// version 2: each glyph's alphabet, and the other twin of a glyph drawn both ways
		if (end - p < 4) return false;
		uint32_t nscript = rd32(p);
		p += 4;
		for (uint32_t i = 0; i < nscript; i++) {
			if (end - p < 9) return false;
			stxtGlyph probe;
			probe.key = rd64(p);
			const uint8_t cls = p[8] & 0x7f;
			const bool wide = (p[8] & 0x80) != 0;	// bit 7: a proportional font's wide letter
			p += 9;
			std::vector<stxtGlyph>::iterator it = std::lower_bound(fnt.glyphs.begin(), fnt.glyphs.end(), probe, by_key);
			if ((it != fnt.glyphs.end()) && (it->key == probe.key)) {
				it->script = cls;
				it->wide = wide;
			}
			if ((cls == 3) || (cls == 4)) {
				if (end - p < STXT_TWIN) return false;
				p = rd_rows(p, probe.rows);
				probe.script = cls;
				fnt.alts.push_back(probe);
			}
		}
		std::sort(fnt.alts.begin(), fnt.alts.end(), by_key);
	}
	if (data[4] >= 3) {
		// version 3: glyphs fonts read as different letters, a twin per reading and the keys of its fonts
		if (end - p < 4) return false;
		uint32_t nshared = rd32(p);
		p += 4;
		for (uint32_t i = 0; i < nshared; i++) {
			if (end - p < 9) return false;
			stxtShared sh;
			sh.key = rd64(p);
			const int nread = p[8];
			p += 9;
			for (int k = 0; k < nread; k++) {
				if (end - p < STXT_TWIN + 2) return false;
				stxtReading rd;
				p = rd_rows(p, rd.rows);
				const int nw = p[0] | (p[1] << 8);
				p += 2;
				if (end - p < nw * 8) return false;
				for (int w = 0; w < nw; w++, p += 8)
					rd.witness.push_back(rd64(p));
				std::sort(rd.witness.begin(), rd.witness.end());
				sh.readings.push_back(rd);
			}
			fnt.shared.push_back(sh);
		}
		std::sort(fnt.shared.begin(), fnt.shared.end(), by_shared_key);
	}
	build_index(fnt);
	fonts[pitch - 4] = fnt;
	lastIn.clear();
	work.reset();		// its lookups point into the fonts
	return true;
}

namespace {

struct Cell {
	int x;		// -1: the left edge cell, a letter the screen's edge cuts by its gap column, drawn from half-dot 2
	uint8_t key[8];
	uint64_t hash;
	uint16_t rows[8];
	int split;		// columns before split read with flipL, from it with flipR (inverted: inverse text, a picture)
	bool flipL;
	bool flipR;
	uint64_t glyph;		// the key of the glyph found (flipped as found)
	uint8_t script;		// its stxtGlyph::script; 0 once a pair rule redrew the cell
	bool same;		// the twin is the glyph doubled
	bool open;		// the top or bottom line blank, as a letter's is
	bool gap;		// the gap column blank, as most letters' is
	bool wide;		// its stxtGlyph::wide
};

// a cell's column i read inverted
bool flip_at(const Cell& c, int i) {
	return (i < c.split) ? c.flipL : c.flipR;
}

struct Screen {
	uint8_t dot[STXT_H][STXT_W];		// 1: not the paper of its 8x8 cell
	uint64_t bits[STXT_H][STXT_W / 64 + 1];	// dot as bits from bit 63 of word 0, a zero word after
	uint64_t bandBits[STXT_BANDS][STXT_W / 64 + 1];	// the 8 lines of a band ORed: a blank cell skipped at once
	uint32_t paper[STXT_ROWS][STXT_COLS];
	uint32_t ink[STXT_ROWS][STXT_COLS];
	bool inked[STXT_ROWS][STXT_COLS];	// the cell has a second colour
	bool other[STXT_ROWS][STXT_COLS];	// a dot of a layer left alone (redraw's mask): read blank, never drawn on
	uint32_t rowInk[STXT_ROWS];
	bool rowInked[STXT_ROWS];
};

// one phase of one band in one font: the cells known, and the x of those not
struct Scan {
	bool done;
	int unknown;
	int unknownX[STXT_W / 4];
	std::vector<Cell> cells;
};

// a cell's lookup, by its key and where the 8x8 grid splits it: the glyph found and the try that found it
struct Found {
	uint64_t tag;
	const stxtGlyph* g;
	uint8_t t;
	bool valid;
};

#define STXT_FOUND	4096

struct Run {
	int from, to, ph;
	size_t first, end;		// in Mixed::all
};

// read_mixed's lists, kept between calls
struct Mixed {
	std::vector<Cell> all, in;
	std::vector<Run> runs;
	std::vector<int> most, before;
	std::vector<const Run*> pick;
	std::vector<uint64_t> kinds;
	std::vector<std::pair<int, int> > gaps;
};

}

struct xStxtWork {
	Screen s;
	Scan scans[STXT_FONTS][STXT_BANDS][STXT_PHASES];	// this frame's, made on first use
	Found found[STXT_FONTS][STXT_FOUND];	// lookups, for every frame: a screen repeats its cells
	Mixed mixed;
	std::vector<Cell> cells, mine;
	std::vector<std::vector<Cell> > best;
	std::vector<const stxtFont*> bestFont;
	std::vector<int> weight, most, chosen;
	std::vector<bool> taken;
	std::vector<uint64_t> shown, kinds;
};

namespace {

bool by_x(const Cell& a, const Cell& b) {
	return a.x < b.x;
}

int ones(uint8_t v) {
	v = (uint8_t)(v - ((v >> 1) & 0x55));
	v = (uint8_t)((v & 0x33) + ((v >> 2) & 0x33));
	return (v + (v >> 4)) & 0x0f;
}

// the 64 dots of a line from x on, from bit 63; x = -1 (the left edge cell): the dot left of the screen blank
uint64_t dots_from(const uint64_t* b, int x) {
	if (x < 0) return b[0] >> 1;
	const int w = x >> 6;
	const int sh = x & 63;
	return sh ? ((b[w] << sh) | (b[w + 1] >> (64 - sh))) : b[w];
}

// the cell of pitch p at x of the band at line y, a byte a line from bit 7; its dots
int cell_key(const Screen& s, int y, int x, int p, uint8_t* key) {
	const uint8_t mask = (uint8_t)(0xff00 >> p);
	int n = 0;
	for (int r = 0; r < 8; r++) {
		const uint64_t v = dots_from(s.bits[y + r], x);
		key[r] = (uint8_t)(v >> 56) & mask;
		n += ones(key[r]);
	}
	return n;
}

// cells the font does not have that a row may hold side by side (a mouse pointer over the text)
#define STXT_UNKNOWN 4

// the cells of the band at phase ph, those of a stray dot or nearly full left out; made once a frame
const Scan& scan_row(xStxtWork& w, const stxtFont& f, int y, int ph) {
	Scan& sc = w.scans[f.pitch - 4][y][ph];
	if (sc.done) return sc;
	sc.done = true;
	const Screen& s = w.s;
	const int p = f.pitch;
	const uint8_t full = (uint8_t)(((1 << p) - 1) << (8 - p));
	static const uint8_t flips[4][2] = {{0, 0}, {1, 1}, {0, 1}, {1, 0}};
	sc.unknown = 0;
	sc.cells.clear();
	// the last phase from x = -1, the left edge cell: a gap-last font's line from column 0, its gap off screen
	for (int x = (ph == p - 1) ? -1 : ph; x + p <= STXT_W; x += p) {
		if (!(dots_from(s.bandBits[y], x) >> (64 - p))) continue;
		Cell c;
		c.x = x;
		int n = cell_key(s, y, x, p, c.key);
		if ((n < 3) || (n > 8 * p - 3)) continue;
		if ((x < 0) && c.key[0] && c.key[7]) continue;		// a left edge cell inked top and bottom: a block or a frame, not a letter
		c.hash = stxt_hash(c.key);
		c.split = ((x + p - 1) / 8 != x / 8) ? 8 - (x % 8) : p;
		const uint8_t right = (uint8_t)(full & (0xff >> c.split));
		const int tries = (c.split < p) ? 4 : 2;
		const uint64_t tag = c.hash ^ ((uint64_t)c.split * 0x9e3779b97f4a7c15ULL);
		Found& fd = w.found[p - 4][(tag ^ (tag >> 32)) & (STXT_FOUND - 1)];
		const stxtGlyph* g = NULL;
		uint8_t k[8];
		if (fd.valid && (fd.tag == tag)) {
			g = fd.g;
			const int t = fd.t;
			const uint8_t m = (uint8_t)((flips[t][0] ? (full & ~right) : 0) | (flips[t][1] ? right : 0));
			for (int r = 0; r < 8; r++) k[r] = c.key[r] ^ m;
			c.flipL = flips[t][0];
			c.flipR = flips[t][1];
		} else {
			int t = 0;
			for (; !g && (t < tries); t++) {
				const uint8_t m = (uint8_t)((flips[t][0] ? (full & ~right) : 0) | (flips[t][1] ? right : 0));
				for (int r = 0; r < 8; r++) k[r] = c.key[r] ^ m;
				g = find_glyph(f, m ? stxt_hash(k) : c.hash);
				c.flipL = flips[t][0];
				c.flipR = flips[t][1];
			}
			fd.tag = tag;
			fd.g = g;
			fd.t = (uint8_t)(t - 1);
			fd.valid = true;
		}
		if (!g) {
			if (x >= 0) sc.unknownX[sc.unknown++] = x;		// an unknown left edge cell is passed over: no band refused for it
			continue;
		}
		memcpy(c.rows, g->rows, sizeof(c.rows));
		c.glyph = g->key;
		c.script = g->script;
		c.wide = g->wide;
		c.same = true;
		for (int r = 0; r < 8; r++) {
			uint16_t d = 0;
			for (int i = 0; i < p; i++)
				if (k[r] & (0x80 >> i)) d |= (uint16_t)(0xc000 >> (2 * i));
			c.same = c.same && (d == g->rows[r]);
		}
		c.open = !k[0] || !k[7];
		c.gap = true;
		for (int r = 0; r < 8; r++) c.gap = c.gap && !(k[r] & 0x80);
		sc.cells.push_back(c);
	}
	return sc;
}

// cells inked on three lines or more, as a letter is (not a bar's edge or a dash); drawn: not doubled either
int letters_in(const Cell* c, size_t n, bool drawn = false) {
	int letters = 0;
	for (size_t i = 0; i < n; i++) {
		int lines = 0;
		for (int r = 0; r < 8; r++) lines += (c[i].key[r] != 0);
		if ((lines > 2) && !(drawn && c[i].same)) letters++;
	}
	return letters;
}

// a reading's cells less a left edge cell: a tie with another phase keeps the earlier one
int weighed(const std::vector<Cell>& c) {
	return (int)c.size() - ((!c.empty() && (c[0].x < 0)) ? 1 : 0);
}

// the band at phase ph: its unknown cells (0: read whole), -1 if more than a pointer's; seen: known; stop: met
int read_row(xStxtWork& w, const stxtFont& f, int y, int ph, bool wide, std::vector<Cell>& cells, int* seen,
	bool* stop) {
	const int p = f.pitch;
	const Scan& sc = scan_row(w, f, y, ph);
	cells = sc.cells;
	*seen = (int)cells.size();
	for (const Cell& c : cells) *stop = *stop || (c.script == 6);
	// the left edge cell before an unknown one is a wide letter's left part (Cyrillic De): the band reads without it
	if ((cells.size() > 1) && (cells[0].x < 0) && sc.unknown && (sc.unknownX[0] < cells[1].x)) cells.erase(cells.begin());
	if (letters_in(cells.data(), cells.size()) < 2) cells.clear();		// bar edges only: no text
	if (!sc.unknown) return 0;
	if (cells.size() < 4 * STXT_UNKNOWN) return -1;
	int inside = 0;
	int first = -1, last = -1;
	for (int i = 0; i < sc.unknown; i++) {
		if (wide && ((sc.unknownX[i] < cells.front().x) || (sc.unknownX[i] > cells.back().x))) continue;
		if (first < 0) first = sc.unknownX[i];
		last = sc.unknownX[i];
		inside++;
	}
	if ((inside > STXT_UNKNOWN) || (inside && (last - first >= STXT_UNKNOWN * p))) return -1;
	return sc.unknown;
}

// a band read in pieces knows this many cells over its phases at least
#define STXT_PIECES_SEEN 6
// a piece: this many letters side by side at one phase
#define STXT_PIECE 3
// a row in pieces: letters in all, letters not doubled, glyphs different (not a logo's strokes or shades)
#define STXT_PIECES_READ 12
#define STXT_PIECES_DRAWN 4
#define STXT_PIECES_KINDS 6

// a band printed in pieces at different phases: the places of ink left (columns in *inkLeft), -1 if no text
int read_mixed(xStxtWork& w, const stxtFont& f, int y, std::vector<Cell>& cells, int* inkLeft) {
	const Screen& s = w.s;
	Mixed& m = w.mixed;
	const int p = f.pitch;
	bool colInk[STXT_W];
	for (int x = 0; x < STXT_W; x++) {
		bool d = false;
		for (int r = 0; r < 8; r++) d |= (s.dot[y + r][x] != 0);
		colInk[x] = d;
	}
	const Scan* phase[STXT_PHASES];
	for (int ph = 0; ph < p; ph++) phase[ph] = &scan_row(w, f, y, ph);
	m.all.clear();
	m.runs.clear();
	for (int ph = 0; ph < p; ph++) {
		const std::vector<Cell>& got = phase[ph]->cells;
		const int unknown = phase[ph]->unknown;
		const int* unknownX = phase[ph]->unknownX;
		int u = 0;
		for (size_t i = 0; i < got.size(); ) {
			size_t j = i + 1;
			while ((u < unknown) && (unknownX[u] < got[i].x)) u++;
			while ((j < got.size()) && !((u < unknown) && (unknownX[u] < got[j].x))) j++;
			const size_t e0 = (got[i].x < 0) ? 1 : 0;		// the left edge cell is no letter of a piece
			if (letters_in(&got[i] + e0, j - i - e0) >= STXT_PIECE) {
				Run r = {got[i].x, got[j - 1].x + p, ph, m.all.size(), m.all.size() + (j - i)};
				m.all.insert(m.all.end(), got.begin() + i, got.begin() + j);
				m.runs.push_back(r);
			}
			i = j;
		}
	}
	cells.clear();
	if (m.runs.size() < 2) return -1;
	// weighted interval scheduling
	std::sort(m.runs.begin(), m.runs.end(), [](const Run& a, const Run& b) { return a.to < b.to; });
	const size_t n = m.runs.size();
	m.most.assign(n + 1, 0);
	m.before.assign(n, 0);
	for (size_t i = 0; i < n; i++) {
		int k = (int)i;
		while ((k > 0) && (m.runs[k - 1].to > m.runs[i].from)) k--;
		m.before[i] = k;
		// a piece from the left edge cell weighs a cell less: one as long at another phase is the reading
		const int edge = (m.all[m.runs[i].first].x < 0) ? 1 : 0;
		m.most[i + 1] = std::max(m.most[i], (int)(m.runs[i].end - m.runs[i].first) - edge + m.most[k]);
	}
	m.pick.clear();
	for (size_t i = n; i > 0; ) {
		const Run& r = m.runs[i - 1];
		if (m.most[i] == m.most[i - 1]) {
			i--;
			continue;
		}
		m.pick.push_back(&r);
		i = m.before[i - 1];
	}
	std::vector<const Run*>& pick = m.pick;
	bool phases = false;
	for (const Run* r : pick) phases |= (r->ph != pick.front()->ph);
	if (!phases) return -1;
	// the phase changes at a space, at ink no piece reads or at a wide letter read whole - not between letters
	std::sort(pick.begin(), pick.end(), [](const Run* a, const Run* b) { return a->from < b->from; });
	for (size_t i = 1; i < pick.size(); i++) {
		if (pick[i]->ph == pick[i - 1]->ph) continue;
		int blank = 0, ink = 0, mostBlank = 0, mostInk = 0;
		for (int x = pick[i - 1]->to; x < pick[i]->from; x++) {
			blank = colInk[x] ? 0 : blank + 1;
			ink = colInk[x] ? ink + 1 : 0;
			mostBlank = std::max(mostBlank, blank);
			mostInk = std::max(mostInk, ink);
		}
		if ((mostBlank < 2) && !mostInk && m.all[pick[i]->first].gap) return -1;
	}
	bool coveredAt[STXT_W + 1] = {};
	bool* covered = coveredAt + 1;		// from x = -1, the left edge cell
	for (const Run* r : pick) {
		for (int x = r->from; x < r->to; x++) covered[x] = true;
		cells.insert(cells.end(), m.all.begin() + r->first, m.all.begin() + r->end);
	}
	std::sort(cells.begin(), cells.end(), by_x);
	if ((letters_in(cells.data(), cells.size()) < STXT_PIECES_READ) ||
		(letters_in(cells.data(), cells.size(), true) < STXT_PIECES_DRAWN)) return -1;
	m.kinds.clear();
	int open = 0, gap = 0;
	for (const Cell& c : cells) {
		m.kinds.push_back(c.glyph);
		open += c.open;
		gap += c.gap;
	}
	if ((4 * open < 3 * (int)cells.size()) || (4 * gap < 3 * (int)cells.size())) return -1;
	std::sort(m.kinds.begin(), m.kinds.end());
	if (std::unique(m.kinds.begin(), m.kinds.end()) - m.kinds.begin() < STXT_PIECES_KINDS) return -1;
	// between the pieces and past them, a run of ink to two blank columns: read where one phase knows all of it
	m.gaps.clear();
	m.gaps.push_back(std::make_pair(-1, pick.front()->from));		// the left edge cell may start it
	for (size_t i = 1; i < pick.size(); i++) m.gaps.push_back(std::make_pair(pick[i - 1]->to, pick[i]->from));
	m.gaps.push_back(std::make_pair(pick.back()->to, (int)STXT_W));
	for (const std::pair<int, int>& gp : m.gaps) {
		const int g0 = gp.first;
		const int g1 = gp.second;
		for (int a = std::max(g0, 0); a < g1; ) {
			if (!colInk[a]) {
				a++;
				continue;
			}
			int b = a + 1, blank = 0;
			for (; (b < g1) && (blank < 2); b++) blank = colInk[b] ? 0 : blank + 1;
			const int e = b - blank;
			bool filled = false;
			for (int ph = 0; !filled && (ph < p); ph++) {
				m.in.clear();
				bool ok = true;
				for (int u = 0; ok && (u < phase[ph]->unknown); u++) {
					const int ux = phase[ph]->unknownX[u];
					ok = (ux + p <= a) || (ux >= e);
				}
				for (const Cell& c : phase[ph]->cells)
					if ((c.x + p > a) && (c.x < e)) {
						ok = ok && (c.x >= g0) && (c.x + p <= g1);
						for (int x = c.x; ok && (x < c.x + p); x++) ok = !covered[x];
						m.in.push_back(c);
					}
				for (int x = a; ok && (x < e); x++) {
					bool inside = !colInk[x];
					for (const Cell& c : m.in) inside |= (x >= c.x) && (x < c.x + p);
					ok = inside;
				}
				if (!ok || m.in.empty()) continue;
				for (const Cell& c : m.in)
					for (int x = c.x; x < c.x + p; x++) covered[x] = true;
				cells.insert(cells.end(), m.in.begin(), m.in.end());
				filled = true;
			}
			// no one phase (a proportional font): letter by letter, each where its ink starts after a blank column
			for (int x = a; !filled && (x < e); ) {
				if (!colInk[x]) {
					x++;
					continue;
				}
				const Cell* take = NULL;
				for (int ph = 0; !take && (ph < p); ph++)
					for (const Cell& c : phase[ph]->cells) {
						// a letter's cell, its top or bottom line blank: not a frame's side
						if (((c.x != x - 1) && (c.x != x)) || (c.x < g0) || (c.x + p > g1) || !c.open) continue;
						bool free = true;
						for (int k = c.x; free && (k < c.x + p); k++) free = !covered[k];
						if (free) {
							take = &c;
							break;
						}
					}
				if (take) {
					for (int k = take->x; k < take->x + p; k++) covered[k] = true;
					cells.push_back(*take);
					x = take->x + p;
					continue;
				}
				while ((x < e) && colInk[x]) x++;
			}
			a = b;
		}
	}
	std::sort(cells.begin(), cells.end(), by_x);
	// a wide letter cut at its last column: read a column on where the library marks that cell wide
	for (size_t i = 0; i < cells.size(); i++) {
		const Cell& c = cells[i];
		if (!c.gap || c.flipL || c.flipR || (c.x + p >= STXT_W)) continue;
		bool runsOn = false;
		for (int r = 0; r < 8; r++) runsOn |= s.dot[y + r][c.x + p - 1] && s.dot[y + r][c.x + p];
		if (!runsOn) continue;
		const size_t j = i + 1;
		bool drop = false;
		if ((j < cells.size()) && (cells[j].x <= c.x + p)) {
			if (cells[j].x != c.x + p) continue;
			bool bare = true;		// the cell after holds that column alone
			for (int r = 0; r < 8; r++) bare = bare && !(cells[j].key[r] & 0x7f);
			if (!bare) continue;
			drop = true;
		}
		const Cell* whole = NULL;
		for (const Cell& o : phase[(c.x + 1) % p]->cells)
			if (o.x == c.x + 1) whole = &o;
		if (!whole || !whole->wide || whole->flipL || whole->flipR) continue;
		covered[c.x + p] = true;
		cells[i] = *whole;
		if (drop) cells.erase(cells.begin() + j);
	}
	// the ink left: runs of inked columns no piece covers
	int places = 0, left = 0;
	for (int x = 0; x < STXT_W; ) {
		if (!colInk[x] || covered[x]) {
			x++;
			continue;
		}
		int e = x;
		while ((e < STXT_W) && !covered[e] && colInk[e]) e++;
		if (e - x > (STXT_UNKNOWN + 1) * p) return -1;
		places++;
		left += e - x;
		x = e;
	}
	if (2 * left > (int)cells.size() * p) return -1;
	*inkLeft = left;
	return places;
}

// ink of the colour col at line y, i, with another colour beside it (a line, not a bar)
bool line_at(const uint32_t* in, int y, int i, uint32_t col) {
	const uint32_t* r = in + y * STXT_W;
	return (r[i] == col) && (((i > 0) && (r[i - 1] != col)) || ((i + 1 < STXT_W) && (r[i + 1] != col)));
}

// a line of the cell running on two lines past the band: box drawing, left as drawn to meet the next rows
bool runs_on(const Screen& s, const uint32_t* in, int y, const Cell& c, int p) {
	for (int i = std::max(c.x, 0); i < c.x + p; i++) {
		const uint8_t f = flip_at(c, i - c.x) ? 1 : 0;
		const uint32_t ct = in[y * STXT_W + i];
		const uint32_t cb = in[(y + 7) * STXT_W + i];
		if ((y >= 2) && (s.dot[y][i] ^ f) && (s.dot[y + 1][i] ^ f) && line_at(in, y - 1, i, ct) && line_at(in, y - 2, i, ct))
			return true;
		if ((y + 9 < STXT_H) && (s.dot[y + 6][i] ^ f) && (s.dot[y + 7][i] ^ f) && line_at(in, y + 8, i, cb) && line_at(in, y + 9, i, cb))
			return true;
	}
	return false;
}

// a cell left as the machine drew it: box drawing, or one over a layer left alone
bool kept(const Screen& s, const uint32_t* in, int y, const Cell& c, int p) {
	if (runs_on(s, in, y, c, p)) return true;
	const int ca = c.x / 8;
	const int cb = (c.x + p - 1) / 8;
	const int ra = y / 8;
	const int rb = (y + 7) / 8;
	return s.other[ra][ca] || s.other[ra][cb] || s.other[rb][ca] || s.other[rb][cb];
}

uint8_t col0_of(const Cell& c) {
	uint8_t col0 = 0;
	for (int k = 0; k < 8; k++) col0 |= (uint8_t)((c.key[k] >> 7) << (7 - k));
	return col0;
}

// a letter over two cells: the rule's twins for the cell before and the cell
void pair_rules(const Screen& s, const stxtFont& f, int y, std::vector<Cell>& cells) {
	if (f.rules.empty()) return;
	const int p = f.pitch;
	std::vector<std::pair<int, size_t> > at;		// x -> index
	std::vector<uint8_t> col0;
	for (size_t i = 0; i < cells.size(); i++) {
		at.push_back(std::make_pair(cells[i].x, i));
		col0.push_back(col0_of(cells[i]));
	}
	for (const stxtRule& r : f.rules) {
		const size_t n = cells.size();
		for (size_t i = 0; i < n; i++) {
			const int x = cells[i].x;
			if ((x < p - 1) || (col0[i] != r.mask)) continue;		// the cell before may be the left edge cell
			if (std::find(r.except.begin(), r.except.end(), cells[i].hash) != r.except.end()) continue;
			uint8_t prev[8];
			cell_key(s, y, x - p, p, prev);
			if (stxt_hash(prev) != r.after) continue;
			// the cell before: the one at x - p, if read; one of another phase over it leaves the pair as read
			size_t j = at.size();
			bool clash = false;
			for (size_t k = 0; k < at.size(); k++) {
				if (at[k].first == x - p) j = k;
				else if ((at[k].first > x - 2 * p) && (at[k].first < x)) clash = true;
			}
			if (clash) continue;
			if (!r.keep) {
				const stxtGlyph* g = find_sorted(r.repl, cells[i].hash);
				if (!g) continue;		// found inverted: not the rule's
				memcpy(cells[i].rows, g->rows, sizeof(cells[i].rows));
				cells[i].flipL = cells[i].flipR = false;
				cells[i].script = 0;
			}
			Cell c;
			c.x = x - p;
			memcpy(c.key, prev, sizeof(prev));
			c.hash = r.after;
			memcpy(c.rows, r.rows, sizeof(c.rows));
			c.split = p;
			c.flipL = c.flipR = false;
			c.glyph = r.after;
			c.script = 0;
			c.same = false;
			c.open = true;
			c.gap = true;
			c.wide = false;
			if (j < at.size()) {
				cells[at[j].second] = c;
			} else {
				cells.push_back(c);
				at.push_back(std::make_pair(c.x, cells.size() - 1));
				col0.push_back(col0_of(c));
			}
		}
	}
}

void count_votes(const Cell* c, size_t n, int* votes) {
	for (size_t i = 0; i < n; i++)
		if ((c[i].script == 1) || (c[i].script == 2)) votes[c[i].script - 1]++;
}

struct Word {
	size_t first, end;
	int vote;		// 0 none or a tie, 1 Latin, 2 Cyrillic
	bool twoWay;
};

// a glyph drawn both ways takes its word's alphabet, else its neighbours', else the screen's; cells by x
void choose(const stxtFont& f, std::vector<Cell>& cells, const int* screen) {
	if (f.alts.empty()) return;
	std::vector<Word> words;
	bool rowVotes = false;
	for (size_t i = 0; i < cells.size(); ) {
		if (cells[i].script == 5) {
			i++;
			continue;
		}
		size_t j = i + 1;
		while ((j < cells.size()) && (cells[j].x == cells[j - 1].x + f.pitch) && (cells[j].script != 5)) j++;
		int v[2] = {0, 0};
		count_votes(&cells[i], j - i, v);
		Word w = {i, j, (v[0] == v[1]) ? 0 : (v[0] > v[1]) ? 1 : 2, false};
		for (size_t k = i; k < j; k++) w.twoWay |= (cells[k].script == 3) || (cells[k].script == 4);
		rowVotes |= (w.vote != 0);
		words.push_back(w);
		i = j;
	}
	const int screenVote = (screen[0] == screen[1]) ? 0 : (screen[0] > screen[1]) ? 1 : 2;
	for (size_t wi = 0; wi < words.size(); wi++) {
		const Word& w = words[wi];
		if (!w.twoWay) continue;
		int want = w.vote;
		if (!want && (w.end - w.first == 1)) {
			want = 2;
		} else if (!want && rowVotes) {
			int left = 0, right = 0;
			for (size_t k = wi; (k > 0) && !left; k--) left = words[k - 1].vote;
			for (size_t k = wi + 1; (k < words.size()) && !right; k++) right = words[k].vote;
			want = (!right || (left == right)) ? left : !left ? right : 0;
		} else if (!want) {
			want = screenVote;
		}
		for (size_t k = w.first; k < w.end; k++) {
			if ((cells[k].script != 3) && (cells[k].script != 4)) continue;
			if (!want || (want == cells[k].script - 2)) continue;
			const stxtGlyph* g = find_sorted(f.alts, cells[k].glyph);
			if (g) memcpy(cells[k].rows, g->rows, sizeof(cells[k].rows));
		}
	}
}

// a left edge cell's twin row folded: half-dot 1, off screen, onto 2 and 2 onto 3 (f not F, o not D)
uint16_t left_fold(uint16_t v) {
	const uint16_t left = (v >> 14) & 1;
	const uint16_t first = ((v >> 13) | (v >> 12)) & 1;
	v &= (uint16_t)~(3u << 12);
	return (uint16_t)(v | (left << 13) | (first << 12));
}

// a twin's row folded: the half-dot past the cell, not to draw, onto the last one and that onto the one before
uint16_t right_fold(uint16_t v, int p) {
	const int at = 15 - 2 * p;		// the bit of the half-dot past the cell
	const uint16_t past = (v >> at) & 1;
	const uint16_t last = ((v >> (at + 1)) | (v >> (at + 2))) & 1;
	v &= (uint16_t)~(7u << at);
	return (uint16_t)(v | (past << (at + 1)) | (last << (at + 2)));
}

// a row's stroke that is the half-dot past the cell alone: the row's end back over the nearest gap two wide, else onto the last
uint16_t tuck(uint16_t v, int p) {
	const int at = 15 - 2 * p;
	if (!((v >> at) & 1) || ((v >> (at + 1)) & 1)) return v;
	for (int k = 1; k < 2 * p - 2; k++) {
		if ((v >> (at + k)) & 3) continue;
		const uint16_t end = v & (uint16_t)(((1u << k) - 1) << at);
		return (uint16_t)((v ^ end) | (end << 1));
	}
	return (uint16_t)((v & ~(1u << at)) | (1u << (at + 1)));
}

// the runs of ink of a twin's row from half-dot from on
int ink_runs(uint16_t v, int from) {
	v &= (uint16_t)((1u << (16 - from)) - 1);
	int n = 0;
	for (uint16_t s = v & (uint16_t)~(v >> 1); s; s &= (uint16_t)(s - 1)) n++;
	return n;
}

// a left edge letter (open) with twin ink off screen is folded, if no row loses a gap (W, M, the Cyrillic sha)
bool folds_left(const Cell& c) {
	if ((c.x >= 0) || !c.open) return false;
	bool cut = false;
	for (int r = 0; r < 8; r++) cut = cut || ((c.rows[r] >> 14) & 1);
	if (!cut) return false;
	for (int r = 0; r < 8; r++)
		if (ink_runs(left_fold(c.rows[r]), 2) != ink_runs(c.rows[r], 1)) return false;
	return true;
}

// a letter (open) with a half-dot past the cell not to draw is folded, if no row loses a gap
bool folds_right(const Cell& c, int p) {
	if (!c.open) return false;
	for (int r = 0; r < 8; r++)
		if (ink_runs(right_fold(c.rows[r], p), 0) != ink_runs(c.rows[r], 0)) return false;
	return true;
}

// the colour behind a cell's strokes in an 8x8 cell: the paper, an inverse cell's ink
uint32_t back_of(const Screen& s, int cy, int cx, bool flip) {
	return (flip && s.inked[cy][cx]) ? s.ink[cy][cx] : s.paper[cy][cx];
}

// the rows of a twin with ink in the half-dot past the cell: bit r for row r
uint8_t past_rows(const Cell& c, int p) {
	uint8_t past = 0;
	for (int r = 0; r < 8; r++) past |= (uint8_t)(((c.rows[r] >> (15 - 2 * p)) & 1) << r);
	return past;
}

// the rows where a cell's half-dot past it is not drawn: off screen, a layer left alone, another background, a stroke there
uint8_t shut_rows(const Screen& s, const uint32_t* in, int y, const Cell& c, int p, const Cell* next) {
	const int ox = c.x + p;
	uint8_t shut = 0;
	for (int r = 0; r < 8; r++) {
		const int cy = (y + r) / 8;
		bool t = (ox >= STXT_W) || s.other[cy][ox / 8];
		if (!t) {
			const uint32_t back = back_of(s, cy, (ox - 1) / 8, flip_at(c, p - 1));
			if (next)
				t = ((next->rows[r] >> 15) & 1) || (back_of(s, cy, ox / 8, next->flipL) != back);
			else
				t = (in[(y + r) * STXT_W + ox] != back);
		}
		if (t) shut |= (uint8_t)(1 << r);
	}
	return shut;
}

// a band cutting a row of text: more than a quarter of its cells with ink past its top or bottom line
bool band_cut(const Screen& s, int y, const std::vector<Cell>& cells, int p) {
	int cut = 0;
	for (const Cell& c : cells) {
		for (int i = std::max(c.x, 0); i < c.x + p; i++) {
			if (((y > 0) && s.dot[y][i] && s.dot[y - 1][i]) || ((y + 8 < STXT_H) && s.dot[y + 7][i] && s.dot[y + 8][i])) {
				cut++;
				break;
			}
		}
	}
	return 4 * cut > (int)cells.size();
}

// Auto: a band looks like text by its letters' tops or bottoms, how many different ones there are, and the gaps
// between them or twins that are not the glyph doubled; a screen holds text with this many letters in such bands.
// Measured on 387 programs: a pattern repeats a few glyphs, a drawing has no gaps
#define STXT_TEXT_LETTERS 16
#define STXT_TEXT_KINDS 6
// text shown for this many frames after the last one that held it, so that a page half printed does not blink
#define STXT_HOLD 25

// the letters of a band that looks like text, 0: it does not
int text_letters(const std::vector<Cell>& cells, int p, std::vector<uint64_t>& kinds) {
	const int n = (int)cells.size();
	int open = 0, left = 0, right = 0;
	kinds.clear();
	for (const Cell& c : cells) {
		uint8_t col = 0;		// the last column's ink: a font may have its gap there
		for (int r = 0; r < 8; r++) col |= (uint8_t)(c.key[r] ^ (flip_at(c, p - 1) ? 0xff : 0));
		open += c.open;
		left += c.gap;
		right += !(col & (0x80 >> (p - 1)));
		kinds.push_back(c.glyph);
	}
	std::sort(kinds.begin(), kinds.end());
	const int diff = (int)(std::unique(kinds.begin(), kinds.end()) - kinds.begin());
	const int drawn = letters_in(cells.data(), cells.size(), true);
	if ((10 * open < 7 * n) || (diff < STXT_TEXT_KINDS) || (10 * diff < 3 * n)) return 0;
	if (10 * (std::max(left, right) + drawn) < 8 * n) return 0;
	return letters_in(cells.data(), cells.size());
}

// ink and paper of each 8x8 cell of row cy: the paper the row's majority colour, else the cell's
void read_colours(Screen& s, const uint32_t* in, int cy) {
	uint32_t col2[STXT_COLS][2];
	int cnt2[STXT_COLS][2];
	int got2[STXT_COLS];
	uint32_t rowCol[STXT_COLS];
	int rowVote[STXT_COLS];
	int rowGot = 0;
	for (int cx = 0; cx < STXT_COLS; cx++) {
		uint32_t* col = col2[cx];
		int* cnt = cnt2[cx];
		int got = 0;
		cnt[0] = cnt[1] = 0;
		col[0] = col[1] = 0;
		if (s.other[cy][cx]) {
			got2[cx] = 0;
			continue;
		}
		for (int y = cy * 8; y < cy * 8 + 8; y++) {
			for (int x = cx * 8; x < cx * 8 + 8; x++) {
				const uint32_t c = in[y * STXT_W + x];
				int k = 0;
				while ((k < got) && (col[k] != c)) k++;
				if (k == got) {
					if (got == 2) continue;		// a third colour: not text
					col[got++] = c;
				}
				cnt[k]++;
			}
		}
		got2[cx] = got;
		if ((got == 2) && (cnt[0] != cnt[1])) {
			const uint32_t major = col[(cnt[1] > cnt[0]) ? 1 : 0];
			int k = 0;
			while ((k < rowGot) && (rowCol[k] != major)) k++;
			if (k == rowGot) {
				rowCol[rowGot] = major;
				rowVote[rowGot++] = 0;
			}
			rowVote[k]++;
		}
	}
	int top = -1;
	for (int k = 0; k < rowGot; k++)
		if ((top < 0) || (rowVote[k] > rowVote[top])) top = k;
	s.rowInked[cy] = false;
	for (int cx = 0; cx < STXT_COLS; cx++) {
		const uint32_t* col = col2[cx];
		const int* cnt = cnt2[cx];
		const int got = got2[cx];
		if (s.other[cy][cx]) {
			s.paper[cy][cx] = s.ink[cy][cx] = 0;
			s.inked[cy][cx] = false;
			for (int y = cy * 8; y < cy * 8 + 8; y++) memset(&s.dot[y][cx * 8], 0, 8);
			continue;
		}
		int pk = (got == 2 && cnt[1] > cnt[0]) ? 1 : 0;
		if ((got == 2) && (top >= 0) && (col[0] == rowCol[top])) pk = 0;
		if ((got == 2) && (top >= 0) && (col[1] == rowCol[top])) pk = 1;
		s.paper[cy][cx] = col[pk];
		s.ink[cy][cx] = col[pk ^ 1];
		s.inked[cy][cx] = (got == 2);
		if ((got == 2) && !s.rowInked[cy]) {
			s.rowInk[cy] = col[pk ^ 1];
			s.rowInked[cy] = true;
		}
		for (int y = cy * 8; y < cy * 8 + 8; y++)
			for (int x = cx * 8; x < cx * 8 + 8; x++)
				s.dot[y][x] = (in[y * STXT_W + x] != col[pk]) ? 1 : 0;
	}
}

void read_bits(Screen& s) {
	for (int y = 0; y < STXT_H; y++) {
		for (int w = 0; w < STXT_W / 64; w++) {
			uint64_t v = 0;
			for (int i = 0; i < 64; i++) v = (v << 1) | s.dot[y][w * 64 + i];
			s.bits[y][w] = v;
		}
		s.bits[y][STXT_W / 64] = 0;
	}
	for (int y = 0; y < STXT_BANDS; y++)
		for (int w = 0; w <= STXT_W / 64; w++) {
			uint64_t v = 0;
			for (int r = 0; r < 8; r++) v |= s.bits[y + r][w];
			s.bandBits[y][w] = v;
		}
}

}

xSmallText::xSmallText() {
	for (int i = 0; i < STXT_FONTS; i++) fonts[i].pitch = 0;
	lastRows = 0;
	lastText = lastDrawn = false;
	textFrame = -1;
}

xSmallText::~xSmallText() {
}

int xSmallText::redraw(uint32_t* pic, int stride, int x0, int y0, const uint8_t* under, bool always, int frame) {
	if (!loaded()) return 0;
	// near by the machine's own count, back as well as on: a rewind or a loaded state that jumps starts anew
	const bool held = (frame >= 0) && (textFrame >= 0) && (std::abs(frame - textFrame) <= STXT_HOLD);
	if (!held && (frame >= 0)) textFrame = -1;		// or a count begun again would come by it
	cur.resize(STXT_W * STXT_H);
	if (under)
		curOther.assign(under, under + STXT_ROWS * STXT_COLS);
	else
		curOther.clear();
	for (int y = 0; y < STXT_H; y++) {
		const uint32_t* src = pic + (size_t)(y0 + y) * stride + x0;
		for (int x = 0; x < STXT_W; x++) {
			if (src[2 * x] != src[2 * x + 1]) return 0;		// hi-res
			cur[y * STXT_W + x] = src[2 * x];
		}
	}
	const bool same = (cur == lastIn) && (curOther == lastOther);
	if (same && lastText && (frame >= 0)) textFrame = frame;
	if (same && !always && !lastText && !held) return 0;
	if (same && lastDrawn) {
		for (int y = 0; y < STXT_H; y++)
			memcpy(pic + (size_t)(y0 + y) * stride + x0, &lastOut[y * STXT_W * 2], STXT_W * 2 * 4);
		return lastRows;
	}
	if (!work) work.reset(new xStxtWork());		// zeroed: no lookup valid yet
	xStxtWork& w = *work;
	Screen& s = w.s;
	for (int cy = 0; cy < STXT_ROWS; cy++) {
		for (int cx = 0; cx < STXT_COLS; cx++) s.other[cy][cx] = under && under[cy * STXT_COLS + cx];
		read_colours(s, cur.data(), cy);
	}
	read_bits(s);
	for (int fi = 0; fi < STXT_FONTS; fi++)
		for (int y = 0; y < STXT_BANDS; y++)
			for (int ph = 0; ph < STXT_PHASES; ph++) w.scans[fi][y][ph].done = false;
	// every band's best reading, then the bands that do not overlap and read most; a second, wide pass for the rest
	const int bands = STXT_BANDS;
	std::vector<Cell>& cells = w.cells;
	std::vector<std::vector<Cell> >& best = w.best;
	std::vector<const stxtFont*>& bestFont = w.bestFont;
	std::vector<int>& weight = w.weight;
	std::vector<int>& most = w.most;		// the most weight the bands from line y on can take
	std::vector<int>& chosen = w.chosen;
	std::vector<bool>& taken = w.taken;
	best.resize(bands);
	bestFont.assign(bands, NULL);
	weight.assign(bands, 0);
	taken.assign(STXT_H, false);
	most.assign(STXT_H + 8, 0);
	chosen.clear();
	int screen[STXT_FONTS][2] = {};		// the voting letters of each width's rows
	for (int pass = 0; pass < 2; pass++) {
		const bool wide = (pass == 1);
		for (int y = 0; y < bands; y++) {
			weight[y] = 0;
			bool free = true;
			for (int r = 0; r < 8; r++) free = free && !taken[y + r];
			if (!free) continue;
			best[y].clear();
			bestFont[y] = NULL;
			bool whole = false;
			int bestW = 0;		// best[y] weighed
			int seen[STXT_FONTS] = {};
			for (int fi = 0; fi < STXT_FONTS; fi++) {
				const stxtFont& f = fonts[fi];
				if (!f.pitch) continue;
				bool stop = false;		// a stop glyph at any phase: this font leaves the band alone
				std::vector<Cell>& mine = w.mine;
				mine.clear();
				bool mineWhole = false;
				int mineW = 0;
				for (int ph = 0; ph < f.pitch; ph++) {
					int n = 0;
					const int unknown = read_row(w, f, y, ph, wide, cells, &n, &stop);
					seen[fi] += n;
					const int cellsW = weighed(cells);
					if ((unknown >= 0) && (cells.size() >= 2) && (cellsW > mineW)) {
						mine.swap(cells);
						mineW = cellsW;
						mineWhole = (unknown == 0);
					}
				}
				if (stop) {
					seen[fi] = 0;
					continue;
				}
				if (mineW > bestW) {
					best[y].swap(mine);
					bestW = mineW;
					bestFont[y] = &f;
					whole = mineWhole;
				}
			}
			// in pieces: in the wide pass only, where no one phase read the band whole
			const bool read = ((bestFont[y] != NULL) && whole) || !wide;
			bool pieces = false;
			int piecesLeft = 0;
			for (int fi = 0; !read && (fi < STXT_FONTS); fi++) {
				const stxtFont& f = fonts[fi];
				if (!f.pitch || (seen[fi] < STXT_PIECES_SEEN)) continue;
				int left = 0;
				const int places = read_mixed(w, f, y, cells, &left);
				// over a wide reading: a second column past its ends
				int past = 0;
				if (bestFont[y] && (places >= 0))
					for (const Cell& c : cells)
						past += (c.x + f.pitch <= best[y].front().x) || (c.x >= best[y].back().x + bestFont[y]->pitch);
				const bool more = bestFont[y] ? (past >= STXT_PIECES_READ / 2) : (cells.size() > best[y].size());
				if ((places >= 0) && more) {
					best[y].swap(cells);
					bestFont[y] = &f;
					whole = (places == 0);
					pieces = true;
					piecesLeft = left;
				}
			}
			if (!bestFont[y]) continue;
			if (wide && (y % 8) && band_cut(s, y, best[y], bestFont[y]->pitch)) continue;
			// in pieces: the cells less the cells' worth of ink left, so of two bands a line apart the fuller wins
			weight[y] = pieces ? (int)best[y].size() - (piecesLeft + bestFont[y]->pitch - 1) / bestFont[y]->pitch :
				(int)best[y].size() + ((whole && !(y % 8)) ? 100000 : 0);
		}
		for (int y = STXT_H - 1; y >= 0; y--) {
			most[y] = most[y + 1];
			if ((y < bands) && weight[y] && (weight[y] + most[y + 8] > most[y])) most[y] = weight[y] + most[y + 8];
		}
		for (int y = 0; y < bands; ) {
			if (!weight[y] || (weight[y] + most[y + 8] != most[y])) {
				y++;
				continue;
			}
			std::vector<Cell>& band = best[y];
			pair_rules(s, *bestFont[y], y, band);
			std::sort(band.begin(), band.end(), by_x);
			count_votes(band.data(), band.size(), screen[bestFont[y]->pitch - 4]);
			chosen.push_back(y);
			for (int r = 0; r < 8; r++) taken[y + r] = true;
			y += 8;
		}
	}
	std::sort(chosen.begin(), chosen.end());
	// a glyph fonts read as different letters: the reading whose fonts' own glyphs the screen shows most
	std::vector<uint64_t>& shown = w.shown;
	shown.clear();
	for (int y : chosen)
		for (const Cell& c : best[y]) shown.push_back(c.glyph);
	std::sort(shown.begin(), shown.end());
	shown.erase(std::unique(shown.begin(), shown.end()), shown.end());
	for (int y : chosen) {
		const stxtFont& f = *bestFont[y];
		if (f.shared.empty()) continue;
		for (Cell& c : best[y]) {
			stxtShared probe;
			probe.key = c.glyph;
			std::vector<stxtShared>::const_iterator it = std::lower_bound(f.shared.begin(), f.shared.end(), probe, by_shared_key);
			if ((it == f.shared.end()) || (it->key != c.glyph)) continue;
			const stxtReading* pick = NULL;
			size_t shows = 0;
			for (const stxtReading& rd : it->readings) {
				size_t n = 0;
				for (uint64_t k : rd.witness) n += std::binary_search(shown.begin(), shown.end(), k) ? 1 : 0;
				if (n > shows) {
					shows = n;
					pick = &rd;
				}
			}
			if (!pick) continue;
			memcpy(c.rows, pick->rows, sizeof(c.rows));
			c.script = 0;
		}
	}
	int letters = 0;
	for (int y : chosen) letters += text_letters(best[y], bestFont[y]->pitch, w.kinds);
	lastIn.swap(cur);
	lastOther.swap(curOther);
	lastText = (letters >= STXT_TEXT_LETTERS);
	if (lastText && (frame >= 0)) textFrame = frame;
	lastDrawn = always || lastText || held;
	if (!lastDrawn) return 0;
	const uint32_t* in = lastIn.data();
	const int rows = (int)chosen.size();
	for (int y : chosen) {
		std::vector<Cell>& band = best[y];
		choose(*bestFont[y], band, screen[bestFont[y]->pitch - 4]);
		const int p = bestFont[y]->pitch;
		// right to left: a twin's half-dot past its cell (a 4-dot letter's right stem) goes over the cell after, drawn already
		bool nextKept = false;
		for (size_t n = band.size(); n-- > 0; ) {
			const Cell& c = band[n];
			const Cell* next = (!nextKept && (n + 1 < band.size()) && (band[n + 1].x == c.x + p)) ? &band[n + 1] : NULL;
			nextKept = kept(s, in, y, c, p);
			if (nextKept) continue;
			const int ca = c.x / 8;
			const int cb = (c.x + p - 1) / 8;
			const int h0 = (c.x < 0) ? 2 : 0;		// the left edge cell: no half-dot left of the screen
			// the 8x8 cells holding the glyph's own dots: a twin's ink elsewhere takes the glyph's colour
			bool own[2][2] = {{false, false}, {false, false}};
			for (int r = 0; r < 8; r++) {
				const int k = (y + r) / 8 - y / 8;
				for (int i = h0 / 2; i < p; i++)
					if (s.dot[y + r][c.x + i]) own[k][((c.x + i) / 8 == ca) ? 0 : 1] = true;
			}
			const uint8_t past = past_rows(c, p);
			const uint8_t shut = past ? shut_rows(s, in, y, c, p, next) : 0;
			const bool foldL = folds_left(c);
			const bool foldR = !foldL && (past & shut) && folds_right(c, p);		// else the stem is cut to a half-dot there
			const uint8_t cut = foldR ? 0 : (past & shut);
			const uint8_t drawn = foldR ? 0 : (past & ~shut);
			for (int r = 0; r < 8; r++) {
				// a twin's ink over a cell of one colour takes the ink of the glyph's other cell, else the row's
				const int cy = (y + r) / 8;
				const bool* mine = own[cy - y / 8];
				const bool spareOk = s.inked[cy][ca] || s.inked[cy][cb] || s.rowInked[cy];
				const uint32_t spare = s.inked[cy][ca] ? s.ink[cy][ca] : s.inked[cy][cb] ? s.ink[cy][cb] : s.rowInk[cy];
				uint16_t v = foldL ? left_fold(c.rows[r]) : foldR ? right_fold(c.rows[r], p) : c.rows[r];
				if ((cut >> r) & 1) v = tuck(v, p);
				uint32_t* dst = pic + (size_t)(y0 + y + r) * stride + x0;		// the cell at dst[2 * c.x]
				for (int h = h0; h < 2 * p + ((drawn >> r) & 1); h++) {
					const int i = std::min(h / 2, p - 1);		// the half-dot past the cell: the last column's stroke
					const int cx = (c.x + i) / 8;
					const bool flip = flip_at(c, i);
					const int side = (cx == ca) ? 0 : 1;
					uint32_t col;
					if ((((v >> (15 - h)) & 1) != 0) == flip) {
						col = s.paper[cy][cx];
					} else if (!c.flipL && !c.flipR && (ca != cb) && !mine[side] && mine[side ^ 1] && s.inked[cy][side ? ca : cb]) {
						col = s.ink[cy][side ? ca : cb];
					} else if (s.inked[cy][cx]) {
						col = s.ink[cy][cx];
					} else if (spareOk) {
						col = spare;
					} else {
						continue;
					}
					dst[2 * c.x + h] = col;
				}
			}
		}
	}
	lastOut.resize(STXT_W * 2 * STXT_H);
	for (int y = 0; y < STXT_H; y++)
		memcpy(&lastOut[y * STXT_W * 2], pic + (size_t)(y0 + y) * stride + x0, STXT_W * 2 * 4);
	lastRows = rows;
	return rows;
}

#ifndef STXT_LAB

const char* stxtModeTab[] = {"no", "auto", "always", NULL};

// yes: the one mode there was, on
int stxt_mode_id(const char* nam) {
	for (int i = 0; stxtModeTab[i]; i++)
		if (!strcmp(nam, stxtModeTab[i])) return i;
	return !strcmp(nam, "yes") ? STXT_AUTO : STXT_OFF;
}

xSmallText* stxt_new() {
	xSmallText* st = new xSmallText;
	static const char* files[] = {":/res/smalltext/twins4.bin", ":/res/smalltext/twins5.bin", ":/res/smalltext/twins6.bin", NULL};
	for (int i = 0; files[i]; i++) {
		QFile file(files[i]);
		if (!file.open(QIODevice::ReadOnly)) continue;
		QByteArray data = file.readAll();
		if (!st->load((const unsigned char*)data.constData(), data.size()))
			xlog(XLG_VIDEO, XLL_WARN, "crisp text: twins library %s not loaded", files[i]);
	}
	return st;
}

xSmallText* stxt_shared() {
	static xSmallText* st = NULL;
	if (!st) st = stxt_new();
	return st;
}

bool stxt_screen(Video* vid) {
	return conf.vid.smallText && vid_zx_shown(vid) && (vid->scrn.x == 256) && (vid->scrn.y == 192);
}

// layers over the ZX screen: read through the layer mask only (video.h)
bool stxt_layered(Video* vid) {
	return (vid->vmode == VID_NEXT) || (vid->vmode == VID_TSL_NORMAL);
}

// Next or TSConf: its renderer writes the layer mask (video.h)
bool stxt_mask_hw(Computer* comp) {
	return comp->hw && ((comp->hw->id == HW_ZXNEXT) || (comp->hw->id == HW_TSLAB));
}

// the 8x8 cells of the screen at x0 (pixels), y0 of a raster stride pixels wide that hold a
// pixel of the mask (redraw's under)
void stxt_mask_cut(std::vector<uint8_t>& to, const unsigned char* mask, int stride, int x0, int y0) {
	to.assign(STXT_ROWS * STXT_COLS, 0);
	for (int y = 0; y < STXT_H; y++) {
		const unsigned char* m = mask + (size_t)(y0 + y) * stride + x0;
		uint8_t* c = &to[(y / 8) * STXT_COLS];
		for (int x = 0; x < STXT_W * 2; x++) c[x / 16] |= m[x];
	}
}

// the cells antiflicker marked (frame_mix_cells) on top of redraw's under, empty or stxt_mask_cut's
void stxt_mask_add(std::vector<uint8_t>& to, const std::vector<uint8_t>& cells) {
	if (cells.empty()) return;
	to.resize(cells.size(), 0);
	for (size_t i = 0; i < cells.size(); i++) to[i] |= cells[i];
}

#endif
