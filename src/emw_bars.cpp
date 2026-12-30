// The toolbar and the status bar of the main window

#include <QApplication>
#include <QActionGroup>
#include <QToolBar>
#include <QToolButton>
#include <QStatusBar>
#include <QMenu>
#include <QMenuBar>
#include <QDrag>
#include <QMimeData>
#include <QPainter>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QTimer>
#include <QSlider>
#include <QLabel>
#include <QWidgetAction>
#include <QFileInfo>
#include <QStyleOption>
#include <QStyleOptionSlider>
#include <QVBoxLayout>
#include <QThread>
#include <QDir>
#include <QToolTip>
#include <QCursor>
#include <functional>

#include "emulwin.h"
#include "xcore/rzxrecord.h"
#include "filer.h"
#include "xcore/vidrec.h"
#include "xcore/pacing.h"
#include "xcore/vscalers.h"
#include "xcore/vfat_scan.h"
#include "xcore/szxmount.h"

#define TB_MIME "application/x-xpeccy-toolbar-item"

// a status light's picture, every pixel put through f
static QPixmap sb_map(const QString& path, std::function<QRgb(QRgb)> f) {
	QImage img = QImage(path).convertToFormat(QImage::Format_ARGB32);
	for (int y = 0; y < img.height(); y++)
		for (int x = 0; x < img.width(); x++)
			img.setPixel(x, y, f(img.pixel(x, y)));
	return QPixmap::fromImage(img);
}

// A status light in another state: the same picture tinted, so the set stays one.
// alpha < 1 is a slot with nothing in it.
static QPixmap sb_tint(const QString& path, QColor col, double alpha) {
	return sb_map(path, [col, alpha](QRgb p) {
		double l = std::min(1.0, qGray(p) / 160.0);
		return qRgba(int(col.red() * l), int(col.green() * l), int(col.blue() * l), int(qAlpha(p) * alpha));
	});
}

// the same picture, lit up: every channel times gain
static QPixmap sb_bright(const QString& path, double gain) {
	return sb_map(path, [gain](QRgb p) {
		return qRgba(std::min(255, int(qRed(p) * gain)), std::min(255, int(qGreen(p) * gain)),
			std::min(255, int(qBlue(p) * gain)), qAlpha(p));
	});
}

// the same picture, lit: its bright face goes toward white by k, the dark outline stays
static QPixmap sb_lit(const QString& path, double k) {
	return sb_map(path, [k](QRgb p) {
		if (qMax(qRed(p), qMax(qGreen(p), qBlue(p))) < 200) return p;
		return qRgba(int(qRed(p) + (255 - qRed(p)) * k), int(qGreen(p) + (255 - qGreen(p)) * k),
			int(qBlue(p) + (255 - qBlue(p)) * k), qAlpha(p));
	});
}

// struck through: a light for something out of the machine for now
static QPixmap sb_strike(QPixmap pix) {
	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(QPen(QColor(200, 70, 60), 2));
	p.drawLine(QPointF(1.5, pix.height() - 1.5), QPointF(pix.width() - 1.5, 1.5));
	return pix;
}

// A drive's light with its head's cylinder on the label, in a 3x5 pixel font; a "1" is one
// pixel wide, so 127 fits. The label is widened to 12x7 and filled with its own dark color,
// the digits in the face's bright one.
static QPixmap sb_number(const QPixmap& pix, int num) {
	static const char* const glyphs[10][5] = {
		{"###", "#.#", "#.#", "#.#", "###"}, {"#", "#", "#", "#", "#"},
		{"###", "..#", "###", "#..", "###"}, {"###", "..#", ".##", "..#", "###"},
		{"#.#", "#.#", "###", "..#", "..#"}, {"###", "#..", "###", "..#", "###"},
		{"###", "#..", "###", "#.#", "###"}, {"###", "..#", "..#", "..#", "..#"},
		{"###", "#.#", "###", "#.#", "###"}, {"###", "#.#", "###", "..#", "###"}};
	QImage img = pix.toImage().convertToFormat(QImage::Format_ARGB32);
	QRgb dark = img.pixel(6, 9);
	QRgb lit = img.pixel(6, 6);
	for (int y = 7; y <= 13; y++)
		for (int x = 2; x <= 13; x++)
			if (!((x == 2 || x == 13) && (y == 7 || y == 13))) img.setPixel(x, y, dark);
	QByteArray txt = QByteArray::number(num);
	int wid = txt.size() - 1;
	for (char c : txt) wid += int(qstrlen(glyphs[c - '0'][0]));
	int x = 2 + (13 - wid) / 2;
	for (char c : txt) {
		const char* const* g = glyphs[c - '0'];
		int w = int(qstrlen(g[0]));
		for (int r = 0; r < 5; r++)
			for (int k = 0; k < w; k++)
				if (g[r][k] == '#') img.setPixel(x + k, 8 + r, lit);
		x += w + 1;
	}
	return QPixmap::fromImage(img);
}

// netplay's light: a dot
static QPixmap sb_dot(QColor col) {
	QPixmap pix(16, 16);
	pix.fill(Qt::transparent);
	QPainter pnt(&pix);
	pnt.setRenderHint(QPainter::Antialiasing);
	pnt.setPen(col.darker(150));
	pnt.setBrush(col);
	pnt.drawEllipse(QRectF(3.5, 3.5, 9, 9));
	return pix;
}

#define TB_SEPARATOR "|"
#define TB_SPACE "~"		// takes what room is left, so what follows sits at the right edge

// what a toolbar holds until the user says otherwise
static const char* tbDefault = "key.load,key.save,|,menu.reset,menu.machine,|,key.tapewin,menu.disks,|,"
	"key.fullscreen,key.keywin,key.padwin,|,menu.debug,key.options,|,key.mute,~,key.rewind,key.slowmo,key.pause,key.ffwd,key.fast";

enum {TB_PLAIN = 0, TB_LIST, TB_SPLIT};	// a button; a list that opens on a click; a button with a list beside it

// The window is as wide as the picture, not as these bars: what does not fit
// the toolbar goes under its arrow, and the status bar is cut at the edge.
class xToolBar : public QToolBar {
	public:
		xToolBar(QWidget* p) : QToolBar(p) {setAcceptDrops(true);}
		std::function<void(const QPoint&, int)> onMenu;		// at a point of the screen, on an item or -1
		std::function<void(int, int)> onMove;			// an item dragged from one place to another
		std::function<void()> onRestyle;			// a style or a font: the buttons have new widths
		void watch();
		QSize sizeHint() const override {return QSize(0, QToolBar::sizeHint().height());}
		QSize minimumSizeHint() const override {return QSize(0, QToolBar::minimumSizeHint().height());}
	protected:
		bool eventFilter(QObject*, QEvent*) override;
		void changeEvent(QEvent* ev) override {
			QToolBar::changeEvent(ev);
			if (onRestyle && ((ev->type() == QEvent::StyleChange) || (ev->type() == QEvent::FontChange)))
				onRestyle();
		}
		void contextMenuEvent(QContextMenuEvent*) override;
		void dragEnterEvent(QDragEnterEvent*) override;
		void dragMoveEvent(QDragMoveEvent*) override;
		void dragLeaveEvent(QDragLeaveEvent*) override;
		void dropEvent(QDropEvent*) override;
		void paintEvent(QPaintEvent*) override;
	private:
		int indexOf(QObject*) const;
		int indexAt(const QPoint&) const;
		int dropAt(const QPoint&, int* x) const;
		QPoint pressAt;
		int pressIdx = -1;
		bool pressEaten = false;
		int dropX = -1;
};

enum {SB_NAME = 0, SB_LIGHT, SB_TAIL};		// the machine's name; the lights; netplay, Aa, the clock, the rate

#define SB_GAP	6	// between two things of the bar: QStatusBar's own
#define SB_EDGE	2	// and before the first
#define SB_ICON	16
#define SB_PAD	4	// a light and its text: at both sides of the two
#define SB_NEAR	3	// and between them

// One row, or two in a narrow window: the name and the tail over the lights.
// One row is QStatusBar's own layout. Two rows are a single widget in it, so a message hides
// both and takes the whole bar. The height stays: QStatusBar counts hidden widgets too.
class xStatusBar : public QStatusBar {
	public:
		xStatusBar(QWidget* p) : QStatusBar(p) {}
		QSize sizeHint() const override {return QSize(0, QStatusBar::sizeHint().height());}
		QSize minimumSizeHint() const override {return QSize(0, QStatusBar::minimumSizeHint().height());}
		void put(QWidget* w, int part);		// in the order of the one row, the name first
		int rows() const {return box ? 2 : 1;}
		bool setRows(int n);		// true if that changed
		void setLightGap(int px) {if (low && (low->spacing() != px)) low->setSpacing(px);}
	protected:
		void paintEvent(QPaintEvent*) override;
		void showEvent(QShowEvent* ev) override {
			QStatusBar::showEvent(ev);
			underMessage();
		}
	private:
		void underMessage();
		struct xItem {QWidget* wid; int part;};
		void addOne(const xItem&);
		QList<xItem> items;
		QWidget* room = nullptr;	// one row: what is free between the name and the lights
		QWidget* box = nullptr;		// two rows
		QHBoxLayout* low = nullptr;
};

void xStatusBar::addOne(const xItem& it) {
	if (it.part != SB_NAME) {
		addPermanentWidget(it.wid);
		return;
	}
	addWidget(it.wid);
	room = new QWidget;
	addWidget(room, 1);
}

