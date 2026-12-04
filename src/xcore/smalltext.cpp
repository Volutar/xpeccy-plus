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
	if ((size < 16) || memcmp(data, "XPST", 4) || (data[4] < 1) || (data[4] > 2)) return false;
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
			const uint8_t cls = p[8];
			p += 9;
			std::vector<stxtGlyph>::iterator it = std::lower_bound(fnt.glyphs.begin(), fnt.glyphs.end(), probe, by_key);
			if ((it != fnt.glyphs.end()) && (it->key == probe.key)) it->script = cls;
			if ((cls == 3) || (cls == 4)) {
				if (end - p < rowBytes) return false;
				p = rd_rows(p, pitch, probe.rows);
				probe.script = cls;
				fnt.alts.push_back(probe);
			}
		}
		std::sort(fnt.alts.begin(), fnt.alts.end(), by_key);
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

// every inked cell of the row at phase ph known, else false; a stray dot or a filled cell is left alone
bool read_row(const Screen& s, const stxtFont& f, int y, int ph, std::vector<Cell>& cells) {
	const int p = f.pitch;
	const uint8_t full = (uint8_t)(((1 << p) - 1) << (8 - p));
	static const uint8_t flips[4][2] = {{0, 0}, {1, 1}, {0, 1}, {1, 0}};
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
		for (int t = 0; !g && (t < tries); t++) {
			const uint8_t m = (uint8_t)((flips[t][0] ? (full & ~right) : 0) | (flips[t][1] ? right : 0));
			uint8_t k[8];
			for (int r = 0; r < 8; r++) k[r] = c.key[r] ^ m;
			g = find_glyph(f.glyphs, m ? stxt_hash(k) : c.hash);
			c.flipL = flips[t][0];
			c.flipR = flips[t][1];
		}
		if (!g) return false;
		memcpy(c.rows, g->rows, sizeof(c.rows));
		c.glyph = g->key;
		c.script = g->script;
		cells.push_back(c);
	}
	// a row of bar edges only (the 128 menu's stripes cut by a band, an underline, dashes)
	// is no text: at least two cells inked on three lines or more, as any letter is
	int letters = 0;
	for (const Cell& c : cells) {
		int lines = 0;
		for (int r = 0; r < 8; r++) lines += (c.key[r] != 0);
		if (lines > 2) letters++;
	}
	if (letters < 2) cells.clear();
	return true;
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
			size_t j = 0;
			while ((j < at.size()) && (at[j].first != x - p)) j++;
			if (j < at.size()) {
				cells[at[j].second] = c;
			} else {
				cells.push_back(c);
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
	// not overlap and read the most cells - a band of the grid wherever one reads at all, as cut
	// pieces of grid text are known too and would read it off the grid as well
	const int bands = STXT_H - 7;
	std::vector<Cell> cells;
	std::vector<std::vector<Cell> > best(bands);
	std::vector<const stxtFont*> bestFont(bands, (const stxtFont*)NULL);
	std::vector<int> weight(bands, 0);
	for (int y = 0; y < bands; y++) {
		for (int fi = 0; fi < STXT_FONTS; fi++) {
			const stxtFont& f = fonts[fi];
			if (!f.pitch) continue;
			for (int ph = 0; ph < f.pitch; ph++) {
				if (read_row(s, f, y, ph, cells) && (cells.size() >= 2) && (cells.size() > best[y].size())) {
					best[y].swap(cells);
					bestFont[y] = &f;
				}
			}
		}
		if (bestFont[y]) weight[y] = (int)best[y].size() + ((y % 8) ? 0 : 100000);
	}
	std::vector<int> most(STXT_H + 8, 0);		// the most weight the bands from line y on can take
	for (int y = STXT_H - 1; y >= 0; y--) {
		most[y] = most[y + 1];
		if ((y < bands) && weight[y] && (weight[y] + most[y + 8] > most[y])) most[y] = weight[y] + most[y + 8];
	}
	std::vector<int> chosen;
	int screen[STXT_FONTS][2] = {};		// the voting letters of each width's rows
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
		y += 8;
	}
	const int rows = (int)chosen.size();
	for (int y : chosen) {
		std::vector<Cell>& band = best[y];
		choose(*bestFont[y], band, screen[bestFont[y]->pitch - 4]);
		const int p = bestFont[y]->pitch;
		for (const Cell& c : band) {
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
