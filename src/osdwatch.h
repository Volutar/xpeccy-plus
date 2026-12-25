#pragma once

#include <QImage>
#include <QPoint>
#include <QRectF>
#include <QSize>

#include "osdfont.h"
#include "xcore/watches.h"

class QPainter;

// The Watcher's values over the picture, a block of lines the user drags to its place.
// Sizes and places here are in device pixels.
class OsdWatch {
	public:
		OsdWatch() = default;
		// pic: the picture; dot: a pixel of the machine; scale: how much larger the letters
		// are than the messages'; first: where the block goes until it is dragged
		void paint(QPainter& pnt, const xWatchVals& vals, const QRectF& pic, const QSizeF& dot,
			const QSize& win, qreal dpr, double scale, const QPoint& first);
		void paintAgain(QPainter& pnt) const;		// the same over what was cleared since
		void gone() {at = QRect();}		// not drawn in this paint
		bool holds(const QPointF& p) const {return at.contains(p.toPoint());}

		void grab(const QPointF& p);		// a press on it
		bool grabbed() const {return held;}
		bool dragged() const {return moved;}
		void drag(const QPointF& p, bool far);	// far: past what a click may shake
		void drop();				// the place it was left at is kept
	private:
		Q_DISABLE_COPY(OsdWatch)
		void render(const xWatchVals& vals, qreal letters, const QSize& win);

		OsdFont font;			// its own: the messages' keeps their size picked
		QImage img;
		xWatchVals drawn;		// what img shows
		QSize room;			// the letters the window had room for
		int hexForm = -1;		// ...and dbg_hexfmt()
		int nameCols = 0;		// the widths only grow while the list stays the same
		int valueCols = 0;
		qreal size = 0;
		unsigned look = 0;	// OsdFont::changes() img was drawn at

		QPoint inWindow(const QPoint& pos) const;	// all of the block, however small the window

		QRect at;			// where it is, empty: not drawn
		QSize view;
		qreal ratio = 1;
		QRectF picture;
		QSizeF dots;
		bool held = false;
		bool moved = false;
		QPointF from;			// the press
		QPoint was;			// ...and the block then
};
