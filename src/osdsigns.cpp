#include "osdsigns.h"

#include <QDateTime>
#include <QPainter>
#include <cmath>

#define SIGN_SIDE	24	// logical pixels
#define SIGN_PITCH	26
#define SIGN_LEFT	3
#define SMALL_SIDE	18	// a 16 px picture and its rim
#define SMALL_PITCH	19
#define SMALL_LEFT	2
#define SIGN_GAP	6	// to what stands beside the column
#define SMALL_GAP	3
#define SIGN_HOLD_MS	500	// stays after its state is over, and then fades
#define SNOW_DIM	0.3	// the snowflake's dark phase
// in the 144 px pictures
#define LABEL_TOP	66	// the disk's number
#define ROWS_TOP	4	// the keys' half-rows
#define ROW_HEIGHT	32

static const char* const signFiles[sign_count] = {
	"tape", "tape-hi", "tape-rec", "tape-rec-hi", "disk", "disk-wr", "disk-run",
	"card", "card-wr", "joy", "mouse", "keys", "wav", "snow"
};

static QImage signLoad(const QString& name) {
	return QImage(QString(":/images/%1.png").arg(name)).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

OsdSigns::OsdSigns() {
	for (int i = 0; i < sign_count; i++)
		pics[i] = signLoad(QString("osd-") + signFiles[i]);
	keysLit = signLoad("osd-keys-lit");
	digits = signLoad("osd-digits");
	snow16 = signLoad("snowflake-16");
	wav16 = signLoad("osd-wav-16");
	keys16 = signLoad("osd-keys-16");
	keysLit16 = signLoad("osd-keys-lit-16");
	clock.start();
}

int OsdSigns::past(bool small) {
	return small ? SMALL_LEFT + SMALL_SIDE + SMALL_GAP : SIGN_LEFT + SIGN_SIDE + SIGN_GAP;
}

void OsdSigns::begin(int y, bool small, qreal dpr) {
	const int px = qMax(1, int(std::lround((small ? SMALL_SIDE : SIGN_SIDE) * dpr)));
	if (px != side)
		for (Sign& s : signs) s.key = -1;
	side = px;
	pitch = int(std::lround((small ? SMALL_PITCH : SIGN_PITCH) * dpr));
	left = int(std::lround((small ? SMALL_LEFT : SIGN_LEFT) * dpr));
	top = int(std::lround(y * dpr));
	ratio = dpr;
	now = clock.elapsed();
}

void OsdSigns::clear() {
	for (Sign& s : signs) s.place = -1;
}

void OsdSigns::show(int sign, int pic, const QPixmap& bar, int num) {
	Sign& s = signs[sign];
	if (s.place < 0) {
		int busy = 0;
		for (const Sign& o : signs)
			if (o.place >= 0) busy |= 1 << o.place;
		s.place = 0;
		while (busy & (1 << s.place)) s.place++;
	}
	s.pic = pic;
	s.num = num;
	s.bar = bar;
	s.seen = now;
}

// The rows being read, copied from the picture with all of them lit. bits: 0..3 the left
// half-rows from the bottom up, 4..7 the right ones from the top down; row 0 is at y = top
static void keysLight(QImage& img, const QImage& lit, int bits, int top, int height) {
	const int wid = img.width() / 2;
	QPainter pnt(&img);
	pnt.setCompositionMode(QPainter::CompositionMode_Source);
	for (int i = 0; i < 8; i++) {
		if (!(bits & (1 << i))) continue;
		const QRect cell((i < 4) ? 0 : wid, top + height * ((i < 4) ? 3 - i : i - 4), wid, height);
		pnt.drawImage(cell, lit, cell);
	}
}

// the sign's picture at its own size, its number or its lit rows on it
QImage OsdSigns::picture(const Sign& s) {
	QImage img = pics[s.pic];
	if (img.isNull()) return img;
	if ((s.pic >= sign_disk) && (s.pic <= sign_disk_run)) {
		const QByteArray txt = QByteArray::number(s.num);
		const int wid = digits.width() / 10;
		const int high = digits.height() / 3;
		QPainter pnt(&img);
		int x = (img.width() - wid * int(txt.size())) / 2;
		for (char c : txt) {
			pnt.drawImage(x, LABEL_TOP, digits, (c - '0') * wid, (s.pic - sign_disk) * high, wid, high);
			x += wid;
		}
	} else if (s.pic == sign_keys) {
		keysLight(img, keysLit, s.num, ROWS_TOP, ROW_HEIGHT);
	}
	return img;
}

// the same at the small size and 100 %: the 16 px pictures as they are, the status bar's where it has one
QImage OsdSigns::pictureSmall(const Sign& s) {
	QImage img = (s.pic == sign_snow) ? snow16 : (s.pic == sign_wav) ? wav16 : (s.pic == sign_keys) ? keys16 : s.bar.toImage();
	if (s.pic == sign_keys) keysLight(img, keysLit16, s.num, 0, 4);
	QImage res(SMALL_SIDE, SMALL_SIDE, QImage::Format_ARGB32_Premultiplied);
	res.fill(Qt::transparent);
	QPainter pnt(&res);
	pnt.drawImage(QRect((SMALL_SIDE - 16) / 2, (SMALL_SIDE - 16) / 2, 16, 16), img);
	return res;
}

void osd_put(QPainter& pnt, QPoint at, const QImage& img, qreal dpr) {
	pnt.save();
	pnt.setWorldTransform(QTransform::fromScale(1.0 / dpr, 1.0 / dpr), true);
	pnt.drawImage(at, img);
	pnt.restore();
}

void OsdSigns::put(QPainter& pnt, Sign& s, double dim) {
	const int key = (s.pic << 8) | (s.num & 0xff);
	if (s.key != key) {
		s.fitted = (side == SMALL_SIDE) ? pictureSmall(s) : picture(s).scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		s.key = key;
	}
	const qreal was = pnt.opacity();
	pnt.setOpacity(s.alpha * dim);
	osd_put(pnt, QPoint(left, top + s.place * pitch), s.fitted, ratio);
	pnt.setOpacity(was);
}

void OsdSigns::paint(QPainter& pnt, bool fade) {
	for (int i = 0; i < COUNT; i++) {
		Sign& s = signs[i];
		if (s.place < 0) continue;
		const qint64 over = now - s.seen - SIGN_HOLD_MS;
		if (over >= (fade ? SIGN_FADE_MS : 0)) {
			s.place = -1;
			continue;
		}
		s.alpha = (over < 0) ? 1.0 : SIGN_FADE_FROM * (1.0 - double(over) / SIGN_FADE_MS);
		if (i != SNOW) put(pnt, s);
	}
}

// Asked between the window's paints too, by the snowfall
void OsdSigns::paintSnow(QPainter& pnt) {
	Sign& s = signs[SNOW];
	if (s.place < 0) return;
	const bool lit = (QDateTime::currentMSecsSinceEpoch() / SIGN_BLINK_MS) & 1;
	put(pnt, s, lit ? 1.0 : SNOW_DIM);
}
