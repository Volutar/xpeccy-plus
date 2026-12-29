#include "libpic.h"

#include <QBuffer>
#include <QImageReader>
#include <QtEndian>
#include <cmath>
#include <vector>
#include <zlib.h>

#include "../libxpeccy/filetypes/filetypes.h"
#include "../xcore/library.h"

#define PIC_PNG_SIDE	2048	// the largest in the list are 1920x1080
#define PIC_JPG_SCANS	32	// a progressive one has about 10; each goes over the whole picture
#define PIC_GIF_SIDE	1024	// ...and 500x375

static QImage lib_screen(const QByteArray& scr) {
	QImage img(256, 192, QImage::Format_RGB32);
	for (int y = 0; y < 192; y++) {
		QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(y));
		for (int x = 0; x < 256; x++) {
			const int atr = (unsigned char)scr[zx_atr_adr_xy(x, y)];
			const bool ink = (scr[zx_pix_adr_xy(x, y)] << (x & 7)) & 0x80;
			const int col = ink ? atr : (atr >> 3);
			const int lev = (atr & 0x40) ? 255 : 205;
			line[x] = qRgb((col & 2) ? lev : 0, (col & 4) ? lev : 0, (col & 1) ? lev : 0);
		}
	}
	return img;
}

// two screens shown in turn, mixed as the eye does: by light, not by value
static QImage lib_giga(const QByteArray& data) {
	QImage img = lib_screen(data.left(SCR_SIZE));
	const QImage other = lib_screen(data.mid(SCR_SIZE));
	auto mix = [](int a, int b) {
		return (a == b) ? a : qRound(std::pow((std::pow(a, 2.2) + std::pow(b, 2.2)) / 2, 1 / 2.2));
	};
	int mixed[3][3];
	static const int levels[] = {0, 205, 255};
	for (int i = 0; i < 9; i++) mixed[i / 3][i % 3] = mix(levels[i / 3], levels[i % 3]);
	auto level = [](int val) {return (val > 205) ? 2 : (val ? 1 : 0);};
	for (int y = 0; y < img.height(); y++) {
		QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(y));
		const QRgb* with = reinterpret_cast<const QRgb*>(other.constScanLine(y));
		for (int x = 0; x < img.width(); x++) {
			line[x] = qRgb(mixed[level(qRed(line[x]))][level(qRed(with[x]))],
				mixed[level(qGreen(line[x]))][level(qGreen(with[x]))],
				mixed[level(qBlue(line[x]))][level(qBlue(with[x]))]);
		}
	}
	return img;
}

// the data unpack to no more than a picture of this size can take
static bool png_fits(const QByteArray& data, const QSize& size) {
	const quint64 most = quint64(size.width()) * size.height() * 8 + size.height() * 4 + 64;
	std::vector<unsigned char> buf(1 << 16);
	z_stream zs = {};
	if (inflateInit(&zs) != Z_OK) return false;
	zs.next_in = (Bytef*)data.constData();
	zs.avail_in = data.size();
	quint64 out = 0;
	int err = Z_OK;
	while ((err == Z_OK) && (out <= most)) {
		zs.next_out = buf.data();
		zs.avail_out = (uInt)buf.size();
		err = inflate(&zs, Z_NO_FLUSH);
		out += buf.size() - zs.avail_out;
	}
	inflateEnd(&zs);
	return (err == Z_STREAM_END) && (out <= most);
}

// Only what makes the picture: packed texts and profiles unpack to a thousand times their size
static QByteArray png_plain(const QByteArray& data, QSize* size) {
	QByteArray res = data.left(8);
	QByteArray packed;
	bool clear = false;		// one tRNS: each more is a warning in the log
	qint64 pos = 8;
	while (pos + 12 <= data.size()) {
		const qint64 len = qFromBigEndian<quint32>(data.constData() + pos);
		if (pos + 12 + len > data.size()) return QByteArray();
		const QByteArray type = data.mid(pos + 4, 4);
		if ((pos == 8) != (type == "IHDR")) return QByteArray();
		if (type == "IHDR") {
			if (len != 13) return QByteArray();
			const quint32 wid = qFromBigEndian<quint32>(data.constData() + pos + 8);
			const quint32 hei = qFromBigEndian<quint32>(data.constData() + pos + 12);
			if (!wid || !hei || (wid > PIC_PNG_SIDE) || (hei > PIC_PNG_SIDE)) return QByteArray();
			*size = QSize(wid, hei);
		}
		const bool trns = (type == "tRNS") && !clear && packed.isEmpty();
		clear |= trns;
		if ((type == "IHDR") || (type == "PLTE") || trns || (type == "IDAT") || (type == "IEND"))
			res += data.mid(pos, 12 + len);
		if (type == "IDAT") packed += data.mid(pos + 8, len);
		if (type == "IEND") return png_fits(packed, *size) ? res : QByteArray();
		pos += 12 + len;
	}
	return QByteArray();
}