void xStatusBar::put(QWidget* w, int part) {
	items.append({w, part});
	addOne(items.last());
}

// What a message covers is hidden as QStatusBar hides it, so the message's end shows it again.
// QStatusBar does it only as the message comes, and only in a bar on the screen
void xStatusBar::underMessage() {
	if (currentMessage().isEmpty()) return;
	for (QWidget* w : box ? QList<QWidget*>{box} : QList<QWidget*>{items[0].wid, room}) {
		w->hide();
		w->setAttribute(Qt::WA_WState_ExplicitShowHide, false);
	}
}

bool xStatusBar::setRows(int n) {
	if (n == rows()) return false;
	QList<bool> shown;
	for (const xItem& it : items)
		shown << ((it.part == SB_NAME) || !it.wid->isHidden());		// the name: only a message hides it
	if (n == 2) {
		for (const xItem& it : items) removeWidget(it.wid);
		removeWidget(room);
		delete room;
		room = nullptr;
		box = new QWidget;
		// the styles give a plain widget a ground of its own, a patch on the bar's
		box->setObjectName("sbRows");
		box->setStyleSheet("#sbRows, #sbRows > QWidget {background: transparent;}");
		QVBoxLayout* col = new QVBoxLayout(box);
		col->setContentsMargins(0, 0, 0, 0);
		col->setSpacing(2);
		QHBoxLayout* top = new QHBoxLayout;
		low = new QHBoxLayout;
		// the lights' row has no text with no tape and no drives: as high as with one
		const int high = std::max(SB_ICON, items[0].wid->sizeHint().height());
		for (QHBoxLayout* row : {top, low}) {
			row->setSpacing(0);		// the tail's texts have spaces round them
			row->addStrut(high);
			col->addLayout(row);
		}
		low->addStretch(1);
		for (const xItem& it : items) {
			(it.part == SB_LIGHT ? low : top)->addWidget(it.wid);
			if (it.part == SB_NAME) top->addStretch(1);
		}
	} else {
		QWidget* was = box;
		removeWidget(box);
		box = nullptr;
		low = nullptr;
		for (const xItem& it : items) addOne(it);
		delete was;
	}
	for (int i = 0; i < items.size(); i++) items[i].wid->setVisible(shown[i]);
	// added last, at its full height: if it grew later, QStatusBar would show it over a message
	if (box) addWidget(box, 1);
	underMessage();
	updateGeometry();
	return true;
}

// QStatusBar says a message in one line: over two rows it is wrapped. The margins are
// QStatusBar's, as it repaints no more than that for the next message
void xStatusBar::paintEvent(QPaintEvent* ev) {
	if (!box || currentMessage().isEmpty()) {
		QStatusBar::paintEvent(ev);
		return;
	}
	QPainter pnt(this);
	QStyleOption opt;
	opt.initFrom(this);
	style()->drawPrimitive(QStyle::PE_PanelStatusBar, &opt, &pnt, this);
	pnt.setPen(palette().windowText().color());
	pnt.drawText(rect().adjusted(6, 0, -12, 0), Qt::AlignLeading | Qt::AlignVCenter | Qt::TextWordWrap, currentMessage().trimmed());
}

// The machine's name: the one text of the bar that gives way, ending in dots
class xNameLabel : public QLabel {
	public:
		bool cut() const {return width() < sizeHint().width();}
		QSize minimumSizeHint() const override {
			QSize sz = QLabel::minimumSizeHint();
			return QSize(std::min(sz.width(), fontMetrics().horizontalAdvance("ZX...")), sz.height());
		}
	protected:
		void paintEvent(QPaintEvent* ev) override {
			if (!cut()) {
				QLabel::paintEvent(ev);
				return;
			}
			QPainter pnt(this);
			const QRect rc = contentsRect();
			style()->drawItemText(&pnt, rc, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, palette(), isEnabled(),
				fontMetrics().elidedText(text(), Qt::ElideRight, rc.width()), foregroundRole());
		}
};

// A folder read that goes on for seconds holds the window: the bar says so first, painted
// there and then, as nothing else is until the read is over
static QStatusBar* slowBar = NULL;

static void folder_slow(const QString& path, bool on) {
	if (!slowBar || (QThread::currentThread() != qApp->thread())) return;
	xlog(XLG_DISK, XLL_DEBUG, "folder %s: %s", path.toLocal8Bit().constData(), on ? "a long read, said in the status bar" : "read");
	QString name = QFileInfo(QDir::cleanPath(path)).fileName();
	if (name.isEmpty()) name = QDir::toNativeSeparators(path);		// a drive's root
	if (on) slowBar->showMessage(QString(" Reading the folder %0... ").arg(name));
	else slowBar->clearMessage();
	if (slowBar->isVisible()) slowBar->repaint();
}

// the buttons are made by the bar, after every rebuild
void xToolBar::watch() {
	foreach(QAction* act, actions()) {
		QWidget* w = widgetForAction(act);
		if (w) w->installEventFilter(this);
	}
}

int xToolBar::indexOf(QObject* obj) const {
	QList<QAction*> acts = actions();
	for (int i = 0; i < acts.size(); i++)
		if (widgetForAction(acts[i]) == obj) return i;
	return -1;
}

int xToolBar::indexAt(const QPoint& pos) const {
	QList<QAction*> acts = actions();
	for (int i = 0; i < acts.size(); i++) {
		QWidget* w = widgetForAction(acts[i]);
		if (w && w->isVisible() && w->geometry().contains(pos)) return i;
	}
	return -1;
}

// the item a drop at pos goes before, and where the mark for it is drawn
int xToolBar::dropAt(const QPoint& pos, int* x) const {
	QList<QAction*> acts = actions();
	int last = -1;
	for (int i = 0; i < acts.size(); i++) {
		QWidget* w = widgetForAction(acts[i]);
		if (!w || !w->isVisible()) break;		// what is under the arrow goes after the rest
		QRect rc = w->geometry();
		if (pos.x() < rc.center().x()) {
			*x = rc.left();
			return i;
		}
		last = rc.right();
	}
	*x = last + 1;
	return acts.size();
}

// A press is a drag once it moves. A list button opens on the press, so the
// press is held back from it and the list opened on a release that did not move.
// A locked bar drags nothing, and its buttons take their presses as Qt gives them.
bool xToolBar::eventFilter(QObject* obj, QEvent* ev) {
	if (conf.win.tbLocked) return QToolBar::eventFilter(obj, ev);
	QToolButton* btn = qobject_cast<QToolButton*>(obj);
	bool list = btn && (btn->popupMode() == QToolButton::InstantPopup) && btn->menu();
	switch (ev->type()) {
		case QEvent::MouseButtonPress: {
			QMouseEvent* me = static_cast<QMouseEvent*>(ev);
			if (me->button() != Qt::LeftButton) break;
			pressAt = QPoint(me->xGlobalX, me->xGlobalY);
			pressIdx = indexOf(obj);
			pressEaten = list;
			if (list) return true;
			break;
		}
		case QEvent::MouseMove: {
			QMouseEvent* me = static_cast<QMouseEvent*>(ev);
			if ((pressIdx < 0) || !(me->buttons() & Qt::LeftButton)) break;
			if ((QPoint(me->xGlobalX, me->xGlobalY) - pressAt).manhattanLength() < QApplication::startDragDistance()) break;
			int from = pressIdx;
			pressIdx = -1;
			pressEaten = false;
			QWidget* w = static_cast<QWidget*>(obj);
			if (btn && btn->isDown()) {
				btn->setDown(false);
				emit btn->released();		// a held button would never see its release
			}
			QDrag* drag = new QDrag(this);
			QMimeData* mime = new QMimeData;
			mime->setData(TB_MIME, QByteArray::number(from));
			drag->setMimeData(mime);
			drag->setPixmap(w->grab());
			drag->setHotSpot(w->mapFromGlobal(pressAt));
			drag->exec(Qt::MoveAction);
			return true;
		}
		case QEvent::MouseButtonRelease: {
			bool eaten = pressEaten && (pressIdx >= 0);
			pressIdx = -1;
			pressEaten = false;
			if (eaten && list) {
				btn->showMenu();
				return true;
			}
			break;
		}
		default:
			break;
	}
	return QToolBar::eventFilter(obj, ev);
}

void xToolBar::contextMenuEvent(QContextMenuEvent* ev) {
	if (onMenu) onMenu(ev->globalPos(), indexAt(mapFromGlobal(ev->globalPos())));
	ev->accept();
}

void xToolBar::dragEnterEvent(QDragEnterEvent* ev) {
	if (ev->mimeData()->hasFormat(TB_MIME)) ev->acceptProposedAction();
}

void xToolBar::dragMoveEvent(QDragMoveEvent* ev) {
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
	QPoint pos = ev->position().toPoint();
#else
	QPoint pos = ev->pos();
#endif
	dropAt(pos, &dropX);
	update();
	ev->acceptProposedAction();
}

void xToolBar::dragLeaveEvent(QDragLeaveEvent*) {
	dropX = -1;
	update();
}

void xToolBar::dropEvent(QDropEvent* ev) {
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
	QPoint pos = ev->position().toPoint();
#else
	QPoint pos = ev->pos();
#endif
	int x;
	int to = dropAt(pos, &x);
	int from = ev->mimeData()->data(TB_MIME).toInt();
	dropX = -1;
	update();
	ev->acceptProposedAction();
	// not from here: the rebuild deletes the button the drag is still running from
	if (onMove) QTimer::singleShot(0, this, [this, from, to]() {onMove(from, to);});
}

