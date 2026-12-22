#include "displaysheet.h"

#include "xgui.h"

#include "../xcore/xcore.h"
#include "dispsync.h"

#include <QComboBox>
#include <QGroupBox>
#include <QShowEvent>
#include <QTimer>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

#define	KNOB_WIDTH	200		// a slider, as wide as a list
#define	KNOB_STEPS	100		// of a parameter that names no step
#define	KNOB_POS_MOST	1000000		// a slider's positions
#define	KNOB_ITEMS_MOST	1000		// a list's items past its names

namespace {

float knob_step(const xShdParam& p) {
	return (p.step > 0) ? p.step : (p.max - p.min) / KNOB_STEPS;
}

// a preset's range and step make the count, KNOB_POS_MOST at most
int knob_count(const xShdParam& p) {
	const double step = knob_step(p);
	if (!(step > 0)) return 1;
	const double n = (p.max - p.min) / step;
	if (!(n >= 1)) return 1;
	return (n >= KNOB_POS_MOST) ? KNOB_POS_MOST : (int)qRound(n);
}

// a list's last item: its names, and values past them up to KNOB_ITEMS_MOST
int knob_items(const xShdParam& p) {
	return qMin(knob_count(p), qMax((int)p.names.size() - 1, KNOB_ITEMS_MOST - 1));
}

// where a value stands on the knob
int knob_pos(const xShdParam& p, float val) {
	const float step = knob_step(p);
	return qBound(0, qRound((val - p.min) / ((step > 0) ? step : 1.0f)), knob_count(p));
}

// as many decimals as the step has
QString knob_text(const xShdParam& p, float val) {
	const float step = knob_step(p);
	const int dec = (step >= 1) ? 0 : (step >= 0.1f) ? 1 : (step >= 0.01f) ? 2 : 3;
	return QString::number(val, 'f', dec);
}

}

xDisplaySheet::xDisplaySheet(QWidget* parent) : QDialog(parent) {
	lay = new QVBoxLayout(this);
	// the window is as large as its rows need, whenever they change
	lay->setSizeConstraint(QLayout::SetFixedSize);
	QHBoxLayout* row = new QHBoxLayout;
	btnAll = new QPushButton(tr("All settings"));
	btnAll->setCheckable(true);
	btnAll->setToolTip(tr("The finer knobs too"));
	btnDef = new QPushButton(tr("Defaults"));
	btnDef->setToolTip(tr("Resets every knob to this look's values"));
	btnSave = new QPushButton(tr("Save as preset..."));
	btnSave->setToolTip(tr("Save as a new look in the Display list"));
	btnDel = new QPushButton(tr("Delete preset"));
	QPushButton* btnClose = new QPushButton(tr("Close"));
	btnAll->setObjectName("dispAll");
	btnDef->setObjectName("dispDefaults");
	btnSave->setObjectName("dispSave");
	btnDel->setObjectName("dispDelete");
	btnClose->setObjectName("dispClose");
	foreach(QPushButton* btn, QList<QPushButton*>() << btnAll << btnDef << btnSave << btnDel << btnClose)
		btn->setAutoDefault(false);
	gpuLab = new QLabel;
	gpuLab->setToolTip(tr("GPU time per frame for this look, and its share of a display refresh"));
	QFont fnt = gpuLab->font();
	fnt.setItalic(true);
	gpuLab->setFont(fnt);
	lay->addWidget(gpuLab);
	row->addWidget(btnAll);
	row->addWidget(btnDef);
	row->addStretch(1);
	row->addWidget(btnSave);
	row->addWidget(btnDel);
	row->addWidget(btnClose);
	lay->addLayout(row);
	connect(btnAll, &QPushButton::toggled, this, [this](bool on) {
		all = on;
		build();
	});
	connect(btnDef, &QPushButton::clicked, this, &xDisplaySheet::defaults);
	connect(btnSave, &QPushButton::clicked, this, &xDisplaySheet::savePreset);
	connect(btnDel, &QPushButton::clicked, this, &xDisplaySheet::deletePreset);
	connect(btnClose, &QPushButton::clicked, this, &QDialog::close);
	QTimer* tick = new QTimer(this);
	tick->setInterval(500);
	connect(tick, &QTimer::timeout, this, [this]() {
		if (!isVisible()) return;
		const double us = conf.vid.shdGpuUs;
		if (us < 0) {
			gpuLab->setText(QString());
			return;
		}
		QString text = tr("GPU time: %1 ms a frame").arg(us / 1000.0, 0, 'f', 2);
		// ...and its share of a refresh of the main window's display: how far from falling behind
		double hz = dsync_rate();
		if ((hz <= 1.0) && screen()) hz = screen()->refreshRate();
		if (hz > 1.0) {
			const double pct = us * hz / 10000.0;
			text += " " + tr("(%1% at %2 Hz)").arg(pct, 0, 'f', (pct < 1.0) ? 2 : 1).arg(qRound(hz));
		}
		gpuLab->setText(text);
	});
	tick->start();
}