static QImage png_picture(const QByteArray& data) {
	QSize size;
	QByteArray plain = png_plain(data, &size);
	if (plain.isEmpty()) return QImage();
	QBuffer buf(&plain);
	buf.open(QIODevice::ReadOnly);
	QImageReader rd(&buf, "png");
	rd.setAutoDetectImageFormat(false);	// else any plugin may take the file, SVG's too
	const QImage img = rd.read();
	return (img.size() == size) ? img : QImage();
}

// As png_plain(): no profiles, camera data or texts, a known size, and not scan after scan
static QByteArray jpeg_plain(const QByteArray& data, QSize* size) {
	auto byte = [&data](qint64 pos) {return int((unsigned char)data[int(pos)]);};
	QByteArray res = data.left(2);
	int scans = 0;
	qint64 pos = 2;
	while (pos + 4 <= data.size()) {
		if (byte(pos) != 0xff) return QByteArray();
		const int mark = byte(pos + 1);
		if (mark == 0xff) {		// a filler
			pos++;
			continue;
		}
		const qint64 len = 2 + ((byte(pos + 2) << 8) | byte(pos + 3));
		if ((len < 4) || (pos + len > data.size())) return QByteArray();
		const bool frame = (mark >= 0xc0) && (mark <= 0xc2);
		if (frame) {
			if (!size->isEmpty() || (len < 10)) return QByteArray();
			*size = QSize((byte(pos + 7) << 8) | byte(pos + 8), (byte(pos + 5) << 8) | byte(pos + 6));
			if (size->isEmpty() || (size->width() > PIC_PNG_SIDE) || (size->height() > PIC_PNG_SIDE)) return QByteArray();
		}
		// the tables, the restart interval, JFIF's and Adobe's marks: how the colors are kept
		if (frame || (mark == 0xc4) || (mark == 0xda) || (mark == 0xdb) || (mark == 0xdd) || (mark == 0xe0) || (mark == 0xee))
			res += data.mid(int(pos), int(len));
		else if (((mark < 0xe0) || (mark > 0xef)) && (mark != 0xfe))
			return QByteArray();
		pos += len;
		if (mark != 0xda) continue;
		if (size->isEmpty() || (++scans > PIC_JPG_SCANS)) return QByteArray();
		const qint64 from = pos;
		while ((pos + 1 < data.size()) && ((byte(pos) != 0xff) || !byte(pos + 1) || ((byte(pos + 1) & 0xf8) == 0xd0))) pos++;
		res += data.mid(int(from), int(pos - from));
		while ((pos + 1 < data.size()) && (byte(pos + 1) == 0xff)) pos++;
		if ((pos + 1 < data.size()) && (byte(pos + 1) == 0xd9)) return res + QByteArray("\xff\xd9", 2);
	}
	return QByteArray();
}

static QImage jpeg_picture(const QByteArray& data) {
	QSize size;
	QByteArray plain = jpeg_plain(data, &size);
	if (plain.isEmpty()) return QImage();
	QBuffer buf(&plain);
	buf.open(QIODevice::ReadOnly);
	QImageReader rd(&buf, "jpeg");
	rd.setAutoDetectImageFormat(false);
	const QImage img = rd.read();
	return (img.size() == size) ? img : QImage();
}

// A GIF's first frame, read here: Qt's plugin is not in every build, and it unpacks all the
// data there are, for as long as they last

static int gif_colors(int flags) {
	return (flags & 0x80) ? (2 << (flags & 7)) : 0;
}

// a chain of blocks joined; pos goes past it
static QByteArray gif_blocks(const QByteArray& data, int& pos) {
	QByteArray res;
	while (pos < data.size()) {
		const int len = (unsigned char)data[pos++];
		if (!len) break;
		res += data.mid(pos, len);
		pos += len;
	}
	return res;
}

