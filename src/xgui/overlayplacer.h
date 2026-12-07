#pragma once

// An overlay of the user's own (Bezel): a PNG laid over the picture, the screen in a
// rectangle of it. The placing window shows the PNG with that rectangle over it, moved
// and sized as a source is in OBS; each change is shown in the emulator's window at once.

#include <QDialog>
#include <QImage>
#include <QRect>
#include <QString>
#include <functional>

class QLabel;
class QLineEdit;
class QSpinBox;
class QTimer;

// the picture and the rectangle: dragged inside to move it, by a handle to size it; the
// arrows move it a pixel of the picture (Shift: ten)
class xOverlayCanvas : public QWidget {
	Q_OBJECT
	public:
		xOverlayCanvas(const QImage& img, QWidget* parent = nullptr);
		void setScreen(const QRect& r);
		QRect screen() const {return scr;}
		QRect inside(const QRect& r) const;	// that rectangle held inside the picture, 8 x 8 at the least
		QSize sizeHint() const override;
	signals:
		void s_moved();			// the rectangle moved by the mouse or a key
	protected:
		void paintEvent(QPaintEvent*) override;
		void resizeEvent(QResizeEvent*) override;
		void mousePressEvent(QMouseEvent*) override;
		void mouseMoveEvent(QMouseEvent*) override;
		void mouseReleaseEvent(QMouseEvent*) override;
		void keyPressEvent(QKeyEvent*) override;
	private:
		QImage img;
		QImage small;			// it over a checker, at the size it is shown at
		QRect scr;			// the screen, the picture's pixels
		int held = -1;			// what is dragged: a handle (0 top left, clockwise), 8 all of it; -1 nothing
		QPointF from;			// where the drag started, the picture's pixels
		QRect was;			// ...and the rectangle then
		QRectF place() const;		// where the picture is drawn in the widget
		QPointF toPic(const QPointF& at) const;
		QPointF toView(const QPointF& at) const;
		QRectF viewRect() const;	// the rectangle as it is shown
		int hit(const QPointF& at) const;
		void put(const QRect& r);
};

class xOverlayPlacer : public QDialog {
	Q_OBJECT
	public:
		xOverlayPlacer(const QString& name, QWidget* parent = nullptr);
		void done(int r) override;
	signals:
		void s_change();		// what is tried on changed: the window to show it
	private:
		QString name;
		QRect found;			// the hole found in it; empty: none
		xOverlayCanvas* canvas;
		QLineEdit* title;
		QSpinBox* num[4];		// x, y, width, height
		QTimer* tell;			// (a drag's moves told at most so often)
		void byFields();
		void showRect(const QRect& r);
		void tryOn();
};

// A PNG asked for and taken in as an overlay, picked and placed; changed: the window to show
// what conf has now. false: none taken, the Bezel as it was
bool overlay_add(QWidget* host, const std::function<void()>& changed);
// the overlay of that name placed again; false: cancelled, it is as it was
bool overlay_place(QWidget* host, const QString& name, const std::function<void()>& changed);