void xDisplaySheet::showEvent(QShowEvent* ev) {
	if (!ev->spontaneous()) {
		conf.vid.shdGpuUs = -1;
		conf.vid.shdTiming++;
		gpuLab->setText(QString());
	}
	QDialog::showEvent(ev);
}

void xDisplaySheet::hideEvent(QHideEvent* ev) {
	if (!ev->spontaneous() && (conf.vid.shdTiming > 0)) conf.vid.shdTiming--;
	look_store_save();
	QDialog::hideEvent(ev);
}

void xDisplaySheet::setLook() {
	const xLook now = look_current();
	const bool same = (now == look);
	if (!same) lastOn.clear();	// what a stage had is its look's alone
	look = now;
	// the same knobs: set where they are, a sheet made anew shows its sliders jump
	if (same && body && (shown() == rows)) refresh();
	else build();
}

// a copy: the file may be read again, and its parameters made anew, while one is used
QVector<xShdParam> xDisplaySheet::params() const {
	const xShdPreset* file = look_has_knobs(look) ? look_file(look.file) : nullptr;
	return file ? file->params : QVector<xShdParam>();
}

bool xDisplaySheet::param(const QString& name, xShdParam* out) const {
	for (const xShdParam& p : params()) {
		if (p.name != name) continue;
		*out = p;
		return true;
	}
	return false;
}

// the knobs build() would make now, all that shapes them: the same, and they need only be set
QString xDisplaySheet::shown() const {
	QString res;
	for (const xShdParam& p : params()) {
		if (p.more && !all) continue;
		res += QString("%1 %2 %3 %4 %5 %6 %7|").arg(p.name).arg(p.min).arg(p.max).arg(p.step)
			.arg(p.names.join(','), p.group, p.groupSwitch);
	}
	return res;
}

static QString knob_tip(const xShdParam& p) {
	if (!(p.flat && conf.vid.flatScreen)) return p.tip;
	QString tip = p.tip;
	while (tip.endsWith('.')) tip.chop(1);
	return tip.isEmpty() ? xDisplaySheet::tr("Flat screen is on. Moving this turns it off")
		: xDisplaySheet::tr("%1. Flat screen is on. Moving this turns it off").arg(tip);
}

void xDisplaySheet::refresh() {
	if (!body) return;
	for (const xShdParam& p : params()) {
		const QString name = p.name;
		const float val = look_value(look, name);
		const int pos = knob_pos(p, val);
		if (QSlider* sld = body->findChild<QSlider*>("knob_" + name)) {
			sld->blockSignals(true);
			sld->setValue(pos);
			sld->blockSignals(false);
		}
		if (QComboBox* box = body->findChild<QComboBox*>("knob_" + name)) {
			box->blockSignals(true);
			box->setCurrentIndex(qMin(pos, knob_items(p)));
			box->blockSignals(false);
		}
		if (QLabel* fig = body->findChild<QLabel*>("fig_" + name)) fig->setText(knob_text(p, val));
		if (QToolButton* back = body->findChild<QToolButton*>("back_" + name)) back->setVisible(look_turned(look, name));
		if (QLabel* lab = body->findChild<QLabel*>("label_" + name)) lab->setToolTip(plainTip(knob_tip(p)));
	}
	// a stage's frame ticked as its switch stands (the frame's knobs go with it)
	for (QGroupBox* grp : body->findChildren<QGroupBox*>()) {
		if (!grp->objectName().startsWith("group_")) continue;
		grp->blockSignals(true);
		grp->setChecked(look_value(look, grp->objectName().mid(6)) != 0.0f);
		grp->blockSignals(false);
	}
	btnDef->setEnabled(look_changed(look));
}