void xToolBar::paintEvent(QPaintEvent* ev) {
	// A style sheet gives a bar no ground of its own, and both bars are seen over the
	// picture: fullscreen's, and the window's one when its arrow lays the rest out under it
	{
		QPainter pnt(this);
		pnt.fillRect(rect(), parentWidget()->palette().window());
	}
	QToolBar::paintEvent(ev);
	if (dropX < 0) return;
	QPainter pnt(this);
	pnt.fillRect(dropX - 1, 2, 2, height() - 4, palette().highlight());
}

// A volume is set by eye: a click puts the handle where it lands, and the press
// then drags it, instead of the slider stepping towards the click a page at a time.
class xVolSlider : public QSlider {
	public:
		xVolSlider(QWidget* p) : QSlider(Qt::Horizontal, p) {}
	protected:
		void mousePressEvent(QMouseEvent* ev) override {
			if (ev->button() == Qt::LeftButton) {
				QStyleOptionSlider opt;
				initStyleOption(&opt);
				QRect groove = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderGroove, this);
				QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
				int x = int(ev->xEventX) - groove.x() - handle.width() / 2;
				setValue(QStyle::sliderValueFromPosition(minimum(), maximum(), x, groove.width() - handle.width(), opt.upsideDown));
			}
			QSlider::mousePressEvent(ev);
		}
};

// the slider and the figure beside it: in the button's list, and in the pop-up
// Alt+wheel brings up
class xVolBox : public QFrame {
	public:
		xVolBox(QWidget* p, Qt::WindowFlags f = Qt::WindowFlags()) : QFrame(p, f) {
			QHBoxLayout* lay = new QHBoxLayout(this);
			lay->setContentsMargins(8, 4, 8, 4);
			sld = new xVolSlider(this);
			sld->setRange(0, 100);
			sld->setPageStep(10);
			sld->setMinimumWidth(120);
			lab = new QLabel(this);
			lab->setMinimumWidth(lab->fontMetrics().boundingRect("100%").width());
			lab->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
			lay->addWidget(sld);
			lay->addWidget(lab);
			connect(sld, &QSlider::valueChanged, this, [this](int v) {
				conf.snd.vol.master = v;
				figure();
			});
		}
		void load() {
			sld->setValue(conf.snd.vol.master);
			figure();		// the value may not have moved
		}
	private:
		QSlider* sld;
		QLabel* lab;
		void figure() {lab->setText(QString("%0%").arg(conf.snd.vol.master));}
};

// Qt refills the arrow's menu on every layout of its bar, open or not
class xRefillFilter : public QObject {
	public:
		xRefillFilter(QObject* p, std::function<void()> f) : QObject(p), fn(f) {}
	protected:
		bool eventFilter(QObject*, QEvent* ev) override {
			if ((ev->type() == QEvent::ActionAdded) && !queued) {
				queued = true;
				QTimer::singleShot(0, this, [this]() {
					queued = false;
					fn();
				});
			}
			return false;
		}
	private:
		std::function<void()> fn;
		bool queued = false;
};

// MainWin