// at most as many dots as the frame has; fewer if the data are cut short or wrong
static std::vector<unsigned char> gif_unpack(const QByteArray& data, int bits, size_t dots) {
	std::vector<unsigned char> out;
	out.reserve(dots);
	const int clear = 1 << bits;
	std::vector<size_t> from(4096);		// where a code's string lies in out
	std::vector<int> len(4096);
	int next = clear + 2, wide = bits + 1, prev = -1;
	size_t prevAt = 0;
	unsigned acc = 0;
	int have = 0;
	for (int pos = 0; (pos < data.size()) && (out.size() < dots);) {
		acc |= unsigned((unsigned char)data[pos++]) << have;
		have += 8;
		while ((have >= wide) && (out.size() < dots)) {
			const int code = acc & ((1 << wide) - 1);
			acc >>= wide;
			have -= wide;
			if (code == clear) {
				next = clear + 2;
				wide = bits + 1;
				prev = -1;
				continue;
			}
			if ((code == clear + 1) || (code > next) || ((code == next) && (prev < 0))) return out;
			const size_t at = out.size();
			if ((prev >= 0) && (next < 4096)) {	// the last string and the first dot of this one
				from[next] = prevAt;
				len[next] = ((prev < clear) ? 1 : len[prev]) + 1;
				next++;
				if ((next == (1 << wide)) && (wide < 12)) wide++;
			} else if (code >= next) {
				return out;
			}
			if (code < clear) {
				out.push_back((unsigned char)code);
			} else {
				for (int i = 0; (i < len[code]) && (out.size() < dots); i++) out.push_back(out[from[code] + i]);
			}
			prev = code;
			prevAt = at;
		}
	}
	return out;
}

static QImage gif_picture(const QByteArray& data) {
	auto byte = [&data](int pos) {return int((unsigned char)data[pos]);};
	auto word = [&byte](int pos) {return byte(pos) | (byte(pos + 1) << 8);};
	if (data.size() < 13) return QImage();
	const QSize size(word(6), word(8));
	if (size.isEmpty() || (size.width() > PIC_GIF_SIDE) || (size.height() > PIC_GIF_SIDE)) return QImage();
	int pal = 13;
	int colors = gif_colors(byte(10));
	int pos = pal + colors * 3;
	int none = -1;		// the transparent color
	while ((pos + 11 <= data.size()) && (byte(pos) == 0x21)) {
		const bool control = (byte(pos + 1) == 0xf9);
		pos += 2;
		const QByteArray ext = gif_blocks(data, pos);
		if (control && (ext.size() >= 4)) none = (ext[0] & 1) ? (unsigned char)ext[3] : -1;
	}
	if ((pos + 11 > data.size()) || (byte(pos) != 0x2c)) return QImage();
	const QRect frame(word(pos + 1), word(pos + 3), word(pos + 5), word(pos + 7));
	if (frame.isEmpty() || !QRect(QPoint(0, 0), size).contains(frame)) return QImage();
	const int flags = byte(pos + 9);
	pos += 10;
	if (flags & 0x80) {
		pal = pos;
		colors = gif_colors(flags);
		pos += colors * 3;
	}
	if (!colors || (pos >= data.size())) return QImage();
	const int bits = byte(pos++);
	if ((bits < 2) || (bits > 8)) return QImage();
	const std::vector<unsigned char> dots = gif_unpack(gif_blocks(data, pos), bits, size_t(frame.width()) * frame.height());
	if (dots.empty()) return QImage();
	QImage img(size, QImage::Format_ARGB32);
	img.fill(0);
	static const int first[] = {0, 4, 2, 1}, step[] = {8, 8, 4, 2};
	int y = 0, pass = 0;
	for (size_t n = 0; n < dots.size(); n += frame.width()) {
		QRgb* line = reinterpret_cast<QRgb*>(img.scanLine(frame.y() + y)) + frame.x();
		for (int x = 0; (x < frame.width()) && (n + x < dots.size()); x++) {
			const int col = dots[n + x];
			if ((col == none) || (col >= colors)) continue;
			line[x] = qRgb(byte(pal + col * 3), byte(pal + col * 3 + 1), byte(pal + col * 3 + 2));
		}
		y += (flags & 0x40) ? step[pass] : 1;
		while ((flags & 0x40) && (y >= frame.height()) && (pass < 3)) y = first[++pass];
	}
	return img;
}

QImage lib_picture(const QString& path, const QByteArray& data) {
	if (lib_is_scr(path)) return (data.size() == SCR_SIZE) ? lib_screen(data) : QImage();
	if (lib_is_giga(path, data.size())) return lib_giga(data);
	if (data.startsWith("\xff\xd8\xff")) return jpeg_picture(data);
	if (data.startsWith("\x89PNG\r\n\x1a\n")) return png_picture(data);
	if (data.startsWith("GIF87a") || data.startsWith("GIF89a")) return gif_picture(data);
	return QImage();
}