void xDisplaySheet::build() {
	setWindowTitle(tr("Display: %1").arg(look.title));
	// a copy: the file is looked at again as the rows are made, and may have changed
	const QVector<xShdParam> list = params();
	const bool head = !list.isEmpty();
	bool more = false;
	xOptSheet sheet;
	if (head) {
		// A look of many stages stands in two columns of frames, about as tall as each
		// other, so that the window fits a screen: the frames in their order, the first
		// ones on the left. A frame weighs its rows and a row and a half for itself
		QList<int> rowsOf;
		QString group;
		bool first = true;
		for (const xShdParam& p : list) {
			if (p.more && !all) continue;
			const QString name = p.group.isEmpty() ? tr("Parameters") : p.group;
			if (first || (name != group)) rowsOf << 0;
			rowsOf.last()++;
			first = false;
			group = name;
		}
		float whole = 0;
		for (int n : rowsOf) whole += n + 1.5f;
		int left = rowsOf.size();		// frames in the left column; all: one column
		if ((rowsOf.size() > 1) && (whole > 16)) {
			float sum = 0;
			float best = whole;
			for (int i = 0; i < rowsOf.size() - 1; i++) {
				sum += rowsOf[i] + 1.5f;
				if (qAbs(whole - 2 * sum) < best) {
					best = qAbs(whole - 2 * sum);
					left = i + 1;
				}
			}
		}
		const bool columns = (left < rowsOf.size());
		int frame = -1;
		first = true;
		for (const xShdParam& p : list) {
			more = more || p.more;
			if (p.more && !all) continue;
			const QString name = p.group.isEmpty() ? tr("Parameters") : p.group;
			if (first || (name != group)) {
				frame++;
				QGroupBox* box = sheet.group(name, columns ? ((frame < left) ? 0 : 1) : -1);
				// a stage with a switch: off, its pass is not run and its knobs stand idle
				if (!p.groupSwitch.isEmpty()) {
					const QString sw = p.groupSwitch;
					const float on = p.groupOn;
					box->setObjectName("group_" + sw);
					box->setCheckable(true);
					box->setChecked(look_value(look, sw) != 0.0f);
					connect(box, &QGroupBox::toggled, this, [this, sw, on](bool yes) {
						float val = 0;
						// back on: what it had, if that was anything; else the file's value
						const float had = look_value(look, sw);
						if (yes) val = lastOn.value(sw, on);
						else if (had != 0.0f) lastOn[sw] = had;
						moved(sw, val);
						refresh();
					});
				}
			}
			first = false;
			group = name;
			QWidget* wid = knob(p);
			QLabel* lab = sheet.row(p.text, wid);
			lab->setObjectName("label_" + p.name);
			lab->setTextFormat(Qt::PlainText);	// the shader's own text
			lab->setToolTip(plainTip(knob_tip(p)));
		}
	} else {
		sheet.group(QString());
		sheet.wide(new QLabel(tr("This look has no settings.")));
	}
	// shown at once: a layout shows it a turn later, and the window would shrink and grow
	setUpdatesEnabled(false);
	if (body) {
		body->hide();
		lay->removeWidget(body);
		body->deleteLater();
	}
	body = sheet.body;
	lay->insertWidget(0, body);
	body->show();
	setUpdatesEnabled(true);
	rows = shown();
	btnAll->setVisible(more);
	btnAll->setText(all ? tr("Fewer settings") : tr("All settings"));
	btnDef->setEnabled(look_changed(look));
	btnSave->setEnabled(head);
	btnDel->setVisible(look.user);
}

