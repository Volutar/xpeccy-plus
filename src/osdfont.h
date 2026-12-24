#pragma once

#include <QFont>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QString>

class QPainter;

// The letters over the picture: Terminus Font bold, cut into one atlas a pixel size
// (res/osd, tools/osd_font.py). The size is picked for the screen's pixel ratio and
// drawn at whole device pixels, so the letters stay sharp at any scale.
class OsdFont {
	public:
		OsdFont() = default;
		// in the widget's own (logical) pixels, at this pixel ratio
		int width(const QString& text, qreal dpr);
		int height(qreal dpr);
		// x, y: the top left, in logical pixels; the letters go on a half black box
		void draw(QPainter* pnt, int x, int y, const QString& text, qreal dpr);
	private:
		Q_DISABLE_COPY(OsdFont)
		struct Atlas {
			QImage img;
			int cw = 0;		// one cell, in the atlas
			int ch = 0;
		};
		void loadCells();
		const Atlas& pick(qreal dpr);
		QHash<char32_t, int> cells;		// code point -> cell
		QMap<int, Atlas> atlases;		// by pixel size, as loaded
		qreal pickedDpr = 0;
		const Atlas* picked = nullptr;
		int mul = 1;		// the picked atlas, drawn this many device pixels a pixel
		QFont fallback;		// for a letter the atlases have not, sized to the picked cell
};
