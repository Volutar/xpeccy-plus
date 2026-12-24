#include "osdsigns.h"

#include <QDateTime>
#include <QPainter>
#include <cmath>

#define SIGN_SIDE	36	// logical pixels at scale 1
#define SIGN_PITCH	34	// the pictures have a rim of their own
#define SIGN_LEFT	2
#define SIGN_HOLD_MS	500	// stays after its state is over, and then fades
#define SNOW_DIM	0.3	// the snowflake's dark phase
// in the 144 px pictures: osd-disk*.png's label, osd-keys*.png's grid of half-rows
#define LABEL_TOP	62
#define LABEL_WIDTH	76
#define ROW_WIDTH	72
#define ROW_HEIGHT	22
#define ROW_LAST	95	// the bottom row's top

static const char* const signFiles[sign_count] = {
	"tape", "tape-hi", "tape-rec", "tape-rec-hi", "disk", "disk-wr", "disk-run",
	"card", "card-wr", "joy", "mouse", "keys", "wav", "snow"
};

static QImage signLoad(const char* name) {
	return QImage(QString(":/images/osd-%1.png").arg(name)).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

OsdSigns::OsdSigns() {
	for (int i = 0; i < sign_count; i++)
		pics[i] = signLoad(signFiles[i]);
	keysLit = signLoad("keys-lit");
	digits = signLoad("digits");
	clock.start();
}

void OsdSigns::begin(int y, double scale, qreal dpr) {
	const double k = scale * dpr;
	const int px = qMax(1, int(std::lround(SIGN_SIDE * k)));
	if (px != side)
		for (Sign& s : signs) s.key = -1;
	side = px;
	pitch = int(std::lround(SIGN_PITCH * k));
	left = int(std::lround(SIGN_LEFT * k));
	top = int(std::lround(y * dpr));
	ratio = dpr;
	now = clock.elapsed();
}

void OsdSigns::show(int sign, int pic, int num) {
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
	s.seen = now;
}

// the sign's picture at its own size, its number or its lit rows on it
QImage OsdSigns::picture(const Sign& s) {
	QImage img = pics[s.pic];
	if (img.isNull()) return img;
	if ((s.pic >= sign_disk) && (s.pic <= sign_disk_run)) {
		// on the label: two digits at their own width, three narrowed
		const QByteArray txt = QByteArray::number(s.num);
		const int cw = digits.width() / 10;
		const int wid = qMin(cw, LABEL_WIDTH / int(txt.size()));
		QPainter pnt(&img);
		pnt.setRenderHint(QPainter::SmoothPixmapTransform, true);
		int x = (img.width() - wid * int(txt.size())) / 2;
		for (char c : txt) {
			pnt.drawImage(QRect(x, LABEL_TOP, wid, digits.height()), digits, QRect((c - '0') * cw, 0, cw, digits.height()));
			x += wid;
		}
	} else if (s.pic == sign_keys) {
		// bits 0..3 the left half-rows from the bottom up, 4..7 the right ones from the top down
		QPainter pnt(&img);
		pnt.setCompositionMode(QPainter::CompositionMode_Source);
		for (int i = 0; i < 8; i++) {
			if (!(s.num & (1 << i))) continue;
			const QRect cell((i < 4) ? 0 : ROW_WIDTH, ROW_LAST - ROW_HEIGHT * ((i < 4) ? i : 7 - i), ROW_WIDTH, ROW_HEIGHT);
			pnt.drawImage(cell, keysLit, cell);
		}
	}
	return img;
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
		s.fitted = picture(s).scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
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
