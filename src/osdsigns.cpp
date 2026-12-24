#include "osdsigns.h"

#include <QDateTime>
#include <QPainter>
#include <cmath>

#define SIGN_SIDE	36	// logical pixels at scale 1
#define SIGN_PITCH	34	// the pictures have a rim of their own
#define SIGN_LEFT	2
#define SIGN_HOLD_MS	500	// stays after its state is over
#define SIGN_FADE_MS	500	// and then fades
#define SIGN_FADE_FROM	0.6
#define SNOW_BLINK_MS	500	// as the recording sign
#define SNOW_DIM	0.3	// the snowflake's dark phase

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
	for (int& key : fittedKey) key = -1;
}

void OsdSigns::begin(int y, double scale, qreal dpr) {
	const double k = scale * dpr;
	const int px = qMax(1, int(std::lround(SIGN_SIDE * k)));
	if (px != side) fitted.clear();
	side = px;
	pitch = int(std::lround(SIGN_PITCH * k));
	left = int(std::lround(SIGN_LEFT * k));
	top = int(std::lround(y * dpr));
	ratio = dpr;
	now = QDateTime::currentMSecsSinceEpoch();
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
		// on the label: 76 pixels wide, two digits at their own width, three narrowed
		const QByteArray txt = QByteArray::number(s.num);
		const int cw = digits.width() / 10;
		const int wid = qMin(cw, 76 / int(txt.size()));
		QPainter pnt(&img);
		pnt.setRenderHint(QPainter::SmoothPixmapTransform, true);
		int x = (img.width() - wid * int(txt.size())) / 2;
		for (char c : txt) {
			pnt.drawImage(QRect(x, 62, wid, digits.height()), digits, QRect((c - '0') * cw, 0, cw, digits.height()));
			x += wid;
		}
	} else if (s.pic == sign_keys) {
		// bits 0..3 the left half-rows from the bottom up, 4..7 the right ones from the top down
		QPainter pnt(&img);
		pnt.setCompositionMode(QPainter::CompositionMode_Source);
		for (int i = 0; i < 8; i++) {
			if (!(s.num & (1 << i))) continue;
			const QRect cell((i < 4) ? 0 : 72, 95 - 22 * ((i < 4) ? i : 7 - i), 72, 22);
			pnt.drawImage(cell, keysLit, cell);
		}
	}
	return img;
}

void OsdSigns::put(QPainter& pnt, const Sign& s, double dim) {
	const int id = int(&s - signs);
	const int key = (s.pic << 8) | (s.num & 0xff);
	QImage& img = fitted[id];
	if (img.isNull() || (fittedKey[id] != key)) {
		img = picture(s).scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		fittedKey[id] = key;
	}
	pnt.save();
	pnt.setWorldTransform(QTransform::fromScale(1.0 / ratio, 1.0 / ratio), true);	// whole device pixels
	pnt.setOpacity(s.alpha * dim);
	pnt.drawImage(left, top + s.place * pitch, img);
	pnt.restore();
}

void OsdSigns::paint(QPainter& pnt, bool fade) {
	for (int i = 0; i < COUNT; i++) {
		Sign& s = signs[i];
		if (s.place < 0) continue;
		const qint64 over = now - s.seen - SIGN_HOLD_MS;
		if ((over >= (fade ? SIGN_FADE_MS : 0)) || (over < -SIGN_HOLD_MS)) {	// (the clock set back)
			s.place = -1;
			continue;
		}
		s.alpha = (over < 0) ? 1.0 : SIGN_FADE_FROM * (1.0 - double(over) / SIGN_FADE_MS);
		if (i != SNOW) put(pnt, s);
	}
}

// Asked between the window's paints too, by the snowfall
void OsdSigns::paintSnow(QPainter& pnt) {
	const Sign& s = signs[SNOW];
	if (s.place < 0) return;
	const bool on = (QDateTime::currentMSecsSinceEpoch() / SNOW_BLINK_MS) & 1;
	put(pnt, s, on ? 1.0 : SNOW_DIM);
}
