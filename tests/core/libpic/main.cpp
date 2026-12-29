// The Online Library's pictures (src/xgui/libpic.cpp): good files read as they were drawn, and
// bad ones refused or cut short, as their bytes come from a server.
#include <QBuffer>
#include <QImage>
#include <QString>
#include <QtEndian>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include <zlib.h>

#include "../../../src/xgui/libpic.h"

static int failures;

static void check(const char* name, bool ok) {
	std::printf("%s: %s\n", name, ok ? "ok" : "FAIL");
	if (!ok) failures++;
}

// ------------------------------------------------------------------ GIF

static QByteArray gif_lzw(const std::vector<unsigned char>& dots, int bits) {
	QByteArray out;
	unsigned acc = 0;
	int have = 0, wide = bits + 1, next = (1 << bits) + 2;
	auto put = [&](int code) {
		acc |= unsigned(code) << have;
		for (have += wide; have >= 8; have -= 8, acc >>= 8) out.append(char(acc & 0xff));
	};
	std::map<std::string, int> codes;
	auto code = [&](const std::string& str) {return (str.size() == 1) ? int((unsigned char)str[0]) : codes[str];};
	put(1 << bits);
	std::string str;
	for (unsigned char dot : dots) {
		const std::string more = str + char(dot);
		if ((more.size() == 1) || codes.count(more)) {
			str = more;
			continue;
		}
		put(code(str));
		// a full table stays as it is: no clear code after it
		if (next < 4096) {
			codes[more] = next;
			if ((next++ == (1 << wide)) && (wide < 12)) wide++;
		}
		str = std::string(1, char(dot));
	}
	put(code(str));
	put((1 << bits) + 1);
	if (have) out.append(char(acc));
	return out;
}

struct xGif {
	int wid = 16, hei = 16, bits = 4;
	bool rows = false;		// interlaced
	int none = -1;			// the transparent color
	QRect frame;			// null: the whole picture
};

static unsigned char gif_dot(int x, int y, int bits) {
	return (unsigned char)((x * 7 + y * 13 + x * y) & ((1 << bits) - 1));
}

static QRgb gif_color(int col) {
	return qRgb(col, 255 - col, (col * 5) & 255);
}

static QByteArray gif_make(const xGif& gif) {
	const QRect frame = gif.frame.isNull() ? QRect(0, 0, gif.wid, gif.hei) : gif.frame;
	QByteArray res("GIF89a");
	auto word = [&res](int num) {res.append(char(num & 255)); res.append(char(num >> 8));};
	word(gif.wid);
	word(gif.hei);
	res.append(char(0x80 | (gif.bits - 1)));
	res.append(2, char(0));
	for (int i = 0; i < (1 << gif.bits); i++) {
		const QRgb col = gif_color(i);
		res.append(char(qRed(col)));
		res.append(char(qGreen(col)));
		res.append(char(qBlue(col)));
	}
	if (gif.none >= 0) {
		res.append("\x21\xf9\x04\x01", 4);
		res.append(2, char(0));
		res.append(char(gif.none));
		res.append(char(0));
	}
	res.append(char(0x2c));
	word(frame.x());
	word(frame.y());
	word(frame.width());
	word(frame.height());
	res.append(char(gif.rows ? 0x40 : 0));
	std::vector<unsigned char> dots;
	auto row = [&](int y) {for (int x = 0; x < frame.width(); x++) dots.push_back(gif_dot(x, y, gif.bits));};
	if (gif.rows) {
		for (int y = 0; y < frame.height(); y += 8) row(y);
		for (int y = 4; y < frame.height(); y += 8) row(y);
		for (int y = 2; y < frame.height(); y += 4) row(y);
		for (int y = 1; y < frame.height(); y += 2) row(y);
	} else {
		for (int y = 0; y < frame.height(); y++) row(y);
	}
	res.append(char(gif.bits));
	const QByteArray data = gif_lzw(dots, gif.bits);
	for (int pos = 0; pos < data.size(); pos += 255) {
		const QByteArray part = data.mid(pos, 255);
		res.append(char(part.size()));
		res.append(part);
	}
	res.append(char(0));
	res.append(char(0x3b));
	return res;
}

