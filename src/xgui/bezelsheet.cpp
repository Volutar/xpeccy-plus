#include "bezelsheet.h"
#include "bezelskin.h"

#include "xgui.h"
#include "xcore/xcore.h"
#include "xcore/vscalers.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>

namespace {

const xSliderRow rows[xBezelSheet::Count] = {
	{"bezelDepth", "Depth", "How deep the screen sits behind the cabinet's face", BEZEL_DEPTH_MIN, BEZEL_DEPTH_MAX, 5, 10, BEZEL_DEPTH_DEF},
	{"bezelRing", "Black rim", "How wide the black rim round the picture is", 0, BEZEL_RING_MAX, 1, 5, BEZEL_RING_DEF},
	{"bezelGlass", "Glass corners", "How round the glass's corners are", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_GLASS_DEF},
	{"bezelSlope", "Slope corners", "How round the slope's outer edge is", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_SLOPE_DEF},
	{"bezelCorner", "Cabinet corners", "How round the cabinet's corners are", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_CORNER_DEF},
	{"bezelReflect", "Reflection", "How much the cabinet reflects the picture's light", 0, 100, 5, 10, BEZEL_REFLECT_DEF},
	{"bezelZoomX", "Zoom horizontal", "Zooms in on the picture's middle:\nthe cabinet's sides go past the window", 0, 100, 5, 10, 0},
	{"bezelZoomY", "Zoom vertical", "Zooms in on the picture's middle:\nits top and bottom go past the window", 0, 100, 5, 10, 0},
};

} // anonymous namespace

int* xBezelSheet::value(int i) {
	int* vals[Count] = {&conf.vid.bezelDepth, &conf.vid.bezelRing, &conf.vid.bezelGlass, &conf.vid.bezelSlope, &conf.vid.bezelCorner,
		&conf.vid.bezelReflect, &conf.vid.bezelZoomX, &conf.vid.bezelZoomY};
	return vals[i];
}

xBezelSheet::xBezelSheet(QWidget* parent) : QWidget(parent) {
	QGridLayout* lay = new QGridLayout(this);
	for (int i = 0; i < Count; i++) {
		sld[i] = slider_row(lay, i, rows[i]);
		connect(sld[i], &QSlider::valueChanged, this, [this, i](int val) {
			*value(i) = val;
			// the cabinet's own (Zoom is how it is looked at: one for all)
			if (i < ZoomX) bezel_keep(QString::fromStdString(conf.vid.bezel), i, val);
			emit s_change();
		});
	}
	inside = new QCheckBox(tr("Fill inside"));
	inside->setObjectName("bezelInside");
	inside->setToolTip(tr("The cabinet as wide as the window,\nthe side fill inside its glass"));
	lay->addWidget(inside, Count, 1);
	connect(inside, &QCheckBox::toggled, this, [this](bool on) {
		conf.vid.bezelInside = on ? 1 : 0;
		sld[Corner]->setEnabled(!on);		// as wide as the window: no corners of its own to round
		backdrop->setEnabled(!on);
		emit s_change();
	});
	dark = new QCheckBox(tr("Dark room"));
	dark->setObjectName("bezelDark");
	dark->setToolTip(tr("The cabinet in a dim room:\nits lamps glow, the picture stays"));
	lay->addWidget(dark, Count + 1, 1);
	connect(dark, &QCheckBox::toggled, this, [this](bool on) {
		conf.vid.bezelDark = on ? 1 : 0;
		emit s_change();
	});
	backdrop = new QCheckBox(tr("Backdrop"));
	backdrop->setObjectName("bezelBackdrop");
	backdrop->setToolTip(tr("Behind the cabinet: carbon fiber,\nor bezels/backdrop.png of the config"));
	lay->addWidget(backdrop, Count + 2, 1);
	connect(backdrop, &QCheckBox::toggled, this, [this](bool on) {
		conf.vid.bezelBackdrop = on ? 1 : 0;
		bezel_keep(QString::fromStdString(conf.vid.bezel), BEZEL_BACKDROP, conf.vid.bezelBackdrop);
		emit s_change();
	});
	QPushButton* def = slider_defaults(lay, Count + 3, "bezelDefaults", rows, sld, Count);
	// the cabinet's own values, not the rows' defaults: set at once, the window redrawn once
	QObject::disconnect(def, &QPushButton::released, nullptr, nullptr);
	connect(def, &QPushButton::released, this, [this]() {
		const QString name = QString::fromStdString(conf.vid.bezel);
		for (int i = 0; i < Count; i++) *value(i) = (i >= ZoomX) ? rows[i].def : bezel_own(name, i);
		conf.vid.bezelBackdrop = bezel_own(name, BEZEL_BACKDROP);
		bezel_reset(name);
		conf.vid.bezelInside = 0;
		conf.vid.bezelDark = 0;
		load();
		emit s_change();
	});
	load();
}

void xBezelSheet::load() {
	for (int i = 0; i < Count; i++) {
		sld[i]->blockSignals(true);
		sld[i]->setValue(*value(i));
		sld[i]->blockSignals(false);
	}
	inside->blockSignals(true);
	inside->setChecked(conf.vid.bezelInside);
	inside->blockSignals(false);
	dark->blockSignals(true);
	dark->setChecked(conf.vid.bezelDark);
	dark->blockSignals(false);
	backdrop->blockSignals(true);
	backdrop->setChecked(conf.vid.bezelBackdrop > 0);
	backdrop->blockSignals(false);
	// (a cabinet as wide as the window has nothing behind it)
	backdrop->setEnabled(!conf.vid.bezelInside);
	sld[Corner]->setEnabled(!conf.vid.bezelInside);
}
