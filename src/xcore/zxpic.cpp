// ZX pictures read to dots (zxpic.h)

#include "zxpic.h"

#include <algorithm>
#include <cstring>

#define PIC_PIX		6144
#define PIC_SCR		6912
#define PIC_PLUS	6976		// with the ULA+ palette
#define PIC_ATTR	768
#define PIC_LINES	(2 * PIC_PIX)	// an attribute for each eight dots

static int pix_adr(int x, int y) {
	return ((y & 0xc0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2) | (x >> 3);
}

static int line_adr(int x, int y) {
	return (y << 5) | (x >> 3);
}

static unsigned char dot_color(int bits, int attr, int x) {
	const int col = ((bits << (x & 7)) & 0x80) ? attr : (attr >> 3);
	return (unsigned char)((col & 7) | ((attr & 0x40) >> 3));
}

static unsigned char scr_dot(const unsigned char* scr, int x, int y) {
	return dot_color(scr[pix_adr(x, y)], scr[PIC_PIX + ((y >> 3) << 5) + (x >> 3)], x);
}

static bool ends(const std::string& name, const char* ext) {
	const size_t len = std::strlen(ext);
	if (name.size() <= len) return false;
	for (size_t i = 0; i < len; i++) {
		char ch = name[name.size() - len + i];
		if ((ch >= 'A') && (ch <= 'Z')) ch += 32;
		if (ch != ext[i]) return false;
	}
	return true;
}

static bool is_attr(const std::string& name, size_t size) {
	return (size == PIC_ATTR) && (ends(name, ".atr") || ends(name, ".attr"));
}

static bool is_giga(const std::string& name, size_t size) {
	return (size == 2 * PIC_SCR) && (ends(name, ".img") || ends(name, ".gsc") || ends(name, ".scr"));
}

static bool is_chr(const std::string& name) {
	return ends(name, ".ch$") || ends(name, ".chr$") || ends(name, ".ch-");
}

static bool is_lines(const std::string& name, size_t size) {
	return (size == PIC_LINES) && (ends(name, ".scr") || ends(name, ".mlt") || ends(name, ".mc"));
}

bool zxpic_ext(const std::string& name) {
	return is_chr(name) || ends(name, ".atr") || ends(name, ".attr") || ends(name, ".gsc") || ends(name, ".mlt") || ends(name, ".mc");
}

bool zxpic_may_be(const std::string& name, size_t size) {
	return is_attr(name, size) || is_giga(name, size) || is_lines(name, size) || (is_chr(name) && (size > 7) && (size <= ZXPIC_MAX));
}

template <typename Dot> static void put_dots(xZxPic* pic, Dot dot) {
	pic->dots.resize(ZXPIC_WID * ZXPIC_HEI);
	for (int y = 0; y < ZXPIC_HEI; y++)
		for (int x = 0; x < ZXPIC_WID; x++) pic->dots[y * ZXPIC_WID + x] = dot(x, y);
}

// "chr$", the cells across and down, 9 or 18 bytes a cell: 8 of dots and the attribute, once or
// for each frame. A small one stands in the middle, on black
static bool read_chr(const unsigned char* data, size_t size, xZxPic* pic) {
	static const char mark[] = "chr$";
	for (int i = 0; i < 4; i++)
		if ((size < 7) || ((data[i] | (((data[i] >= 'A') && (data[i] <= 'Z')) ? 0x20 : 0)) != (unsigned char)mark[i])) return false;
	const int wid = data[4], hei = data[5], cell = data[6];
	if (!wid || !hei || (wid > 32) || (hei > 24) || ((cell != 9) && (cell != 18))) return false;
	if (size < size_t(7 + wid * hei * cell)) return false;
	const int left = (32 - wid) / 2 * 8, top = (24 - hei) / 2 * 8;
	put_dots(pic, [=](int x, int y) {
		x -= left;
		y -= top;
		if ((x < 0) || (y < 0) || (x >= wid * 8) || (y >= hei * 8)) return (unsigned char)0;
		const unsigned char* at = data + 7 + ((y >> 3) * wid + (x >> 3)) * cell;
		const unsigned char one = dot_color(at[y & 7], at[8], x);
		const unsigned char two = (cell == 18) ? dot_color(at[9 + (y & 7)], at[17], x) : one;
		return (unsigned char)(one | (two << 4));
	});
	return true;
}

static int edge_color(const std::vector<unsigned char>& dots) {
	int cnt[8] = {0};
	auto add = [&](int x, int y) {
		const unsigned char dot = dots[y * ZXPIC_WID + x];
		cnt[dot & 7]++;
		cnt[(dot >> 4) & 7]++;
	};
	for (int x = 0; x < ZXPIC_WID; x++) {
		add(x, 0);
		add(x, ZXPIC_HEI - 1);
	}
	for (int y = 1; y < ZXPIC_HEI - 1; y++) {
		add(0, y);
		add(ZXPIC_WID - 1, y);
	}
	return int(std::max_element(cnt, cnt + 8) - cnt);
}

bool zxpic_read(const unsigned char* data, size_t size, const std::string& name, xZxPic* pic) {
	*pic = xZxPic();
	if (ends(name, ".scr") && ((size == PIC_PIX) || (size == PIC_SCR) || (size == PIC_PLUS))) {
		pic->scr.assign(data, data + size);
		if (size == PIC_PIX) pic->scr.resize(PIC_SCR, 0x38);	// black on white
		return true;
	}
	if (is_attr(name, size)) {	// every second dot is ink
		pic->scr.resize(PIC_SCR);
		for (int y = 0; y < ZXPIC_HEI; y++)
			std::memset(&pic->scr[pix_adr(0, y)], (y & 1) ? 0xaa : 0x55, 32);
		std::copy(data, data + size, pic->scr.begin() + PIC_PIX);
		return true;
	}
	if (is_giga(name, size)) {
		put_dots(pic, [=](int x, int y) {return (unsigned char)(scr_dot(data, x, y) | (scr_dot(data + PIC_SCR, x, y) << 4));});
	} else if (is_lines(name, size)) {
		// .mlt has its attributes line by line, .mc its dots too; Timex's are both as the screen
		const bool dots = ends(name, ".mc"), attrs = dots || ends(name, ".mlt");
		put_dots(pic, [=](int x, int y) {
			const unsigned char one = dot_color(data[dots ? line_adr(x, y) : pix_adr(x, y)], data[PIC_PIX + (attrs ? line_adr(x, y) : pix_adr(x, y))], x);
			return (unsigned char)(one | (one << 4));
		});
	} else if (!is_chr(name) || !read_chr(data, size, pic)) {
		return false;
	}
	pic->border = edge_color(pic->dots);
	return true;
}
