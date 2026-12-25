#pragma once

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QSize>
#include <QString>
#include <memory>

class QPainter;

#define OSD_FONT_MAX 28		// points: past this the Console holds too few lines

// The letters over the picture: Terminus Bold from its atlases (res/osd, tools/osd_font.py), or
// a font of the system's (conf.osdFont). Drawn at whole device pixels, so they stay sharp.
class OsdFont {
	public:
		OsdFont() = default;
		static bool readFont(const QString& font, QFont* to);	// false: none, or no font's text
		static bool installed(const QFont& fnt);		// this family, not one in its place
		static unsigned changes();		// another after each change of conf.osdFont: what was drawn is out of date
		// in the widget's own (logical) pixels, at this pixel ratio
		int width(const QString& text, qreal dpr);
		int height(qreal dpr);
		// x, y: the top left, in logical pixels; the letters go on a half black box
		void draw(QPainter* pnt, int x, int y, const QString& text, qreal dpr);

		// for a layout in device pixels: a letter's cell, the cells a text takes, and the
		// letters alone, by a painter whose unit is a device pixel
		QSize cell(qreal dpr);
		int cells(const QString& text);
		void letters(QPainter& pnt, int px, int py, const QString& text, qreal dpr, const QColor& ink);
	private:
		Q_DISABLE_COPY(OsdFont)
		struct Atlas {
			QImage img;
			int cw = 0;		// one cell, in the atlas
			int ch = 0;
		};
		void loadCells();
		const Atlas& pick(qreal dpr);
		void pickSystem();
		const QImage& systemText(const QString& text, qreal dpr);
		QHash<char32_t, int> cellOf;		// code point -> cell
		QMap<int, Atlas> atlases;		// by pixel size, as loaded
		QHash<quint64, QImage> inked;		// the same in another color than white, by size and color
		qreal pickedDpr = 0;
		const Atlas* picked = nullptr;
		int mul = 1;		// the picked atlas, drawn this many device pixels a pixel
		QFont fallback;		// for a letter the atlases have not, sized to the picked cell
		unsigned seen = 0;	// changes() at the last pick
		bool system = false;	// letters by sysFont, not the atlas
		QFont sysFont;
		std::unique_ptr<QFontMetricsF> sysMetrics;
		QHash<QString, QImage> said;		// draw()'s last texts by sysFont
		QSize sysCell;
		int sysAscent = 0;
};
