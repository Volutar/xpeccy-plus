#pragma once

#include <stddef.h>
#include <stdint.h>
#include <vector>

#define STXT_FONTS	3

// View > Crisp Text: a row of 4 to 6 dot text whose glyphs are all known is redrawn on the half-dot grid

typedef struct {
	uint64_t key;			// FNV-1a 64 of the cell's 8 bytes, dots from bit 7, the gap column first
	uint16_t rows[8];		// the twin: 2 * pitch half-dots a row from bit 15 down
	uint8_t script;			// 1/2: votes Latin/Cyrillic; 3/4: drawn Latin/Cyrillic, the other twin in alts; 5: a mark; 6: a stop - its row not read
	bool wide;			// a proportional font's wide letter, read whole where a cell cuts it
} stxtGlyph;

// a letter drawn over two cells: the cell after `after`, with `mask` in its column 0, redraws `after`
typedef struct {
	uint64_t after;
	uint8_t mask;			// column 0, bit 7 = line 0
	uint8_t keep;			// the cell itself stays as it is
	uint16_t rows[8];		// what the cell before becomes
	std::vector<uint64_t> except;
	std::vector<stxtGlyph> repl;	// what the cell becomes, by its key; sorted
} stxtRule;

// a glyph one font reads as one letter and another as another (N of one, M of another): a twin for each,
// taken where the screen shows the glyphs only those fonts have
typedef struct {
	uint16_t rows[8];
	std::vector<uint64_t> witness;	// keys, sorted
} stxtReading;

typedef struct {
	uint64_t key;
	std::vector<stxtReading> readings;
} stxtShared;

typedef struct {
	int pitch;			// 0: not loaded
	std::vector<stxtGlyph> glyphs;	// sorted by key
	std::vector<stxtRule> rules;
	std::vector<stxtGlyph> alts;	// a glyph drawn both ways (Latin N, Cyrillic I): its other twin; sorted
	std::vector<stxtShared> shared;	// sorted by key
} stxtFont;

class xSmallText {
	public:
		xSmallText();
		bool load(const unsigned char* data, size_t size);	// one res/smalltext/twinsN.bin
		bool loaded() const;
		// the 256x192 screen at x0,y0 of frame (RGBA words, 2 pixels a dot) redrawn into out, which
		// holds a copy of frame (or is frame); the rows redrawn, 0 for a hi-res screen
		int redraw(const uint32_t* frame, uint32_t* out, int stride, int x0, int y0);
	private:
		stxtFont fonts[STXT_FONTS];	// 4, 5 and 6 dots
		std::vector<uint32_t> cur;	// the screen read, a colour a dot
		std::vector<uint32_t> lastIn;	// the screen last redrawn, and what went out
		std::vector<uint32_t> lastOut;
		int lastRows;
		std::vector<uint64_t> work;	// smalltext.cpp's Screen
};

// the program's own, from the resources (gui thread)
xSmallText* stxt_shared();
// one more from the resources, for another thread
xSmallText* stxt_new();