void MainWin::initBars() {
	frame->setContextMenuPolicy(Qt::PreventContextMenu);	// its own one lists the bars
	auto makeBar = [this](QWidget* parent) {
		xToolBar* tb = new xToolBar(parent);
		tb->setObjectName("toolbar");
		tb->setMovable(false);
		tb->setFloatable(false);
		tb->setFocusPolicy(Qt::NoFocus);
		tb->onMenu = [this](const QPoint& pos, int idx) {tbMenu(pos, idx);};
		tb->onMove = [this](int from, int to) {tbMove(from, to);};
		tb->onRestyle = [this]() {tbRestyled.start();};
		return tb;
	};
	// once the new style is on every widget, not at the first of them
	tbRestyled.setSingleShot(true);
	tbRestyled.setInterval(0);
	connect(&tbRestyled, &QTimer::timeout, this, &MainWin::tbAuto);
	toolBar = makeBar(frame);
	over_picture(toolBar);		// its arrow lays it out over the picture
	frame->addToolBar(Qt::TopToolBarArea, toolBar);
	// the bar over the picture, in a box: a main window's child out of its layout never lays out again after its arrow
	if (fsBar) {
		fsToolBox = new QWidget(frame);
		over_picture(fsToolBox);
		QVBoxLayout* lay = new QVBoxLayout(fsToolBox);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		fsTool = makeBar(fsToolBox);
		lay->addWidget(fsTool);
		fsToolBox->hide();
	}

	// the catalog: everything a button can be, in the groups the Add menu shows
	auto add = [this](const char* id, const char* grp, QAction* act, int kind, QMenu* list = nullptr) {
		tbCatalog.append({QString(id), QString(grp), act, kind, list});
	};
	// a speed mode: the menu item switches it, the toolbar's button is held as the key
	// is (see tbFill), and the click Qt makes of its release is not one more switch
	auto speed = [this](const char* name, int xcut, int mode, const char* icon) {
		QAction* act = new QAction(QIcon(QString(":/images/%0.png").arg(icon)), name, this);
		act->setCheckable(true);
		connect(act, &QAction::triggered, this, [this, mode]() {
			if (tbDown) return;
			xspeed_toggle(mode);
		});
		cutActs.append({act, QString(name), xcut});
		return act;
	};
	auto cut = [this](const char* name, int xcut, const char* icon) {return cutAct(name, xcut, icon);};
	add("key.load", "File", cut("Open...", XCUT_LOAD, "fileopen"), TB_PLAIN);
	// a button of its own: the menu bar took over the list's own action, which has no icon there
	// a click opens the list itself, Organize... is at its foot
	QAction* favAct = new QAction(QIcon(":/images/star.png"), "Favorites", this);
	add("menu.favorites", "File", favAct, TB_LIST, bookmarkMenu);
	add("key.library", "File", cut("Online Library...", XCUT_LIBRARY, "search"), TB_PLAIN);
	add("key.slideshow", "File", cut("Slide Show...", XCUT_SLIDES, "grp-picture"), TB_PLAIN);
	add("key.reload", "File", cut("Reload", XCUT_RELOAD, "refresh"), TB_PLAIN);
	add("key.save", "File", cut("Save...", XCUT_SAVE, "floppy"), TB_PLAIN);
	add("key.fastsave", "File", cut("Save Changed Disks", XCUT_FASTSAVE, "save_all"), TB_PLAIN);
	add("key.scrshot", "Capture", cut("Screenshot", XCUT_SCRSHOT, "grp-screenshot"), TB_PLAIN);
	add("key.scrshot.copy", "Capture", cut("Screenshot to Clipboard", XCUT_SCRCOPY, "screenshot-copy"), TB_PLAIN);
	add("key.video.rec", "Capture", recAct, TB_PLAIN);
	add("key.write.wav", "Capture", wavAct, TB_PLAIN);
	add("key.rzx.rec", "Capture", rzxRecAct, TB_PLAIN);
	add("menu.machine", "Machine", profileMenu->menuAction(), TB_LIST);
	add("menu.reset", "Machine", resMenu->menuAction(), TB_SPLIT);
	add("key.nmi", "Machine", cut("NMI", XCUT_NMI, "grp-nmi"), TB_PLAIN);
	add("menu.turbo", "Machine", turboMenu->menuAction(), TB_LIST);
	pauseAct = cut("Pause", XCUT_PAUSE, "time-pause");
	pauseAct->setCheckable(true);
	add("key.pause", "Time", pauseAct, TB_PLAIN);
	// the menu item switches it whatever the key's hold mode: a press and release
	// of a key that has to be held would undo itself. The button is held, as speed's
	fastAct = cut("Fast Mode", XCUT_FAST, "time-fast");
	fastAct->setCheckable(true);
	fastAct->disconnect(SIGNAL(triggered(bool)));		// the key's press and release
	connect(fastAct, &QAction::triggered, this, [this]() {
		if (tbDown) return;
		if (!conf.emu.pause) fast_toggle();		// as the key: not while paused
		syncActions();
	});
	add("key.fast", "Time", fastAct, TB_PLAIN);
	ffAct = speed("Fast Forward", XCUT_FFWD, XTM_FFWD, "time-ffwd");
	add("key.ffwd", "Time", ffAct, TB_PLAIN);
	slowAct = speed("Slow Motion", XCUT_SLOWMO, XTM_SLOW, "time-slow");
	speedIcons();
	add("key.slowmo", "Time", slowAct, TB_PLAIN);
	// held like its key: the button's press and release drive it, see tbFill
	rewAct = new QAction(QIcon(":/images/time-rewind.png"), "Rewind", this);
	cutActs.append({rewAct, QString("Rewind"), XCUT_REWIND});
	cutById[XCUT_REWIND] = rewAct;
	add("key.rewind", "Time", rewAct, TB_PLAIN);
	// not the key's own action: a tape armed to start by itself counts as playing
	// there, so a click on a button that shows it stopped would stop it
	tapeAct = new QAction(QIcon(":/images/tape-play.png"), "Tape Play/Stop", this);
	connect(tapeAct, &QAction::triggered, this, [this]() {
		tapStateChanged(TW_STATE, conf.zx->tape->on ? TWS_STOP : TWS_PLAY);
	});
	cutActs.append({tapeAct, QString("Tape Play/Stop"), XCUT_TAPLAY});
	tapeAct->setCheckable(true);
	add("key.tape.play", "Media", tapeAct, TB_PLAIN);
	tapeRecAct = cut("Tape Record/Stop", XCUT_TAPREC, "tape-rec");
	tapeRecAct->setCheckable(true);
	add("key.tape.rec", "Media", tapeRecAct, TB_PLAIN);
	add("key.tapewin", "Media", cut("Tape Player", XCUT_TAPWIN, "tape"), TB_PLAIN);
	// a button of its own, not the menu's: that one is hidden on a machine with no drives
	diskAct = new QAction(QIcon(":/images/fdd_disk.png"), "Disk Manager", this);
	connect(diskAct, &QAction::triggered, this, [this]() {diskWin->showWindow();});
	add("menu.disks", "Media", diskAct, TB_SPLIT, dskMenu);
	add("menu.cartridge", "Media", cartMenu->menuAction(), TB_LIST);
	add("key.divmmc", "Media", divAct, TB_SPLIT, divMenu);	// the arrow: its cards
	add("menu.sdcard", "Media", sdcMenu->menuAction(), TB_LIST);
	add("menu.hdd", "Media", hddMenu->menuAction(), TB_LIST);
	add("key.rzxwin", "Capture", cut("RZX Player", XCUT_RZXWIN, "video"), TB_PLAIN);
	add("key.fullscreen", "View", fullAct, TB_PLAIN);
	add("key.ratio", "View", ratioAct, TB_PLAIN);
	add("menu.size", "View", sizeMenu->menuAction(), TB_LIST);
	add("menu.shaders", "View", shdMenu->menuAction(), TB_LIST);
	add("menu.palette", "View", palMenu->menuAction(), TB_LIST);
	add("key.keywin", "View", cut("Virtual Keyboard", XCUT_KEYBOARD, "vkeys"), TB_PLAIN);
	add("key.keyboard.grab", "Input", pckAct, TB_PLAIN);
	mouseAct = cut("Grab Mouse", XCUT_MOUSE, "mouse");
	mouseAct->setCheckable(true);
	add("key.mouse.grab", "Input", mouseAct, TB_PLAIN);
	add("menu.keymap", "Input", keyMenu->menuAction(), TB_LIST);
	add("key.padwin", "Input", cut("Gamepads", XCUT_PADWIN, "gamepad"), TB_SPLIT, padMenu);
	add("key.cheats", "Tools", cut("Cheats...", XCUT_CHEATS, "cheats"), TB_PLAIN);
	add("menu.debug", "Tools", dbgMenu->menuAction(), TB_SPLIT);
	add("key.scrwin", "Tools", cut("Screen", XCUT_SCRWIN, "rulers"), TB_PLAIN);
	add("key.sndwin", "Tools", cut("Sound Chips", XCUT_SNDWIN, "note"), TB_PLAIN);
	add("key.heatwin", "Tools", cut("Heat Map", XCUT_HEATWIN, "memory"), TB_PLAIN);
	add("key.options", "Tools", cut("Options...", XCUT_OPTIONS, "other"), TB_PLAIN);
	muteAct = cut("Mute", XCUT_MUTE, "speaker");
	muteAct->setCheckable(true);
	{
		QIcon icon(":/images/speaker.png");
		icon.addFile(":/images/speaker-mute.png", QSize(), QIcon::Normal, QIcon::On);
		muteAct->setIcon(icon);
	}
	makeBoardActs();
	add("key.mute", "Sound", muteAct, TB_SPLIT, volumeMenu());
	sndMenu->addAction(muteAct);
	addBoardActs(sndMenu);
	// shown, not used: it takes no focus and no clicks, so the machine keeps the keys
	volPop = new xVolBox(this, Qt::ToolTip | Qt::FramelessWindowHint);
	volPop->setFrameShape(QFrame::StyledPanel);
	volPop->setAttribute(Qt::WA_ShowWithoutActivating);
	volPop->setAttribute(Qt::WA_TransparentForMouseEvents);
	volTimer.setSingleShot(true);
	volTimer.setInterval(1500);
	connect(&volTimer, &QTimer::timeout, this, [this]() {
		volPop->hide();
		saveConfig();
	});
	foreach(const xTbItem& it, tbCatalog) {
		// a list opened from here has had no right-click menu fill it; one opened
		// inside a menu has, and refilling everything on each hover costs disk reads
		if (QMenu* list = it.list ? it.list : it.act->menu()) {
			connect(list, &QMenu::aboutToShow, this, [this]() {
				if (!QApplication::activePopupWidget()) fillUserMenu();
			});
			// the volume is set by ear: the machine plays on under it
			if (it.act != muteAct) menuWatch(list);
		}
	}
	// the arrow's menu over the picture holds bare actions: Favorites gets its list, Rewind (held only) goes
	QToolButton* ext = fsTool ? fsTool->findChild<QToolButton*>("qt_toolbar_ext_button") : nullptr;
	if (QMenu* rest = ext ? ext->menu() : nullptr) {
		menuWatch(rest);
		QAction* favList = new QAction(favAct->icon(), favAct->text(), this);	// not the menu's: its clear() would delete it
		QAction* own = bookmarkMenu->menuAction();
		auto fixUp = [this, rest, favAct, favList]() {
			if (rest->actions().contains(favAct)) {
				rest->insertAction(favAct, favList);
				rest->removeAction(favAct);
			}
			rest->removeAction(rewAct);
		};
		rest->installEventFilter(new xRefillFilter(rest, fixUp));
		// the list's menuAction() is favList only while this menu is open (see initMenuBar)
		connect(rest, &QMenu::aboutToShow, this, [this, favList, fixUp]() {
			fillUserMenu();
			favList->setMenu(bookmarkMenu);
			fixUp();
		});
		connect(rest, &QMenu::aboutToHide, this, [this, own]() {own->setMenu(bookmarkMenu);});
	}

	tbList = QString::fromStdString((conf.win.tbItems == "*") ? std::string(tbDefault) : conf.win.tbItems).split(',', X_SkipEmptyParts);
	tbBuild();
	initMachineMenus();

	xStatusBar* sb = new xStatusBar(frame);
	statusBar = sb;
	slowBar = sb;
	vfat_scan_notify(folder_slow);
	sb->setSizeGripEnabled(false);
	sbMachine = new xNameLabel;
	sbMachine->setTextFormat(Qt::PlainText);	// a netplay host's name is the host's text
	sbClock = new QLabel;
	sbFps = new QLabel;
	// the name opens the Model menu; only the name, not the bar beside it (the tip is updateStatus()'s)
	sbMachine->installEventFilter(this);
	sb->put(sbMachine, SB_NAME);
	// tape and drives in one set: dim with nothing in, gray with something, green reading, red
	// writing, a drive's motor or head yellow
	sbPix[SB_TAPE_EMPTY] = sb_tint(":/images/tapeGreen.png", QColor(170, 170, 170), 0.45);
	sbPix[SB_TAPE_IN] = sb_tint(":/images/tapeGreen.png", QColor(200, 200, 200), 1.0);
	sbPix[SB_TAPE_RD] = QPixmap(":/images/tapeGreen.png");
	sbPix[SB_TAPE_WR] = QPixmap(":/images/tapeRed.png");
	sbPix[SB_TAPE_RD_HI] = sb_lit(":/images/tapeGreen.png", 0.5);	// the other half of a blink
	sbPix[SB_TAPE_WR_HI] = sb_lit(":/images/tapeRed.png", 0.5);
	sbPix[SB_DISK_EMPTY] = sb_tint(":/images/diskGreen.png", QColor(170, 170, 170), 0.45);
	sbPix[SB_DISK_IN] = sb_tint(":/images/diskGreen.png", QColor(200, 200, 200), 1.0);
	sbPix[SB_DISK_RD] = QPixmap(":/images/diskGreen.png");
	sbPix[SB_DISK_WR] = QPixmap(":/images/diskRed.png");
	sbPix[SB_DISK_RUN] = sb_tint(":/images/diskGreen.png", QColor(255, 205, 45), 1.0);
	sbPix[SB_DISK_OUT] = sb_strike(sbPix[SB_DISK_EMPTY]);	// out under the divMMC
	// the divMMC's cards, one light for both: dim with none in, blue with one, green read,
	// red written
	sbPix[SB_CARD_EMPTY] = sb_tint(":/images/cardGreen.png", QColor(170, 170, 170), 0.45);
	sbPix[SB_CARD_IN] = sb_tint(":/images/cardGreen.png", QColor(120, 170, 240), 1.0);
	sbPix[SB_CARD_RD] = QPixmap(":/images/cardGreen.png");
	sbPix[SB_CARD_WR] = QPixmap(":/images/cardRed.png");
	sbPix[SB_JOY_READ] = QPixmap(":/images/joystick.png");
	sbPix[SB_JOY_IDLE] = sb_tint(":/images/joystick.png", QColor(150, 150, 150), 0.3);
	sbPix[SB_MOUSE_READ] = sb_bright(":/images/mouse.png", 1.3);	// gray of its own, so lit up instead of coloured
	sbPix[SB_MOUSE_IDLE] = sb_tint(":/images/mouse.png", QColor(150, 150, 150), 0.3);
	// gray while nothing is linked, green direct, amber through the relay
	sbPix[SB_NET_IDLE] = sb_dot(QColor(160, 160, 160));
	sbPix[SB_NET_DIRECT] = sb_dot(QColor(60, 190, 60));
	sbPix[SB_NET_RELAY] = sb_dot(QColor(230, 170, 40));
	// a light and what it is about, side by side; the pair takes the clicks
	auto pair = [this, sb](QLabel* text, QLabel* icon, int part = SB_LIGHT) {
		QWidget* box = new QWidget;
		QHBoxLayout* lay = new QHBoxLayout(box);
		lay->setContentsMargins(SB_PAD, 0, SB_PAD, 0);
		lay->setSpacing(SB_NEAR);
		lay->addWidget(text);
		lay->addWidget(icon);
		box->installEventFilter(this);
		sb->put(box, part);
		return box;
	};
	sbTape = new QLabel;
	sbTape->ensurePolished();		// sbSize() measures its longest text
	sbTapeIcon = new QLabel;
	sbTapeBox = pair(sbTapeIcon, sbTape);		// the light first: the count is what follows it
	// then where the tape stands in the block it plays
	sbTapeBar = new QProgressBar;
	sbTapeBar->setTextVisible(false);
	sbTapeBar->setFixedSize(36, 8);
	sbTapeBox->layout()->addWidget(sbTapeBar);
	// the SD cards at work: the divMMC's while it is on, or the slot's on a machine with one
	// (never both: a divMMC fits none of them)
	sbCard = new QLabel("SD");
	sbCardIcon = new QLabel;
	sbCardBox = pair(sbCard, sbCardIcon);
	for (int i = 0; i < 4; i++) {
		sbDisk[i] = new QLabel(QString("%0:").arg(QChar('A' + i)));
		sbDiskIcon[i] = new QLabel;
		sbDiskBox[i] = pair(sbDisk[i], sbDiskIcon[i]);
	}
	// lit while the machine reads them, so the slot is kept while they are idle
	sbJoyIcon = new QLabel;		// the tips are updateStatus()'s, with what they are doing
	sbMouseIcon = new QLabel;
	sbInputBox = pair(sbJoyIcon, sbMouseIcon);
	sbInputBox->layout()->setSpacing(6);		// two lights, not a light and its text
	// netplay's: there while a session is (emw_netplay.cpp)
	sbNet = new QLabel;
	sbNetIcon = new QLabel;
	// as wide as the most it says, so the bar keeps still as the figures change
	sbNet->ensurePolished();
	sbNet->setMinimumWidth(sbNetWidth(false));
	sbNet->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	sbNetBox = pair(sbNetIcon, sbNet, SB_TAIL);
	sbNetBox->hide();
	sbNetBox->setObjectName("sbNetBox");		// for the control port's tests
	sbNetBox->setContextMenuPolicy(Qt::CustomContextMenu);	// the Netplay menu
	connect(sbNetBox, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {netContextMenu(sbNetBox->mapToGlobal(at));});
	// Crisp Text: its room is always there, so nothing shifts as Aa comes and goes
	sbText = new QLabel;
	sbText->ensurePolished();
	sbText->setFixedWidth(sbText->fontMetrics().horizontalAdvance(" Aa "));
	sbText->setAlignment(Qt::AlignCenter);
	sb->put(sbText, SB_TAIL);
	// as wide as the longest they can say, or every change of clock or rate
	// would shift the lights to their left
	auto fixed = [sb](QLabel* lab, const char* longest) {
		lab->ensurePolished();
		lab->setMinimumWidth(lab->fontMetrics().horizontalAdvance(longest));
		lab->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		sb->put(lab, SB_TAIL);
	};
	fixed(sbClock, " 88.888 MHz ");
	fixed(sbFps, " 8888.8 fps ");
	sbFpsWidth = sbFps->minimumWidth();
	// their pictures come later, and sbSize() asks for the widths before that
	for (QLabel* icon : {sbCardIcon, sbDiskIcon[0], sbDiskIcon[1], sbDiskIcon[2], sbDiskIcon[3], sbJoyIcon, sbMouseIcon})
		icon->setMinimumWidth(SB_ICON);
	frame->setStatusBar(sb);
	updateStatus();
	cutTexts();
}

