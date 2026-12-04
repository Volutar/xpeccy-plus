#include "smalltext.h"

#include <string.h>
#include <algorithm>

#ifndef STXT_LAB
#include <QFile>
#endif

#define STXT_W		256
#define STXT_H		192
#define STXT_COLS	(STXT_W / 8)
#define STXT_ROWS	(STXT_H / 8)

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

// a twin's 8 rows as the file has them, made 16-bit rows from bit 15
static const unsigned char* rd_rows(const unsigned char* p, int pitch, uint16_t* rows) {
	for (int i = 0; i < 8; i++) {
		if (pitch == 4) {
			rows[i] = (uint16_t)(*p++ << 8);
		} else {
			rows[i] = (uint16_t)(p[0] | (p[1] << 8));
			p += 2;
		}
	}
	return p;
}

static bool by_key(const stxtGlyph& a, const stxtGlyph& b) {
	return a.key < b.key;
}

static const stxtGlyph* find_glyph(const std::vector<stxtGlyph>& v, uint64_t key) {
	stxtGlyph probe;
	probe.key = key;
	std::vector<stxtGlyph>::const_iterator it = std::lower_bound(v.begin(), v.end(), probe, by_key);
	return ((it != v.end()) && (it->key == key)) ? &*it : NULL;
}

xSmallText::xSmallText() {
	for (int i = 0; i < STXT_FONTS; i++) fonts[i].pitch = 0;
	lastRows = 0;
}

bool xSmallText::loaded() const {
	for (int i = 0; i < STXT_FONTS; i++)
		if (fonts[i].pitch) return true;
	return false;
}

bool xSmallText::load(const unsigned char* data, size_t size) {
	const unsigned char* end = data + size;
	if ((size < 16) || memcmp(data, "XPST", 4) || (data[4] < 1) || (data[4] > 3)) return false;
	int pitch = data[5];
	if ((pitch < 4) || (pitch > 6)) return false;
	uint32_t nglyph = rd32(data + 8);
	uint32_t nrule = rd32(data + 12);
	const int rowBytes = (pitch == 4) ? 8 : 16;
	const unsigned char* p = data + 16;
	stxtFont fnt;
	fnt.pitch = pitch;
	if ((size_t)(end - p) < (size_t)nglyph * (8 + rowBytes)) return false;
	fnt.glyphs.resize(nglyph);
	for (uint32_t i = 0; i < nglyph; i++) {
		fnt.glyphs[i].key = rd64(p);
		fnt.glyphs[i].script = 0;
		fnt.glyphs[i].wide = false;
		p = rd_rows(p + 8, pitch, fnt.glyphs[i].rows);
	}
	std::sort(fnt.glyphs.begin(), fnt.glyphs.end(), by_key);
	for (uint32_t i = 0; i < nrule; i++) {
		if (end - p < 16 + rowBytes) return false;
		stxtRule r;
		r.after = rd64(p);
		r.mask = p[8];
		r.keep = p[9];
		int nexc = p[10] | (p[11] << 8);
		uint32_t nrep = rd32(p + 12);
		p = rd_rows(p + 16, pitch, r.rows);
		if ((size_t)(end - p) < (size_t)nexc * 8 + (size_t)nrep * (8 + rowBytes)) return false;
		for (int k = 0; k < nexc; k++, p += 8)
			r.except.push_back(rd64(p));
		r.repl.resize(nrep);
		for (uint32_t k = 0; k < nrep; k++) {
			r.repl[k].key = rd64(p);
			p = rd_rows(p + 8, pitch, r.repl[k].rows);
		}
		std::sort(r.repl.begin(), r.repl.end(), by_key);
		fnt.rules.push_back(r);
	}
	if (data[4] >= 2) {
		// the alphabet each glyph votes for, and the twins of the glyphs drawn both ways
		if (end - p < 4) return false;
		uint32_t nscript = rd32(p);
		p += 4;
		for (uint32_t i = 0; i < nscript; i++) {
			if (end - p < 9) return false;
			stxtGlyph probe;
			probe.key = rd64(p);
			// bit 7: a proportional font's wide letter
			const uint8_t cls = p[8] & 0x7f;
			const bool wide = (p[8] & 0x80) != 0;
			p += 9;
			std::vector<stxtGlyph>::iterator it = std::lower_bound(fnt.glyphs.begin(), fnt.glyphs.end(), probe, by_key);
			if ((it != fnt.glyphs.end()) && (it->key == probe.key)) {
				it->script = cls;
				it->wide = wide;
			}
			if ((cls == 3) || (cls == 4)) {
				if (end - p < rowBytes) return false;
				p = rd_rows(p, pitch, probe.rows);
				probe.script = cls;
				fnt.alts.push_back(probe);
			}
		}
		std::sort(fnt.alts.begin(), fnt.alts.end(), by_key);
	}
	if (data[4] >= 3) {
		// the glyphs fonts read as different letters: per reading its twin and the keys only its fonts have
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
				if (end - p < rowBytes + 2) return false;
				stxtReading rd;
				p = rd_rows(p, pitch, rd.rows);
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
		std::sort(fnt.shared.begin(), fnt.shared.end(), [](const stxtShared& a, const stxtShared& b) { return a.key < b.key; });
	}
	fonts[pitch - 4] = fnt;
	lastIn.clear();
	return true;
}

