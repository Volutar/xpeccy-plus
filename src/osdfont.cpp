#include "osdfont.h"

#include <QFile>
#include <QFont>
#include <QPainter>
#include <QTextStream>
#include <cmath>

static const int osdSizes[] = {14, 16, 18, 20, 22, 24, 28, 32};		// the atlases in res/osd
static const int osdBase = 14;		// the size at 100 %
static const int osdCols = 32;		// cells a row in an atlas

// The atlas and the whole multiple that come nearest to the base size at this ratio:
// 18 px at 125 %, 20 or 22 at 150 %, 28 at 200 %, 14 x3 at 300 %. On a tie the
// smaller multiple, then the larger size.
const OsdFont::Atlas& OsdFont::pick(qreal dpr) {
	if (picked && (dpr == pickedDpr)) return *picked;
	if (cells.isEmpty()) {
		QFile file(":/res/osd/font.txt");
		if (file.open(QIODevice::ReadOnly)) {
			QTextStream in(&file);
			int n = 0;
			while (!in.atEnd()) {
				const QString line = in.readLine();
				if (line.startsWith('#')) continue;
				for (const QString& cp : line.split(' ', Qt::SkipEmptyParts))
					cells.insert(cp.toUInt(nullptr, 16), n++);
			}
		}
	}
	const double want = osdBase * std::max(dpr, 1.0);
	int size = osdBase;
	int mul = 1;
	double best = 1e9;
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
	Atlas& a = atlases[size * 16 + mul];
	if (a.img.isNull()) {
		a.img = QImage(QString(":/res/osd/font-%1.png").arg(size)).convertToFormat(QImage::Format_ARGB32_Premultiplied);
		const int rows = (cells.size() + osdCols - 1) / osdCols;
		a.cw = a.img.width() / osdCols;
		a.ch = rows ? a.img.height() / rows : 0;
		a.mul = mul;
	}
	pickedDpr = dpr;
	picked = &a;
	return a;
}

int OsdFont::width(const QString& text, qreal dpr) {
	const Atlas& a = pick(dpr);
	return int(std::ceil(text.toUcs4().size() * a.cw * a.mul / dpr - 1e-6));
}

int OsdFont::height(qreal dpr) {
	const Atlas& a = pick(dpr);
	return int(std::ceil(a.ch * a.mul / dpr - 1e-6));
}

void OsdFont::draw(QPainter* pnt, int x, int y, const QString& text, qreal dpr) {
	const Atlas& a = pick(dpr);
	if (a.img.isNull()) return;
	const auto chars = text.toUcs4();
	const int cw = a.cw * a.mul;
	const int ch = a.ch * a.mul;
	pnt->save();
	// whole device pixels from here on
	pnt->setWorldTransform(QTransform::fromScale(1.0 / dpr, 1.0 / dpr), true);
	pnt->setRenderHint(QPainter::SmoothPixmapTransform, false);
	int px = int(std::lround(x * dpr));
	const int py = int(std::lround(y * dpr));
	pnt->fillRect(px, py, cw * int(chars.size()), ch, QColor(0, 0, 0, 128));
	for (char32_t c : chars) {
		const int n = cells.value(c, -1);
		if (n >= 0) {
			const QRect src((n % osdCols) * a.cw, (n / osdCols) * a.ch, a.cw, a.ch);
			pnt->drawImage(QRect(px, py, cw, ch), a.img, src);
		} else if (c > 0x20) {
			// a letter the font has not: the bundled mono font, unsmoothed, in the same cell
			QFont fnt("DejaVu Sans Mono");
			fnt.setBold(true);
			fnt.setPixelSize(std::max(1, std::min(int(ch * 0.9), int(cw / 0.62))));
			fnt.setStyleStrategy(QFont::NoAntialias);
			const QRect cell(px, py, cw, ch);
			pnt->save();
			pnt->setClipRect(cell);
			pnt->setFont(fnt);
			pnt->setPen(Qt::white);
			pnt->drawText(cell, Qt::AlignCenter, QString::fromUcs4(&c, 1));
			pnt->restore();
		}
		px += cw;
	}
	pnt->restore();
}