const MainWin::xTbItem* MainWin::tbFind(const QString& id) {
	foreach(const xTbItem& it, tbCatalog)
		if (it.id == id) return &it;
	return nullptr;
}

// the menus' own names, without what the menu bar adds to them
static QString tb_name(QAction* act) {
	QString name = act->text().section('\t', 0, 0);
	name.remove("...");
	return name;
}

// both bars hold the same actions, so a switch shows the same on either
void MainWin::tbBuild() {
	tbLetGo();		// the button held down goes with the old bar
	tbFill(toolBar);
	if (fsTool) tbFill(fsTool);
}

void MainWin::tbFill(QToolBar* bar) {
	bar->clear();
	foreach(const QString& id, tbList) {
		if (id == TB_SEPARATOR) {
			bar->addSeparator();
			continue;
		}
		if (id == TB_SPACE) {
			QWidget* space = new QWidget;
			space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
			bar->addWidget(space);
			continue;
		}
		const xTbItem* it = tbFind(id);
		if (!it) {
			// an id this build does not know is kept, so another build still finds it
			bar->addSeparator()->setVisible(false);
			continue;
		}
		bar->addAction(it->act);
		QToolButton* btn = qobject_cast<QToolButton*>(bar->widgetForAction(it->act));
		if (!btn) continue;
		btn->setFocusPolicy(Qt::NoFocus);
		if (it->list)
			btn->setMenu(it->list);
		if (it->kind != TB_PLAIN)
			btn->setPopupMode((it->kind == TB_LIST) ? QToolButton::InstantPopup : QToolButton::MenuButtonPopup);
		if (it->act->menu())
			btn->setToolTip(tb_name(it->act));
		// the time buttons are their keys: pressed and released, so they work as the
		// key's Toggle, Hold or Tap or hold says
		int held = (it->act == rewAct) ? XCUT_REWIND : (it->act == fastAct) ? XCUT_FAST
			: (it->act == ffAct) ? XCUT_FFWD : (it->act == slowAct) ? XCUT_SLOWMO : 0;
		if (held) {
			connect(btn, &QToolButton::pressed, this, [this, held]() {
				tbDown = true;
				tbHeld = held;
				xkey_press(held, true);
				syncActions();
			});
			connect(btn, &QToolButton::released, this, [this, held]() {
				tbDown = false;
				if (tbHeld == held) tbLetGo();
			});
		}
	}
	bar->setAcceptDrops(!conf.win.tbLocked);
	static_cast<xToolBar*>(bar)->watch();
	// what there is to fit is known now; the bar over the picture is as wide as the window
	if ((bar == fsTool) && fsToolBox->isVisible()) fsPlace();	// its box follows the new height
	else tbSize(bar, (bar == fsTool) ? frame->width() : drawRoomW);
}

// The user's size, or Auto: 24 while every button fits the width at 24, else 16. The
// width the bar wants at 24 is taken from the bar itself - its own hint counts the
// buttons under the arrow too - with the size put back in the same call, so nothing is
// drawn in between. One width always gives one size: nothing flips at the edge.
void MainWin::tbSize(QToolBar* bar, int width) {
	int px = conf.win.tbIcons;
	if (!px) {
		QSize was = bar->iconSize();
		if (was.width() != 24) bar->setIconSize(QSize(24, 24));
		int need = bar->QToolBar::sizeHint().width();	// xToolBar's own says 0
		if (was.width() != 24) bar->setIconSize(was);
		px = (need <= width) ? 24 : 16;
	}
	if (bar->iconSize().width() != px)
		bar->setIconSize(QSize(px, px));
}

// Auto, looked at again: the window follows a change of the bar's height. The width
// comes from the picture alone, so updateWindow decides the same size and stops there.
void MainWin::tbAuto() {
	int was = toolBar->iconSize().width();
	tbSize(toolBar, drawRoomW);
	if (fsToolBox && fsToolBox->isVisible()) fsPlace();
	if ((toolBar->iconSize().width() != was) && !conf.vid.fullScreen)
		updateWindow();
}

// What the machine has, in the status bar: its name, its drives, its card
void MainWin::sbFitted() {
	Computer* comp = conf.zx;
	const xMachine* mac = xm_find(conf.macId);
	sbMachine->setText(mac ? QString::fromLocal8Bit(mac->name.c_str()) : QString());
	for (int i = 0; i < 4; i++)
		sbDiskBox[i]->setVisible(comp->dif->flp[i]->fitted && (comp->dif->cfg != DIF_NONE));
	sbCardBox->setVisible(comp_has_sd(comp) || comp->div->model);
	const bool joy = (comp->joy->type == XJ_KEMPSTON) || (comp->joyb->type != XJ_NONE);
	sbJoyIcon->setVisible(joy);
	sbMouseIcon->setVisible(comp->mouse->enable);
	sbInputBox->setVisible(joy || comp->mouse->enable);
}

// netplay's figures, the ping alone where there is no room for the rest
int MainWin::sbNetWidth(bool brief) {
	return sbNet->fontMetrics().horizontalAdvance(brief ? ">999 ms " : ">999 ms, loss 100%, D8 ");
}

