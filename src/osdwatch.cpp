#include "osdwatch.h"

#include <QPainter>
#include <algorithm>
#include <cmath>

static const QColor nameInk(170, 170, 170);
#define COL_GAP		2	// letters between a name and its value, at the least

void OsdWatch::render(const QList<xWatchLine>& lines, qreal letters) {
	QString key;
	for (const xWatchLine& l : lines) key += l.name + '\t' + l.value + '\n';
	if (gen != watches_gen()) {
		gen = watches_gen();
		nameCols = valueCols = 0;
		drawn.clear();
	}
	if ((key == drawn) && (size == letters) && (look == OsdFont::changes())) return;
	drawn = key;
	look = OsdFont::changes();
	size = letters;
	for (const xWatchLine& l : lines) {
		nameCols = std::max(nameCols, font.cells(l.name));
		valueCols = std::max(valueCols, font.cells(l.value));
	}
	const QSize cell = font.cell(letters);
	const int cols = 1 + nameCols + COL_GAP + valueCols + 1;
	img = QImage(cols * cell.width(), int(lines.size()) * cell.height(), QImage::Format_ARGB32_Premultiplied);
	img.fill(QColor(0, 0, 0, 128));
	QPainter p(&img);
	int y = 0;
	for (const xWatchLine& l : lines) {
		font.letters(p, cell.width(), y, l.name, letters, nameInk);
		font.letters(p, (cols - 1 - font.cells(l.value)) * cell.width(), y, l.value, letters, Qt::white);
		y += cell.height();
	}
}

QPoint OsdWatch::inWindow(const QPoint& pos) const {
	return QPoint(std::max(0, std::min(pos.x(), view.width() - img.width())),
		std::max(0, std::min(pos.y(), view.height() - img.height())));
}

void OsdWatch::paint(QPainter& pnt, const QList<xWatchLine>& lines, const QRectF& pic, const QSizeF& dot,
		const QSize& win, qreal dpr, double scale, const QPoint& first) {
	const qreal letters = std::max(dpr, 1.0) * std::max(scale, 1.0);
	if (lines.isEmpty() || dot.isEmpty() || font.cell(letters).isEmpty()) {
		gone();
		return;
	}
	render(lines, letters);
	view = win;
	picture = pic;
	dots = dot;
	QPoint pos = first;
	const xWatchPlace plc = watches_place();
	if (held && moved) {
		pos = at.topLeft();
	} else if (plc.set) {
		const double x = plc.x * dot.width();
		const double y = plc.y * dot.height();
		const bool right = plc.corner & 1;
		const bool below = plc.corner & 2;
		pos = QPoint(int(std::lround(right ? pic.right() - x - img.width() : pic.left() + x)),
			int(std::lround(below ? pic.bottom() - y - img.height() : pic.top() + y)));
	}
	pos = inWindow(pos);
	at = QRect(pos, img.size());
	pnt.save();
	pnt.setWorldTransform(QTransform::fromScale(1.0 / dpr, 1.0 / dpr), true);
	pnt.setRenderHint(QPainter::SmoothPixmapTransform, false);
	pnt.drawImage(pos, img);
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
		plc.corner = (right ? 1 : 0) | (below ? 2 : 0);
		plc.x = (right ? picture.right() - at.x() - at.width() : at.x() - picture.left()) / dots.width();
		plc.y = (below ? picture.bottom() - at.y() - at.height() : at.y() - picture.top()) / dots.height();
		watches_place_set(plc);
	}
	held = moved = false;
}
