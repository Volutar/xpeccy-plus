#include "bezelsheet.h"

#include "xgui.h"
#include "xcore/xcore.h"
#include "xcore/vscalers.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>

namespace {

const struct {const char* id; const char* name; const char* tip; int min; int max; int step; int tick; int def;} rows[xBezelSheet::Count] = {
	{"bezelDepth", "Depth", "How deep the screen sits behind the cabinet's face", BEZEL_DEPTH_MIN, BEZEL_DEPTH_MAX, 5, 10, BEZEL_DEPTH_DEF},
	{"bezelOpen", "Glass corners", "How round the slope is by the glass", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_OPEN_DEF},
	{"bezelSlope", "Slope corners", "How round the slope's outer edge is", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_SLOPE_DEF},
	{"bezelCorner", "Cabinet corners", "How round the cabinet's own corners are", 0, BEZEL_CORNER_MAX, 2, 10, BEZEL_CORNER_DEF},
	{"bezelReflect", "Reflection", "How much of the picture's light the cabinet shows", 0, 100, 5, 10, BEZEL_REFLECT_DEF},
	{"bezelZoom", "Zoom", "Closer to the screen: the cabinet runs past the window", 0, 100, 5, 10, 0},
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
		QLabel* lab = new QLabel(tr(rows[i].name));
		lab->setToolTip(tr(rows[i].tip));
		xSlider* s = new xSlider;
		s->setObjectName(rows[i].id);
		s->setOrientation(Qt::Horizontal);
		s->setRange(rows[i].min, rows[i].max);
		s->setSingleStep(rows[i].step);
		s->setPageStep(rows[i].tick);
		s->setTickPosition(QSlider::TicksBelow);
		s->setTickInterval(rows[i].tick);
		s->setMinimumWidth(200);
		s->setToolTip(lab->toolTip());
		lay->addWidget(lab, i, 0);
		lay->addWidget(s, i, 1);
		label_for(lab, s);
		sld[i] = s;
		connect(s, &QSlider::valueChanged, this, [this, i](int val) {
			*value(i) = val;
			emit s_change();
		});
	}
	inside = new QCheckBox(tr("Fill inside"));
	inside->setObjectName("bezelInside");
	inside->setToolTip(tr("The cabinet as wide as the window,\nthe side fill inside its glass"));
	lay->addWidget(inside, Count, 1);
	connect(inside, &QCheckBox::toggled, this, [this](bool on) {
		conf.vid.bezelInside = on ? 1 : 0;
		sld[3]->setEnabled(!on);		// as wide as the window: no corners of its own to round
		emit s_change();
	});
	QPushButton* def = new QPushButton(tr("Defaults"));
	def->setObjectName("bezelDefaults");
	def->setAutoDefault(false);
	def->setToolTip(tr("Every slider back to where it starts"));
	lay->addWidget(def, Count + 1, 1, Qt::AlignRight);
	connect(def, &QPushButton::released, this, [this]() {
		for (int i = 0; i < Count; i++)
			sld[i]->setValue(rows[i].def);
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