// One row while it holds the most this machine can say, else two; true if that changed.
// What is in the drives and netplay do not count: the window's height would change with them
bool MainWin::sbSize(int width) {
	xStatusBar* sb = static_cast<xStatusBar*>(statusBar);
	sbFitted();
	const int around = SB_PAD + SB_ICON + SB_NEAR + SB_PAD;		// a light, without its text
	const int bar = SB_NEAR + sbTapeBar->width();
	int lights = around + sbTape->fontMetrics().horizontalAdvance("999/999") + 1 + bar;
	int gaps = 0;
	for (QWidget* box : {sbCardBox, sbDiskBox[0], sbDiskBox[1], sbDiskBox[2], sbDiskBox[3], sbInputBox}) {
		if (box->isHidden()) continue;
		lights += box->sizeHint().width();
		gaps++;
	}
	// VSync's word by its setting, not by the lock, which comes and goes
	const int fps = std::max(sbFpsWidth, conf.vid.vsync ? sbFps->fontMetrics().horizontalAdvance(" 888.8 fps, VSync ") : 0);
	const int top = SB_EDGE + sbMachine->sizeHint().width() + sbText->minimumWidth() + sbClock->minimumWidth() + fps;
	// five gaps more: after the name, after the free room, and before Aa, the clock and the rate
	const int one = top + lights + (gaps + 5) * SB_GAP;
	const int net = around + sbNetWidth(false);
	const bool two = (one > width);
	const bool turned = sb->setRows(two ? 2 : 1);
	// two rows too narrow as well: the gaps go first, then the tape's progress
	int free = width - SB_EDGE - lights;
	sbBarRoom = !two || (free >= 0);
	if (!sbBarRoom) free += bar;
	sb->setLightGap(gaps ? qBound(0, free / gaps, SB_GAP) : 0);
	sbNetBrief = (two ? top : one + SB_GAP) + net > width;
	const int netWidth = sbNetWidth(sbNetBrief);
	if (sbNet->minimumWidth() != netWidth) {
		sbNet->setMinimumWidth(netWidth);
		sbNet->setText(sbNetBrief ? sbNetText.section(',', 0, 0) : sbNetText);
	}
	return turned;
}

// Looked at again: another machine, a drive more, another font. The window follows the height.
// Options sets fullscreen before the bar is hidden: updateWindow sees to it then
void MainWin::sbAuto() {
	if (!conf.vid.fullScreen && sbSize(winFit ? width() : drawRoomW)) updateWindow();
}

// the list as the user left it, and the bar rebuilt from it
void MainWin::tbApply() {
	int was = toolBar->iconSize().width();
	conf.win.tbItems = tbList.join(",").toStdString();
	tbBuild();
	saveConfig();
	if ((toolBar->iconSize().width() != was) && !conf.vid.fullScreen)
		updateWindow();		// a button more or less can change Auto's size
}

void MainWin::tbMove(int from, int to) {
	if ((from < 0) || (from >= tbList.size())) return;
	if (to > from) to--;
	if (to == from) return;
	tbList.move(from, std::min(to, (int)tbList.size() - 1));
	tbApply();
}

void MainWin::tbMenu(const QPoint& pos, int idx) {
	QMenu menu(this);
	if ((idx >= 0) && (idx < tbList.size())) {
		const xTbItem* it = tbFind(tbList[idx]);
		QString name = it ? tb_name(it->act) : QString((tbList[idx] == TB_SPACE) ? "space" : "separator");
		menu.addAction(QIcon(":/images/cancel.png"), QString("Remove \"%0\"").arg(name), this, [this, idx]() {
			tbList.removeAt(idx);
			tbApply();
		});
		menu.addAction("Add Separator Here", this, [this, idx]() {
			tbList.insert(idx, TB_SEPARATOR);
			tbApply();
		});
		// the rest of the bar goes to the right edge
		menu.addAction("Add Space Here", this, [this, idx]() {
			tbList.insert(idx, TB_SPACE);
			tbApply();
		});
		menu.addSeparator();
	}
	// everything there is, a tick on what the bar holds; a new one goes after the item clicked on
	QMenu* add = menu.addMenu(QIcon(":/images/add.png"), "Buttons");
	QMap<QString, QMenu*> groups;
	foreach(const xTbItem& it, tbCatalog) {
		QMenu* grp = groups.value(it.group);
		if (!grp) {
			grp = add->addMenu(it.group);
			groups[it.group] = grp;
		}
		QAction* act = grp->addAction(it.act->icon(), tb_name(it.act));
		act->setCheckable(true);
		act->setChecked(tbList.contains(it.id));
		QString id = it.id;
		connect(act, &QAction::triggered, this, [this, id, idx](bool on) {
			if (on) {
				tbList.insert(((idx >= 0) && (idx < tbList.size())) ? idx + 1 : tbList.size(), id);
			} else {
				tbList.removeAll(id);
			}
			tbApply();
		});
	}
	// Auto: as big as the window's width allows
	QMenu* size = menu.addMenu("Icon Size");
	QActionGroup* pick = new QActionGroup(size);
	foreach(int px, QList<int>() << 0 << 16 << 24) {
		QAction* act = size->addAction(px ? QString("%0 x %0").arg(px) : QString("Auto"), this, [this, px]() {
			conf.win.tbIcons = px;
			tbApply();		// and the window follows the bar's height
		});
		act->setCheckable(true);
		act->setChecked(conf.win.tbIcons == px);
		pick->addAction(act);
	}
	menu.addAction("Restore Default Buttons", this, [this]() {
		tbList = QString(tbDefault).split(',', X_SkipEmptyParts);
		tbApply();
	});
	menu.addSeparator();
	// as the taskbar's: a slip of the mouse moves no button
	QAction* lock = menu.addAction("Lock Toolbar", this, [this](bool on) {
		conf.win.tbLocked = on;
		tbBuild();
		saveConfig();
	});
	lock->setCheckable(true);
	lock->setChecked(conf.win.tbLocked);
	menu.addAction("Hide Toolbar", tbShowAct, &QAction::trigger);
	menu.exec(pos);
	setFocus();
}

// what the settings and the screen mode say is shown; updateWindow sizes the window after it
void MainWin::showBars() {
	bool full = barsOver();
	// hidden, not just covered: a widget off screen costs the frame nothing
	bool native = frame->menuBar()->isNativeMenuBar();
	if (!native)
		frame->menuBar()->setVisible(conf.win.menubar && !full);
	if (mbShowAct) {
		mbShowAct->setVisible(!native);
		mbShowAct->setChecked(conf.win.menubar);
	}
	blAct->setChecked(conf.win.borderless);
	topAct->setChecked(conf.win.onTop);
	bool tb = conf.win.toolbar && !full && !mbHidden();	// a hidden menu bar takes it along
	if (!tb) tbLetGo();		// hidden, its button lets go of the mode
	toolBar->setVisible(tb);
	statusBar->setVisible(conf.win.statusbar && !full);
	if (!full) fsHide();
	mbHintShow(false);
	tbShowAct->setChecked(conf.win.toolbar);
	sbShowAct->setChecked(conf.win.statusbar);
}

// the master volume, beside the mute button
QMenu* MainWin::volumeMenu() {
	QMenu* menu = new QMenu(this);
	xVolBox* box = new xVolBox(menu);
	QWidgetAction* wact = new QWidgetAction(menu);
	wact->setDefaultWidget(box);
	menu->addAction(wact);
	connect(menu, &QMenu::aboutToShow, box, &xVolBox::load);	// the wheel moves it too
	connect(menu, &QMenu::aboutToHide, this, []() {saveConfig();});
	addBoardActs(menu);
	return menu;
}

// The Sound page's Board filter, one pick for every machine: its actions, made once and
// listed under the volume and in the right-click menu's Sound. A pick there is heard at
// once: the running machine's own filter goes for it. The checked one picked again does nothing
void MainWin::makeBoardActs() {
	boardGrp = new QActionGroup(this);
	for (const xBoardPick& p : board_picks()) {
		QAction* act = new QAction(p.name, boardGrp);
		act->setToolTip(p.tip);
		act->setData(p.val);
		act->setCheckable(true);
		if (p.val == BOARD_MACHINE) boardMacAct = act;
	}
	connect(boardGrp, &QActionGroup::triggered, this, [this](QAction* act) {
		if (act->data().toInt() == conf.snd.vol.board) return;		// the one heard, checked already
		conf.snd.all.board = act->data().toInt();
		int own = xm_snd_drop_running(SND_GRP_BOARD);
		setMessage((own == SND_GLOBAL) ? QString(" board filter: %0 ").arg(act->text())
			: QString(" board filter: %0 instead of %1 ").arg(act->text(), board_type_name(own)));
		saveConfig();
	});
	// and the Sound page's Low cut and High cut, switches of their own
	QList<xCutPick> cuts = cut_picks();
	lowCutAct = new QAction(cuts[CUT_LOW].name, this);
	lowCutAct->setToolTip(cuts[CUT_LOW].tip);
	highCutAct = new QAction(cuts[CUT_HIGH].name, this);
	highCutAct->setToolTip(cuts[CUT_HIGH].tip);
	for (QAction* act : {lowCutAct, highCutAct}) {
		act->setCheckable(true);
		connect(act, &QAction::triggered, this, [this, act](bool on) {
			if (act == lowCutAct) conf.snd.vol.dc = on ? 1 : 0;
			else conf.snd.filter = on ? 1 : 0;
			setMessage(QString(" %0: %1 ").arg(act->text().toLower(), on ? "on" : "off"));
			saveConfig();
		});
	}
}

// a menu's heading: bold, greyed, not to be picked
static void menu_heading(QMenu* menu, const char* text) {
	QAction* act = menu->addAction(text);
	QFont font = act->font();
	font.setBold(true);
	act->setFont(font);
	act->setEnabled(false);
}