namespace {

struct Cell {
	int x;
	uint8_t key[8];
	uint64_t hash;
	uint16_t rows[8];
	// found with the dots before split / from split on read inverted (inverse text, or text beside a picture)
	int split;
	bool flipL;
	bool flipR;
	uint64_t glyph;		// the key of the glyph found (flipped as found)
	uint8_t script;		// its stxtGlyph::script; 0 once a pair rule redrew the cell
	bool same;		// the twin is the glyph doubled (a shade, a frame, a letter already sharp)
	bool open;		// the glyph's top or bottom line blank, as a letter's is
	bool gap;		// the glyph's gap column blank, as most letters' is
	bool wide;		// its stxtGlyph::wide
};

struct Screen {
	uint8_t dot[STXT_H][STXT_W];		// 1: not the paper of its 8x8 cell
	uint32_t paper[STXT_ROWS][STXT_COLS];
	uint32_t ink[STXT_ROWS][STXT_COLS];
	bool inked[STXT_ROWS][STXT_COLS];	// the cell has a second colour
	uint32_t rowInk[STXT_ROWS];
	bool rowInked[STXT_ROWS];
};

// the cell of pitch p at x of the text row at line y, keyed as the lab keys it; its dots inked back
int cell_key(const Screen& s, int y, int x, int p, uint8_t* key) {
	int n = 0;
	for (int r = 0; r < 8; r++) {
		int v = 0;
		for (int i = 0; i < p; i++) {
			v = (v << 1) | s.dot[y + r][x + i];
			n += s.dot[y + r][x + i];
		}
		key[r] = (uint8_t)(v << (8 - p));
	}
	return n;
}

// cells the font does not have that a row may hold side by side (a mouse pointer over the text): left as the
// machine draws them
#define STXT_UNKNOWN 4

// the cells of the row at phase ph, a stray dot or a filled cell left out: the known ones into cells, the x of
// the others into unknownX; how many those are
int scan_row(const Screen& s, const stxtFont& f, int y, int ph, std::vector<Cell>& cells, int* unknownX) {
	const int p = f.pitch;
	const uint8_t full = (uint8_t)(((1 << p) - 1) << (8 - p));
	static const uint8_t flips[4][2] = {{0, 0}, {1, 1}, {0, 1}, {1, 0}};
	int unknown = 0;
	cells.clear();
	for (int x = ph; x + p <= STXT_W; x += p) {
		Cell c;
		c.x = x;
		int n = cell_key(s, y, x, p, c.key);
		if ((n < 3) || (n > 8 * p - 3)) continue;
		c.hash = stxt_hash(c.key);
		c.split = ((x + p - 1) / 8 != x / 8) ? 8 - (x % 8) : p;
		const uint8_t right = (uint8_t)(full & (0xff >> c.split));
		const int tries = (c.split < p) ? 4 : 2;
		const stxtGlyph* g = NULL;
		uint8_t k[8];
		for (int t = 0; !g && (t < tries); t++) {
			const uint8_t m = (uint8_t)((flips[t][0] ? (full & ~right) : 0) | (flips[t][1] ? right : 0));
			for (int r = 0; r < 8; r++) k[r] = c.key[r] ^ m;
			g = find_glyph(f.glyphs, m ? stxt_hash(k) : c.hash);
			c.flipL = flips[t][0];
			c.flipR = flips[t][1];
		}
		if (!g) {
			unknownX[unknown++] = x;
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
		cells.push_back(c);
	}
	return unknown;
}

// a cell inked on three lines or more, as any letter is (not a bar's edge, an underline, a dash); drawn: and
// redrawn other than doubled
int letters_in(const Cell* c, size_t n, bool drawn = false) {
	int letters = 0;
	for (size_t i = 0; i < n; i++) {
		int lines = 0;
		for (int r = 0; r < 8; r++) lines += (c[i].key[r] != 0);
		if ((lines > 2) && !(drawn && c[i].same)) letters++;
	}
	return letters;
}

// every inked cell of the row at phase ph known, but in a long row (a short one may be 8 dot text read in halves,
// "48 BASIC" of a 128 menu) a few side by side, and - wide - any past the text's ends (a frame's side, a picture
// beside the text): the cells not known (0: the row read whole), else -1; a stray dot or a filled cell is left
// alone. seen: the cells known, whatever the verdict; stop: set when one is a stop glyph
int read_row(const Screen& s, const stxtFont& f, int y, int ph, bool wide, std::vector<Cell>& cells, int* seen,
	bool* stop) {
	const int p = f.pitch;
	int unknownX[STXT_W / 4];
	const int unknown = scan_row(s, f, y, ph, cells, unknownX);
	*seen = (int)cells.size();
	// a stop glyph: a font the library leaves as the machine draws it (stops.py)
	for (const Cell& c : cells) *stop = *stop || (c.script == 6);
	// a row of bar edges only (the 128 menu's stripes cut by a band, an underline, dashes) is no text
	if (letters_in(cells.data(), cells.size()) < 2) cells.clear();
	if (!unknown) return 0;
	if (cells.size() < 4 * STXT_UNKNOWN) return -1;
	int inside = 0;
	int first = -1, last = -1;
	for (int i = 0; i < unknown; i++) {
		if (wide && ((unknownX[i] < cells.front().x) || (unknownX[i] > cells.back().x))) continue;
		if (first < 0) first = unknownX[i];
		last = unknownX[i];
		inside++;
	}
	if ((inside > STXT_UNKNOWN) || (inside && (last - first >= STXT_UNKNOWN * p))) return -1;
	return unknown;
}

// a row read in pieces knows this many cells over its phases at least (fewer: no pieces of text there)
#define STXT_PIECES_SEEN 6
// a piece: this many letters known side by side at one phase; the pieces of a row: this many in all (a few
// strokes of a logo read as letters are not a row of text), this many of them redrawn other than doubled (the
// shades of a picture are not), this many glyphs different and most of them with their top or bottom line
// blank (not a picture's stripes) and their gap column blank (not slices of bold letters)
#define STXT_PIECE 3
#define STXT_PIECES_READ 12
#define STXT_PIECES_DRAWN 4
#define STXT_PIECES_KINDS 6

// A row printed in pieces at different phases (a status line laid out field by field, a letter boxed in inverse
// wider than a cell, NextZXOS's Browser): the runs of cells known at one phase - blank cells inside, none not
// known - that do not overlap and read the most cells, from two phases at least. The ink they leave is a few
// cells and a box wide at most a place (a short word after a boxed letter) and half what they read in all.
// The places left (0: none), and the inked columns left in *inkLeft; else -1
int read_mixed(const Screen& s, const stxtFont& f, int y, std::vector<Cell>& cells, int* inkLeft) {
	const int p = f.pitch;
	struct Run {
		int from, to, ph;
		size_t first, end;		// in all
	};
	std::vector<Cell> all, got;
	std::vector<Run> runs;
	int unknownX[STXT_W / 4];
	for (int ph = 0; ph < p; ph++) {
		const int unknown = scan_row(s, f, y, ph, got, unknownX);
		int u = 0;
		for (size_t i = 0; i < got.size(); ) {
			size_t j = i + 1;
			while ((u < unknown) && (unknownX[u] < got[i].x)) u++;
			while ((j < got.size()) && !((u < unknown) && (unknownX[u] < got[j].x))) j++;
			if (letters_in(&got[i], j - i) >= STXT_PIECE) {
				Run r = {got[i].x, got[j - 1].x + p, ph, all.size(), all.size() + (j - i)};
				all.insert(all.end(), got.begin() + i, got.begin() + j);
				runs.push_back(r);
			}
			i = j;
		}
	}
	cells.clear();
	if (runs.size() < 2) return -1;
	// the runs that do not overlap and read the most cells (weighted interval scheduling)
	std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.to < b.to; });
	const size_t n = runs.size();
	std::vector<int> most(n + 1, 0), before(n, 0);
	for (size_t i = 0; i < n; i++) {
		int k = (int)i;
		while ((k > 0) && (runs[k - 1].to > runs[i].from)) k--;
		before[i] = k;
		most[i + 1] = std::max(most[i], (int)(runs[i].end - runs[i].first) + most[k]);
	}
	std::vector<const Run*> pick;
	for (size_t i = n; i > 0; ) {
		const Run& r = runs[i - 1];
		if (most[i] == most[i - 1]) {
			i--;
			continue;
		}
		pick.push_back(&r);
		i = before[i - 1];
	}
	bool phases = false;
	for (const Run* r : pick) phases |= (r->ph != pick.front()->ph);
	if (!phases) return -1;
	// the phase changes at a space (two blank columns), at ink no piece reads (a box, a wide letter left
	// as drawn) or at a wide letter read whole (its gap column inked: the text after it a dot on - Spectrofon's
	// Cyrillic em, yery), not between two letters read (a wide letter cut into cells of another phase)
	std::sort(pick.begin(), pick.end(), [](const Run* a, const Run* b) { return a->from < b->from; });
	for (size_t i = 1; i < pick.size(); i++) {
		if (pick[i]->ph == pick[i - 1]->ph) continue;
		int blank = 0, ink = 0, mostBlank = 0, mostInk = 0;
		for (int x = pick[i - 1]->to; x < pick[i]->from; x++) {
			bool dot = false;
			for (int r = 0; r < 8; r++) dot |= (s.dot[y + r][x] != 0);
			blank = dot ? 0 : blank + 1;
			ink = dot ? ink + 1 : 0;
			mostBlank = std::max(mostBlank, blank);
			mostInk = std::max(mostInk, ink);
		}
		if ((mostBlank < 2) && !mostInk && all[pick[i]->first].gap) return -1;
	}
	bool covered[STXT_W] = {};
	for (const Run* r : pick) {
		for (int x = r->from; x < r->to; x++) covered[x] = true;
		cells.insert(cells.end(), all.begin() + r->first, all.begin() + r->end);
	}
	std::sort(cells.begin(), cells.end(), [](const Cell& a, const Cell& b) { return a.x < b.x; });
	if ((letters_in(cells.data(), cells.size()) < STXT_PIECES_READ) ||
		(letters_in(cells.data(), cells.size(), true) < STXT_PIECES_DRAWN)) return -1;
	std::vector<uint64_t> kinds;
	int open = 0, gap = 0;
	for (const Cell& c : cells) {
		kinds.push_back(c.glyph);
		open += c.open;
		gap += c.gap;
	}
	if ((4 * open < 3 * (int)cells.size()) || (4 * gap < 3 * (int)cells.size())) return -1;
	std::sort(kinds.begin(), kinds.end());
	if (std::unique(kinds.begin(), kinds.end()) - kinds.begin() < STXT_PIECES_KINDS) return -1;
	// between two pieces, words too short for a piece ("E - v", Cyrillic ve, before a wide letter's piece): each run of
	// ink there (spaces of two blank columns apart) read when one phase knows every inked cell of it
	std::vector<Cell> phaseCells[8];
	int phaseUnknown[8][STXT_W / 4];
	int phaseUnknowns[8];
	for (int ph = 0; ph < p; ph++) phaseUnknowns[ph] = scan_row(s, f, y, ph, phaseCells[ph], phaseUnknown[ph]);
	// and before the first piece and after the last: a word the pieces left at the row's ends
	std::vector<std::pair<int, int> > gaps;
	gaps.push_back(std::make_pair(0, pick.front()->from));
	for (size_t i = 1; i < pick.size(); i++) gaps.push_back(std::make_pair(pick[i - 1]->to, pick[i]->from));
	gaps.push_back(std::make_pair(pick.back()->to, (int)STXT_W));
	for (const std::pair<int, int>& gp : gaps) {
		const int g0 = gp.first;
		const int g1 = gp.second;
		for (int a = g0; a < g1; ) {
			bool dot = false;
			for (int r = 0; r < 8; r++) dot |= (s.dot[y + r][a] != 0);
			if (!dot) {
				a++;
				continue;
			}
			int b = a + 1, blank = 0;		// the run: to two blank columns
			for (; (b < g1) && (blank < 2); b++) {
				bool d = false;
				for (int r = 0; r < 8; r++) d |= (s.dot[y + r][b] != 0);
				blank = d ? 0 : blank + 1;
			}
			const int e = b - blank;
			bool filled = false;
			for (int ph = 0; !filled && (ph < p); ph++) {
				// the cells over the run, inside the gap, all known
				std::vector<Cell> in;
				bool ok = true;
				for (int u = 0; ok && (u < phaseUnknowns[ph]); u++) {
					const int ux = phaseUnknown[ph][u];
					ok = (ux + p <= a) || (ux >= e);
				}
				for (const Cell& c : phaseCells[ph])
					if ((c.x + p > a) && (c.x < e)) {
						ok = ok && (c.x >= g0) && (c.x + p <= g1);
						for (int x = c.x; ok && (x < c.x + p); x++) ok = !covered[x];
						in.push_back(c);
					}
				for (int x = a; ok && (x < e); x++) {
					bool d = false;
					for (int r = 0; r < 8; r++) d |= (s.dot[y + r][x] != 0);
					bool inside = !d;
					for (const Cell& c : in) inside |= (x >= c.x) && (x < c.x + p);
					ok = inside;
				}
				if (!ok || in.empty()) continue;
				for (const Cell& c : in)
					for (int x = c.x; x < c.x + p; x++) covered[x] = true;
				cells.insert(cells.end(), in.begin(), in.end());
				filled = true;
			}
			// no one phase: letter by letter (a proportional font, its wide letters moving the text on) - each
			// letter where its ink starts after a blank column, the cell at the phase that puts its gap there
			// (or the letter itself in column 0, a wide one); what no cell reads stays as drawn
			for (int x = a; !filled && (x < e); ) {
				bool d = false;
				for (int r = 0; r < 8; r++) d |= (s.dot[y + r][x] != 0);
				if (!d) {
					x++;
					continue;
				}
				const Cell* take = NULL;
				for (int ph = 0; !take && (ph < p); ph++)
					for (const Cell& c : phaseCells[ph]) {
						// a letter's cell (a blank top or bottom line): not a frame's side or a picture's edge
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
				while (x < e) {		// to the next blank column
					bool dd = false;
					for (int r = 0; r < 8; r++) dd |= (s.dot[y + r][x] != 0);
					if (!dd) break;
					x++;
				}
			}
			a = b;
		}
	}
	std::sort(cells.begin(), cells.end(), [](const Cell& a, const Cell& b) { return a.x < b.x; });
	// a letter cut at its last column - a cell with its gap column blank whose ink runs on into the column after
	// it (a proportional font's wide letter: Spectrofon's Cyrillic yu, ef) - is read a column on, where one cell holds it;
	// a cell after it holding that column alone (a bare stroke) goes. Only a letter drawn for that font (the
	// library marks it wide): another font's glyph met there draws it worse than the cut cells do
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
			bool bare = true;
			for (int r = 0; r < 8; r++) bare = bare && !(cells[j].key[r] & 0x7f);
			if (!bare) continue;
			drop = true;
		}
		const Cell* whole = NULL;
		for (const Cell& o : phaseCells[(c.x + 1) % p])
			if (o.x == c.x + 1) whole = &o;
		if (!whole || !whole->wide || whole->flipL || whole->flipR) continue;
		covered[c.x + p] = true;
		cells[i] = *whole;
		if (drop) cells.erase(cells.begin() + j);
	}
	// the ink left: runs of inked columns no piece covers
	int places = 0, left = 0;
	for (int x = 0; x < STXT_W; ) {
		bool ink = false;
		for (int r = 0; r < 8; r++) ink |= (s.dot[y + r][x] != 0);
		if (!ink || covered[x]) {
			x++;
			continue;
		}
		int e = x;
		bool more = true;
		while (more && (e < STXT_W) && !covered[e]) {
			more = false;
			for (int r = 0; r < 8; r++) more |= (s.dot[y + r][e] != 0);
			if (more) e++;
		}
		if (e - x > (STXT_UNKNOWN + 1) * p) return -1;
		places++;
		left += e - x;
		x = e;
	}
	if (2 * left > (int)cells.size() * p) return -1;
	*inkLeft = left;
	return places;
}

