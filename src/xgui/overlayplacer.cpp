#include "overlayplacer.h"
#include "bezelskin.h"

#include "xgui.h"
#include "xcore/xcore.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

const int kSmallest = BEZEL_PIC_LEAST;		// the screen's least width and height, the picture's pixels
const int kHandle = 4;			// a handle's half size, the widget's pixels
const int kGrip = 7;			// ...and how near it a press takes it

// where a mouse event is, the widget's pixels
QPointF posOf(const QMouseEvent* e) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	return e->position();
#else
	return e->localPos();
#endif
}

} // anonymous namespace

// ---------------------------------------------------------------- the canvas

xOverlayCanvas::xOverlayCanvas(const QImage& pic, QWidget* parent) : QWidget(parent), img(pic) {
	setFocusPolicy(Qt::StrongFocus);
	setMouseTracking(true);
	setMinimumSize(320, 200);
}

QSize xOverlayCanvas::sizeHint() const {
	// (as much of the picture as a window of a usual screen shows well)
	if (img.isNull()) return QSize(640, 360);
	const double k = std::min(960.0 / img.width(), 560.0 / img.height());
	return QSize(std::max(320, int(img.width() * k)), std::max(200, int(img.height() * k)));
}

QRectF xOverlayCanvas::place() const {
	if (img.isNull()) return QRectF();
	const double k = std::min(double(width()) / img.width(), double(height()) / img.height());
	const double w = img.width() * k;
	const double h = img.height() * k;
	return QRectF((width() - w) / 2, (height() - h) / 2, w, h);
}

QPointF xOverlayCanvas::toPic(const QPointF& at) const {
	const QRectF pl = place();
	if (pl.isEmpty()) return QPointF();
	return QPointF((at.x() - pl.x()) * img.width() / pl.width(), (at.y() - pl.y()) * img.height() / pl.height());
}

QPointF xOverlayCanvas::toView(const QPointF& at) const {
	const QRectF pl = place();
	return QPointF(pl.x() + at.x() * pl.width() / std::max(img.width(), 1), pl.y() + at.y() * pl.height() / std::max(img.height(), 1));
}

void xOverlayCanvas::setScreen(const QRect& r) {
	if (r == scr) return;
	scr = r;
	update();
}

QRect xOverlayCanvas::inside(const QRect& r) const {
	const int w = std::max(kSmallest, std::min(r.width(), img.width()));
	const int h = std::max(kSmallest, std::min(r.height(), img.height()));
	return QRect(std::max(0, std::min(r.x(), img.width() - w)), std::max(0, std::min(r.y(), img.height() - h)), w, h);
}

QRectF xOverlayCanvas::viewRect() const {
	return QRectF(toView(scr.topLeft()), toView(QPointF(scr.x() + scr.width(), scr.y() + scr.height())));
}

// the rectangle as it is shown: its corners and its edges' middles, clockwise from the top left
static QVector<QPointF> handles(const QRectF& r) {
	return {r.topLeft(), QPointF(r.center().x(), r.top()), r.topRight(), QPointF(r.right(), r.center().y()),
		r.bottomRight(), QPointF(r.center().x(), r.bottom()), r.bottomLeft(), QPointF(r.left(), r.center().y())};
}

int xOverlayCanvas::hit(const QPointF& at) const {
	const QRectF r = viewRect();
	const QVector<QPointF> hs = handles(r);
	for (int i = 0; i < hs.size(); i++) {
		if ((std::fabs(at.x() - hs[i].x()) <= kGrip) && (std::fabs(at.y() - hs[i].y()) <= kGrip)) return i;
	}
	return r.contains(at) ? 8 : -1;
}

void xOverlayCanvas::resizeEvent(QResizeEvent*) {
	small = QImage();
}