// a slider with its figure, or a list where the values have names
QWidget* xDisplaySheet::knob(const xShdParam& p) {
	const float step = knob_step(p);
	const int count = knob_count(p);
	const float val = look_value(look, p.name);
	const int pos = knob_pos(p, val);
	const QString name = p.name;
	const float min = p.min;
	const float max = p.max;
	// back to the look's own value: there while the knob is turned, its room kept when not
	QToolButton* back = new QToolButton;
	back->setIcon(QIcon(":/images/refresh.png"));
	back->setAutoRaise(true);
	back->setToolTip(tr("Restore this look's value"));
	back->setObjectName("back_" + name);
	QSizePolicy keep = back->sizePolicy();
	keep.setRetainSizeWhenHidden(true);
	back->setSizePolicy(keep);
	// put back, a stage's switch may switch the stage: what it had is kept to tick it on again
	const bool flat = p.flat;
	connect(back, &QToolButton::clicked, this, [this, name, flat]() {
		const float own = look_own(look, name);
		const float had = look_value(look, name);
		if ((own == 0.0f) && (had != 0.0f)) lastOn[name] = had;
		look_back(look, name);
		// under Flat screen the picture keeps its flat value: the look's own is for later
		if (flat && conf.vid.flatScreen) emit s_look();
		else emit s_param(name, own);
		refresh();
	});
	QWidget* wid = new QWidget;
	QHBoxLayout* row = new QHBoxLayout(wid);
	row->setContentsMargins(0, 0, 0, 0);
	if (!p.names.isEmpty()) {
		QComboBox* box = new QComboBox;
		const int items = knob_items(p);
		for (int i = 0; i <= items; i++)
			box->addItem((i < p.names.size()) ? p.names[i] : knob_text(p, min + i * step));
		box->setCurrentIndex(qMin(pos, items));
		box->setToolTip(plainTip(p.tip));
		box->setObjectName("knob_" + name);
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, name, min, max, step, back](int idx) {
			moved(name, qMin(max, min + idx * step));
			back->setVisible(look_turned(look, name));
		});
		// the list as wide as the row lets it, as without the icon
		row->addWidget(box, 1);
		row->addWidget(back);
		wid->setFocusProxy(box);
		// (shown only once in its row: with no parent it would be a window of its own)
		back->setVisible(look_turned(look, name));
		return wid;
	}
	xSlider* sld = new xSlider;
	sld->setOrientation(Qt::Horizontal);
	sld->setRange(0, count);
	sld->setPageStep(qMax(1, count / 10));
	sld->setValue(pos);
	sld->setFixedWidth(KNOB_WIDTH);
	sld->setToolTip(plainTip(p.tip));
	sld->setObjectName("knob_" + name);
	QLabel* fig = new QLabel(knob_text(p, val));
	fig->setObjectName("fig_" + name);
	fig->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	// as wide as its longest figure, so the sliders stand in one column
	const QFontMetrics fm = fig->fontMetrics();
	fig->setFixedWidth(qMax(fm.horizontalAdvance(knob_text(p, min)), fm.horizontalAdvance(knob_text(p, max))) + 4);
	const xShdParam prm = p;
	connect(sld, &QSlider::valueChanged, this, [this, fig, prm, step, back](int at) {
		const float now = qMin(prm.max, prm.min + at * step);
		fig->setText(knob_text(prm, now));
		moved(prm.name, now);
		back->setVisible(look_turned(look, prm.name));
	});
	// what the row has over goes between the two: a short figure does not move its slider
	row->addWidget(sld);
	row->addStretch(1);
	row->addWidget(fig);
	row->addWidget(back);
	wid->setFocusProxy(sld);
	back->setVisible(look_turned(look, name));
	return wid;
}

void xDisplaySheet::moved(const QString& name, float value) {
	look_keep(look, name, value);
	btnDef->setEnabled(look_changed(look));
	// a curve set by hand: the screen is no longer to be flat, for any look
	xShdParam p;
	if (param(name, &p) && p.flat && conf.vid.flatScreen) {
		conf.vid.flatScreen = 0;
		emit s_flat();
		refresh();
		return;
	}
	emit s_param(name, value);
}

void xDisplaySheet::defaults() {
	lastOn.clear();
	look_reset(look);
	emit s_look();
	refresh();
}

void xDisplaySheet::savePreset() {
	bool ok = false;
	const QString name = QInputDialog::getText(this, tr("Save as Preset"), tr("Name"), QLineEdit::Normal,
		look.user ? look.title : QString(), &ok).trimmed();
	if (!ok || name.isEmpty()) return;
	const QString taken = look_preset_taken(name);
	if (!taken.isEmpty()
			&& (plainBox(QMessageBox::Question, this, tr("Save as Preset"), tr("Replace the preset \"%1\"?").arg(taken),
				QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes))
		return;
	QString err;
	if (!look_save_preset(look, name, &err)) {
		plainBox(QMessageBox::Warning, this, tr("Save as Preset"), err);
		return;
	}
	look_store_save();
	emit s_look();
	setLook();
}

void xDisplaySheet::deletePreset() {
	if (!look.user) return;
	if (plainBox(QMessageBox::Question, this, tr("Delete Preset"), tr("Delete the preset \"%1\"?").arg(look.title),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		return;
	if (!look_delete_preset(look)) return;
	look_store_save();
	emit s_look();
	setLook();
}
