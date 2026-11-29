#include "bezelsheet.h"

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
	{"bezelOpen", "Glass corners", "How round the slope's corners are at the glass", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_OPEN_DEF},
	{"bezelSlope", "Slope corners", "How round the slope's outer corners are", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_SLOPE_DEF},
	{"bezelCorner", "Cabinet corners", "How round the cabinet's outer corners are", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_CORNER_DEF},
	{"bezelReflect", "Reflection", "How strongly the cabinet reflects light from the picture", 0, 100, 5, 10, BEZEL_REFLECT_DEF},
	{"bezelZoom", "Zoom", "Zooms in on the screen; the cabinet extends past the window's edges", 0, 100, 5, 10, 0},
};

} // anonymous namespace

int* xBezelSheet::value(int i) {
	int* vals[Count] = {&conf.vid.bezelDepth, &conf.vid.bezelOpen, &conf.vid.bezelSlope, &conf.vid.bezelCorner,
		&conf.vid.bezelReflect, &conf.vid.bezelZoom};
	return vals[i];
}

xBezelSheet::xBezelSheet(QWidget* parent) : QWidget(parent) {
	QGridLayout* lay = new QGridLayout(this);
	for (int i = 0; i < Count; i++) {
		sld[i] = slider_row(lay, i, rows[i]);
		connect(sld[i], &QSlider::valueChanged, this, [this, i](int val) {
			*value(i) = val;
			emit s_change();
		});
	}
	inside = new QCheckBox(tr("Fill inside"));
	inside->setObjectName("bezelInside");
	inside->setToolTip(tr("Makes the cabinet as wide as the window,\nwith the side fill shown inside the glass"));
	lay->addWidget(inside, Count, 1);
	connect(inside, &QCheckBox::toggled, this, [this](bool on) {
		conf.vid.bezelInside = on ? 1 : 0;
		sld[3]->setEnabled(!on);		// as wide as the window: no corners of its own to round
		emit s_change();
	});
	QPushButton* def = slider_defaults(lay, Count + 1, "bezelDefaults", rows, sld, Count);
	connect(def, &QPushButton::released, this, [this]() {
		inside->setChecked(false);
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
	sld[3]->setEnabled(!conf.vid.bezelInside);
}
