// ZX pictures that are not a plain screen (src/xcore/zxpic.cpp): each format's layout, and bad
// files refused, as their bytes come from a server.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../../../src/xcore/zxpic.h"

typedef std::vector<unsigned char> Bytes;

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

static xZxPic got;

// a buffer of exactly this size, so that a read past its end is seen
static bool read(const Bytes& data, const char* name) {
	unsigned char* own = new unsigned char[data.empty() ? 1 : data.size()];
	if (!data.empty()) std::memcpy(own, data.data(), data.size());
	const bool ok = zxpic_read(own, data.size(), name, &got);
	delete[] own;
	return ok;
}

static int dot(int x, int y) {
	return got.dots[y * ZXPIC_WID + x];
}

int main() {
	std::printf("== formats\n");
	Bytes scr(6912, 0);
	check("a plain screen", read(scr, "a.SCR") && (got.scr == scr) && got.dots.empty());
	check("with a palette", read(Bytes(6976, 1), "a.scr") && (got.scr.size() == 6976));
	check("the dots alone: black on white", read(Bytes(6144, 0xff), "a.scr") && (got.scr.size() == 6912) && (got.scr[6143] == 0xff) && (got.scr[6144] == 0x38));

	Bytes attr(768, 0);
	attr[33] = 0x47;
	check("attributes alone", read(attr, "a.atr") && (got.scr.size() == 6912) && (got.scr[6144 + 33] == 0x47)
		&& (got.scr[0] == 0x55) && (got.scr[0x100] == 0xaa) && (got.scr[0x20] == 0x55));

	Bytes two(13824, 0);
	two[0x100] = 0x80;			// the first frame's line 1: ink, bright red
	two[6144] = 0x42;
	two[6912 + 6144] = 0x0c;		// the second's: paper blue
	check("a gigascreen", read(two, "a.img") && (dot(0, 1) == (0x0a | (0x01 << 4))) && (dot(1, 1) == (0x08 | (0x01 << 4))) && (dot(8, 1) == 0));
	check("...under its other names", read(two, "a.gsc") && read(two, "a.scr") && (got.scr.empty()));

	Bytes lines(12288, 0);
	lines[0x100] = 0x01;			// line 1 as the screen has it, line 8 one after another
	lines[6144 + 0x100] = 0x07;
	lines[6144 + 0x20] = 0x04;
	check("Timex: attributes as the dots", read(lines, "a.scr") && (dot(7, 1) == 0x77) && (dot(7, 8) == 0));
	check(".mlt: attributes line by line", read(lines, "a.mlt") && (dot(7, 1) == 0x44));
	check(".mc: the dots too", read(lines, "a.mc") && (dot(7, 1) == 0) && (dot(7, 8) == 0x77));

	Bytes chr = {'C', 'H', 'R', '$', 2, 1, 18};
	chr.resize(7 + 2 * 18, 0);
	chr[7 + 18] = 0x80;			// the second cell, both frames
	chr[7 + 18 + 8] = 0x02;
	chr[7 + 18 + 9] = 0x80;
	chr[7 + 18 + 17] = 0x45;
	check("a small chr$: in the middle", read(chr, "a.ch$") && (dot(15 * 8 + 8, 11 * 8) == (0x02 | (0x0d << 4))) && (dot(15 * 8 + 7, 11 * 8) == 0));
	chr.pop_back();
	check("...cut short", !read(chr, "a.ch$") && got.empty());
	for (int bad : {0, 33, 255}) {
		Bytes wide = {'c', 'h', 'r', '$', (unsigned char)bad, 24, 9};
		wide.resize(7 + 255 * 24 * 9, 0);
		check("...of a wrong width", !read(wide, "a.chr$"));
	}
	Bytes whole = {'c', 'h', 'r', '$', 32, 24, 18};
	whole.resize(ZXPIC_MAX, 0x2a);
	check("...of a whole screen", read(whole, "a.ch-") && (dot(255, 191) != 0) && zxpic_may_be("a.ch-", ZXPIC_MAX));

	for (int y = 0; y < 192; y++) two[((y & 0xc0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2)] = 0;
	for (int i = 0; i < 768; i++) two[6144 + i] = two[6912 + 6144 + i] = 0x20;
	check("the border: the outer dots' color", read(two, "a.img") && (got.border == 4));

	for (const char* name : {"a.scr", "a.img", "a.atr", "a.mlt", "a.mc", "a.ch$", "a.trd", "scr", ""})
		for (size_t size : {0, 1, 6, 7, 767, 769, 6911, 6913, 12287, 13823, 13825})
			if (read(Bytes(size, 0x55), name)) {
				check("a wrong size refused", false);
				std::printf("  %s of %d\n", name, (int)size);
			}
	check("a disk's name and size", !zxpic_may_be("a.img", 737280) && zxpic_may_be("a.img", 13824) && !zxpic_may_be("a.scr", 6912));
	std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