// A line of the cell running on past the band, up or down, two lines each side (a frame's side, a table's rule):
// box drawing, left as the machine draws it so that it meets the rows above and below. A letter touching the next
// row's (a font with no blank line between rows) does not run on so. The cell's ink (the paper, read inverted: a
// dark stripe in a dithered logo) is met past the band by its colour, as the paper of an 8x8 cell there may differ;
// and as a line, with another colour beside it - a bar of the letter's colour under it (a status line) is no line.
bool line_at(const uint32_t* in, int y, int i, uint32_t col) {
	const uint32_t* r = in + y * STXT_W;
	return (r[i] == col) && (((i > 0) && (r[i - 1] != col)) || ((i + 1 < STXT_W) && (r[i + 1] != col)));
}

bool runs_on(const Screen& s, const uint32_t* in, int y, const Cell& c, int p) {
	for (int i = c.x; i < c.x + p; i++) {
		const uint8_t f = ((i - c.x < c.split) ? c.flipL : c.flipR) ? 1 : 0;
		const uint32_t ct = in[y * STXT_W + i];
		const uint32_t cb = in[(y + 7) * STXT_W + i];
		if ((y >= 2) && (s.dot[y][i] ^ f) && (s.dot[y + 1][i] ^ f) && line_at(in, y - 1, i, ct) && line_at(in, y - 2, i, ct))
			return true;
		if ((y + 9 < STXT_H) && (s.dot[y + 6][i] ^ f) && (s.dot[y + 7][i] ^ f) && line_at(in, y + 8, i, cb) && line_at(in, y + 9, i, cb))
			return true;
	}
	return false;
}

