#include "osdfont.h"

#include <QFile>
#include <QPainter>
#include <QTextStream>
#include <algorithm>
#include <cmath>

// the atlases in res/osd: keep in step with tools/osd_font.py's SIZES and COLS and xpeccy.qrc
static const int osdSizes[] = {14, 16, 18, 20, 22, 24, 28, 32};
static const int osdBase = 14;		// the size at 100 %
static const int osdCols = 32;		// cells a row in an atlas

void OsdFont::loadCells() {
	QFile file(":/res/osd/font.txt");
	if (!file.open(QIODevice::ReadOnly)) return;
	QTextStream in(&file);
	int n = 0;
	while (!in.atEnd()) {
		const QString line = in.readLine();
		if (line.startsWith('#')) continue;
		for (const QString& cp : line.split(' ', Qt::SkipEmptyParts))
			cellOf.insert(cp.toUInt(nullptr, 16), n++);
	}
}

// The atlas and the whole multiple that come nearest to the base size at this ratio:
// 18 px at 125 %, 22 at 150 %, 24 at 175 %, 28 at 200 %, 14 x3 at 300 %. On a tie the
// smaller multiple, then the larger size.
static void chooseSize(qreal dpr, int& size, int& mul) {
	const double want = osdBase * std::max(dpr, 1.0);
	double best = 1e9;
	size = osdBase;
	mul = 1;
	for (int k = 1; k <= 8; k++) {
		for (int s : osdSizes) {
			const double d = std::fabs(s * k - want);
			if ((d < best - 1e-9) || ((std::fabs(d - best) < 1e-9) && (k == mul) && (s > size))) {
				best = d;
				size = s;
				mul = k;
			}
		}
	}
}

const OsdFont::Atlas& OsdFont::pick(qreal dpr) {
	if (picked && (dpr == pickedDpr)) return *picked;
	if (cellOf.isEmpty()) loadCells();
	int size;
	chooseSize(dpr, size, mul);
	Atlas& a = atlases[size];
	if (a.img.isNull()) {
		a.img = QImage(QString(":/res/osd/font-%1.png").arg(size)).convertToFormat(QImage::Format_ARGB32_Premultiplied);
		const int rows = (cellOf.size() + osdCols - 1) / osdCols;
		a.cw = a.img.width() / osdCols;
		a.ch = rows ? a.img.height() / rows : 0;
	}
	// the bundled mono font, unsmoothed: 0.9 of the cell high at most, and its letters
	// (0.6 of the size wide) a little narrower than the cell
	fallback = QFont("DejaVu Sans Mono");
	fallback.setBold(true);
	fallback.setStyleStrategy(QFont::NoAntialias);
	fallback.setPixelSize(std::max(1, std::min(int(a.ch * mul * 0.9), int(a.cw * mul / 0.62))));
	pickedDpr = dpr;
	picked = &a;
	return a;
}

// one cell a letter, so a letter and its accents typed apart take one
static auto codePoints(const QString& text) {
	return text.normalized(QString::NormalizationForm_C).toUcs4();
}

int OsdFont::width(const QString& text, qreal dpr) {
	const Atlas& a = pick(dpr);
	return int(std::ceil(codePoints(text).size() * a.cw * mul / dpr - 1e-6));
}

int OsdFont::height(qreal dpr) {
	const Atlas& a = pick(dpr);
	return int(std::ceil(a.ch * mul / dpr - 1e-6));
}

QSize OsdFont::cell(qreal dpr) {
	const Atlas& a = pick(dpr);
	return a.img.isNull() ? QSize() : QSize(a.cw, a.ch) * mul;
}

int OsdFont::cells(const QString& text) {
	return int(codePoints(text).size());
}

void OsdFont::draw(QPainter* pnt, int x, int y, const QString& text, qreal dpr) {
	const QSize one = cell(dpr);
	if (one.isEmpty()) return;
	pnt->save();
	// whole device pixels from here on
	pnt->setWorldTransform(QTransform::fromScale(1.0 / dpr, 1.0 / dpr), true);
	pnt->setRenderHint(QPainter::SmoothPixmapTransform, false);
	const int px = int(std::lround(x * dpr));
	const int py = int(std::lround(y * dpr));
	pnt->fillRect(px, py, one.width() * cells(text), one.height(), QColor(0, 0, 0, 128));
	letters(*pnt, px, py, text, dpr, Qt::white);
	pnt->restore();
}

void OsdFont::letters(QPainter& pnt, int px, int py, const QString& text, qreal dpr, const QColor& ink) {
	const Atlas& a = pick(dpr);
	if (a.img.isNull()) return;
	const int cw = a.cw * mul;
	const int ch = a.ch * mul;
	QImage img = a.img;
	if (ink != QColor(Qt::white)) {
		QImage& own = inked[(quint64(a.ch) << 32) | ink.rgba()];
		if (own.isNull()) {
			own = a.img;
			QPainter dye(&own);
			dye.setCompositionMode(QPainter::CompositionMode_SourceIn);
			dye.fillRect(own.rect(), ink);
		}
		img = own;
	}
	for (char32_t c : codePoints(text)) {
		const int n = cellOf.value(c, -1);
		if (n >= 0) {
			const QRect src((n % osdCols) * a.cw, (n / osdCols) * a.ch, a.cw, a.ch);
			pnt.drawImage(QRect(px, py, cw, ch), img, src);
		} else if (c > 0x20) {
			// a letter the font has not, in the same cell
			const QRect cell(px, py, cw, ch);
			pnt.save();
			pnt.setClipRect(cell);
			pnt.setFont(fallback);
			pnt.setPen(ink);
			pnt.drawText(cell, Qt::AlignCenter, QString::fromUcs4(&c, 1));
			pnt.restore();
		}
		px += cw;
	}
}
