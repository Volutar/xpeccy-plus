#include "bezelsheet.h"
#include "bezelskin.h"
#include "overlayplacer.h"

#include "xgui.h"
#include "xcore/xcore.h"
#include "xcore/vscalers.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <functional>

namespace {

const xSliderRow rows[xBezelSheet::Count] = {
	{"bezelDepth", "Depth", "How deep the screen sits behind the cabinet's face", BEZEL_DEPTH_MIN, BEZEL_DEPTH_MAX, 5, 10, BEZEL_DEPTH_DEF},
	{"bezelRing", "Black rim", "How wide the black rim round the picture is", 0, BEZEL_RING_MAX, 1, 5, BEZEL_RING_DEF},
	{"bezelGlass", "Glass corners", "How round the glass corners are", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_GLASS_DEF},
	{"bezelSlope", "Slope corners", "How round the slope's outer edge is", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_SLOPE_DEF},
	{"bezelCorner", "Cabinet corners", "How round the cabinet's corners are", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_CORNER_DEF},
	{"bezelReflect", "Reflection", "How much the cabinet reflects the picture's light", 0, 100, 5, 10, BEZEL_REFLECT_DEF},
	{"bezelBlur", "Blur", "How fast the reflection blurs away from the glass", 0, 100, 5, 10, BEZEL_BLUR_DEF},
	{"bezelZoomX", "Zoom horizontal", "Zooms in on the middle of the picture.\nThe sides of the cabinet go off-screen", 0, 100, 5, 10, 0},
	{"bezelZoomY", "Zoom vertical", "Zooms in on the middle of the picture.\nThe top and bottom go off-screen", 0, 100, 5, 10, 0},
};

// a list that tells a change by a key, the list closed, from a pick in the open list
class KeyedCombo : public QComboBox {
public:
	bool keyed = false;
protected:
	void keyPressEvent(QKeyEvent* e) override {
		keyed = true;
		QComboBox::keyPressEvent(e);
		keyed = false;
	}
};

// (the skin's values are the sliders before Zoom, then the backdrop and its light)
static_assert(BEZEL_BACKDROP == xBezelSheet::ZoomX, "a skin's values end where Zoom starts");
static_assert(BEZEL_BACK_COUNT == 6, "the Backdrop list has an item for each");

} // anonymous namespace

int* xBezelSheet::value(int i) {
	int* vals[Count] = {&conf.vid.bezelDepth, &conf.vid.bezelRing, &conf.vid.bezelGlass, &conf.vid.bezelSlope, &conf.vid.bezelCorner,
		&conf.vid.bezelReflect, &conf.vid.bezelBlur, &conf.vid.bezelZoomX, &conf.vid.bezelZoomY};
	return vals[i];
}