void xOverlayCanvas::paintEvent(QPaintEvent*) {
	QPainter p(this);
	p.fillRect(rect(), palette().window());
	const QRectF pl = place();
	if (pl.isEmpty()) return;
	// The picture over a checker, so what is clear in it shows as such: made once a size, in
	// the screen's own pixels, smaller by averaging (no shimmer)
	const double dpr = devicePixelRatioF();
	const QSize want(std::max(1, int(std::lround(pl.width() * dpr))), std::max(1, int(std::lround(pl.height() * dpr))));
	if (small.size() != want) {
		small = QImage(want, QImage::Format_ARGB32_Premultiplied);
		const int cell = std::max(1, int(std::lround(8 * dpr)));
		QImage tile(2 * cell, 2 * cell, QImage::Format_ARGB32_Premultiplied);
		tile.fill(QColor(200, 200, 200));
		{
			QPainter tp(&tile);
			tp.fillRect(cell, 0, cell, cell, QColor(150, 150, 150));
			tp.fillRect(0, cell, cell, cell, QColor(150, 150, 150));
		}
		QPainter sp(&small);
		sp.fillRect(small.rect(), QBrush(tile));
		sp.drawImage(0, 0, img.scaled(want, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
		small.setDevicePixelRatio(dpr);
	}
	p.drawImage(pl.topLeft(), small);
	// the rest dimmed, the screen outlined, its handles
	const QRectF r = viewRect();
	QPainterPath out;
	out.setFillRule(Qt::OddEvenFill);
	out.addRect(pl);
	out.addRect(r);
	p.fillPath(out, QColor(0, 0, 0, 110));
	p.setRenderHint(QPainter::Antialiasing, false);
	QPen pen(palette().highlight().color(), 1);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	p.drawRect(r.adjusted(0, 0, -1, -1));
	p.setPen(QPen(Qt::black, 1));
	p.setBrush(Qt::white);
	for (const QPointF& h : handles(r))
		p.drawRect(QRectF(std::floor(h.x()) - kHandle, std::floor(h.y()) - kHandle, 2 * kHandle, 2 * kHandle));
}

void xOverlayCanvas::put(const QRect& r) {
	if (r == scr) return;
	setScreen(r);
	emit s_moved();
}

void xOverlayCanvas::mousePressEvent(QMouseEvent* e) {
	if (e->button() != Qt::LeftButton) return;
	held = hit(posOf(e));
	from = toPic(posOf(e));
	was = scr;
}

void xOverlayCanvas::mouseMoveEvent(QMouseEvent* e) {
	if (held < 0) {
		static const Qt::CursorShape shapes[9] = {Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor,
			Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor, Qt::SizeAllCursor};
		const int at = hit(posOf(e));
		if (at < 0) unsetCursor();
		else setCursor(shapes[at]);
		return;
	}
	const QPointF to = toPic(posOf(e));
	const int dx = int(std::lround(to.x() - from.x()));
	const int dy = int(std::lround(to.y() - from.y()));
	const int iw = img.width();
	const int ih = img.height();
	if (held == 8) {
		// the whole of it, kept inside the picture
		put(inside(was.translated(dx, dy)));
		return;
	}
	// its edges by the handle: left 0, 6, 7; right 2, 3, 4; top 0, 1, 2; bottom 4, 5, 6
	int l = was.x();
	int t = was.y();
	int r = was.x() + was.width();
	int b = was.y() + was.height();
	if ((held == 0) || (held == 6) || (held == 7)) l = std::max(0, std::min(l + dx, r - kSmallest));
	if ((held >= 2) && (held <= 4)) r = std::min(iw, std::max(r + dx, l + kSmallest));
	if (held <= 2) t = std::max(0, std::min(t + dy, b - kSmallest));
	if ((held >= 4) && (held <= 6)) b = std::min(ih, std::max(b + dy, t + kSmallest));
	put(QRect(l, t, r - l, b - t));
}

void xOverlayCanvas::mouseReleaseEvent(QMouseEvent* e) {
	if (e->button() == Qt::LeftButton) held = -1;
}

void xOverlayCanvas::keyPressEvent(QKeyEvent* e) {
	const int step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
	int dx = 0;
	int dy = 0;
	switch (e->key()) {
		case Qt::Key_Left: dx = -step; break;
		case Qt::Key_Right: dx = step; break;
		case Qt::Key_Up: dy = -step; break;
		case Qt::Key_Down: dy = step; break;
		default: QWidget::keyPressEvent(e); return;
	}
	put(inside(scr.translated(dx, dy)));
}

// ---------------------------------------------------------------- the window

xOverlayPlacer::xOverlayPlacer(const QString& nam, QWidget* parent) : QDialog(parent), name(nam) {
	setWindowTitle(tr("Place the Screen"));
	xBezelSkin sk;
	sk.load(name);
	found = bezel_overlay_found(sk.overlayPath());
	const QSize isz = sk.overlayImage.size();
	QVBoxLayout* lay = new QVBoxLayout(this);
	canvas = new xOverlayCanvas(sk.overlayImage);
	canvas->setObjectName("overlayCanvas");
	canvas->setScreen(sk.overlayScreen);
	lay->addWidget(canvas, 1);
	// the title; the rectangle's numbers, each by its name, and Reset at the end of their row
	QHBoxLayout* top = new QHBoxLayout;
	QLabel* labTitle = new QLabel(tr("Title"));
	title = new QLineEdit(sk.title);
	title->setObjectName("overlayTitle");
	title->setToolTip(tr("Its name in the Bezel list"));
	top->addWidget(labTitle);
	top->addWidget(title, 1);
	label_for(labTitle, title);
	lay->addLayout(top);
	QHBoxLayout* row = new QHBoxLayout;
	const char* names[4] = {QT_TR_NOOP("X"), QT_TR_NOOP("Y"), QT_TR_NOOP("Width"), QT_TR_NOOP("Height")};
	const char* ids[4] = {"overlayX", "overlayY", "overlayW", "overlayH"};
	for (int i = 0; i < 4; i++) {
		QLabel* lab = new QLabel(tr(names[i]));
		num[i] = new QSpinBox;
		num[i]->setObjectName(ids[i]);
		num[i]->setRange((i < 2) ? 0 : kSmallest, (i & 1) ? isz.height() : isz.width());
		num[i]->setToolTip(tr("The screen's place in the picture, in its pixels"));
		if (i) row->addSpacing(12);
		row->addWidget(lab);
		row->addWidget(num[i]);
		label_for(lab, num[i]);
		connect(num[i], QOverload<int>::of(&QSpinBox::valueChanged), this, &xOverlayPlacer::byFields);
	}
	row->addStretch(1);
	QPushButton* reset = new QPushButton(tr("Reset"));
	reset->setObjectName("overlayReset");
	reset->setAutoDefault(false);
	reset->setToolTip(tr("Back to the clear hole found in the picture"));
	reset->setEnabled(!found.isEmpty());
	row->addWidget(reset);
	lay->addLayout(row);
	if (found.isEmpty()) {
		QLabel* none = new QLabel(tr("No clear hole was found in the picture: place the screen by hand."));
		none->setWordWrap(true);
		lay->addWidget(none);
	}
	QDialogButtonBox* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	box->button(QDialogButtonBox::Ok)->setObjectName("overlayOk");
	box->button(QDialogButtonBox::Cancel)->setObjectName("overlayCancel");
	lay->addWidget(box);
	connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
	tell = new QTimer(this);
	tell->setSingleShot(true);
	tell->setInterval(30);
	connect(tell, &QTimer::timeout, this, [this]() {
		bezel_overlay_try(name, canvas->screen());
		emit s_change();
	});
	connect(canvas, &xOverlayCanvas::s_moved, this, [this]() {
		showRect(canvas->screen());
		tryOn();
	});
	connect(reset, &QPushButton::clicked, this, [this]() {
		canvas->setScreen(found);
		showRect(found);
		tryOn();
	});
	showRect(sk.overlayScreen);
	canvas->setFocus();
}

void xOverlayPlacer::showRect(const QRect& r) {
	const int v[4] = {r.x(), r.y(), r.width(), r.height()};
	for (int i = 0; i < 4; i++) {
		const QSignalBlocker hold(num[i]);
		num[i]->setValue(v[i]);
	}
}

// a field typed in: the rectangle held inside the picture
void xOverlayPlacer::byFields() {
	const QRect r = canvas->inside(QRect(num[0]->value(), num[1]->value(), num[2]->value(), num[3]->value()));
	canvas->setScreen(r);
	// (a field past the picture's edge is put back at once; the one typed in keeps its text)
	const int v[4] = {r.x(), r.y(), r.width(), r.height()};
	for (int i = 0; i < 4; i++) {
		if ((num[i] == sender()) || (num[i]->value() == v[i])) continue;
		const QSignalBlocker hold(num[i]);
		num[i]->setValue(v[i]);
	}
	tryOn();
}

void xOverlayPlacer::tryOn() {
	tell->start();
}

void xOverlayPlacer::done(int r) {
	tell->stop();
	if (r == QDialog::Accepted) {
		QRect scr = canvas->screen();
		if (!bezel_overlay_save(name, title->text(), scr)) {
			QMessageBox::warning(this, windowTitle(), tr("The overlay could not be written into the configuration's folder"));
			return;
		}
	}
	bezel_overlay_untry();
	QDialog::done(r);
}

// ---------------------------------------------------------------- adding one

bool overlay_place(QWidget* host, const QString& name, const std::function<void()>& changed) {
	xOverlayPlacer dlg(name, host);
	QObject::connect(&dlg, &xOverlayPlacer::s_change, &dlg, [&changed]() {changed();});
	const bool ok = (dlg.exec() == QDialog::Accepted);
	changed();
	return ok;
}

bool overlay_add(QWidget* host, const std::function<void()>& changed) {
	const QString file = QFileDialog::getOpenFileName(host, QCoreApplication::translate("xOverlayPlacer", "Overlay picture"), QString(),
		QCoreApplication::translate("xOverlayPlacer", "PNG pictures (*.png)"), nullptr, QFileDialog::DontUseNativeDialog);
	if (file.isEmpty()) return false;
	QString name;
	const int got = bezel_overlay_take(file, &name);
	if (got != BEZEL_PIC_OK) {
		QMessageBox::warning(host, QCoreApplication::translate("xOverlayPlacer", "Overlay picture"),
			(got == BEZEL_PIC_KIND) ? QCoreApplication::translate("xOverlayPlacer", "This is not a PNG picture, or it is damaged")
			: (got == BEZEL_PIC_BIG) ? QCoreApplication::translate("xOverlayPlacer", "The picture is too large: 64 megapixels at most")
			: (got == BEZEL_PIC_SMALL) ? QCoreApplication::translate("xOverlayPlacer", "The picture is too small: 8 pixels across and down at least")
			: QCoreApplication::translate("xOverlayPlacer", "The picture could not be copied into the configuration's folder"));
		return false;
	}
	// on at once, its screen placed; cancelled: gone again, the Bezel of before back
	const QString was = QString::fromStdString(conf.vid.bezel);
	bezel_pick(name);
	changed();
	if (overlay_place(host, name, changed)) return true;
	bezel_overlay_remove(name);
	bezel_pick(was);
	changed();
	return false;
}
