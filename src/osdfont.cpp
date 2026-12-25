#include "osdfont.h"
#include "xcore/xcore.h"

#include <QFile>
#include <QFontInfo>
#include <QGuiApplication>
#include <QPainter>
#include <QScreen>
#include <QTextStream>
#include <algorithm>
#include <cmath>

// the atlases in res/osd: keep in step with tools/osd_font.py's SIZES and COLS and xpeccy.qrc
static const int osdSizes[] = {14, 16, 18, 20, 22, 24, 28, 32};
static const int osdBase = 14;		// the size at 100 %
static const int osdCols = 32;		// cells a row in an atlas

static QString sysText;			// conf.osdFont as last seen
static bool sysOk = false;
static QFont sysWanted;
static unsigned sysChanges = 1;

bool OsdFont::readFont(const QString& font, QFont* to) {
	QFont fnt;
	if (font.isEmpty() || !fnt.fromString(font)) return false;
	// in pixels only by hand in the settings file: as on a screen of 96 dpi
	const double pt = (fnt.pointSizeF() > 0) ? fnt.pointSizeF() : fnt.pixelSize() * 72.0 / 96;
	fnt.setPointSizeF(qBound(1.0, pt, double(OSD_FONT_MAX)));
	*to = fnt;
	return true;
}

bool OsdFont::installed(const QFont& fnt) {
	const QString name = fnt.family().section(" [", 0, 0);	// "Name [foundry]" where two makers have it
	return QFontInfo(fnt).family().section(" [", 0, 0).compare(name, Qt::CaseInsensitive) == 0;
}

unsigned OsdFont::changes() {
	if (conf.osdFont != sysText) {
		sysText = conf.osdFont;
		sysOk = readFont(sysText, &sysWanted);
		sysChanges++;
	}
	return sysChanges;
}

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

// The size in points is the dialog's: of a screen at 100 %
void OsdFont::pickSystem() {
	system = false;
	said.clear();
	if (!sysOk) return;
	QFont fnt(sysWanted);
	fnt.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));
	// hinted both ways, Windows smooths no small letters of a font that asks for none (Liberation Mono)
	fnt.setHintingPreference(QFont::PreferVerticalHinting);
	if (!installed(fnt)) return;
	const QScreen* scr = QGuiApplication::primaryScreen();
	const double at1 = fnt.pointSizeF() * (scr ? scr->logicalDotsPerInchY() : 96.0) / 72.0;
	fnt.setPixelSize(std::max(4, int(std::lround(at1 * std::max(pickedDpr, 1.0)))));
	const QFontMetricsF fm(fnt);
	const int cw = int(std::lround(fm.horizontalAdvance('0')));
	if ((cw < 1) || (fm.height() < 1)) return;
	sysFont = fnt;
	sysMetrics.reset(new QFontMetricsF(fnt));
	sysAscent = int(std::ceil(fm.ascent()));
	sysCell = QSize(cw, sysAscent + int(std::ceil(fm.descent())));
	system = true;
}

const OsdFont::Atlas& OsdFont::pick(qreal dpr) {
	if (picked && (dpr == pickedDpr) && (seen == changes())) return *picked;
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
	seen = changes();
	pickSystem();
	return a;
}

// one cell a letter, so a letter and its accents typed apart take one
static auto codePoints(const QString& text) {
	return text.normalized(QString::NormalizationForm_C).toUcs4();
}

int OsdFont::width(const QString& text, qreal dpr) {
	return int(std::ceil(cells(text) * cell(dpr).width() / dpr - 1e-6));
}

int OsdFont::height(qreal dpr) {
	return int(std::ceil(cell(dpr).height() / dpr - 1e-6));
}

QSize OsdFont::cell(qreal dpr) {
	const Atlas& a = pick(dpr);
	if (system) return sysCell;
	return a.img.isNull() ? QSize(0, 0) : QSize(a.cw, a.ch) * mul;
}

int OsdFont::cells(const QString& text) {
	return int(codePoints(text).size());
}

// by way of an image: a GL painter draws large letters with no smoothing
const QImage& OsdFont::systemText(const QString& text, qreal dpr) {
	if ((said.size() >= 16) && !said.contains(text)) said.clear();
	QImage& img = said[text];
	if (img.isNull()) {
		img = QImage(sysCell.width() * cells(text), sysCell.height(), QImage::Format_ARGB32_Premultiplied);
		if (img.isNull()) return img;
		img.fill(QColor(0, 0, 0, 128));
		QPainter p(&img);
		letters(p, 0, 0, text, dpr, Qt::white);
	}
	return img;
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
	if (system) {
		pnt->drawImage(px, py, systemText(text, dpr));
	} else {
		pnt->fillRect(px, py, one.width() * cells(text), one.height(), QColor(0, 0, 0, 128));
		letters(*pnt, px, py, text, dpr, Qt::white);
	}
	pnt->restore();
}

void OsdFont::letters(QPainter& pnt, int px, int py, const QString& text, qreal dpr, const QColor& ink) {
	const Atlas& a = pick(dpr);
	if (system) {
		pnt.save();
		pnt.setFont(sysFont);
		pnt.setPen(ink);
		for (char32_t c : codePoints(text)) {
			const QString one = QString::fromUcs4(&c, 1);
			const double wide = sysMetrics->horizontalAdvance(one);
			// one from another font may be wider: squeezed into its cell
			pnt.save();
			pnt.translate(px, py + sysAscent);
			if (wide > sysCell.width() + 0.5) pnt.scale(sysCell.width() / wide, 1);
			if (c > 0x20) pnt.drawText(QPointF(0, 0), one);
			pnt.restore();
			px += sysCell.width();
		}
		pnt.restore();
		return;
	}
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