// ...in a menu's root, each set under a line and a heading, with what is in use checked as
// it opens
void MainWin::addBoardActs(QMenu* menu) {
	menu->setToolTipsVisible(true);
	menu->addSeparator();
	menu_heading(menu, "Board filter");
	QList<xBoardPick> picks = board_picks();
	QList<QAction*> acts = boardGrp->actions();
	for (int i = 0; (i < picks.size()) && (i < acts.size()); i++) {
		if (picks[i].sep) menu->addSeparator();
		menu->addAction(acts[i]);
	}
	menu->addSeparator();
	menu_heading(menu, "Output filters");
	menu->addAction(lowCutAct);
	menu->addAction(highCutAct);
	connect(menu, &QMenu::aboutToShow, menu, [this]() {
		// the check on what is heard: a machine's own filter where it has one
		for (QAction* act : boardGrp->actions())
			act->setChecked(act->data().toInt() == conf.snd.vol.board);
		boardMacAct->setText(board_machine_note());
		lowCutAct->setChecked(conf.snd.vol.dc);
		highCutAct->setChecked(conf.snd.filter);
	});
}

// Alt+wheel moved the volume: the slider comes up under the button for a moment,
// where the toolbar shows one, and the picture says it otherwise
void MainWin::volumeChanged() {
	QWidget* btn = toolBar->isVisible() ? toolBar->widgetForAction(muteAct) : nullptr;
	if (btn && btn->isVisible()) {
		volPop->load();
		volPop->adjustSize();
		volPop->move(btn->mapToGlobal(QPoint(0, btn->height())));
		volPop->show();
	} else {
		setMessage(QString(" volume %0% ").arg(conf.snd.vol.master), 3.0, OSDT_VOLUME);
	}
	volTimer.start();	// and the file is written once the wheel stops
}

// Slow Motion's and Fast Forward's icons show their speeds, 1/2 1/4 1/8 and x2 x4 x8 x16;
// time-slow and time-ffwd are the defaults', 1/4 and x4
void MainWin::speedIcons() {
	auto set = [](QAction* act, const char* name, int n, int& shown) {
		if (n == shown) return;
		shown = n;
		act->setIcon(QIcon((n == 4) ? QString(":/images/%0.png").arg(name) : QString(":/images/%0%1.png").arg(name).arg(n)));
	};
	set(slowAct, "time-slow", conf.emu.slowDiv, slowShown);
	set(ffAct, "time-ffwd", conf.emu.ffMul, ffShown);
}

// a time button held down lets go of its mode: released, or hidden or gone. tbDown
// stays: a hidden button still gets its release, and the click Qt makes of it must
// not switch the mode back on (the Machine menu clears it, should none come)
void MainWin::tbLetGo() {
	if (!tbHeld) return;
	int id = tbHeld;
	tbHeld = 0;
	xcut_release(id);
	syncActions();
}

// the buttons that are switches, read from what they switch
void MainWin::syncActions() {
	Computer* comp = conf.zx;
	pauseAct->setChecked(slidesShown() ? slidesHeld() : bool(conf.emu.pause & PR_PAUSE));
	fastAct->setChecked(conf.emu.fast);
	ffAct->setChecked(conf.emu.tmode == XTM_FFWD);
	slowAct->setChecked(conf.emu.tmode == XTM_SLOW);
	speedIcons();		// Options may have changed the speeds
	rewAct->setEnabled(conf.emu.rewind.on);
	diskAct->setEnabled(!dskMenu->isEmpty());
	// on a machine that takes no board the switch stays, off, and says why
	bool fits = hw_takes_divmmc(comp->hw);
	divAct->setEnabled(fits);
	divAct->setChecked(fits && comp->div->model);
	QString divTip = "No divMMC on this machine";
	if (fits) {
		divTip = comp->div->model ? "Hard Reset with divMMC off" : "Hard Reset with divMMC on";
		QString key = shortcut_key(XCUT_DIVMMC);
		if (!key.isEmpty()) divTip += QString(" (%0)").arg(key);
	}
	if (divAct->toolTip() != divTip) divAct->setToolTip(divTip);
	tapeAct->setChecked(comp->tape->on && !comp->tape->rec);	// moving, not waiting to be started
	tapeRecAct->setChecked(comp->tape->on && comp->tape->rec);
	mouseAct->setChecked(grabMice);
	recAct->setChecked(vrec_state() == VREC_RUN);
	rzxRecAct->setChecked(rzxr_on());
	wavAct->setChecked(conf.snd.wavout);
	muteAct->setChecked(conf.snd.mute);
	// the button is the volume too: what a click does, then where the volume stands
	QString tip = conf.snd.mute ? "Unmute" : "Mute";
	QString key = shortcut_key(XCUT_MUTE);
	if (!key.isEmpty()) tip += QString(" (%0)").arg(key);
	tip += QString(" - volume %0%").arg(conf.snd.vol.master);
	if (muteAct->toolTip() != tip) muteAct->setToolTip(tip);	// a change repaints the button
	fullAct->setChecked(conf.vid.fullScreen);
	ptrAct->setChecked(conf.win.ptrHide);
	ratioAct->setChecked(conf.vid.keepRatio);
	intAct->setChecked(conf.vid.intScale);
	intAct->setEnabled(conf.vid.keepRatio);		// a stretched picture has no scale to keep whole
	stxtMenu->actions().at(conf.vid.smallText)->setChecked(true);
	watchOsdAct->setChecked(conf.watchOsd);
	osdAct->setChecked(conf.osdShow);
	for (int i = 0; i < sizeActs.size(); i++)
		sizeActs[i]->setChecked(conf.vid.scale == i + 1);
}

// the deck at hand: what the tape player's buttons do, without the window
void MainWin::tapeMenu(const QPoint& pos) {
	Tape* tape = conf.zx->tape;
	syncActions();
	QMenu menu(this);
	menu.addAction(tapeAct);
	menu.addAction(tapeRecAct);
	menu.addAction(QIcon(":/images/tape-rewind.png"), "Rewind", this, [this]() {tapStateChanged(TW_REWIND, 0);});
	menu.addSeparator();
	menu.addAction(QIcon(":/images/fileopen.png"), "Open Tape...", this, [this]() {openMedia(QString(), FG_TAPE, -1, 0);});
	otherImages(&menu, FG_TAPE, -1);
	QAction* act = menu.addAction(QIcon(":/images/tape-eject.png"), "Eject", this, &MainWin::tapeEject);
	act->setEnabled(!tape->on);
	menu.addSeparator();
	menu.addAction(cutById.value(XCUT_TAPWIN));
	menu.exec(pos);
}

// Five times a second, for the status bar and the lights over the picture alike. Something
// going on blinks: a moving tape between its color and a brighter one every other look, never
// gray while it works. A drive reading or writing is lit green or red; the drive the controller
// has is yellow while its motor turns or its head steps, with a disk in or none.
void MainWin::lightLook() {
	Computer* comp = conf.zx;
	Tape* tape = comp->tape;
	lightPhase ^= 1;
	// the tape counts as playing when it moves, not when it waits to be started or the machine stands
	if (tape->on && !conf.emu.pause) {
		tapeLight = tape->rec ? (lightPhase ? SB_TAPE_WR_HI : SB_TAPE_WR) : (lightPhase ? SB_TAPE_RD_HI : SB_TAPE_RD);
	} else {
		tapeLight = (tape->blkCount > 0) ? SB_TAPE_IN : SB_TAPE_EMPTY;
	}
	for (int i = 0; i < 4; i++) {
		Floppy* flp = comp->dif->flp[i];
		int seen = flpSeen[i];
		flpSeen[i] = 0;
		diskTrk[i] = flp->trk;
		if (comp->dif->out) {
			diskLight[i] = SB_DISK_OUT;
		} else if (flp->insert && (seen & 2)) {
			diskLight[i] = SB_DISK_WR;	// a write reads the sector headers on the way, so it wins over a read
		} else if (flp->insert && (seen & 1)) {
			diskLight[i] = SB_DISK_RD;
		} else if (seen & 12) {
			diskLight[i] = SB_DISK_RUN;
		} else {
			diskLight[i] = flp->insert ? SB_DISK_IN : SB_DISK_EMPTY;
		}
	}
	// over the picture one drive: lit, fitted, the selected one if two are - by the look, not
	// by each frame, as a program may select a drive that is not there for a moment
	diskOsd = -1;
	for (int i = 0; i < 4; i++) {
		Floppy* flp = comp->dif->flp[i];
		if (!flp->fitted || !sb_disk_lit(diskLight[i])) continue;
		if ((diskOsd < 0) || (flp == comp->dif->fdc->flp)) diskOsd = i;
	}
	// the SD light: the divMMC's cards, or the slot's on a machine with one; lit for a look
	// after a block went either way
	int card = 0;
	bool any = false;
	bool slot = comp_has_sd(comp);
	SDCard* cards[3] = {comp->div->card[0], comp->div->card[1], comp->sdc};
	for (int i = 0; i < 3; i++) {
		SDCard* sdc = cards[i];
		bool shown = slot ? (i == 2) : (i < 2);		// the others' looks are kept up all the same
		if (shown) {
			if (sdc->reads != cardLook[i][0]) card |= 1;
			if (sdc->writes != cardLook[i][1]) card |= 2;
			if (sdc->image && !sdc_unread(sdc)) any = true;		// one not read yet is no card to the machine
		}
		cardLook[i][0] = sdc->reads;
		cardLook[i][1] = sdc->writes;
	}
	cardLight = (card & 2) ? SB_CARD_WR : (card & 1) ? SB_CARD_RD : any ? SB_CARD_IN : SB_CARD_EMPTY;
}

