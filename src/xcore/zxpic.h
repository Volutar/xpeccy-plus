#pragma once

// ZX pictures that are not a plain screen: read to dots, no window and no machine here. The
// bytes may come from a server: sizes are checked before anything is read.

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#define ZXPIC_WID	256
#define ZXPIC_HEI	192
#define ZXPIC_MAX	13831		// bytes of the largest: a chr$ of a whole screen, two frames

struct xZxPic {
	// a plain screen the machine can show itself: 6912 bytes, or 6976 with the ULA+ palette
	std::vector<unsigned char> scr;
	// else ZXPIC_WID x ZXPIC_HEI dots: a color of each frame, 0..15, the second in the high
	// bits. A picture of one frame has the same in both
	std::vector<unsigned char> dots;
	int border = 0;		// the color its outer dots have most; the view finds a plain screen's
	bool empty() const {return scr.empty() && dots.empty();}
};

// One of a dot's three lights, 0..255, of two frames shown in turn: mixed as the eye does, by
// light, not by value
inline int zxpic_mix(int one, int two) {
	return (one == two) ? one : int(std::lround(std::pow((std::pow(one, 2.2) + std::pow(two, 2.2)) / 2, 1 / 2.2)));
}

// By the name's extension and the size: .scr (Timex 8x1 too), .atr, .img of two screens (.gsc),
// chr$ of 32x24 cells at most (many are larger), .mlt, .mc. false for anything else; FLASH is not shown but in a plain one
bool zxpic_read(const unsigned char* data, size_t size, const std::string& name, xZxPic* pic);
// an extension only these pictures have: not .scr, nor .img, a disk's too
bool zxpic_ext(const std::string& name);
// the size and the extension alone: may be one of those; a plain screen is none
bool zxpic_may_be(const std::string& name, size_t size);