// the pair rules, as the lab's batchshow.redraw runs them
void pair_rules(const Screen& s, const stxtFont& f, int y, std::vector<Cell>& cells) {
	const int p = f.pitch;
	for (const stxtRule& r : f.rules) {
		std::vector<std::pair<int, size_t> > at;		// x -> index, as the rule found them
		for (size_t i = 0; i < cells.size(); i++) at.push_back(std::make_pair(cells[i].x, i));
		const size_t n = cells.size();
		for (size_t i = 0; i < n; i++) {
			const int x = cells[i].x;
			if (x < p) continue;
			uint8_t col0 = 0;
			for (int k = 0; k < 8; k++) col0 |= (uint8_t)((cells[i].key[k] >> 7) << (7 - k));
			if (col0 != r.mask) continue;
			if (std::find(r.except.begin(), r.except.end(), cells[i].hash) != r.except.end()) continue;
			uint8_t prev[8];
			cell_key(s, y, x - p, p, prev);
			if (stxt_hash(prev) != r.after) continue;
			// the cell before, if read: the one at x - p; one of another phase over it (a row read in pieces)
			// leaves the pair as read
			size_t j = at.size();
			bool clash = false;
			for (size_t k = 0; k < at.size(); k++) {
				if (at[k].first == x - p) j = k;
				else if ((at[k].first > x - 2 * p) && (at[k].first < x)) clash = true;
			}
			if (clash) continue;
			if (!r.keep) {
				const stxtGlyph* g = find_glyph(r.repl, cells[i].hash);
				if (!g) continue;		// a cell found inverted: not the rule's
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

// A glyph drawn both ways (Latin N, Cyrillic I) takes the twin of its word's alphabet: the word's voting letters; a word
// of that glyph alone is Cyrillic (the word "i", and); else the nearest words of the row that vote, on either side, if
// they agree (or one side has none); if no word of the row votes, the screen's letters; else the twin
// drawn. Words end at a space or a mark. Cells sorted by x; as the lab's batchshow.choose.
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
			const stxtGlyph* g = find_glyph(f.alts, cells[k].glyph);
			if (g) memcpy(cells[k].rows, g->rows, sizeof(cells[k].rows));
		}
	}
}

// a band cutting a row of text: more than a quarter of its cells with ink running on past its top or bottom line
bool band_cut(const Screen& s, int y, const std::vector<Cell>& cells, int p) {
	int cut = 0;
	for (const Cell& c : cells) {
		for (int i = c.x; i < c.x + p; i++) {
			if (((y > 0) && s.dot[y][i] && s.dot[y - 1][i]) || ((y + 8 < STXT_H) && s.dot[y + 7][i] && s.dot[y + 8][i])) {
				cut++;
				break;
			}
		}
	}
	return 4 * cut > (int)cells.size();
}

bool by_x(const Cell& a, const Cell& b) {
	return a.x < b.x;
}

// Ink and paper of each 8x8 cell of row cy. The paper is the colour that has more dots in most
// cells of the row, where the cell has it (a bold letter, a heading); else the cell's majority.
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
		for (int y = cy * 8; y < cy * 8 + 8; y++) {
			for (int x = cx * 8; x < cx * 8 + 8; x++) {
				const uint32_t c = in[y * STXT_W + x];
				int k = 0;
				while ((k < got) && (col[k] != c)) k++;
				if (k == got) {
					if (got == 2) continue;		// a third colour: not text, it reads as it may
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

}

int xSmallText::redraw(const uint32_t* frame, uint32_t* out, int stride, int x0, int y0) {
	if (!loaded()) return 0;
	cur.resize(STXT_W * STXT_H);
	for (int y = 0; y < STXT_H; y++) {
		const uint32_t* src = frame + (size_t)(y0 + y) * stride + x0;
		for (int x = 0; x < STXT_W; x++) {
			if (src[2 * x] != src[2 * x + 1]) return 0;		// hi-res
			cur[y * STXT_W + x] = src[2 * x];
		}
	}
	if (cur == lastIn) {
		for (int y = 0; y < STXT_H; y++)
			memcpy(out + (size_t)(y0 + y) * stride + x0, &lastOut[y * STXT_W * 2], STXT_W * 2 * 4);
		return lastRows;
	}
	if (work.size() * sizeof(uint64_t) < sizeof(Screen)) work.resize(sizeof(Screen) / sizeof(uint64_t) + 1);
	Screen& s = *reinterpret_cast<Screen*>(work.data());
	for (int cy = 0; cy < STXT_ROWS; cy++)
		read_colours(s, cur.data(), cy);
	// Every 8-line band, from any line (text printed off the 8x8 grid): the pitch and phase reading
	// most of it, 2 cells at least (not a glyph met by chance in a picture); then the bands that do
	// not overlap and read the most cells - a band of the grid wherever one reads whole, as cut
	// pieces of grid text are known too and would read it off the grid as well (a band of the grid
	// read with cells not known within its text, or with letters running on past its edges, may be
	// rows of text off the grid cut). A second pass reads the lines no band took, wide: a row of text
	// beside a picture or in a frame, not cutting letters off the grid
	const int bands = STXT_H - 7;
	std::vector<Cell> cells;
	std::vector<std::vector<Cell> > best(bands);
	std::vector<const stxtFont*> bestFont(bands, (const stxtFont*)NULL);
	std::vector<int> weight(bands, 0);
	std::vector<bool> taken(STXT_H, false);
	std::vector<int> most(STXT_H + 8, 0);		// the most weight the bands from line y on can take
	std::vector<int> chosen;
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
			int seen[STXT_FONTS] = {};
			for (int fi = 0; fi < STXT_FONTS; fi++) {
				const stxtFont& f = fonts[fi];
				if (!f.pitch) continue;
				// a stop glyph at any phase: this font leaves the band alone
				bool stop = false;
				std::vector<Cell> mine;
				bool mineWhole = false;
				for (int ph = 0; ph < f.pitch; ph++) {
					int n = 0;
					const int unknown = read_row(s, f, y, ph, wide, cells, &n, &stop);
					seen[fi] += n;
					if ((unknown >= 0) && (cells.size() >= 2) && (cells.size() > mine.size())) {
						mine.swap(cells);
						mineWhole = (unknown == 0);
					}
				}
				if (stop) {
					seen[fi] = 0;
					continue;
				}
				if (mine.size() > best[y].size()) {
					best[y].swap(mine);
					bestFont[y] = &f;
					whole = mineWhole;
				}
			}
			// no phase reads it: a row printed in pieces at different phases - in the wide pass, once no band
			// of the grid read it at one phase and the wide reading failed too (a wide letter its pair rule
			// draws) or left cells unknown past its ends (a second column at another phase)
			const bool read = ((bestFont[y] != NULL) && whole) || !wide;
			bool pieces = false;
			int piecesLeft = 0;
			for (int fi = 0; !read && (fi < STXT_FONTS); fi++) {
				const stxtFont& f = fonts[fi];
				if (!f.pitch || (seen[fi] < STXT_PIECES_SEEN)) continue;
				int left = 0;
				const int places = read_mixed(s, f, y, cells, &left);
				// over a wide reading, a second column past its ends (not a stray cell of a picture beside it)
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
			// a row read in pieces weighs its cells less the cells' worth of ink it left: of two bands a line
			// apart the one reading more of the text wins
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
	// a glyph fonts read as different letters takes the reading whose fonts' own glyphs the screen shows most;
	// none shown, it stays as drawn (and its word may choose)
	std::vector<uint64_t> shown;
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
			std::vector<stxtShared>::const_iterator it = std::lower_bound(f.shared.begin(), f.shared.end(), probe,
				[](const stxtShared& a, const stxtShared& b) { return a.key < b.key; });
			if ((it == f.shared.end()) || (it->key != c.glyph)) continue;
			const stxtReading* pick = NULL;
			size_t most = 0;
			for (const stxtReading& rd : it->readings) {
				size_t n = 0;
				for (uint64_t w : rd.witness) n += std::binary_search(shown.begin(), shown.end(), w) ? 1 : 0;
				if (n > most) {
					most = n;
					pick = &rd;
				}
			}
			if (!pick) continue;
			memcpy(c.rows, pick->rows, sizeof(c.rows));
			c.script = 0;
		}
	}
	const int rows = (int)chosen.size();
	for (int y : chosen) {
		std::vector<Cell>& band = best[y];
		choose(*bestFont[y], band, screen[bestFont[y]->pitch - 4]);
		const int p = bestFont[y]->pitch;
		for (const Cell& c : band) {
			if (runs_on(s, cur.data(), y, c, p)) continue;
			const int ca = c.x / 8;
			const int cb = (c.x + p - 1) / 8;
			// which of the (up to) two 8x8 cells across hold dots of the glyph itself, per 8x8 row
			// it spans: the twin's ink in a cell where the glyph has none (its gap column beside
			// a picture) takes the glyph's own colour, not that cell's
			bool own[2][2] = {{false, false}, {false, false}};
			for (int r = 0; r < 8; r++) {
				const int k = (y + r) / 8 - y / 8;
				for (int i = 0; i < p; i++)
					if (s.dot[y + r][c.x + i]) own[k][((c.x + i) / 8 == ca) ? 0 : 1] = true;
			}
			for (int r = 0; r < 8; r++) {
				// the colours of the 8x8 cells the line is in; the twin's ink over a cell of one
				// colour takes the ink of the glyph's other cell, else the row's
				const int cy = (y + r) / 8;
				const bool* mine = own[cy - y / 8];
				const bool spareOk = s.inked[cy][ca] || s.inked[cy][cb] || s.rowInked[cy];
				const uint32_t spare = s.inked[cy][ca] ? s.ink[cy][ca] : s.inked[cy][cb] ? s.ink[cy][cb] : s.rowInk[cy];
				const uint16_t v = c.rows[r];
				uint32_t* dst = out + (size_t)(y0 + y + r) * stride + x0 + 2 * c.x;
				for (int h = 0; h < 2 * p; h++) {
					const int cx = (c.x + h / 2) / 8;
					const bool flip = (h / 2 < c.split) ? c.flipL : c.flipR;
					const int side = (cx == ca) ? 0 : 1;
					if ((((v >> (15 - h)) & 1) != 0) == flip) {
						dst[h] = s.paper[cy][cx];
					} else if (!c.flipL && !c.flipR && (ca != cb) && !mine[side] && mine[side ^ 1] && s.inked[cy][side ? ca : cb]) {
						dst[h] = s.ink[cy][side ? ca : cb];
					} else if (s.inked[cy][cx]) {
						dst[h] = s.ink[cy][cx];
					} else if (spareOk) {
						dst[h] = spare;
					}
				}
			}
		}
	}
	lastIn.swap(cur);
	lastOut.resize(STXT_W * 2 * STXT_H);
	for (int y = 0; y < STXT_H; y++)
		memcpy(&lastOut[y * STXT_W * 2], out + (size_t)(y0 + y) * stride + x0, STXT_W * 2 * 4);
	lastRows = rows;
	return rows;
}

#ifndef STXT_LAB

xSmallText* stxt_new() {
	xSmallText* st = new xSmallText;
	static const char* files[] = {":/res/smalltext/twins4.bin", ":/res/smalltext/twins5.bin", ":/res/smalltext/twins6.bin", NULL};
	for (int i = 0; files[i]; i++) {
		QFile file(files[i]);
		if (!file.open(QIODevice::ReadOnly)) continue;
		QByteArray data = file.readAll();
		st->load((const unsigned char*)data.constData(), data.size());
	}
	return st;
}

xSmallText* stxt_shared() {
	static xSmallText* st = NULL;
	if (!st) st = stxt_new();
	return st;
}

#endif