static bool gif_same(const QImage& img, const xGif& gif) {
	if (img.size() != QSize(gif.wid, gif.hei)) return false;
	const QRect frame = gif.frame.isNull() ? QRect(0, 0, gif.wid, gif.hei) : gif.frame;
	for (int y = 0; y < gif.hei; y++) {
		for (int x = 0; x < gif.wid; x++) {
			const int col = frame.contains(x, y) ? gif_dot(x - frame.x(), y - frame.y(), gif.bits) : gif.none;
			const bool clear = !frame.contains(x, y) || (col == gif.none);
			if (img.pixel(x, y) != (clear ? 0 : gif_color(col))) return false;
		}
	}
	return true;
}

static void gifs() {
	auto read = [](const QByteArray& data) {return lib_picture("a.gif", data);};
	xGif gif;
	check("gif", gif_same(read(gif_make(gif)), gif));
	gif.rows = true;
	gif.hei = 13;
	check("gif, interlaced", gif_same(read(gif_make(gif)), gif));
	gif.none = 3;
	check("gif, transparent", gif_same(read(gif_make(gif)), gif));
	gif.frame = QRect(2, 3, 9, 10);
	check("gif, a frame smaller than the screen", gif_same(read(gif_make(gif)), gif));
	gif.frame = QRect(8, 3, 9, 10);
	check("gif, a frame out of the screen", read(gif_make(gif)).isNull());
	xGif big;
	big.wid = big.hei = 256;
	big.bits = 8;
	const QByteArray full = gif_make(big);
	check("gif, a full table of codes", gif_same(read(full), big));
	const QImage cut = read(full.left(full.size() / 2));
	check("gif, cut short", (cut.size() == QSize(256, 256)) && (cut.pixel(5, 0) == gif_color(gif_dot(5, 0, 8))) && !cut.pixel(5, 255));
	big.bits = 1;
	check("gif, codes of one bit", read(gif_make(big)).isNull());
	big.bits = 2;
	big.wid = 1025;
	check("gif, too wide", read(gif_make(big)).isNull());
	bool calm = true;
	for (int size = 0; size < full.size(); size += (size < 900) ? 1 : 997) {
		const QImage part = read(full.left(size));
		calm &= part.isNull() || (part.size() == QSize(256, 256));
	}
	check("gif, cut anywhere", calm);
}

// ------------------------------------------------------------------ PNG

static QByteArray png_chunk(const char* type, const QByteArray& data) {
	QByteArray res(4, 0);
	qToBigEndian<quint32>(data.size(), res.data());
	const QByteArray body = QByteArray(type, 4) + data;
	QByteArray sum(4, 0);
	qToBigEndian<quint32>(crc32(0, (const Bytef*)body.constData(), body.size()), sum.data());
	return res + body + sum;
}

// 8 bits a dot of a palette, with raw bytes of picture data
static QByteArray png_make(int wid, int hei, const QByteArray& raw, const QByteArray& extra = QByteArray()) {
	QByteArray head(13, 0);
	qToBigEndian<quint32>(wid, head.data());
	qToBigEndian<quint32>(hei, head.data() + 4);
	head[8] = 8;
	head[9] = 3;
	uLongf size = compressBound(raw.size());
	QByteArray data(int(size), 0);
	compress2((Bytef*)data.data(), &size, (const Bytef*)raw.constData(), raw.size(), 9);
	data.truncate(int(size));
	QByteArray pal;
	for (int i = 0; i < 4; i++) pal.append(char(i * 60)).append(char(10)).append(char(200));
	return QByteArray("\x89PNG\r\n\x1a\n", 8) + png_chunk("IHDR", head) + png_chunk("PLTE", pal) + extra
		+ png_chunk("IDAT", data) + png_chunk("IEND", QByteArray());
}

static int said;		// messages of Qt and libpng