xBezelSheet::xBezelSheet(QWidget* parent) : QWidget(parent) {
	QGridLayout* lay = new QGridLayout(this);
	grid = lay;
	for (int i = 0; i < Count; i++) {
		sld[i] = slider_row(lay, i, rows[i]);
		connect(sld[i], &QSlider::valueChanged, this, [this, i](int val) {
			*value(i) = val;
			// the cabinet's own (Zoom is how it is looked at: one for all)
			if (i < ZoomX) bezel_keep(QString::fromStdString(conf.vid.bezel), i, val);
			emit s_change();
		});
	}
	// a tick in a row of its own: set() takes it, then the change is told
	auto tick = [this, lay](const QString& text, const char* id, const QString& tip, int row, std::function<void(int)> set) {
		QCheckBox* box = new QCheckBox(text);
		box->setObjectName(id);
		box->setToolTip(tip);
		lay->addWidget(box, row, 1);
		connect(box, &QCheckBox::toggled, this, [this, set](bool on) {
			set(on ? 1 : 0);
			emit s_change();
		});
		return box;
	};
	inside = tick(tr("Full width"), "bezelInside", tr("Widens the cabinet to the window,\nwith the side fill inside the glass"), Count,
		[this](int on) { conf.vid.bezelInside = on; byInside(); });
	dark = tick(tr("Dark room"), "bezelDark", tr("Dims the room. The lamps glow,\nthe picture stays as it is"), Count + 1,
		[](int on) { conf.vid.bezelDark = on; });
	// what is behind it, an item's data its BEZEL_BACK_*
	QLabel* lab = new QLabel(tr("Backdrop"));
	lab->setToolTip(tr("What is behind the cabinet"));
	KeyedCombo* keyedBack = new KeyedCombo;
	backdrop = keyedBack;
	backdrop->setObjectName("bezelBackdrop");
	backdrop->setToolTip(lab->toolTip());
	backdrop->addItem(tr("Side fill"), BEZEL_BACK_NONE);
	backdrop->addItem(tr("Carbon fiber"), BEZEL_BACK_CARBON);
	backdrop->addItem(tr("Hexagons"), BEZEL_BACK_HEX);
	backdrop->addItem(tr("Hexagons with running light"), BEZEL_BACK_HEX_LIT);
	backdrop->addItem(tr("Hexagons with rainbow lights"), BEZEL_BACK_HEX_RAINBOW);
	backdrop->addItem(tr("Your picture..."), BEZEL_BACK_PICTURE);
	new xWheelGuard(backdrop);
	lay->addWidget(lab, Count + 2, 0);
	light = new QToolButton;
	light->setObjectName("bezelLight");
	light->setToolTip(tr("Light color"));
	QHBoxLayout* brow = new QHBoxLayout;
	brow->addWidget(backdrop, 1);
	brow->addWidget(light);
	lay->addLayout(brow, Count + 2, 1);
	connect(light, &QToolButton::released, this, &xBezelSheet::pickLight);
	label_for(lab, backdrop);
	// (Your picture asks for one each time it is picked from the list; arrowed to, it is what is there)
	connect(backdrop, QOverload<int>::of(&QComboBox::activated), this, [this, keyedBack](int idx) {
		const int back = backdrop->itemData(idx).toInt();
		if ((back == BEZEL_BACK_PICTURE) && !keyedBack->keyed && !pickPicture()) {
			load();
			return;
		}
		conf.vid.bezelBackdrop = back;
		bezel_keep(QString::fromStdString(conf.vid.bezel), BEZEL_BACKDROP, back);
		byBackdrop();
		emit s_change();
	});
	// an overlay's: its screen placed again, or it removed (with its picture); Defaults
	// joins their row while it shows
	overlayRow = new QWidget;
	QHBoxLayout* orow = new QHBoxLayout(overlayRow);
	orow->setContentsMargins(0, 0, 0, 0);
	QPushButton* place = new QPushButton(tr("Place Screen..."));
	place->setObjectName("bezelPlace");
	place->setAutoDefault(false);
	place->setToolTip(tr("Set where the screen sits in the overlay"));
	QPushButton* drop = new QPushButton(tr("Remove"));
	drop->setObjectName("bezelRemove");
	drop->setAutoDefault(false);
	drop->setToolTip(tr("Removes the overlay and its picture"));
	orow->addWidget(place);
	orow->addWidget(drop);
	orow->addStretch(1);
	lay->addWidget(overlayRow, Count + 3, 0, 1, 2);
	connect(place, &QPushButton::clicked, this, [this]() {
		const QString name = QString::fromStdString(conf.vid.bezel);
		if (!bezel_is_overlay(name)) return;
		overlay_place(dialogHost(), name, [this]() {emit s_change();});
		emit s_skins();
	});
	connect(drop, &QPushButton::clicked, this, [this]() {
		const QString name = QString::fromStdString(conf.vid.bezel);
		if (!bezel_is_overlay(name)) return;
		QWidget* host = dialogHost();
		if (plainBox(QMessageBox::Question, host, tr("Remove Overlay"), tr("Remove the overlay \"%1\" and its picture?").arg(bezel_title(name)),
				QMessageBox::Yes | QMessageBox::No)
			!= QMessageBox::Yes) return;
		bezel_overlay_remove(name);
		bezel_pick(QString());
		load();
		emit s_skins();
		emit s_change();
	});
	// the cabinet's own values, not the rows' defaults: set at once, the window redrawn once
	QPushButton* def = slider_defaults(lay, Count + 3, "bezelDefaults", rows, sld, 0);
	defaults = def;
	connect(def, &QPushButton::released, this, [this]() {
		const QString name = QString::fromStdString(conf.vid.bezel);
		bezel_reset(name);
		bezel_pick(name);
		conf.vid.bezelZoomX = 0;
		conf.vid.bezelZoomY = 0;
		conf.vid.bezelInside = 0;
		conf.vid.bezelDark = 0;
		load();
		emit s_change();
	});
	load();
}

