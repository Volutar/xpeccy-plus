#pragma once

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <vector>

#define STXT_FONTS	3

// View > Crisp Text: a row of 4 to 6 dot text whose glyphs are all known is redrawn on the half-dot grid

typedef struct {
	uint64_t key;			// FNV-1a 64 of the cell's 8 bytes, dots from bit 7, the gap column first
	uint16_t rows[8];		// the twin: 2 * pitch half-dots a row from bit 15 down, then one past the cell at any pitch (4 dot twins have it)
	uint8_t script;			// 1/2: votes Latin/Cyrillic; 3/4: drawn both ways, other twin in alts; 5: a mark; 6: a stop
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

// one font's letter for a glyph fonts read as different letters, taken where that font's own glyphs show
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
	std::vector<uint32_t> index;	// glyphs by key, open addressing: position + 1, 0 empty
	std::vector<stxtRule> rules;
	std::vector<stxtGlyph> alts;	// a glyph drawn both ways: its other twin; sorted
	std::vector<stxtShared> shared;	// sorted by key
} stxtFont;

struct xStxtWork;

class xSmallText {
	public:
		xSmallText();
		~xSmallText();
		bool load(const unsigned char* data, size_t size);	// one res/smalltext/twinsN.bin
		bool loaded() const;
		// the 256x192 screen at x0,y0 of pic (RGBA, 2 pixels a dot) redrawn in place: rows redrawn, 0 if hi-res
		// or Auto found no text.
		// under: 32x24 bytes, non-zero on a cell left alone: a layer (stxt_mask_cut), shapes mixed (stxt_mask_add); null: none.
		// always: any screen, else Auto; frame: the machine's frame number, for Auto's hold (STXT_HOLD), -1: no hold
		int redraw(uint32_t* pic, int stride, int x0, int y0, const uint8_t* under = NULL, bool always = true, int frame = -1);
	private:
		stxtFont fonts[STXT_FONTS];	// 4, 5 and 6 dots
		std::unique_ptr<xStxtWork> work;	// a frame's buffers, kept for the next
		std::vector<uint32_t> cur;	// the screen read, a colour a dot
		std::vector<uint32_t> lastIn;	// the screen last read
		std::vector<uint8_t> curOther, lastOther;	// redraw's cells, of cur and of lastIn
		std::vector<uint32_t> lastOut;	// lastIn redrawn
		int lastRows;
		bool lastText;			// lastIn holds text
		bool lastDrawn;			// lastOut is lastIn's
		int textFrame;			// the last frame that held text, -1: none
};

// the program's own, from the resources (gui thread)
xSmallText* stxt_shared();
// one more from the resources, for another thread
xSmallText* stxt_new();