static void pngs() {
	auto read = [](const QByteArray& data) {return lib_picture("a.png", data);};
	QByteArray raw;
	for (int y = 0; y < 8; y++) {
		raw.append(char(0));
		for (int x = 0; x < 8; x++) raw.append(char((x + y) & 3));
	}
	const QImage img = read(png_make(8, 8, raw));
	check("png", (img.size() == QSize(8, 8)) && (img.pixel(2, 1) == qRgb(180, 10, 200)));
	const QByteArray clear = png_chunk("tRNS", QByteArray(1, 0));
	said = 0;
	const QtMessageHandler was = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString&) {said++;});
	const QImage thin = read(png_make(8, 8, raw, clear + png_chunk("tRNS", QByteArray(4, 0))));
	qInstallMessageHandler(was);
	check("png, the second tRNS left out", !said && (qAlpha(thin.pixel(0, 0)) == 0) && (qAlpha(thin.pixel(1, 0)) == 255));
	const QImage told = read(png_make(8, 8, raw, png_chunk("tEXt", QByteArray("a\0b", 3))));
	check("png, a text left out", (told.size() == QSize(8, 8)) && told.text("a").isEmpty());
	check("png, data past the picture", read(png_make(8, 8, raw + QByteArray(1 << 24, 0))).isNull());
	check("png, too large", read(png_make(2049, 8, raw)).isNull());
	const QByteArray whole = png_make(8, 8, raw);
	bool calm = true;
	for (int size = 0; size < whole.size(); size++) calm &= read(whole.left(size)).isNull();
	check("png, cut anywhere", calm);
}

// ------------------------------------------------------------------ JPEG

static void jpegs() {
	auto read = [](const QByteArray& data) {return lib_picture("a.jpg", data);};
	auto make = [](int wid, int hei) {
		QImage img(wid, hei, QImage::Format_RGB32);
		img.fill(qRgb(200, 40, 90));
		QByteArray res;
		QBuffer buf(&res);
		buf.open(QIODevice::WriteOnly);
		img.save(&buf, "jpeg", 95);
		return res;
	};
	auto part = [](int mark, const QByteArray& data) {
		QByteArray res(4, char(0xff));
		res[1] = char(mark);
		qToBigEndian<quint16>(quint16(data.size() + 2), res.data() + 2);
		return res + data;
	};
	const QByteArray whole = make(40, 24);
	const QImage img = read(whole);
	check("jpeg", (img.size() == QSize(40, 24)) && (qAbs(qRed(img.pixel(9, 9)) - 200) < 6) && (qAbs(qGreen(img.pixel(9, 9)) - 40) < 6));
	const QImage told = read(whole.left(2) + part(0xfe, "a text") + part(0xe1, QByteArray("Exif\0\0", 6) + QByteArray(9000, 'x')) + whole.mid(2));
	check("jpeg, a text and camera data left out", (told == img) && told.textKeys().isEmpty());
	check("jpeg, too large", read(make(2049, 8)).isNull());
	const int scan = whole.indexOf("\xff\xda");
	QByteArray many = whole.left(whole.size() - 2);
	for (int i = 0; i < 40; i++) many += whole.mid(scan, whole.size() - 2 - scan);
	check("jpeg, scan after scan", (scan > 0) && read(many + whole.right(2)).isNull());
	bool calm = true;
	for (int size = 0; size < whole.size(); size++) calm &= read(whole.left(size)).isNull();
	check("jpeg, cut anywhere", calm);
	unsigned seed = 1;
	for (int i = 0; i < 3000; i++) {	// any byte wrong: nothing, or a picture of a size allowed
		QByteArray bad = whole;
		for (int n = 0; n < 3; n++) {
			seed = seed * 1103515245 + 12345;
			bad[int((seed >> 8) % bad.size())] = char(seed >> 24);
		}
		const QImage got = read(bad);
		calm &= got.isNull() || ((got.width() <= 2048) && (got.height() <= 2048));
	}
	check("jpeg, wrong bytes", calm);
}

int main() {
	QByteArray scr(6912, 0);
	scr[0] = char(0x80);
	scr[6144] = 0x46;
	const QImage img = lib_picture("a.SCR", scr);
	check("scr", (img.size() == QSize(256, 192)) && (img.pixel(0, 0) == qRgb(255, 255, 0)) && (img.pixel(1, 0) == qRgb(0, 0, 0)));
	check("scr of another size", lib_picture("a.scr", scr.left(6911)).isNull());
	QByteArray giga = scr + scr;
	giga[6912 + 6144] = 0x07;		// yellow and white in turn; black in both
	const QImage two = lib_picture("a.img", giga);
	check("gigascreen", (two.size() == QSize(256, 192)) && (two.pixel(0, 0) == qRgb(232, 232, 150)) && (two.pixel(1, 0) == qRgb(0, 0, 0)));
	check("img of another size", lib_picture("a.img", giga + "a").isNull());
	check("another format", lib_picture("a.gif", "BM not a picture").isNull() && lib_picture("a.png", QByteArray()).isNull());
	gifs();
	pngs();
	jpegs();
	std::printf("%d failed\n", failures);
	return failures ? 1 : 0;
}