// what a dialog of the sheet's stands over: its window
// (from the Options pop-up: it goes first, or it would hold the dialog's clicks)
QWidget* xBezelSheet::dialogHost() {
	QWidget* host = window();
	if (host->windowType() == Qt::Popup) {
		host->hide();
		if (host->parentWidget()) host = host->parentWidget()->window();
	}
	return host;
}

// Your picture: one asked for and copied into the config; false: none taken, and none there before
bool xBezelSheet::pickPicture() {
	QWidget* host = dialogHost();
	xBezelSkin sk;
	const QString was = sk.backdropFile();
	const QString file = QFileDialog::getOpenFileName(host, tr("Backdrop picture"), was.isEmpty() ? QString() : QFileInfo(was).path(),
		tr("Pictures (*.png *.jpg *.jpeg)"), nullptr, QFileDialog::DontUseNativeDialog);
	const int got = file.isEmpty() ? -1 : bezel_backdrop_take(file);
	if (got == BEZEL_PIC_OK) return true;
	if (got > 0) {
		QMessageBox::warning(host, tr("Backdrop picture"),
			(got == BEZEL_PIC_KIND) ? tr("This is not a PNG or JPEG picture, or it is damaged")
			: (got == BEZEL_PIC_BIG) ? tr("The picture is larger than 64 megapixels")
			: tr("Could not copy the picture to the config folder"));
	}
	// (none taken: one that is there stays on)
	return !was.isEmpty() || (conf.vid.bezelBackdrop == BEZEL_BACK_PICTURE);
}

void xBezelSheet::pickLight() {
	const QColor col = QColorDialog::getColor(QColor::fromRgb(QRgb(conf.vid.bezelLight)), dialogHost(), tr("Light color"),
		QColorDialog::DontUseNativeDialog);
	if (!col.isValid()) return;
	conf.vid.bezelLight = int(col.rgb() & 0xffffff);
	bezel_keep(QString::fromStdString(conf.vid.bezel), BEZEL_LIGHT, conf.vid.bezelLight);
	byBackdrop();
	emit s_change();
}

// the hexagons' light has a color to set, but for the rainbow
void xBezelSheet::byBackdrop() {
	const int back = conf.vid.bezelBackdrop;
	light->setIcon(color_icon(QColor::fromRgb(QRgb(conf.vid.bezelLight))));
	light->setEnabled(backdrop->isEnabled() && ((back == BEZEL_BACK_HEX) || (back == BEZEL_BACK_HEX_LIT)));
}

// a cabinet as wide as the window has no corners of its own, nothing behind it
void xBezelSheet::byInside() {
	const bool over = bezel_is_overlay(QString::fromStdString(conf.vid.bezel));
	sld[Corner]->setEnabled(!conf.vid.bezelInside);
	backdrop->setEnabled(over || !conf.vid.bezelInside);
	byBackdrop();
}

// An overlay has none of a cabinet's own: no depth, rim, corners or reflection, and it is not
// made as wide as the window. Their rows hidden, its own buttons shown
void xBezelSheet::byKind() {
	const bool over = bezel_is_overlay(QString::fromStdString(conf.vid.bezel));
	for (int i = Depth; i <= Blur; i++) {
		for (int c = 0; c < 2; c++) {
			if (QLayoutItem* it = grid->itemAtPosition(i, c)) {
				if (it->widget()) it->widget()->setVisible(!over);
			}
		}
	}
	inside->setVisible(!over);
	overlayRow->setVisible(over);
	QBoxLayout* orow = static_cast<QBoxLayout*>(overlayRow->layout());
	const bool joined = (orow->indexOf(defaults) >= 0);
	if (over && !joined) {
		grid->removeWidget(defaults);
		orow->addWidget(defaults);
	} else if (!over && joined) {
		orow->removeWidget(defaults);
		grid->addWidget(defaults, Count + 3, 1, Qt::AlignRight);
	}
	defaults->show();
}

void xBezelSheet::load() {
	for (int i = 0; i < Count; i++) {
		const QSignalBlocker hold(sld[i]);
		sld[i]->setValue(*value(i));
	}
	{
		const QSignalBlocker a(inside);
		const QSignalBlocker b(dark);
		const QSignalBlocker c(backdrop);
		inside->setChecked(conf.vid.bezelInside);
		dark->setChecked(conf.vid.bezelDark);
		backdrop->setCurrentIndex(qMax(0, backdrop->findData(conf.vid.bezelBackdrop)));
	}
	byKind();
	byInside();
}
