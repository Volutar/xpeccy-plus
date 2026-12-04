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
	fonts[0].pitch = 0;
	fonts[1].pitch = 0;
	lastRows = 0;
}

bool xSmallText::loaded() const {
	return fonts[0].pitch || fonts[1].pitch;
}

bool xSmallText::load(const unsigned char* data, size_t size) {
	const unsigned char* end = data + size;
	if ((size < 16) || memcmp(data, "XPST", 4) || (data[4] != 1)) return false;
	int pitch = data[5];
	if ((pitch != 4) && (pitch != 6)) return false;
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
	fonts[(pitch == 4) ? 0 : 1] = fnt;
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
		cells.push_back(c);
	}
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
			}
			Cell c;
			c.x = x - p;
			memcpy(c.key, prev, sizeof(prev));
			c.hash = r.after;
			memcpy(c.rows, r.rows, sizeof(c.rows));
			c.split = p;
			c.flipL = c.flipR = false;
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
	int rows = 0;
	std::vector<Cell> cells, best;
	for (int y = 0; y < STXT_H; y += 8) {
		// the pitch and phase reading most of the row; 2 cells at least, not a glyph met by chance in a picture
		const stxtFont* bestFont = NULL;
		best.clear();
		for (int fi = 0; fi < 2; fi++) {
			const stxtFont& f = fonts[fi];
			if (!f.pitch) continue;
			for (int ph = 0; ph < f.pitch; ph++) {
				if (read_row(s, f, y, ph, cells) && (cells.size() >= 2) && (cells.size() > best.size())) {
					best.swap(cells);
					bestFont = &f;
				}
			}
		}
		if (!bestFont) continue;
		pair_rules(s, *bestFont, y, best);
		rows++;
		const int p = bestFont->pitch;
		const int cy = y / 8;
		for (const Cell& c : best) {
			// the twin's ink over a cell of one colour: the ink of the glyph's other cell, else the row's
			const int ca = c.x / 8;
			const int cb = (c.x + p - 1) / 8;
			const bool spareOk = s.inked[cy][ca] || s.inked[cy][cb] || s.rowInked[cy];
			const uint32_t spare = s.inked[cy][ca] ? s.ink[cy][ca] : s.inked[cy][cb] ? s.ink[cy][cb] : s.rowInk[cy];
			for (int r = 0; r < 8; r++) {
				const uint16_t v = c.rows[r];
				uint32_t* dst = out + (size_t)(y0 + y + r) * stride + x0 + 2 * c.x;
				for (int h = 0; h < 2 * p; h++) {
					const int cx = (c.x + h / 2) / 8;
					const bool flip = (h / 2 < c.split) ? c.flipL : c.flipR;
					if ((((v >> (15 - h)) & 1) != 0) == flip) {
						dst[h] = s.paper[cy][cx];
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

xSmallText* stxt_shared() {
	static xSmallText* st = NULL;
	if (!st) {
		st = new xSmallText;
		static const char* files[] = {":/res/smalltext/twins4.bin", ":/res/smalltext/twins6.bin", NULL};
		for (int i = 0; files[i]; i++) {
			QFile file(files[i]);
			if (!file.open(QIODevice::ReadOnly)) continue;
			QByteArray data = file.readAll();
			st->load((const unsigned char*)data.constData(), data.size());
		}
	}
	return st;
}

#endif
