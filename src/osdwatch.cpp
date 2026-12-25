#include "osdwatch.h"
#include "xcore/xcore.h"

#include <QPainter>
#include <algorithm>
#include <cmath>

static const QColor nameInk(170, 170, 170);
#define COL_GAP		2	// letters between a name and its value, at the least

void OsdWatch::render(const xWatchVals& vals, qreal letters, const QSize& win) {
	const QSize cell = font.cell(letters);
	const QSize fits(win.width() / cell.width(), win.height() / cell.height());
	if ((vals == drawn) && (size == letters) && (look == OsdFont::changes()) && (room == fits) && (hexForm == dbg_hexfmt())) return;
	if (drawn.gen != vals.gen) nameCols = valueCols = 0;
	drawn = vals;
	look = OsdFont::changes();
	size = letters;
	room = fits;
	hexForm = dbg_hexfmt();
	const QList<xWatchLine> lines = watches_lines(vals);
	for (const xWatchLine& l : lines) {
		nameCols = std::max(nameCols, font.cells(l.name));
		valueCols = std::max(valueCols, font.cells(l.value));
	}
	// no larger than the window: the names are cut, then the last lines
	const int names = std::max(1, std::min(nameCols, room.width() - COL_GAP - valueCols - 2));
	const int rows = std::max(1, std::min(int(lines.size()), room.height()));
	const int cols = 1 + names + COL_GAP + valueCols + 1;
	img = QImage(cols * cell.width(), rows * cell.height(), QImage::Format_ARGB32_Premultiplied);
	img.fill(QColor(0, 0, 0, 128));
	QPainter p(&img);
	for (int i = 0; i < rows; i++) {
		const xWatchLine& l = lines.at(i);
		const int y = i * cell.height();
		p.setClipRect(cell.width(), y, names * cell.width(), cell.height());
		font.letters(p, cell.width(), y, l.name, letters, nameInk);
		p.setClipping(false);
		font.letters(p, (cols - 1 - font.cells(l.value)) * cell.width(), y, l.value, letters, Qt::white);
	}
}

QPoint OsdWatch::inWindow(const QPoint& pos) const {
	return QPoint(std::max(0, std::min(pos.x(), view.width() - img.width())),
		std::max(0, std::min(pos.y(), view.height() - img.height())));
}

void OsdWatch::paint(QPainter& pnt, const xWatchVals& vals, const QRectF& pic, const QSizeF& dot,
		const QSize& win, qreal dpr, double scale, const QPoint& first) {
	const qreal letters = std::max(dpr, 1.0) * std::max(scale, 1.0);
	if (vals.val.empty() || (vals.gen != watches_gen()) || dot.isEmpty() || font.cell(letters).isEmpty()) {
		gone();
		return;
	}
	render(vals, letters, win);
	view = win;
	ratio = dpr;
	picture = pic;
	dots = dot;
	QPoint pos = first;
	const xWatchPlace plc = watches_place();
	if (held && moved) {
		pos = at.topLeft();
	} else if (plc.set) {
		const double x = plc.x * dot.width();
		const double y = plc.y * dot.height();
		const bool right = plc.corner & WCR_RIGHT;
		const bool below = plc.corner & WCR_BOTTOM;
		pos = QPoint(int(std::lround(right ? pic.right() - x - img.width() : pic.left() + x)),
			int(std::lround(below ? pic.bottom() - y - img.height() : pic.top() + y)));
	}
	pos = inWindow(pos);
	at = QRect(pos, img.size());
	paintAgain(pnt);
}

void OsdWatch::paintAgain(QPainter& pnt) const {
	if (at.isEmpty()) return;
	pnt.save();
	pnt.setWorldTransform(QTransform::fromScale(1.0 / ratio, 1.0 / ratio), true);
	pnt.setRenderHint(QPainter::SmoothPixmapTransform, false);
	pnt.drawImage(at.topLeft(), img);
	pnt.restore();
}

void OsdWatch::grab(const QPointF& p) {
	held = true;
	moved = false;
	from = p;
	was = at.topLeft();
}

void OsdWatch::drag(const QPointF& p, bool far) {
	if (!held || (!moved && !far)) return;
	moved = true;
	at.moveTopLeft(inWindow(was + (p - from).toPoint()));
}

void OsdWatch::drop() {
	if (held && moved && !at.isEmpty() && !dots.isEmpty()) {
		const QPointF mid = QRectF(at).center();
		const bool right = mid.x() > picture.center().x();
		const bool below = mid.y() > picture.center().y();
		xWatchPlace plc;
		plc.corner = (right ? WCR_RIGHT : 0) | (below ? WCR_BOTTOM : 0);
		plc.x = (right ? picture.right() - at.x() - at.width() : at.x() - picture.left()) / dots.width();
		plc.y = (below ? picture.bottom() - at.y() - at.height() : at.y() - picture.top()) / dots.height();
		watches_place_set(plc);
	}
	held = moved = false;
}