// Each frame shown: the head's cylinder, so the number follows a seek (the light's color stays
// the look's); the status bar's icon only when its number moved
void MainWin::diskTrkFrame() {
	Computer* comp = conf.zx;
	for (int i = 0; i < 4; i++) {
		int trk = comp->dif->flp[i]->trk;
		if (trk == diskTrk[i]) continue;
		diskTrk[i] = trk;
		if (statusBar->isVisible()) diskIconShow(i);
	}
}

// a drive's light carries its head's cylinder: lit, or gray with a disk in where the head stopped
const QPixmap& MainWin::diskLightPix(int drv) {
	int st = diskLight[drv];
	bool num = sb_disk_lit(st) || (st == SB_DISK_IN);
	int key = (st << 8) | (num ? diskTrk[drv] : 0);
	if (key != diskPixKey[drv]) {
		diskPix[drv] = num ? sb_number(sbPix[st], diskTrk[drv]) : sbPix[st];
		diskPixKey[drv] = key;
	}
	return diskPix[drv];
}

// the status bar's light of a drive, set again only when it changed
void MainWin::diskIconShow(int drv) {
	const QPixmap& pix = diskLightPix(drv);
	if (diskPixKey[drv] == sbDiskShown[drv]) return;
	sbDiskIcon[drv]->setPixmap(pix);
	sbDiskShown[drv] = diskPixKey[drv];
}

// a few times a second: QLabel leaves the text alone when it has not changed
void MainWin::updateStatus() {
	if (!statusBar->isVisible()) return;
	Computer* comp = conf.zx;
	sbAuto();
	QString nameTip = "Choose model";
	if (static_cast<xNameLabel*>(sbMachine)->cut()) nameTip = plainTip(sbMachine->text() + "\n" + nameTip);
	if (sbMachine->toolTip() != nameTip) sbMachine->setToolTip(nameTip);
	sbClock->setText(QString(" %0 MHz ").arg(xspeed_clock(), 0, 'g', 4));
	// VSync said while it holds the machine to the display's rate
	sbFps->setText(conf.emu.pause ? QString(" paused ") : QString(" %0 fps%1 ").arg(conf.vid.curfps, 0, 'f', 1)
		.arg(pacing_locked() ? ", VSync" : ""));
	const int fpsWidth = std::max(sbFpsWidth, sbFps->sizeHint().width());	// never cut: the name gives way
	if (sbFps->minimumWidth() != fpsWidth) sbFps->setMinimumWidth(fpsWidth);
	// gray while the last picture had no text redrawn
	const bool textOn = conf.vid.smallText != STXT_OFF;
	sbText->setText(textOn ? QString("Aa") : QString());
	sbText->setEnabled(stxtRows > 0);
	QString textTip;
	if (textOn && (stxtRows > 0)) textTip = QString("Crisp Text: %0 rows redrawn").arg(stxtRows);
	else if (textOn) textTip = "Crisp Text: no text found";
	if (sbText->toolTip() != textTip) sbText->setToolTip(textTip);
	// the light stays with no tape in: a click on it is the way to one
	Tape* tape = comp->tape;
	if (tapeLight != sbTapeShown) {
		sbTapeIcon->setPixmap(sbPix[tapeLight]);
		sbTapeShown = tapeLight;
	}
	bool got = (tape->blkCount > 0);
	// a tape played out stands past its last block (tapNextBlock)
	bool inBlock = got && !tape->rec && (tape->block < tape->blkCount);
	sbTape->setVisible(got);
	sbTapeBar->setVisible(got && sbBarRoom);
	if (got)
		sbTape->setText(QString("%0/%1").arg(qMin(tape->block + 1, tape->blkCount)).arg(tape->blkCount));
	if (inBlock) {
		sbTapeBar->setMaximum(qMax(1, tape->blkData[tape->block].sigCount));
		sbTapeBar->setValue(tape->pos);
	} else {
		sbTapeBar->setValue(0);		// past the last block, or recording
	}
	QString tip = got ? plainTip(media_shown(QString::fromLocal8Bit(tape->path))) : QString("empty");
	if (sbTapeBox->toolTip() != tip) sbTapeBox->setToolTip(tip);	// a change is an event
	// the drives the machine is set to have; out under the divMMC, dim and struck through
	bool out = comp->dif->out;
	for (int i = 0; i < 4; i++) {
		Floppy* flp = comp->dif->flp[i];
		sbDisk[i]->setEnabled(!out);
		diskIconShow(i);
		QString tip = out ? QString("Unavailable while divMMC is enabled")
			: flp->insert ? plainTip(media_shown(QString::fromLocal8Bit(flp->path))) : QString("empty");
		if (sbDiskBox[i]->toolTip() != tip) sbDiskBox[i]->setToolTip(tip);
	}
	bool slot = comp_has_sd(comp);
	if (slot || comp->div->model) {
		if (cardLight != sbCardShown) {
			sbCardIcon->setPixmap(sbPix[cardLight]);
			sbCardShown = cardLight;
		}
		QString tip;
		if (slot) {
			SDCard* sdc = comp->sdc;
			tip = "SD card\n" + (sdc->image ? QDir::toNativeSeparators(QString::fromLocal8Bit(sdc->image)) : QString("(no card)"));
			if (sdc->image && xm_next_own_in()) tip += "\nthe Next card (System/Next)";
			QString prog = xm_next_launch_what();
			if (!prog.isEmpty()) {
				QString user = QString::fromLocal8Bit(xm_next_card_kept().c_str());
				tip = QString("SD card\nCard for %0: %1").arg(prog, (sdc->vfat && !sdc->vfat->home)
					? QString("System/Next (writes stay in memory)") : QString("System/Next and the program's folder"));
				if (!user.isEmpty()) tip += QString("\nEject puts your %0 back in").arg(QFileInfo(user).fileName());
			}
			if (sdc->image && sdc_protected(sdc)) tip += "\nwrite protected";
		} else {
			QStringList cards;
			for (int i = 0; i < 2; i++) {
				const char* img = comp->div->card[i]->image;
				cards << QString("Card %0: %1").arg(i + 1).arg(img ? QFileInfo(QString::fromLocal8Bit(img)).fileName() : QString("(no card)"));
			}
			tip = "divMMC\n" + cards.join("\n");
		}
		tip = plainTip(tip);
		if (sbCardBox->toolTip() != tip) sbCardBox->setToolTip(tip);
	}
	// lit if the machine read it since the last look
	auto light = [this](QLabel* icon, bool& seen, int& shown, int idle) {
		int st = seen ? idle + 1 : idle;
		seen = false;
		if (st != shown) {
			icon->setPixmap(sbPix[st]);
			shown = st;
		}
		return st != idle;
	};
	// the tip says the same, and what drives it, a line each (nobr: Qt wraps a rich
	// tip); one on screen is put up anew, as setToolTip leaves it as it was
	auto tell = [](QLabel* icon, const QString& name, bool read, const QStringList& more) {
		QString tip = QString("<nobr>%0: <b>%1</b></nobr>").arg(name, read ? "active" : "idle");
		foreach(const QString& line, more)
			tip += "<br><nobr>" + line.toHtmlEscaped() + "</nobr>";
		if (icon->toolTip() == tip) return;
		icon->setToolTip(tip);
		if (QToolTip::isVisible() && icon->underMouse())
			QToolTip::showText(QCursor::pos(), tip, icon);
	};
	const bool joy1 = (comp->joy->type == XJ_KEMPSTON);
	const bool joy2 = (comp->joyb->type != XJ_NONE);
	const bool fuller = (comp->joyb->type == XJ_FULLER);
	bool mouse = comp->mouse->enable;
	bool joyRead = light(sbJoyIcon, joySeen, sbJoyShown, SB_JOY_IDLE);
	bool mouseRead = light(sbMouseIcon, mouseSeen, sbMouseShown, SB_MOUSE_IDLE);
	if (joy1 || joy2) {
		QStringList players;
		xGamepad* pads[2] = {conf.gpctrl->gpada, conf.gpctrl->gpadb};
		for (int i = 0; i < 2; i++) {
			xGamepad* gp = pads[i];
			const bool second = joy2 && gp->drives(comp->joyb->type);
			if (!second && !(joy1 && gp->drives(XJ_KEMPSTON))) continue;
			players << QString("Player %0: %1").arg(i + 1)
				.arg(gp->isKeyboard() ? QString(pad_kbd_name(gp->keyboard())) : gp->padId().title());
			if (joy1 && second) players.last() += fuller ? ", Fuller" : ", port 55";
		}
		const char* name = (joy1 && joy2) ? (fuller ? "Kempston and Fuller joysticks" : "Kempston joysticks")
			: fuller ? "Fuller joystick" : "Kempston joystick";
		tell(sbJoyIcon, name, joyRead, players);
	}
	if (mouse) {
		QStringList grab;
		// a grabbed pointer never gets here: it is free over the bar only while paused
		if (grabMice) grab << (mouseHeld() ? "Grabbed" : "Grabbed, freed on pause");
		tell(sbMouseIcon, "Kempston mouse", mouseRead, grab);
	}
}
