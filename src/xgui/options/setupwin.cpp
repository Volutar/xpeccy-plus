#include <QThread>
#include <QTimer>
#include <QStandardItemModel>
#include <QInputDialog>
#include <QColorDialog>
#include <QFontDialog>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QMainWindow>
#include <QMenuBar>
#include <QPushButton>
#include <QVBoxLayout>
#include <QLabel>
#include <QComboBox>
#include <QToolButton>
#include <QRadioButton>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>
#include <QMessageBox>
#include <QVector3D>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QListWidget>
#include <QStylePainter>
#include <QStyleOptionComboBox>
#include <QLineEdit>
#include <QIntValidator>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QAbstractTextDocumentLayout>
#include <QFontDatabase>
#include <QDateTime>
#include <QGuiApplication>
#include <QScreen>
#include <QDesktopServices>
#include <QUrl>
#include <QRegularExpression>
#include <QPointer>
#include <QSharedPointer>
#include <QShowEvent>
#include <QSpinBox>
#include <QListView>
#include <QDoubleSpinBox>
#include <QAbstractSlider>
#include <QDebug>
#include <functional>
#include <stdlib.h>

#include <SDL.h>

#include "osdfont.h"
#include "filer.h"
#include "setupwin.h"
#include "xcore/vidrec.h"
#include "xcore/pacing.h"
#include "xgui/xgui.h"
#include "xgui/favorites.h"
#include "xcore/gamepad.h"
#include "xcore/xcore.h"
#include "xcore/npsync.h"
#include "xcore/netplay.h"
#include "xgui/netplaywin.h"
#include "xcore/vscalers.h"
#include "xgui/bezelskin.h"
#include "xgui/overlayplacer.h"
#include "xcore/sound.h"
#include "xcore/log.h"
#include "xcore/vfilters.h"
#include "xcore/vfat_scan.h"
#include "libxpeccy/spectrum.h"
#include "xcore/rewind.h"
#include "libxpeccy/filetypes/filetypes.h"
#include "libxpeccy/input/input.h"
#include "xcore/rzxrecord.h"
#include "xcore/serial.h"

// the turbo step lists the box offers before a machine of its own adds one
#define CPU_TURBO_ROWS	3

// the SD card row's items
enum {SD_BOARD_NONE = 0, SD_BOARD_DIVMMC, SD_BOARD_ZC};
// Joystick 1's list: MAC_JOY_*, then this. Joystick 2's is MAC_JOY2_*
enum {JOYROW_FULLER = MAC_JOY_KEMPSTON8 + 1};

// the Fit list's items, in its order: keepratio and integerscale of the config
enum {FIT_STRETCH = 0, FIT_KEEP, FIT_INT};

void setRFIndex(QComboBox* box, QVariant data, int defidx) {
	int idx = box->findData(data);
	if (idx < 0) idx = defidx;
	box->setCurrentIndex(idx);
}

int getRFIData(QComboBox* box) {
	bool isok = false;
	int res = box->itemData(box->currentIndex()).toInt(&isok);
	return isok ? res : -1;
}

QString getRFSData(QComboBox* box) {
	return box->itemData(box->currentIndex()).toString();
}

// a stereo separation slider, 0-100, and its label kept in step with it
static xSlider* sep_slider(QLabel** lab) {
	xSlider* sld = new xSlider;
	sld->setRange(0, 100);
	sld->setPageStep(5);
	sld->setTickInterval(25);
	sld->setOrientation(Qt::Horizontal);
	sld->setTickPosition(QSlider::TicksBelow);
	QLabel* l = new QLabel(QString("%0%").arg(sld->value()));
	l->setMinimumWidth(32);
	l->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	QObject::connect(sld, &QSlider::valueChanged, l, [l](int v) {l->setText(QString("%0%").arg(v));});
	*lab = l;
	return sld;
}

// The machine's joysticks as the two rows say them: a Fuller alone is the first
static void joyRowsOf(Computer* comp, int* row) {
	row[0] = xm_joy_of(comp);
	row[1] = xm_joy2_of(comp);
	if (row[0] != MAC_JOY_NONE) return;
	if (row[1] == MAC_JOY2_FULLER) row[0] = JOYROW_FULLER;
	row[1] = MAC_JOY2_NONE;
}

// an item the machine cannot take: out of the list, and off, so the wheel and the keys pass it by too
static void comboRow(QComboBox* box, int row, bool on) {
	QListView* view = qobject_cast<QListView*>(box->view());
	if (view) view->setRowHidden(row, !on);
	QStandardItemModel* items = qobject_cast<QStandardItemModel*>(box->model());
	if (items) items->item(row)->setEnabled(on);
}

// a ROM list on its file: one missing, or of the user's own from elsewhere, goes in
static void rom_box_pick(QComboBox* box, const QString& cur) {
	if (!cur.isEmpty() && (box->findData(cur) < 0)) box->insertItem(1, cur, cur);
	box->setCurrentIndex(qMax(0, box->findData(cur)));
}

std::string getRFText(QComboBox* box) {
	QString res = "";
	if (box->currentIndex() >= 0) res = box->currentText();
	return std::string(res.toLocal8Bit().data());
}

// the machines, parted by family the way the emulator's own menu parts them

void fill_machine_list(QComboBox* box) {
	box->clear();
	std::string family;
	foreach(const xMachine& mac, xm_list()) {
		if (!family.empty() && (mac.family != family))
			box->insertSeparator(9999);
		family = mac.family;
		box->addItem(xm_list_name(mac), QString::fromLocal8Bit(mac.id.c_str()));
	}
	box->setMaxVisibleItems(box->count());
}

void fill_layout_list(QComboBox* box, QString txt = QString()) {
	if (txt.isEmpty())
		txt = box->currentText();
	box->clear();
	foreach(xLayout ly, conf.layList) {
		box->addItem(QString::fromLocal8Bit(ly.name.c_str()));
	}
	box->setCurrentIndex(box->findText(txt));
}

// a sheet as wide as its rows: ones added while it was hidden leave a layout's size stale
static void sheet_open(QDialog* win) {
	foreach(QLayout* lay, win->findChildren<QLayout*>()) lay->invalidate();
	if (win->layout()) win->layout()->activate();
	win->adjustSize();
	win->show();
	win->raise();
}

// The button beside the Display list, in the gear's place after a load that failed: the first
// error in its tip, whole, all of them in a window on a click.
void SetupWin::shaderError(const QString& log) {
	if (log == shdErrLog) return;
	shdErrLog = log;
	// the one that goes, goes first: the two side by side would widen the window for good
	QWidget* in = log.isEmpty() ? static_cast<QWidget*>(ui.tbDisplay) : ui.pbShaderErr;
	QWidget* out = log.isEmpty() ? static_cast<QWidget*>(ui.pbShaderErr) : ui.tbDisplay;
	out->hide();
	in->show();
	ui.pbShaderErr->setToolTip(plainTip(log.section('\n', 0, 0)));
}

void SetupWin::shaderErrorLog() {
	QDialog dlg(this);
	dlg.setWindowTitle("Shader errors");
	QVBoxLayout* lay = new QVBoxLayout(&dlg);
	QPlainTextEdit* edit = new QPlainTextEdit(&dlg);
	edit->setReadOnly(true);
	edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	edit->setPlainText(shdErrLog);
	lay->addWidget(edit);
	QDialogButtonBox* box = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
	connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	lay->addWidget(box);
	dlg.resize(640, 240);
	dlg.exec();
}

// The Display list: the looks, a line between its parts; an item's data is the
// look's file and preset. With no shaders it holds None only.
static void fill_look_list(QComboBox* box) {
	box->blockSignals(true);
	box->clear();
	int part = LOOK_BASIC;
	foreach(const xLook& lk, look_list()) {
		if (lk.part != part) box->insertSeparator(box->count());
		part = lk.part;
		// (the menu has the older files in a submenu)
		if (lk.part == LOOK_LEGACY) {
			box->addItem(QCoreApplication::translate("Display", "Legacy: %1").arg(lk.title), QStringList() << lk.file << lk.preset);
			box->setItemData(box->count() - 1, look_legacy_tip(), Qt::ToolTipRole);
		} else {
			box->addItem(lk.title, QStringList() << lk.file << lk.preset);
		}
	}
	const xLook cur = look_current();
	box->setCurrentIndex(qMax(0, box->findData(QStringList() << cur.file << cur.preset)));
	box->blockSignals(false);
}

static xLook list_look(QComboBox* box) {
	const QStringList id = box->currentData().toStringList();
	xLook lk;
	lk.file = id.value(0);
	lk.preset = id.value(1);
	return lk;
}

// The Display list and its gear. A look picked is shown at once, as a side fill is,
// and Cancel puts the look and its knobs back (lookTake, lookPut).
void SetupWin::makeDisplay() {
	dispSheet = new xDisplaySheet(this);
	dispSheet->setModal(true);
	connect(dispSheet, &xDisplaySheet::s_param, this, &SetupWin::s_lookParam);
	// a preset saved or deleted: the list has it, or has it no more; Flat screen off by a
	// knob: shown at once, kept by OK as the rest (Cancel puts it back)
	auto follow = [this]() {
		emit s_look();
		lookToUi();
	};
	connect(dispSheet, &xDisplaySheet::s_look, this, follow);
	connect(dispSheet, &xDisplaySheet::s_flat, this, follow);
	connect(ui.tbDisplay, &QToolButton::clicked, this, [this]() {
		dispSheet->setLook();
		dispSheet->show();
		dispSheet->raise();
	});
	connect(ui.cbShader, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
		if (!conf.vid.shd_support) return;
		look_choose(list_look(ui.cbShader));
		ui.tbDisplay->setEnabled(look_has_knobs(look_current()));
		emit s_look();
		bezelEnable();		// (loaded by now: an old one-pass look or not)
	});
	ui.cbFlatScreen->setToolTip(look_flat_tip());
	connect(ui.cbFlatScreen, &QCheckBox::toggled, this, [this](bool on) {
		conf.vid.flatScreen = on ? 1 : 0;
		emit s_look();
	});
}

void SetupWin::lookToUi() {
	fill_look_list(ui.cbShader);
	ui.tbDisplay->setEnabled(look_has_knobs(look_current()));
	ui.cbFlatScreen->blockSignals(true);
	ui.cbFlatScreen->setChecked(conf.vid.flatScreen);
	ui.cbFlatScreen->setEnabled(conf.vid.shd_support);
	ui.cbFlatScreen->blockSignals(false);
}

void SetupWin::lookTake() {
	lookWas[0] = conf.vid.shader;
	lookWas[1] = conf.vid.shdPreset;
	lookKept = look_store_take();
	flatWas = (conf.vid.flatScreen != 0);
}

void SetupWin::lookPut() {
	const bool same = (conf.vid.shader == lookWas[0]) && (conf.vid.shdPreset == lookWas[1]) && (look_store_take() == lookKept)
		&& ((conf.vid.flatScreen != 0) == flatWas);
	if (same) return;
	conf.vid.shader = lookWas[0];
	conf.vid.shdPreset = lookWas[1];
	conf.vid.flatScreen = flatWas ? 1 : 0;
	look_store_put(lookKept);
	look_store_save();
	emit s_look();
}

/*
void fill_palette_list(QComboBox* box) {
	QDir dir(conf.path.palDir.c_str());
	QFileInfoList lst = dir.entryInfoList(QStringList() << "*.txt", QDir::Files, QDir::Name);
	QFileInfo inf;
	box->clear();
	box->addItem("default");					// empty data (no filename = default pal)
	foreach(inf, lst) {
		box->addItem(inf.fileName(), inf.fileName());		// need data=text, cuz setRFIndex using data, not text
	}
	setRFIndex(box, conf.palette.c_str());
	if (box->currentIndex() < 0)
		box->setCurrentIndex(0);
}
*/

void fillComboBox(QComboBox* box, const char* kind, QStringList filt, QString def = "", QString sel = "") {
	box->clear();
	if (!def.isEmpty()) box->addItem(def);
	foreach(QString nam, xres_list(kind, filt)) {
		box->addItem(nam, nam);
	}
	setRFIndex(box, sel, 0);
}

// Indicators window: the checkbox carries the icon as it is drawn on screen, the
// name is a label in the next column. The style sets the gap after the check
// itself - pad the picture on the left to LED_ICON_GAP; the gap to the name is
// the grid's, the box cut to end at the icon (fitWidths).

#define	LED_ICON_SIZE	16
#define	LED_ICON_GAP	10

static void spaceLedIcon(QCheckBox* box) {
	QPixmap src = box->icon().pixmap(QSize(LED_ICON_SIZE, LED_ICON_SIZE));
	if (src.isNull()) return;
	int pad = LED_ICON_GAP - box->style()->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, NULL, box);
	if (pad < 0) pad = 0;
	qreal dpr = src.devicePixelRatio();
	QPixmap pix(qRound((LED_ICON_SIZE + pad) * dpr), qRound(LED_ICON_SIZE * dpr));
	pix.setDevicePixelRatio(dpr);
	pix.fill(Qt::transparent);
	QPainter pnt(&pix);
	pnt.drawPixmap(pad, 0, src);
	pnt.end();
	box->setIcon(QIcon(pix));
	box->setIconSize(QSize(LED_ICON_SIZE + pad, LED_ICON_SIZE));
}

// OBJECT


// Two-part list items: "value - detail". The value is drawn bold and the
// detail at reduced alpha, so no colour is hardcoded and every style sheet
// keeps working. Items carrying an icon fall back to the plain painting - none
// of them has a detail part.

const QString detail_sep = " - ";
enum {BoldRole = Qt::UserRole + 1};	// set: an item with no detail is bold as a value is

static void draw_two_part(QPainter* pnt, QRect rc, const QFont& fnt, QColor col, const QString& txt, int cut) {
	QFont bld = fnt;
	bld.setBold(true);
	QString head = txt.left(cut);
	pnt->setFont(bld);
	pnt->setPen(col);
	pnt->drawText(rc, Qt::AlignVCenter | Qt::AlignLeft, head);
	QFontMetrics fmb(bld);
	rc.setLeft(rc.left() + fmb.horizontalAdvance(head) + fmb.horizontalAdvance(" "));
	col.setAlphaF(0.55);
	pnt->setFont(fnt);
	pnt->setPen(col);
	// a narrow box cuts the detail with an ellipsis, not at its edge
	QString detail = QFontMetrics(fnt).elidedText(txt.mid(cut + detail_sep.size()), Qt::ElideRight, rc.width());
	pnt->drawText(rc, Qt::AlignVCenter | Qt::AlignLeft, detail);
}

// the popup

class xTwoPartDelegate : public QStyledItemDelegate {
	public:
		xTwoPartDelegate(QObject* par = NULL) : QStyledItemDelegate(par) {}

		void paint(QPainter* pnt, const QStyleOptionViewItem& op, const QModelIndex& idx) const {
			if (is_sep(idx)) {		// insertSeparator()'s, a line as the combo's own delegate draws
				QColor col = op.palette.color(QPalette::Text);
				col.setAlphaF(0.25);
				pnt->setPen(col);
				int y = op.rect.center().y();
				pnt->drawLine(op.rect.left() + 4, y, op.rect.right() - 4, y);
				return;
			}
			QStyleOptionViewItem opt = op;
			initStyleOption(&opt, idx);
			int cut = opt.text.indexOf(detail_sep);
			if ((cut < 0) && idx.data(BoldRole).toBool()) cut = opt.text.size();
			if ((cut < 0) || !opt.icon.isNull()) {
				QStyledItemDelegate::paint(pnt, op, idx);
				return;
			}
			QString txt = opt.text;
			const QWidget* wid = opt.widget;
			QStyle* sty = wid ? wid->style() : QApplication::style();
			opt.text.clear();
			sty->drawControl(QStyle::CE_ItemViewItem, &opt, pnt, wid);
			// the native style paints a light selection and keeps the normal
			// text colour on it, a style sheet sets its own pair
			int sel = (opt.state & QStyle::State_Selected) && !qApp->styleSheet().isEmpty();
			draw_two_part(pnt, opt.rect.adjusted(4, 0, -4, 0), opt.font,
				opt.palette.color(sel ? QPalette::HighlightedText : QPalette::Text), txt, cut);
		}

		QSize sizeHint(const QStyleOptionViewItem& op, const QModelIndex& idx) const {
			QSize sz = QStyledItemDelegate::sizeHint(op, idx);
			if (is_sep(idx)) return QSize(sz.width(), 7);
			sz.rwidth() += 8;			// the bold half is a bit wider
			return sz;
		}
	private:
		static bool is_sep(const QModelIndex& idx) {
			return idx.data(Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator");
		}
};

// The closed box is painted by the style, not by the delegate, so it needs a
// pass of its own. An editable combo keeps its text in a child QLineEdit and
// that one paints itself - hence the two cases. A filter does it without
// having to promote the widget in the .ui files.

class xTwoPartPainter : public QObject {
	public:
		xTwoPartPainter(QComboBox* box) : QObject(box), cbox(box) {
			QWidget* wid = box->isEditable() ? (QWidget*)box->lineEdit() : (QWidget*)box;
			if (wid) wid->installEventFilter(this);
			if (!box->isEditable()) return;
			// an editable box shows the plain text while it has the focus, so
			// let it go as soon as the value is picked or typed in
			connect(box, QOverload<int>::of(&QComboBox::activated), this, [this](int){
				cbox->lineEdit()->clearFocus();
			});
			connect(box->lineEdit(), &QLineEdit::returnPressed, this, [this](){
				cbox->lineEdit()->clearFocus();
			});
		}
	protected:
		bool eventFilter(QObject* obj, QEvent* ev) {
			if (ev->type() != QEvent::Paint) return false;
			QLineEdit* led = cbox->lineEdit();
			if (led && (obj == led)) return paintEdit(led);
			if (obj == cbox) return paintBox();
			return false;
		}
	private:
		QComboBox* cbox;

		int textCut(const QString& txt) {
			int cut = txt.indexOf(detail_sep);
			if ((cut < 0) && cbox->currentData(BoldRole).toBool()) cut = txt.size();
			if (!cbox->itemIcon(cbox->currentIndex()).isNull()) cut = -1;
			return cut;
		}

		bool paintBox() {
			QString txt = cbox->currentText();
			int cut = textCut(txt);
			if (cut < 0) return false;
			QStylePainter pnt(cbox);
			QStyleOptionComboBox opt;
			opt.initFrom(cbox);
			opt.rect = cbox->rect();
			opt.subControls = QStyle::SC_All;
			opt.frame = cbox->hasFrame();
			if (cbox->view() && cbox->view()->isVisible())
				opt.state |= QStyle::State_On;
			pnt.drawComplexControl(QStyle::CC_ComboBox, opt);
			QRect rc = cbox->style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, cbox);
			draw_two_part(&pnt, rc.adjusted(2, 0, -2, 0), cbox->font(), textColor(cbox), txt, cut);
			return true;
		}

		bool paintEdit(QLineEdit* led) {
			if (led->hasFocus()) return false;	// typing: a plain edit again
			QString txt = led->text();
			int cut = textCut(txt);
			if (cut < 0) return false;
			QPainter pnt(led);
			pnt.fillRect(led->rect(), led->palette().brush(led->backgroundRole()));
			draw_two_part(&pnt, led->rect().adjusted(2, 0, -2, 0), led->font(), textColor(led), txt, cut);
			return true;
		}

		QColor textColor(QWidget* wid) {
			return wid->palette().color(wid->isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text);
		}
};


// what the PSG row offers: how many chips, and whether they are the FM ones
enum {PSG_NONE = 0, PSG_ONE, PSG_TS, PSG_TSFM, PSG_NEXT, PSG_FULLER};

// the clock presets, as an AY's
static const struct {double frq; const char* name;} psgFrqTab[] = {
	{1.773447, "ZX 128/+2/+3"},
	{1.75, "ZX 48/ZX-clones"},
};

// THE BOARD FILTER AND THE PSG LAYOUT
//
// The Sound page picks them for every machine (conf.snd.all), By machine taking each one's
// spec: its beeper type and psg.stereo. A machine can have its own over them (conf.snd.own),
// on the Machine page and its PSG sheet. What is heard is xm_snd_apply's.

QString board_type_name(int type) {
	static const char* names[BEEP_ALL] = {"No filter", "48K speaker", "TV (RF)", "+2A/+3",	// BEEP_*
		"ZX Evolution", "Scorpion", "ATM Turbo", "Piezo",
		"Low-pass 5 kHz, 24 dB/oct"};
	return ((type >= 0) && (type < BEEP_ALL)) ? QObject::tr(names[type]) : QString();
}

// a BEEP_* type's tooltip in those lists
static QString board_type_tip(int type) {
	static const char* tips[BEEP_ALL] = {"Sound is not filtered",
		"The 48K speaker gives softer\nhighs and weaker bass",
		"A TV's antenna input\ncuts highs from 3.2 kHz",
		"The +2A/+3's mixer cuts highs\nfrom 2.5 kHz, lows below 340 Hz",
		"The Evo's RC cuts highs from 8.6 kHz",
		"The Scorpion's coupling capacitor\ncuts lows below 530 Hz",
		"The ATM's coupling capacitor\ncuts lows below 80 Hz",
		"A piezo sounder rings at 4.1 kHz\nand lets the bass fade out gently",
		"For PWM music, removes the\ncarrier and keeps the bass"};
	return ((type >= 0) && (type < BEEP_ALL)) ? QObject::tr(tips[type]) : QString();
}

QList<xBoardPick> board_picks() {
	QList<xBoardPick> res;
	res.append({BOARD_MACHINE, QObject::tr("By machine"),
		QObject::tr("Each machine uses its board's filter\nor one picked on its Machine page"), false});
	for (int t = BEEP_LINE; t < BEEP_ALL; t++)		// No filter and the first type under a line each
		res.append({t, board_type_name(t), board_type_tip(t), t <= BEEP_LINE + 1});
	return res;
}

QList<xCutPick> cut_picks() {
	return {{QObject::tr("Low cut (DC)"), QObject::tr("Removes the sound's DC offset")},	// CUT_LOW
		{QObject::tr("High cut (anti-alias)"), QObject::tr("Removes aliasing. Uses a little CPU")}};
}

QString psg_lay_name(int lay) {
	static const char* names[] = {"Mono", "ABC", "ACB", "BAC", "BCA", "CAB", "CBA"};	// AY_*
	return ((lay >= 0) && (lay <= AY_CBA)) ? QString(names[lay]) : QString();
}

// LAY_MACHINE and BOARD_MACHINE (both -1) heard as the machine's spec
static int snd_heard(int pick, int spec) {return (pick == LAY_MACHINE) ? spec : pick;}

// a machine's pick heard: its own, the Sound page's with none, either one's spec the machine's
static int snd_heard(int own, int global, int spec) {return snd_heard((own == SND_GLOBAL) ? global : own, spec);}

// a list item in two parts (xTwoPartDelegate): "Global setting (Machine spec)"
static QString two_part(const QString& name, const QString& detail) {
	return name + detail_sep + QString("(%0)").arg(detail);
}

// a machine's own pick by name: a value, or its spec's ("TV (RF) (machine spec)")
static QString own_pick_name(int pick, int spec, QString (*name)(int)) {
	if (pick == LAY_MACHINE) return QObject::tr("%0 (machine spec)").arg(name(spec));
	return name(pick);
}

// a machine's list for the machine shown: its spec's value marked (the Machine spec pick: ownPicks)
static void own_mark_spec(QComboBox* box, int spec, QString (*name)(int), QString (*tip)(int)) {
	for (int i = 0; i < box->count(); i++) {
		QVariant val = box->itemData(i);
		if (!val.isValid() || (val.toInt() < 0)) continue;		// a line, the first item
		bool is = (val.toInt() == spec);
		box->setItemText(i, is ? two_part(name(spec), QObject::tr("Machine spec")) : name(val.toInt()));
		box->setItemData(i, is ? QObject::tr("As on this machine's real board")
			: tip ? tip(val.toInt()) : QString(), Qt::ToolTipRole);
	}
}

// a machine has its own in a group: Stereo's order, Filters' type
static bool snd_owns_grp(const xSndPicks& p, int grp) {
	return ((grp == SND_GRP_BOARD) ? p.board : p.lay) != SND_GLOBAL;
}

// the first item's tooltip in a machine's lists
static const char* const ownGlobalTip = QT_TR_NOOP("Same as the Sound page. By machine\nthere means this machine's board");

// By machine in those menus, with the running machine's board: "By machine (TV (RF))"
QString board_machine_note() {
	QString name = QObject::tr("By machine");
	Computer* comp = conf.zx;
	if (!comp) return name;
	return QString("%0 (%1)").arg(name, board_type_name(comp->beepType));
}

// the machine list's names, with their marks of the user's changes
static void mach_box_names(QComboBox* box) {
	for (int i = 0; i < box->count(); i++) {
		const xMachine* mac = xm_find(box->itemData(i).toString().toLocal8Bit().data());
		if (mac) box->setItemText(i, xm_list_name(*mac));
	}
}

// The stereo and board filter lists. The Sound page's start with By machine; a machine's
// own with Global setting, its text sndOwnShow's
static void snd_first_item(QComboBox* box, bool own, const QString& tip) {
	box->addItem(own ? QString() : QObject::tr("By machine"), own ? SND_GLOBAL : LAY_MACHINE);
	box->setItemData(0, true, BoldRole);
	box->setItemData(0, own ? QObject::tr(ownGlobalTip) : tip, Qt::ToolTipRole);
}

static void lay_fill_box(QComboBox* box, bool own) {
	snd_first_item(box, own, QObject::tr("Each machine uses its board's order\nor one picked on its PSG sheet"));
	box->insertSeparator(1);
	for (int lay = AY_MONO; lay <= AY_CBA; lay++)
		box->addItem(psg_lay_name(lay), lay);
}

static void board_fill_box(QComboBox* box, bool own) {
	for (const xBoardPick& p : board_picks()) {
		if (p.sep) box->insertSeparator(box->count());
		if (p.val == BOARD_MACHINE) {
			snd_first_item(box, own, p.tip);
			continue;
		}
		box->addItem(p.name, p.val);
		box->setItemData(box->count() - 1, p.tip, Qt::ToolTipRole);
	}
	box->setMaxVisibleItems(box->count());
}

// ...drawn in two parts; narrow: a short width hint, so what stands beside the list keeps its place
static void two_part_box(QComboBox* box, bool narrow) {
	box->setItemDelegate(new xTwoPartDelegate(box));
	new xTwoPartPainter(box);
	if (!narrow) return;
	box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	box->setMinimumContentsLength(8);
}

// the Sound page's Stereo and Filters, side by side between Output and Volumes: what every
// machine is heard through, a matter of taste rather than of the machine
void SetupWin::makeSoundGroup() {
	cbPsgLay = new QComboBox;
	lay_fill_box(cbPsgLay, false);
	cbPsgLay->setToolTip(tr("Orders PSG channels left to right on\nmachines with none set on a PSG sheet.\nThe Next uses what its software sets"));
	sldSep = sep_slider(&labSep);
	sldSep->setToolTip(tr("Stereo width: 100% full stereo, 0% mono.\nFor the PSG, General Sound and the Next"));
	cbBoard = new QComboBox;
	board_fill_box(cbBoard, false);
	cbBoard->setToolTip(tr("Filters all sound on machines that have no\nfilter set on their Machine page. By machine\nuses each board's real filter, on the beeper\nand, on some boards, the PSG"));
	cbPsgLay->setObjectName("sndLayBox");		// for the control port
	sldSep->setObjectName("sndSepSlider");
	cbBoard->setObjectName("sndBoardBox");
	for (QComboBox* box : {cbPsgLay, cbBoard})
		two_part_box(box, true);		// narrow: a mark beside a list leaves the two groups their halves
	// after each list, the mark of the machines that override it: sndOwnShow, sndResetOwn
	for (int grp = SND_GRP_LAY; grp <= SND_GRP_BOARD; grp++) {
		QToolButton* btn = btnOwn[grp] = new QToolButton;
		btn->setIcon(QIcon(":/images/exclamation.png"));
		btn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		btn->setObjectName((grp == SND_GRP_BOARD) ? "ownBoardBtn" : "ownLayBtn");
		btn->hide();
		connect(btn, &QToolButton::clicked, this, [this, grp]() {sndResetOwn(grp);});
	}
	// Stereo: a name and a control a row, the names one width
	QLabel* labs[2] = {new QLabel(tr("PSG stereo")), new QLabel(tr("Separation"))};
	int lw = 0;
	for (QLabel* lab : labs) lw = qMax(lw, lab->sizeHint().width());
	for (QLabel* lab : labs) lab->setMinimumWidth(lw);
	xIconGroup* stereo = grpSnd[SND_GRP_LAY] = new xIconGroup(":/images/grp-stereo.png", tr("Stereo"));
	QGridLayout* sg = new QGridLayout(stereo);
	sg->addWidget(labs[0], 0, 0);
	sg->addWidget(fieldPair(cbPsgLay, btnOwn[SND_GRP_LAY], true), 0, 1);
	sg->addWidget(labs[1], 1, 0);
	sg->addWidget(fieldPair(sldSep, labSep, true), 1, 1);
	sg->setColumnStretch(1, 1);
	sg->setRowStretch(2, 1);		// spare height under the rows
	// Filters: the names in one column, the check boxes left of theirs and the Board filter's
	// icon left of it, the list after its name
	xIconGroup* filters = grpSnd[SND_GRP_BOARD] = new xIconGroup(":/images/grp-filters.png", tr("Filters"));
	QGridLayout* fg = new QGridLayout(filters);
	QLabel* ico = new QLabel;
	ico->setPixmap(QIcon(":/images/board-filter.png").pixmap(16, 16));
	fg->addWidget(ico, 0, 0, Qt::AlignCenter);
	fg->addWidget(new QLabel(tr("Board filter")), 0, 1);
	fg->addWidget(fieldPair(cbBoard, btnOwn[SND_GRP_BOARD], true), 0, 2);
	QList<xCutPick> cuts = cut_picks();
	QCheckBox** chk[2] = {&chkLowCut, &chkHighCut};	// CUT_*
	for (int i = 0; i < 2; i++) {
		*chk[i] = new QCheckBox;
		QLabel* lab = new QLabel(cuts[i].name);
		(*chk[i])->setToolTip(cuts[i].tip);
		lab->setToolTip(cuts[i].tip);
		label_for(lab, *chk[i]);
		// as wide as its box, no gap for a text after it: its middle under the icon's
		QStyleOptionButton opt;
		opt.initFrom(*chk[i]);
		QRect box = (*chk[i])->style()->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, *chk[i]);
		(*chk[i])->setFixedWidth(box.right() + 1);
		fg->addWidget(*chk[i], i + 1, 0, Qt::AlignCenter);
		fg->addWidget(lab, i + 1, 1, 1, 2);
	}
	fg->setColumnStretch(2, 1);
	fg->setRowStretch(3, 1);
	QHBoxLayout* row = new QHBoxLayout;
	row->addWidget(stereo, 1);
	row->addWidget(filters, 1);
	ui.verticalLayout_43->insertLayout(1, row);
	for (QComboBox* box : {cbPsgLay, cbBoard})
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::sndOwnShow);
	// over the groups, the page's own switch: off, nothing is worked out, and the rest greys
	chkSndOn = new QCheckBox(tr("Emulate sound"));
	QLabel* hint = new QLabel(tr("If off, no sound, less CPU"));
	QFont fnt = hint->font();
	fnt.setItalic(true);
	hint->setFont(fnt);
	label_for(hint, chkSndOn);
	QHBoxLayout* top = new QHBoxLayout;
	top->addWidget(chkSndOn);
	top->addSpacing(12);
	top->addWidget(hint);
	top->addStretch(1);
	ui.verticalLayout_43->insertLayout(0, top);
	connect(chkSndOn, &QCheckBox::toggled, this, &SetupWin::soundPageOn);
}

// the Sound page under Emulate sound, greyed while it is off
void SetupWin::soundPageOn(bool on) {
	QLayout* page = ui.verticalLayout_43;
	for (int i = 1; i < page->count(); i++) {
		QLayoutItem* it = page->itemAt(i);
		if (it->widget()) it->widget()->setEnabled(on);
		QLayout* sub = it->layout();
		for (int k = 0; sub && (k < sub->count()); k++)
			if (sub->itemAt(k)->widget()) sub->itemAt(k)->widget()->setEnabled(on);
	}
}

// the machine's lists as they stand: the marked value is the Machine spec pick
xSndPicks SetupWin::ownPicks() {
	xSndPicks res = {getRFIData(cbOwnLay), getRFIData(cbOwnBoard)};
	if (res.lay == conf.zx->ts->chipA->stereo) res.lay = LAY_MACHINE;
	if (res.board == conf.zx->beepType) res.board = BOARD_MACHINE;
	return res;
}

// the machine's own picks as the lists stand, and the Sound page's marks with them
void SetupWin::sndOwnShow() {
	if (!grpSnd[SND_GRP_BOARD] || !ownLayNote) return;		// still being built
	sndGroupTitles();
	Computer* comp = conf.zx;
	int spec = comp->ts->chipA->stereo;
	int sboard = comp->beepType;
	int glay = getRFIData(cbPsgLay);
	int gboard = getRFIData(cbBoard);
	// the first item names the Sound page's pick; what it gives this machine is the note's
	QString spectxt = tr("Machine spec");
	cbOwnLay->setItemText(0, two_part(tr("Global setting"), (glay == LAY_MACHINE) ? spectxt : psg_lay_name(glay)));
	cbOwnBoard->setItemText(0, two_part(tr("Global setting"), (gboard == BOARD_MACHINE) ? spectxt : board_type_name(gboard)));
	int olay = getRFIData(cbOwnLay);
	int oboard = getRFIData(cbOwnBoard);
	ownLayNote->setText((olay != SND_GLOBAL) ? QString()
		: tr("Result: %0").arg(own_pick_name(glay, spec, psg_lay_name)));
	ownBoardNote->setFull((oboard != SND_GLOBAL) ? QString()
		: tr("Result: %0").arg(own_pick_name(gboard, sboard, board_type_name)));
	// the marks: this machine as its lists have it, the others as their files do
	QList<xSndOwnRow> macs;
	const xMachine* mac = xm_find(conf.macId);
	if (mac && (comp->hw->id != HW_ZXNEXT))
		macs << xSndOwnRow{QString::fromLocal8Bit(mac->name.c_str()), ownPicks(), spec, sboard};
	macs << sndOthers;
	for (int grp = SND_GRP_LAY; grp <= SND_GRP_BOARD; grp++) {
		sndOwnTips[grp].clear();
		for (const xSndOwnRow& m : macs) {
			if (!snd_owns_grp(m.snd, grp)) continue;
			sndOwnTips[grp] << QString("%0: %1").arg(m.name, (grp == SND_GRP_BOARD)
				? own_pick_name(m.snd.board, m.specBoard, board_type_name) : own_pick_name(m.snd.lay, m.specLay, psg_lay_name));
		}
		int n = sndOwnTips[grp].size();
		btnOwn[grp]->setVisible(n > 0);
		btnOwn[grp]->setText(QString::number(n));
		btnOwn[grp]->setToolTip(tr("Overridden, click to reset:") + "\n" + sndOwnTips[grp].join("\n"));
	}
}

// The Sound page's groups name what the machine shown has: its own pick or the list's. No
// order with no PSG, nor on the Next, whose software sets it
void SetupWin::sndGroupTitles() {
	if (!grpSnd[SND_GRP_BOARD] || !ownLayNote) return;		// still being built
	Computer* comp = conf.zx;
	bool noLay = (getRFIData(cbPsgCount) == PSG_NONE) || (comp->hw->id == HW_ZXNEXT);
	int lay = snd_heard(getRFIData(cbOwnLay), getRFIData(cbPsgLay), comp->ts->chipA->stereo);
	int board = snd_heard(getRFIData(cbOwnBoard), getRFIData(cbBoard), comp->beepType);
	grpSnd[SND_GRP_LAY]->setText(noLay ? tr("Stereo") : tr("Stereo (current: %0)").arg(psg_lay_name(lay)));
	grpSnd[SND_GRP_BOARD]->setText(tr("Filters (board: %0)").arg(board_type_name(board)));
}

// the other machines with picks of their own, as their files have them (the Next's are
// dropped as it is read: mac_next_drop)
void SetupWin::sndOthersRead() {
	sndOthers.clear();
	for (const xMachine& m : xm_list()) {
		if ((m.id == conf.macId) || ((m.snd.lay == SND_GLOBAL) && (m.snd.board == SND_GLOBAL))) continue;
		sndOthers.append({QString::fromLocal8Bit(m.name.c_str()), m.snd, m.psgStereo, m.beepType});
	}
}

// a list's value on the Sound page set for every machine, their own picks of it dropped;
// asked first, as it is done at once, past Cancel
void SetupWin::sndResetOwn(int grp) {
	bool board = (grp == SND_GRP_BOARD);
	QString val = (board ? cbBoard : cbPsgLay)->currentText();
	QStringList lines;
	for (const QString& tip : sndOwnTips[grp]) lines << tip.toHtmlEscaped();
	QString msg = (board ? tr("Reset the board filter of all machines to <b>%0</b> now?")
		: tr("Reset the PSG stereo of all machines to <b>%0</b> now?")).arg(val.toHtmlEscaped())
		+ "<br>" + tr("The settings below are replaced, and Cancel will not undo it:")
		+ "<br><br>" + lines.join("<br>");
	if (!areSure(msg.toUtf8().constData(), true)) return;
	if (board) conf.snd.all.board = getRFIData(cbBoard);
	else conf.snd.all.lay = getRFIData(cbPsgLay);
	xm_snd_drop_own(grp);		// heard at once
	saveConfig();
	sndOthersRead();
	(board ? cbOwnBoard : cbOwnLay)->setCurrentIndex(0);
	mach_box_names(ui.machbox);		// a machine with nothing else of the user's loses its mark
	updateMachineButtons();
	sndOwnShow();
}

void opt_fill_psg_boxes(QComboBox* cbcount, QComboBox* cbtype, QComboBox* cbfrq) {
	cbcount->clear();
	cbcount->addItem(QIcon(":/images/cancel.png"),"None",PSG_NONE);
	cbcount->addItem("Fuller Box",PSG_FULLER);
	cbcount->addItem(QString::fromUtf8("×1 - AY/YM"),PSG_ONE);
	cbcount->addItem(QString::fromUtf8("×2 - TurboSound"),PSG_TS);
	cbcount->addItem(QString::fromUtf8("×2 - TurboSound FM"),PSG_TSFM);
	cbcount->addItem(QString::fromUtf8("×3 - ZX Next"),PSG_NEXT);
	cbtype->clear();
	cbtype->addItem(QIcon(":/images/MicrochipLogo.png"),find_chip_type(SND_AY)->name,SND_AY);
	cbtype->addItem(QIcon(":/images/YamahaLogo.png"),find_chip_type(SND_YM)->name,SND_YM);
	cbtype->addItem(QIcon(":/images/YamahaLogo.png"),find_chip_type(SND_YM2203)->name,SND_YM2203);
	cbfrq->clear();
	for (size_t i = 0; i <= sizeof(psgFrqTab) / sizeof(psgFrqTab[0]); i++)
		cbfrq->addItem(QString());	// Auto and the presets, filled in by chapsg()
}

// frequency items are "<mhz> - machines", so cut the comment off

double opt_get_psg_frq(QComboBox* box) {
	double frq = box->currentText().section(' ', 0, 0).toDouble();
	if ((frq < 0.1) || (frq > 10.0)) frq = 0.0;	// 0 : chip default
	return frq;
}

void opt_set_psg_frq(QComboBox* box, double frq) {
	for (int i = 0; i < box->count(); i++) {
		if (box->itemText(i).section(' ', 0, 0).toDouble() == frq) {
			box->setCurrentIndex(i);
			return;
		}
	}
	box->setCurrentText(QString::number(frq, 'g', 7));
}

// The machine's devices, made here rather than in the .ui: they live in the
// device pop-ups on the Machine page, which are built in code.
void SetupWin::makeDevWidgets() {
	cbTapeAuto = new QCheckBox;
	cbTapeRewind = new QCheckBox;
	cbTapeSet = new QCheckBox;
	cbTapeFast = new QCheckBox;
	cbTapeFlash = new QCheckBox;
	cbTapeEdge = new QCheckBox;
	bdtbox = new QCheckBox;
	a80box = new QCheckBox;
	b80box = new QCheckBox;
	c80box = new QCheckBox;
	d80box = new QCheckBox;
	adsbox = new QCheckBox;
	bdsbox = new QCheckBox;
	cdsbox = new QCheckBox;
	ddsbox = new QCheckBox;
	gsrbox = new QCheckBox;
	ratWheel = new QCheckBox;
	cbSwapButtons = new QCheckBox;
	diskTypeBox = new QComboBox;
	cbBoot = new QComboBox;
	cbFlpInterleave = new QComboBox;
	hiface = new QComboBox;
	hm_type = new QComboBox;
	hs_type = new QComboBox;
	sdrvBox = new QComboBox;
	cbScanTab = new QComboBox;
	cbCpuTurbo = new QComboBox;
	cbPsgCount = new QComboBox;
	cbPsgCount->setObjectName("psgBox");	// for the control port
	cbPsgType = new QComboBox;
	cbPsgFrq = new QComboBox;
	// the machine's own sound picks over the Sound page's (the texts: sndOwnShow, own_mark_spec)
	cbOwnLay = new QComboBox;
	lay_fill_box(cbOwnLay, true);
	two_part_box(cbOwnLay, false);
	cbOwnBoard = new QComboBox;
	board_fill_box(cbOwnBoard, true);
	two_part_box(cbOwnBoard, true);
	cbOwnLay->setObjectName("ownLayBox");
	cbOwnBoard->setObjectName("ownBoardBox");
	for (QComboBox* box : {cbOwnLay, cbOwnBoard}) {
		// a stray wheel would take the machine off the Sound page: it neither changes the list nor focuses it
		new xWheelGuard(box);
		box->setFocusPolicy(Qt::StrongFocus);
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::sndOwnShow);
	}
	// a note under each: empty, it keeps its line. The Machine page's asks for no width
	ownBoardNote = new xElideLabel;
	ownLayNote = new QLabel;
	for (QLabel* note : QList<QLabel*>{ownBoardNote, ownLayNote}) {
		QFont nfnt = note->font();
		nfnt.setItalic(true);
		note->setFont(nfnt);
		note->setMinimumHeight(QFontMetrics(nfnt).height());
	}
	foreach(QComboBox* box, QList<QComboBox*>() << cbPsgCount << cbPsgType << cbPsgFrq) {
		box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		box->setMinimumContentsLength(8);
	}
	cbPsgFrq->setEditable(true);
	cbPsgFrq->setInsertPolicy(QComboBox::NoInsert);
	sldTapeSpeed = new xSlider;
	sldTapeSpeed->setRange(95, 105);
	sldTapeSpeed->setPageStep(1);
	sldTapeSpeed->setValue(100);
	sldTapeSpeed->setTickInterval(1);
	sldSensitivity = new xSlider;
	sldSensitivity->setRange(100, 1900);
	sldSensitivity->setSingleStep(10);
	sldSensitivity->setPageStep(100);
	sldSensitivity->setValue(1000);
	sldSensitivity->setTickInterval(100);
	foreach(QSlider* sld, QList<QSlider*>() << sldTapeSpeed << sldSensitivity) {
		sld->setOrientation(Qt::Horizontal);
		sld->setTickPosition(QSlider::TicksBelow);
	}
	labTapeSpeedVal = new QLabel("100%");
	labTapeSpeedVal->setMinimumWidth(34);
	labPsgMhz = new QLabel("MHz");
}

// Source, Screenshots' and Recording's: the machine's frame or the window's picture
static QComboBox* src_box(const QString& tip) {
	QComboBox* box = new QComboBox;
	box->addItem(SetupWin::tr("RAW frame"), VREC_SRC_PICTURE);
	box->addItem(SetupWin::tr("Screen"), VREC_SRC_SCREEN);
	box->setToolTip(tip);
	// no GL view: nothing to read the window back from
	if (!conf.vid.gl) box->setItemData(1, 0, Qt::UserRole - 1);
	return box;
}

static QComboBox* scale_box(int most, const QString& tip) {
	QComboBox* box = new QComboBox;
	for (int n = 1; n <= most; n++)
		box->addItem(QString("Scale x%0").arg(n), n);
	box->setToolTip(tip);
	return box;
}

// A file name template's keys, a rich tooltip that is a list. nobr: Qt wraps a
// rich tooltip at its own width, and a key is one line.
static QString name_tip(const QString& more) {
	return SetupWin::tr("<nobr><b>%d</b> date, 20260929</nobr><br><nobr><b>%t</b> time, 153012</nobr><br>"
		"<nobr><b>%image</b> the image in use, else the machine</nobr><br><nobr><b>%machine</b> the machine</nobr>") + more;
}

// the main window's, where the shots and the video are taken
static qreal main_dpr(QWidget* dlg) {
	QWidget* w = dlg->parentWidget() ? dlg->parentWidget()->window() : dlg;
	return w->devicePixelRatioF();
}

// device pixels of a span (vidFit's px..ph) inside a room of size
static int shown_span(int pos, int len, int size) {
	return qMin(pos + len, size) - qMax(pos, 0);
}

SetupWin::SetupWin(QWidget* par):QDialog(par) {
	setModal(true);
	ui.setupUi(this);
	machColMin = ui.machButtons->maximumWidth();
	appColMin = ui.appButtons->maximumWidth();
	makeDevWidgets();
	// the system's own menu bar (macOS, a global menu) is never hidden: View has no item either
	QMainWindow* mwin = par ? qobject_cast<QMainWindow*>(par->window()) : nullptr;
	if (mwin && mwin->menuBar()->isNativeMenuBar()) {
		ui.cbMenuBar->hide();
		ui.labMenuBar->hide();
	}
	// a .ui iconset holds a single pixmap, which the title bar would have
	// to downscale; the application icon carries every drawn
	// size instead. It has to be set explicitly: an unset icon is inherited
	// from the parent window, which wears the pause icon while this dialog
	// is open.
	setWindowIcon(QGuiApplication::windowIcon());

	spaceLedIcon(ui.cbKeysLed);
	spaceLedIcon(ui.cbJoyLed);
	spaceLedIcon(ui.cbMouseLed);
	spaceLedIcon(ui.cbTapeLed);
	spaceLedIcon(ui.cbDiskLed);
	spaceLedIcon(ui.cbFpsLed);
	spaceLedIcon(ui.cbHaltLed);
	spaceLedIcon(ui.cbClockLed);
	spaceLedIcon(ui.cbMessage);
	spaceLedIcon(ui.cbSnowNote);
	spaceLedIcon(ui.cbFadeLed);
	ui.icoOsdIcons->setPixmap(QIcon(":/images/scale.png").pixmap(LED_ICON_SIZE, LED_ICON_SIZE));
	ui.icoOsdIcons->setContentsMargins(0, 0, 2, 0);		// under the boxes' icons, see fitWidths
	ui.cbOsdIcons->addItem("Auto (follow scale)", 0);
	ui.cbOsdIcons->addItem("16 x 16", 16);
	ui.cbOsdIcons->addItem("24 x 24", 24);
	ui.icoStyle->setPixmap(QIcon(":/images/palette.png").pixmap(LED_ICON_SIZE, LED_ICON_SIZE));
	ui.icoOsdFont->setPixmap(QIcon(":/images/font.png").pixmap(LED_ICON_SIZE, LED_ICON_SIZE));
	connect(ui.tbOsdFont, &QToolButton::clicked, this, &SetupWin::selectOsdFont);
	connect(ui.tbOsdFontDef, &QToolButton::clicked, this, [this]() {
		osdFnt.clear();
		showOsdFont();
	});
	// the notice is the window's, for every machine: one place for it
	QWidget* snowRow[] = {ui.cbSnow, ui.nam_cbSnow, ui.lab_cbSnow};
	for (QWidget* w : snowRow)
		w->setToolTip("The snow notice is set in\nOptions > Appearance > Configure indicators");

	rseditor = new xRomsetEditor(this);
	rseditor->setModal(true);
	rsmodel = new xRomsetModel();
	ui.tvRomset->setModel(rsmodel);

	layeditor = new QDialog(this);
	layUi.setupUi(layeditor);
	layeditor->setModal(true);

	kedit = new xKeyEditor(this);

	int i;
	fill_machine_list(ui.machbox);

	for (i = 1; i <= 6; i++)
		ui.cbScale->addItem(QString("Scale x%0").arg(i), i);

	resTarget = RES_128;
	resGroup = new QButtonGroup(this);
	connect(resGroup, QOverload<QAbstractButton*>::of(&QButtonGroup::buttonClicked), this,
		[this](QAbstractButton* btn) {resTarget = resGroup->id(btn);});

	ui.tvRomset->setColumnWidth(0,50);
	ui.tvRomset->setColumnWidth(1,200);
	ui.tvRomset->setColumnWidth(2,70);
	ui.tvRomset->setColumnWidth(3,70);
	ui.tvRomset->setColumnWidth(4,70);
// video
	std::map<std::string,int>::iterator it;
	for (it = shotFormat.begin(); it != shotFormat.end(); it++) {
		// the key is the config value, the label is the format name as it is written
		QString key = QString::fromStdString(it->first);
		ui.ssfbox->addItem((key == "hobeta") ? QString("Hobeta") : key.toUpper(), key);
	}
	cbShotSrc = src_box(tr("RAW frame: the machine's picture, no shader\nScreen: the picture as the window shows it, shader and all"));
	cbShotScale = scale_box(SHOT_SCALE_MAX, tr("x1: one screen pixel per machine pixel.\nHi-res keeps every pixel, lines doubled"));
	ui.horizontalLayout_3->insertWidget(0, cbShotSrc);
	ui.horizontalLayout_3->insertWidget(1, cbShotScale);
	labShotSize = new QLabel;
	labShotSize->setAlignment(Qt::AlignCenter);
	ui.ssColumn->insertWidget(1, labShotSize);
	// rows spread over a taller group would leave the column's behind
	ui.horizontalLayout_22->setAlignment(ui.gridLayout_3, Qt::AlignTop);
	foreach(QComboBox* box, QList<QComboBox*>() << cbShotSrc << cbShotScale << ui.ssfbox)
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showShotSize);
	connect(ui.ssNoBord, &QCheckBox::toggled, this, &SetupWin::showShotSize);
	connect(ui.bszsld, &QSlider::valueChanged, this, &SetupWin::showShotSize);
	connect(ui.cbScale, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showShotSize);
	connect(ui.cbFullscreen, &QCheckBox::toggled, this, &SetupWin::showShotSize);
	// Keep ratio and Integer scale in one list: a stretched picture has no scale to keep whole
	static const struct {int fit; const char* name; const char* tip;} fits[] = {
		{FIT_STRETCH, QT_TR_NOOP("Stretch"), QT_TR_NOOP("Stretches to fill the window")},
		{FIT_KEEP, QT_TR_NOOP("Keep ratio"), QT_TR_NOOP("Keeps the shape")},
		{FIT_INT, QT_TR_NOOP("Integer scale"), QT_TR_NOOP("Uses the largest whole scale that fits")},
	};
	for (auto& f : fits) {
		ui.cbFit->addItem(tr(f.name), f.fit);
		ui.cbFit->setItemData(ui.cbFit->count() - 1, tr(f.tip), Qt::ToolTipRole);
	}
	connect(ui.cbFit, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showShotSize);
	connect(ui.cbSideFill, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showShotSize);
	leShotName = new QLineEdit;
	leShotName->setPlaceholderText(SHOT_NAME_DEF);
	leShotName->setToolTip(name_tip(tr("<br><nobr><b>%n</b> number, 001 on</nobr>")));
	ui.gridLayout_3->addWidget(new QLabel(tr("Name")), 2, 0);
	ui.gridLayout_3->addWidget(leShotName, 2, 1);
	ui.cbContPattern->addItem("No contention", CONT_NONE);
	ui.cbContPattern->addItem("Ferranti (48K, 128K, +2)", CONT_PATA);
	ui.cbContPattern->addItem("Amstrad (+2A, +3)", CONT_PATB);
	ui.cbFloatBus->addItem("None", FBUS_NONE);
	ui.cbFloatBus->addItem("Ferranti ULA", FBUS_ULA);
	ui.cbFloatBus->addItem("Amstrad gate array", FBUS_ASIC);
	ui.cbFloatBus->addItem("Port #FF (clones)", FBUS_ATTR);
	ui.cbEarBack->addItem("Issue 3", EAR_ISSUE3);
	ui.cbEarBack->addItem("Issue 2", EAR_ISSUE2);
	ui.cbEarBack->addItem("Nothing", EAR_NONE);
	{
		static const char* names[] = {"black", "stretched edges", "mirror", "letterbox"};
		for (int i = 0; i < SFILL_ITEMS; i++) {
			const int item = sfillItems[i];
			QString nam = names[item & ~SFILL_BORDER];
			if ((i > 0) && !(item & SFILL_BORDER) && (sfillItems[i - 1] & SFILL_BORDER))
				ui.cbSideFill->insertSeparator(ui.cbSideFill->count());
			if (item & SFILL_BORDER) {
				nam.prepend("Border + ");
			} else {
				nam[0] = nam[0].toUpper();
			}
			ui.cbSideFill->addItem(nam, item);
		}
	}
	makeFillPopup();
	makeBezelPopup();
	// (the Picture group's rows stand in another order than the form lists them: Tab goes
	// down the left column, then down the right one)
	{
		QWidget* const order[] = {ui.cbFit, ui.bszsld, ui.cbSideFill, ui.tbSideFill, ui.cbShader, ui.tbDisplay,
			ui.cbBezel, ui.tbBezel, ui.cbPalPreset, ui.tbPalEdit, ui.tbPalRestore,
			ui.cbScale, ui.cbFullscreen, ui.cbVSync, ui.cbFlatScreen, ui.cbFrameSkip, ui.grayscale};
		for (size_t i = 1; i < sizeof(order) / sizeof(order[0]); i++)
			QWidget::setTabOrder(order[i - 1], order[i]);
	}
	ui.bszsld->setMaximum(VID_BRD_OVERSCAN);	// one tick per border size
	ui.sldSpeed->setMaximum(XSPD_MAX);		// one tick per step of the overclock scale
	ui.cbCpuFrq->addItem("3.5 MHz");
	ui.cbCpuFrq->addItem("3.5469 MHz");
	cbCpuTurbo->addItem(QString::fromUtf8("×1 (no turbo)"), "1");
	cbCpuTurbo->addItem(QString::fromUtf8("×1, ×2"), "1,2");
	cbCpuTurbo->addItem(QString::fromUtf8("×1, ×2, ×4"), "1,2,4");

//	ui.cbScanlines->setVisible(false);
	makeDisplay();
	lookToUi();
	// beside the list, only after a load that failed; the load ends a few frames
	// after Apply, so it is looked at again while the window is up
	// it stands where the gear does: a look that did not load has nothing to tune
	ui.pbShaderErr->hide();
	connect(ui.pbShaderErr, &QPushButton::clicked, this, &SetupWin::shaderErrorLog);
	QTimer* shdErrTimer = new QTimer(this);
	shdErrTimer->setInterval(300);
	connect(shdErrTimer, &QTimer::timeout, this, [this]() {
		if (isVisible()) shaderError(QString::fromStdString(conf.vid.shdError));
	});
	shdErrTimer->start();
	fillPalettes();
	paleditor = new xPalEditor(this);
	paleditor->setModal(true);
	ui.cbNoflicMode->addItem("2-frames (fullscreen)", AF_2C_FULL);
	ui.cbNoflicMode->addItem("2-frames (adaptive)", AF_2C_ADAPTIVE);
	ui.cbNoflicMode->addItem("3-frames (fullscreen)", AF_3C_FULL);
	ui.cbNoflicMode->addItem("2-/3-frames (adaptive)", AF_3C_ADAPTIVE);
// emulation
	ui.cbRunAhead->addItem("Off", 0);
	ui.cbRunAhead->addItem("1", 1);
	ui.cbRunAhead->addItem("2", 2);
	for (int i = 0; xtime_slow_steps[i]; i++)
		ui.cbSlowmo->addItem(QString("1/%0").arg(xtime_slow_steps[i]), xtime_slow_steps[i]);
	for (int i = 0; xtime_ffwd_steps[i]; i++)
		ui.cbFfwd->addItem(QString::fromUtf8("\u00d7%0").arg(xtime_ffwd_steps[i]), xtime_ffwd_steps[i]);
	for (int f : {15, 30, 50, 60})
		ui.cbFastFps->addItem(QString::number(f), f);
	ui.cbFastFps->setValidator(new QIntValidator(1, 100, ui.cbFastFps));
	ui.cbFastFps->setInsertPolicy(QComboBox::NoInsert);
	ui.cbFastPic->addItem("Raster", FPIC_RASTER);
	ui.cbFastPic->setItemData(0, "The normal picture: drawn line by line,\nas at normal speed", Qt::ToolTipRole);
	ui.cbFastPic->addItem("Memory dump", FPIC_WHOLE);
	ui.cbFastPic->setItemData(1, "A simplified picture: video memory\nat a frame end, no multicolor", Qt::ToolTipRole);
	// A few percent of speed is not worth a choice nobody can make: the list is hidden,
	// fast.picture in the config still sets it and Apply keeps what it holds
	ui.cbFastPic->setVisible(false);
	for (QComboBox* box : {ui.cbSlowmoKey, ui.cbFfwdKey, ui.cbFastKey}) {
		box->addItem("Toggle", XHOLD_TOGGLE);
		box->addItem("Hold", XHOLD_HOLD);
		box->addItem("Tap or hold", XHOLD_HYBRID);
	}
	// the rewind's own settings mean nothing while it is off
	for (QWidget* w : {(QWidget*)ui.sbRewStep, (QWidget*)ui.labRewStep, (QWidget*)ui.sbRewSecs, (QWidget*)ui.labRewSecs})
		connect(ui.cbRewind, &QCheckBox::toggled, w, &QWidget::setEnabled);
	// a port means nothing while its server is off
	connect(ui.cbControl, &QCheckBox::toggled, ui.sbPort, &QWidget::setEnabled);
	connect(ui.cbDezog, &QCheckBox::toggled, ui.sbDezogPort, &QWidget::setEnabled);
// sound
	i = 0;
	while (sndTab[i].name) {
		ui.outbox->addItem(QString::fromLocal8Bit(sndTab[i].name));
		i++;
	}
	ui.ratbox->addItem("Auto",0);		// the device's own rate, filled in by start()
	for (i = 0; sndRateTab[i]; i++) {
		ui.ratbox->addItem(QString::number(sndRateTab[i]), sndRateTab[i]);
	}
	opt_fill_psg_boxes(cbPsgCount, cbPsgType, cbPsgFrq);
	makeSoundGroup();
	cbPsgCount->setItemDelegate(new xTwoPartDelegate(cbPsgCount));
	cbPsgFrq->setItemDelegate(new xTwoPartDelegate(cbPsgFrq));
	new xTwoPartPainter(cbPsgCount);
	new xTwoPartPainter(cbPsgFrq);
	sdrvBox->addItem("None",SDRV_NONE);
	sdrvBox->addItem("Covox only",SDRV_COVOX);
	sdrvBox->addItem("Soundrive 1.05 mode 1",SDRV_105_1);
	sdrvBox->addItem("Soundrive 1.05 mode 2",SDRV_105_2);
// flp
	diskTypeBox->addItem("None",DIF_NONE);
	diskTypeBox->addItem("Beta Disk (WD1793)",DIF_BDI);
	diskTypeBox->addItem("+3 (uPD765)",DIF_P3DOS);
	ui.cbAutorun->addItem("Run opened media", AR_RUN);
	ui.cbAutorun->addItem("Mount opened media", AR_MOUNT);
	ui.cbAutorun->addItem("Ask to run or mount", AR_ASK);
	// the order flp_format_trk_buf() lays the 16 sectors out in, for each value
	cbFlpInterleave->addItem("1, 9, 2, 10, 3… (TR-DOS)", 8);
	cbFlpInterleave->addItem("1, 2, 3, 4, 5… (in a row)", 1);
	cbFlpInterleave->addItem("1, 3, 5, 7, 9…", 2);
	cbFlpInterleave->addItem("1, 4, 7, 10, 13…", 3);
	cbFlpInterleave->addItem("1, 5, 9, 13, 2…", 4);
	cbFlpInterleave->addItem("1, 6, 11, 16, 2…", 5);
	cbFlpInterleave->addItem("1, 7, 13, 2, 8…", 6);
	cbFlpInterleave->addItem("1, 8, 15, 2, 9…", 7);
// hdd
	hiface->addItem("None",IDE_NONE);
	hiface->addItem("NemoIDE",IDE_NEMO);
	hiface->addItem("NemoIDE A8",IDE_NEMOA8);
	hiface->addItem("NemoIDE (ZX Evo)",IDE_NEMO_EVO);
	hiface->addItem("SMUC",IDE_SMUC);
	hiface->setItemData(hiface->count() - 1, tr("As on the original Scorpion, its ports\nwork only while TR-DOS is paged in"), Qt::ToolTipRole);
	hiface->addItem("SMUC 2.x",IDE_SMUC2);
	hiface->setItemData(hiface->count() - 1, tr("On home-made boards, the same ports\nwork in any ROM"), Qt::ToolTipRole);
	hiface->addItem("ATM Turbo",IDE_ATM);
	hiface->addItem("Profi",IDE_PROFI);
	hm_type->addItem(QIcon(":/images/cancel.png"),"Not connected",IDE_NONE);
	hm_type->addItem(QIcon(":/images/hdd.png"),"HDD (ATA)",IDE_ATA);
	hs_type->addItem(QIcon(":/images/cancel.png"),"Not connected",IDE_NONE);
	hs_type->addItem(QIcon(":/images/hdd.png"),"HDD (ATA)",IDE_ATA);
// input
	// the pads have a window of their own, live; this only says what is in it
	{
		xIconGroup* grp = new xIconGroup(":/images/gamepad.png", tr("Gamepads"));
		QGridLayout* grd = new QGridLayout(grp);
		grd->setColumnStretch(1, 1);
		for (int i = 0; i < 2; i++) {
			padSum[i] = new QLabel;
			grd->addWidget(new QLabel(tr("Player %0").arg(i + 1)), i, 0);
			grd->addWidget(padSum[i], i, 1);
		}
		cbPadFiles = new QCheckBox(tr("Game bindings"));
		QLabel* lab = new QLabel(tr("Player 1 uses a .pad named after the image, until the next one"));
		QFont fnt = lab->font();
		fnt.setItalic(true);
		lab->setFont(fnt);
		QPushButton* btn = new QPushButton(tr("Gamepads..."));
		connect(btn, &QPushButton::clicked, this, [this]() {
			emit s_padwin();	// returns when the window is closed
			padSummary();
			joyRows(false);
		});
		grd->addWidget(btn, 2, 0, 1, 2, Qt::AlignLeft);
		// a row of its own, so the players' column keeps its width
		QHBoxLayout* gbox = new QHBoxLayout;
		gbox->setSpacing(12);
		gbox->addWidget(cbPadFiles);
		gbox->addWidget(lab, 1);
		grd->addLayout(gbox, 3, 0, 1, 2);
		ui.verticalLayout_2->addWidget(grp);
		ui.verticalLayout_2->addStretch(1);
	}
	// Keymap and Typing: short lists, and what the pick does beside each
	// (connected before they are filled, so the first fill writes the notes too)
	{
		QLabel* kmNote = new QLabel;
		QLabel* tyNote = new QLabel;
		QLabel* baNote = new QLabel;
		QLabel* ghNote = new QLabel;
		for (QLabel* lab : {kmNote, tyNote, baNote, ghNote}) {
			QFont fnt = lab->font();
			fnt.setItalic(true);
			lab->setFont(fnt);
		}
		ui.gridLayout_21->addWidget(kmNote, 1, 2);
		ui.gridLayout_21->addWidget(tyNote, 2, 2);
		// 48 BASIC's keys: keywords or letters (basictype.h)
		cbBasicType = new QComboBox;
		cbBasicType->setToolTip(BASICTYPE_TIP);
		cbBasicType->setSizeAdjustPolicy(QComboBox::AdjustToContents);
		ui.gridLayout_21->addWidget(new QLabel(tr("48 BASIC")), 3, 0);
		ui.gridLayout_21->addWidget(cbBasicType, 3, 1);
		ui.gridLayout_21->addWidget(baNote, 3, 2);
		connect(cbBasicType, QOverload<int>::of(&QComboBox::currentIndexChanged), baNote, [this, baNote]() {
			baNote->setText(getRFIData(cbBasicType) ? tr("P types p, and words become keywords at Enter")
				: tr("P types PRINT, as on the Spectrum"));
		});
		cbBasicType->addItem(tr("Keywords"), 0);
		cbBasicType->addItem(tr("Letters"), 1);
		// Ghosting, below them: the note says what the machine picked on the Machine page does
		cbGhost = new QComboBox;
		cbGhost->setToolTip(tr("Sets whether keys held together can make another\nkey read as pressed"));
		cbGhost->setSizeAdjustPolicy(QComboBox::AdjustToContents);
		ui.gridLayout_21->addWidget(new QLabel(tr("Ghosting")), 4, 0);
		ui.gridLayout_21->addWidget(cbGhost, 4, 1);
		ui.gridLayout_21->addWidget(ghNote, 4, 2);
		auto ghShow = [this, ghNote]() {
			int v = cbGhost->currentData().toInt();
			std::string mid = getRFSData(ui.machbox).toLocal8Bit().data();
			ghNote->setText((v == KBG_OFF) ? tr("Each key reads as pressed only when it is")
				: (xm_ghost_wiring(mid) == KBD_GW_NONE) ? tr("This machine's keyboard never ghosts")
				: (v == KBG_SOLO) ? tr("Three held keys add a fourth, except in netplay")
				: tr("Three held keys add a fourth, as on real machines"));
		};
		connect(cbGhost, QOverload<int>::of(&QComboBox::currentIndexChanged), ghNote, ghShow);
		connect(ui.machbox, QOverload<int>::of(&QComboBox::currentIndexChanged), ghNote, ghShow);
		cbGhost->addItem(tr("Disabled"), KBG_OFF);
		cbGhost->addItem(tr("Off in Netplay"), KBG_SOLO);
		cbGhost->addItem(tr("By machine"), KBG_MACHINE);
		ui.gridLayout_21->setColumnStretch(1, 0);
		ui.gridLayout_21->setColumnStretch(2, 1);
		ui.gridLayout_21->setHorizontalSpacing(12);
		ui.keyMapBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
		ui.typingBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
		// By machine names the keymap of the machine picked on the Machine page
		auto kmShow = [this, kmNote]() {
			QString nam = ui.keyMapBox->currentData().toString();
			std::string mid = getRFSData(ui.machbox).toLocal8Bit().data();
			kmNote->setText((nam == KMAP_MACHINE) ? tr("%1 for this machine").arg(keymap_title(keymap_for_machine(mid)))
				: nam.isEmpty() ? tr("Both Shifts are Caps Shift, both Ctrls Symbol Shift")
				: (nam == KMAP_48K) ? tr("Caps Shift on the left, Symbol Shift on the right")
				: tr("Your own keymap"));
		};
		connect(ui.keyMapBox, QOverload<int>::of(&QComboBox::currentIndexChanged), kmNote, kmShow);
		connect(ui.machbox, QOverload<int>::of(&QComboBox::currentIndexChanged), kmNote, kmShow);
		connect(ui.typingBox, QOverload<int>::of(&QComboBox::currentIndexChanged), tyNote, [this, tyNote]() {
			tyNote->setText(getRFIData(ui.typingBox) ? tr("Shift+; types :, Shift+/ types ?, as on the PC")
				: tr("Shift is Caps Shift with every key, as on the Spectrum"));
		});
		ui.typingBox->addItem("PC Symbols", 1);
		ui.typingBox->addItem("Key Positions", 0);
	}
	cbScanTab->addItem("As the machine has it", 0);
	cbScanTab->addItem("Scanset 1 (XT)", KBD_XT);
	cbScanTab->addItem("Scanset 2 (AT)", KBD_AT);
	cbScanTab->addItem("Scanset 3 (PS/2)", KBD_PS2);
// all
	connect(ui.okbut,SIGNAL(released()),this,SLOT(okay()));
	connect(ui.apbut,SIGNAL(released()),this,SLOT(apply()));
	connect(ui.cnbut,SIGNAL(released()),this,SLOT(reject()));
// machine
	connect(ui.machbox,SIGNAL(currentIndexChanged(int)),this,SLOT(setmszbox(int)));
	connect(ui.tvRomset,SIGNAL(doubleClicked(QModelIndex)),this,SLOT(editRom()));
	// a rom set is the machine's own now, so there is none to add or delete
	connect(rseditor,SIGNAL(complete(xRomFile)),this,SLOT(setRom(xRomFile)));
	connect(ui.tbAddRom,SIGNAL(released()),this,SLOT(addRom()));
	connect(ui.tbEditRom,SIGNAL(released()),this,SLOT(editRom()));
	connect(ui.tbDelRom,SIGNAL(released()),this,SLOT(delRom()));
	connect(ui.tbPreset,SIGNAL(released()),this,SLOT(romPreset()));
	connect(ui.pbResetMachine,SIGNAL(released()),this,SLOT(resetMachine()));
	connect(ui.pbSaveMachine,SIGNAL(released()),this,SLOT(saveMachine()));
	connect(ui.pbDelMachine,SIGNAL(released()),this,SLOT(delMachine()));
	connect(ui.pbCfgExport,SIGNAL(released()),this,SLOT(cfgExport()));
	connect(ui.pbCfgImport,SIGNAL(released()),this,SLOT(cfgImport()));
	connect(ui.pbCfgReset,SIGNAL(released()),this,SLOT(cfgReset()));

	// The settings that define the machine rather than how it is used live in
	// a window of their own. It is the same widgets, moved out of the page -
	// so everything that reads and writes them stays as it is.
	advWin = popOut(ui.advBox, "Machine: Advanced Settings");
	connect(ui.pbAdvMachine, &QPushButton::released, advWin, [this]() {sheet_open(advWin);});

	// the page keeps one button for the ROM set; the slots and the reset
	// target are in this window
	romSetWin = popOut(ui.romBox, "Machine: ROM");
	connect(ui.pbRomSet, &QPushButton::released, romSetWin, [this]() {sheet_open(romSetWin);});

	// the indicators too, and which of them the status bar shows while it is there
	// (fullscreen hides it, and they are over the picture then)
	QLabel* ledNote = new QLabel(tr("Joystick, Mouse, Tape, Disk, FPS and CPU clock go to the status bar if shown"));
	QFont fnt = ledNote->font();
	fnt.setItalic(true);
	ledNote->setFont(fnt);
	ledNote->setWordWrap(true);
	ui.gridLayout_23->addWidget(ledNote, ui.gridLayout_23->rowCount(), 0, 1, 3);
	ui.gbIndicators->setTitle(QString());
	ledWin = popOut(ui.gbIndicators, "Appearance: Indicators");
	connect(ui.pbIndicators, &QPushButton::released, ledWin, [this]() {sheet_open(ledWin);});

	// same for the set file by file: the slots say which file is in which
	// one, this window has the offsets and sizes behind it
	romWin = popOut(ui.romAdvBox, "Machine: ROM Files");
	romWin->resize(620, 340);
	QPushButton* pbExpert = romSetWin->findChild<QDialogButtonBox*>()->addButton(tr("Expert settings"), QDialogButtonBox::ActionRole);
	pbExpert->setIcon(QIcon(":/images/settings.png"));
	pbExpert->setToolTip(tr("Where each file starts, how much of it is read, and where it goes"));
	connect(pbExpert, SIGNAL(released()), this, SLOT(showRomFiles()));
	buildStart();
#ifdef __APPLE__
	ui.cbSingle->hide();		// the system's own way there
#endif
	buildDevices();
	buildRecording();
	buildFolders();
	buildPause();
	buildSaves();
	buildNetwork();
	ui.vidViewGBox->setIcon(":/images/grp-picture.png");
	ui.antiflickerGBox->setIcon(":/images/grp-antiflicker.png");
	ui.groupBox->setIcon(":/images/grp-screenshot.png");
	ui.gbRecording->setIcon(":/images/grp-record.png");
	ui.gbCpu->setIcon(":/images/grp-cpu.png");
	ui.gbUla->setIcon(":/images/grp-ula.png");
	ui.gbBoard->setIcon(":/images/grp-board.png");
	ui.sndOutGBox->setIcon(":/images/speaker.png");
	ui.groupBox_12->setIcon(":/images/grp-volumes.png");
// media
	// the file types sit on the page itself, there is room for them now
	ftbox = new xFileTypesBox;
	QGroupBox* ftgrp = new QGroupBox(tr("File types"));
	QVBoxLayout* ftlay = new QVBoxLayout(ftgrp);
	QLabel* fthint = new QLabel(tr("Which machine a snapshot, a tape or a disk is opened on"));
	QFont fthf = fthint->font();
	fthf.setItalic(true);
	fthint->setFont(fthf);
	ftlay->addWidget(fthint);
	ftlay->addWidget(ftbox, 1);
	QPushButton* ftdef = new QPushButton(tr("Restore defaults"));
	ftdef->setToolTip("Every format back to Auto");
	connect(ftdef, &QPushButton::released, ftbox, [this]() {ftbox->defaults();});
	QHBoxLayout* ftbtn = new QHBoxLayout;
	if (fa_able()) {
		QPushButton* ftopen = new QPushButton(tr("Open with Xpeccy+..."));
		ftopen->setObjectName("openWith");		// for the manual's picture
		ftopen->setToolTip("Choose which files open in Xpeccy+\nwhen you double-click them");
		connect(ftopen, &QPushButton::released, this, [this]() {(new xFileAssocWin(this))->open();});
		ftbtn->addWidget(ftopen);
	}
	ftbtn->addStretch(1);
	ftbtn->addWidget(ftdef);
	ftlay->addLayout(ftbtn);
	ui.verticalLayout_29->insertWidget(1, ftgrp, 1);
// video
	connect(ui.pathtb,SIGNAL(released()),this,SLOT(selsspath()));
	connect(ui.bszsld,SIGNAL(valueChanged(int)),this,SLOT(chabsz()));
	connect(ui.sldSpeed,SIGNAL(valueChanged(int)),this,SLOT(chaspd()));
	connect(ui.sldNoflic,SIGNAL(valueChanged(int)),this,SLOT(chaflc()));
	connect(ui.sldSndLatency,SIGNAL(valueChanged(int)),this,SLOT(chasndlat()));
	connect(cbPsgCount,SIGNAL(currentIndexChanged(int)),this,SLOT(chapsg()));
	connect(ui.cbCpuFrq,SIGNAL(currentTextChanged(QString)),this,SLOT(chapsg()));
	connect(ui.cbSnow,SIGNAL(toggled(bool)),this,SLOT(chasnow()));

	connect(ui.layEdit,SIGNAL(released()),this,SLOT(edLayout()));
	connect(ui.layAdd,SIGNAL(released()),this,SLOT(addNewLayout()));
	connect(ui.layDel,SIGNAL(released()),this,SLOT(delLayout()));

	connect(ui.tbPalEdit,SIGNAL(released()),this,SLOT(paledit()));
	connect(ui.tbPalRestore,SIGNAL(released()),this,SLOT(palRestore()));
	connect(ui.cbPalPreset,SIGNAL(currentIndexChanged(int)),this,SLOT(palButtons()));

	for (int i = 0; i < XLL_COUNT; i++)
		ui.cbxLogLevel->addItem(QString(xlog_level_name(i)).toLower(), i);
	connect(ui.tbLogDir,SIGNAL(released()),this,SLOT(selLogDir()));
	connect(ui.tbLogOpen,SIGNAL(released()),this,SLOT(openLogDir()));
	connect(paleditor, SIGNAL(ready()), this, SLOT(palstore()));

	connect(layUi.layName,SIGNAL(textChanged(QString)),this,SLOT(layNameCheck(QString)));
	connect(layUi.lineBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.rowsBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.brdLBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.brdUBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.hsyncBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.vsyncBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.intLenBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.intPosBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.intRowBox,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.sbScrH,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.sbScrW,SIGNAL(valueChanged(int)),this,SLOT(layEditorChanged()));
	connect(layUi.okButton,SIGNAL(released()),this,SLOT(layEditorOK()));
	connect(layUi.cnButton,SIGNAL(released()),layeditor,SLOT(hide()));
// tape
	// flash loading and edge detection only refine fast loading
	connect(cbTapeFast, &QCheckBox::toggled, cbTapeFlash, &QWidget::setEnabled);
	connect(cbTapeFast, &QCheckBox::toggled, cbTapeEdge, &QWidget::setEnabled);
	connect(cbTapeRewind, &QCheckBox::toggled, cbTapeSet, &QWidget::setEnabled);
	connect(sldTapeSpeed, &QSlider::valueChanged, this, [this](int v){
		labTapeSpeedVal->setText(QString("%0%").arg(v));
	});
//tools
	connect(ui.pbFavorites, &QPushButton::clicked, this, [this]() {fav_manage(this);});
// debuga
	portwid = new xPortWatch;		// the same editor the debugger opens itself
	ui.layDbgPorts->addWidget(portwid);
	connect(ui.tbDbgFont,SIGNAL(released()),this,SLOT(selectDbgFont()));
	ui.cbDbgNumbers->addItem("#FFFF", CPU_NUM_HASH);
	ui.cbDbgNumbers->addItem("$FFFF", CPU_NUM_DOLLAR);
	ui.cbDbgNumbers->addItem("FFFFh", CPU_NUM_H);
	ui.cbDbgNumbers->addItem("65535", CPU_NUM_DEC);
	// the arrows step by 2, a typed-in odd value snaps once the field is left
	connect(ui.sbDbgStackOfs, &QAbstractSpinBox::editingFinished, this, [this](){
		ui.sbDbgStackOfs->setValue(ui.sbDbgStackOfs->value() & ~1);
	});
// palette
	QToolButton* tbarr[] = {
		ui.tbDbgChaBG, ui.tbDbgChaFG, ui.tbDbgHeadBG, ui.tbDbgHeadFG,
		/*ui.tbDbgTxtCol, ui.tbDbgWinCol, ui.tbDbgInputBG, ui.tbDbgInputFG,
		ui.tbDbgTableBG, ui.tbDbgTableFG,*/ ui.tbDbgPcBG, ui.tbDbgPcFG,
		ui.tbDbgSelBG, ui.tbDbgSelFG,
		ui.tbDbgBrkFG,
		ui.tbDbgDskIdBG, ui.tbDbgDskIdFG,
		ui.tbDbgDskDataBG, ui.tbDbgDskDataFG,
		ui.tbDbgDskCrcBG, ui.tbDbgDskCrcFG,
		ui.tbDbgFmBG, ui.tbDbgFmFG,
		ui.tbDbgAsmConstFG,
		NULL
	};
	i = 0;
	while (tbarr[i] != NULL) {
		connect(tbarr[i], SIGNAL(released()), this, SLOT(selectColor()));
		connect(tbarr[i], SIGNAL(customContextMenuRequested(QPoint)), this, SLOT(triggerColor()));
		if (tbarr[i]->toolTip().isEmpty())
			tbarr[i]->setToolTip(tr("Right-click resets to the style color"));
		i++;
	}
// profiles manager
	buildSidebar();
	ui.verticalLayout_40->insertWidget(0, ui.tvHotkeys->controls());
	// a row's name and what it says go to its control: a click on them toggles a box
	label_rows(this);
}

// The page in front, as tables show a selection, with a bar in the style's link color.
// Every icon gets the same square, or a narrow one pulls its name to the left.
class xPageItem : public QStyledItemDelegate {
	public:
		xPageItem(QObject* p) : QStyledItemDelegate(p) {}
		QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
			return QSize(QStyledItemDelegate::sizeHint(opt, idx).width(), 32);
		}
		// the selection in the theme's own colors: the native style frames it in its blue
		void paint(QPainter* pnt, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
			QStyleOptionViewItem o(opt);
			initStyleOption(&o, idx);
			bool sel = o.state & QStyle::State_Selected;
			o.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus | QStyle::State_MouseOver);
			if (sel) {
				pnt->fillRect(o.rect, o.palette.color(QPalette::Highlight));
				o.palette.setColor(QPalette::Text, o.palette.color(QPalette::HighlightedText));
				pnt->fillRect(QRect(o.rect.left(), o.rect.top(), 3, o.rect.height()), o.palette.color(QPalette::Link));
			}
			const QWidget* wid = o.widget;
			(wid ? wid->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &o, pnt, wid);
		}
	protected:
		void initStyleOption(QStyleOptionViewItem* opt, const QModelIndex& idx) const override {
			QStyledItemDelegate::initStyleOption(opt, idx);
			opt->decorationSize = opt->widget ? static_cast<const QAbstractItemView*>(opt->widget)->iconSize() : opt->decorationSize;
		}
};

// The pages are a list down the left side: one level, and room for as many as there are.
void SetupWin::buildSidebar() {
	QListWidget* list = ui.pageList;
	list->setItemDelegate(new xPageItem(list));
	// as wide as the longest name: the list measures nothing until it is shown
	int wid = 0;
	for (int i = 0; i < list->count(); i++)
		wid = qMax(wid, list->fontMetrics().horizontalAdvance(list->item(i)->text()));
	list->setFixedWidth(wid + list->iconSize().width() + 36);
	// a page starts level with the list
	for (int i = 0; i < ui.pages->count(); i++) {
		if (QLayout* lay = ui.pages->widget(i)->layout()) {
			QMargins mrg = lay->contentsMargins();
			mrg.setTop(0);
			lay->setContentsMargins(mrg);
		}
	}
	connect(list, &QListWidget::currentRowChanged, ui.pages, &QStackedWidget::setCurrentIndex);
	list->setCurrentRow(0);
}

void SetupWin::okay() {
	apply();
	reject();
}

QIcon color_icon(const QColor& col) {
	QPixmap pxm(16, 16);
	pxm.fill(col);
	return QIcon(pxm);
}

void setToolButtonColor(QToolButton* tb, QString nm, QString dc) {
	QColor col = conf.pal[nm];
	if (!col.isValid()) col = dc;
	if (!col.isValid()) col = QColor(0,0,0,0);	// transparent
	tb->setIcon(color_icon(col));
	tb->setProperty("colorName", nm);
	tb->setProperty("defaultColor", dc);
}

void SetupWin::fillDbgPalette() {
	static const char* names[] = {
		"dbg.header.bg", "dbg.header.txt",
		"dbg.changed.bg", "dbg.changed.txt",
		"dbg.pc.bg", "dbg.pc.txt",
		"dbg.sel.bg", "dbg.sel.txt",
		"dbg.brk.txt",
		"dbg.disk.id.bg", "dbg.disk.id.txt",
		"dbg.disk.data.bg", "dbg.disk.data.txt",
		"dbg.disk.crc.bg", "dbg.disk.crc.txt",
		"dbg.fmaps.bg", "dbg.fmaps.txt",
		"dbg.asm.const.txt",
		NULL
	};
	QToolButton* tb[] = {
		ui.tbDbgHeadBG, ui.tbDbgHeadFG,
		ui.tbDbgChaBG, ui.tbDbgChaFG,
		ui.tbDbgPcBG, ui.tbDbgPcFG,
		ui.tbDbgSelBG, ui.tbDbgSelFG,
		ui.tbDbgBrkFG,
		ui.tbDbgDskIdBG, ui.tbDbgDskIdFG,
		ui.tbDbgDskDataBG, ui.tbDbgDskDataFG,
		ui.tbDbgDskCrcBG, ui.tbDbgDskCrcFG,
		ui.tbDbgFmBG, ui.tbDbgFmFG,
		ui.tbDbgAsmConstFG
	};
	// the default a right click puts back is the same one the emulator starts
	// with, and the same one "System" restores
	for (int i = 0; names[i]; i++)
		setToolButtonColor(tb[i], names[i], dbgPaletteDefault(names[i]));
}

// What a grid's column really needs: the widest cell in it, taking a widget
// pinned to a fixed width at that width rather than at the hint it asks for.
static int gridColWidth(QGridLayout* grid, int col) {
	int wid = 0;
	for (int i = 0; i < grid->count(); i++) {
		int row, cl, rspan, cspan;
		grid->getItemPosition(i, &row, &cl, &rspan, &cspan);
		QWidget* w = grid->itemAt(i)->widget();
		if (w && (cl == col) && (cspan == 1))
			wid = qMax(wid, qMin(w->sizeHint().width(), w->maximumWidth()));
	}
	return wid;
}

// the Hotkeys page, its search ready: the list of keys a user asks for
void SetupWin::startHotkeys() {
	start();
	ui.pageList->setCurrentRow(ui.pages->indexOf(ui.tab_13));
	ui.tvHotkeys->focusFilter();
}

// the key read from the hotkeys as they are, so another preset reads right
static void fullscreenTip(QCheckBox* box) {
	QString key = shortcut_key(XCUT_FULLSCR);
	box->setToolTip(key.isEmpty() ? QString("Fill the screen with the picture")
		: QString("Fill the screen with the picture. %0 does the same").arg(key));
}

// where it was last, this run or the one before; the first time over the main window
// a guest's machine is the host's: its page is not this side's to change
// as is one borrowed from a host after the session: nothing done to it would be kept
void SetupWin::machPageState() {
	const bool guest = np_sync_guest();
	const bool borrowed = !guest && xm_borrowed();
	ui.tab1->setEnabled(!guest && !borrowed);
	ui.pageList->item(ui.pages->indexOf(ui.tab1))->setToolTip(guest ? "Set by the host"
		: borrowed ? "Set by the host. Pick a machine to change it" : QString());
}

void SetupWin::start() {
	fillPages();
	machPageState();
	bool shown = isVisible();
	const QPoint was = conf.win.optPos;	// (show() moves it, and moveEvent keeps that)
	const bool placed = conf.win.optPlaced;
	show();
	if (shown) return;
	// its own size (the pages make it), wholly on a screen: OK under the bottom edge is no good
	place_window(this, QRect(was, size()), PW_CLIENT | PW_KEEPSIZE | PW_FIT | (placed ? 0 : PW_NOPLACE));
}

// kept as it moves: the program may quit with it open
void SetupWin::moveEvent(QMoveEvent* ev) {
	if (!inBench && isVisible()) {
		conf.win.optPos = geometry().topLeft();
		conf.win.optPlaced = true;
	}
	QDialog::moveEvent(ev);
}

// --bench-apply: Ok pressed on the pages as opening Options fills them, nothing shown.
// The bench runs on no sound output and leaves no files behind.
void SetupWin::benchApply() {
	inBench = true;
	fillPages();
	okay();
	inBench = false;
}

// the pages, from the machine and the settings as they stand
void SetupWin::fillPages() {
	Computer* comp = conf.zx;
	pagesMac = conf.macId;
	pagesBorrowed = xm_borrowed();
	pagesGuest = np_sync_guest();
	fillLogPage();
	QStringList ports = serial_ports();
	for (int i = 0; i < 2; i++) {
		uartBox[i]->clear();
		uartBox[i]->addItem(tr("Not connected"), QString());
		if (i == 0) uartBox[i]->addItem(tr("ESP-01 (emulated)"), QString(SERIAL_ESP));
		foreach(QString p, ports) uartBox[i]->addItem(p, p);
		QString cur = serial_name(i);
		int k = uartBox[i]->findData(cur);
		if (k >= 0) {
			uartBox[i]->setCurrentIndex(k);
		} else {
			uartBox[i]->addItem(cur, cur);		// a pipe, or a port unplugged since
			uartBox[i]->setCurrentIndex(uartBox[i]->count() - 1);
		}
	}
	cbEspLan->setChecked(conf.next.espLan);
	cbZifiLan->setChecked(conf.next.espLan);
	ui.tvHotkeys->load();
// machine
	fill_machine_list(ui.machbox);
	fill_machine_list(cbStart);
	// the first rows: the last one, Ask, the last session; then the machines (MS_THIS)
	cbStart->insertItem(0, tr("Last machine used"), -MS_LAST - 1);
	cbStart->insertItem(1, tr("Ask"), -MS_ASK - 1);
	cbStart->insertItem(2, tr("Resume last session"), -MS_RESUME - 1);
	cbStart->setItemData(0, tr("The machine you picked last, not one a file switched to"), Qt::ToolTipRole);
	cbStart->setItemData(2, tr("Starts where you left off, with the\nsame machine, program and media"), Qt::ToolTipRole);
	cbStart->insertSeparator(3);
	cbStart->setMaxVisibleItems(cbStart->count());
	if (conf.macStart == MS_THIS) {
		setRFIndex(cbStart, QString::fromLocal8Bit(conf.macStartId.c_str()), 1);	// gone: it asks
	} else {
		cbStart->setCurrentIndex((conf.macStart == MS_ASK) ? 1 : (conf.macStart == MS_RESUME) ? 2 : 0);
	}
	updateMachineButtons();
	memArmed = false;
	roms = conf.roms;
	resTarget = xm_own_reset();		// the machine's own, not one a snapshot set
	rsmodel->fill(&roms);
	fillRomSlots();
	ui.machbox->setCurrentIndex(ui.machbox->findData(QString::fromLocal8Bit(conf.macId.c_str())));
	setmszbox(ui.machbox->currentIndex());
	// the machine's own size: one a snapshot runs it on lasts the session only
	ui.mszbox->setCurrentIndex(ui.mszbox->findData(xm_own_ram()));
	if (ui.mszbox->currentIndex() < 0) ui.mszbox->setCurrentIndex(ui.mszbox->count() - 1);
	memArmed = true;
	ui.sldSpeed->setMaximum(xspeed_max());	// a board already on turbo has less room
	ui.sldSpeed->setValue(xspeed_get());
	ui.sldSpeed->setEnabled(!comp->rzx.play);	// an rzx is tied to the frame it was taken at
	chaspd();
	ui.cbCpuFrq->setEditText(QString("%0 MHz").arg(comp->cpuFrq, 0, 'g', 6));
	// a list none of the rows has - an edited machine file - gets a row of its
	// own rather than being quietly turned into one of the three
	QString steps = QString::fromStdString(xm_turbo_str(comp));
	while (cbCpuTurbo->count() > CPU_TURBO_ROWS)
		cbCpuTurbo->removeItem(CPU_TURBO_ROWS);
	if (cbCpuTurbo->findData(steps) < 0)
		cbCpuTurbo->addItem(steps, steps);
	setRFIndex(cbCpuTurbo, steps);
	ui.scrpwait->setChecked(comp->flgEM1);
// emulation
	ui.cbLowLat->setChecked(conf.vid.lowLatency);
	setRFIndex(ui.cbRunAhead, conf.emu.runahead, 0);
	setRFIndex(ui.cbSlowmo, conf.emu.slowDiv, 1);
	setRFIndex(ui.cbFfwd, conf.emu.ffMul, 1);
	setRFIndex(ui.cbSlowmoKey, conf.emu.slowHold, XHOLD_HYBRID);
	setRFIndex(ui.cbFfwdKey, conf.emu.ffHold, XHOLD_HYBRID);
	setRFIndex(ui.cbFastKey, conf.emu.fastHold, XHOLD_HYBRID);
	ui.cbFastFps->setEditText(QString::number(conf.emu.fastFps));
	setRFIndex(ui.cbFastPic, conf.emu.fastPic, FPIC_RASTER);
	setRFIndex(cbFolderWrite, (int)conf.fold.rw);
	setRFIndex(cbFolderTrash, (int)conf.fold.trash);
	fillSaves();
	fillNetwork();
	ui.cbRewind->setChecked(conf.emu.rewind.on);
	for (QWidget* w : {(QWidget*)ui.sbRewStep, (QWidget*)ui.labRewStep, (QWidget*)ui.sbRewSecs, (QWidget*)ui.labRewSecs})
		w->setEnabled(conf.emu.rewind.on);
	ui.sbRewStep->setValue(conf.emu.rewind.step);
	ui.sbRewSecs->setValue(conf.emu.rewind.secs);
	fillComboBox(ui.cbStyleSheet, "styles", QStringList() << "*.qss", "System", conf.style.c_str());
	for (int i = 1; i < ui.cbStyleSheet->count(); i++)
		ui.cbStyleSheet->setItemText(i, QFileInfo(ui.cbStyleSheet->itemText(i)).completeBaseName());
	osdFnt = conf.osdFont;
	showOsdFont();
	ui.cbMenuBar->setChecked(conf.win.menubar);
	ui.cbToolBar->setChecked(conf.win.toolbar);
	ui.cbStatusBar->setChecked(conf.win.statusbar);
	ui.cbOnTop->setChecked(conf.win.onTop);
	ui.cbPtrHide->setChecked(conf.win.ptrHide);
	// Input lag, Rewind, Pause and Folders are grids of their own, and
	// columns line up between them only while all are given the same widths.
	// Measure them here, not in the .ui: a style or a font would outgrow a
	// number set there.
	int ctlw = qMax(comboFitWidth(ui.cbRunAhead), qMax(comboFitWidth(ui.cbSlowmo), comboFitWidth(ui.cbFfwd)));
	ctlw = qMax(ctlw, comboFitWidth(ui.cbFastFps));
	ctlw = qMax(ctlw, comboFitWidth(cbFolderWrite));
	for (QComboBox* box : {ui.cbRunAhead, ui.cbSlowmo, ui.cbFfwd, ui.cbFastFps, cbFolderWrite})
		box->setFixedWidth(ctlw);
	// the keys' column: the three key modes alike, the picture's mode and the deleted
	// files as wide as their own text, so neither widens the keys
	int keyw = comboFitWidth(ui.cbFastKey);
	for (QComboBox* box : {ui.cbSlowmoKey, ui.cbFfwdKey, ui.cbFastKey})
		box->setFixedWidth(keyw);
	for (QComboBox* box : {ui.cbFastPic, cbFolderTrash})
		box->setFixedWidth(comboFitWidth(box));
	ui.cbStyleSheet->setFixedWidth(comboFitWidth(ui.cbStyleSheet));
	QGridLayout* emugrid[4] = {ui.gridLayout_lat, ui.gridLayout_rew, gridPause, gridFolders};
	for (int col = 0; col < 2; col++) {
		int wid = 0;
		for (QGridLayout* g : emugrid)
			wid = qMax(wid, gridColWidth(g, col));
		for (QGridLayout* g : emugrid)
			g->setColumnMinimumWidth(col, wid);
	}
	fitWidths();
	// Saves: the numbers alike, as wide as the widest of them asks; the columns
	// as Emulation's, so the names stand in one place on both pages
	int savw = 0;
	for (QSpinBox* sb : {sbQuickKeep, sbExitKeep, sbTimedMin, sbTimedKeep, sbCleanDays})
		savw = qMax(savw, sb->sizeHint().width());
	for (QSpinBox* sb : {sbQuickKeep, sbExitKeep, sbTimedMin, sbTimedKeep, sbCleanDays})
		sb->setFixedWidth(savw);
	for (QGridLayout* g : gridSaves) {
		g->setColumnMinimumWidth(0, qMax(savw, ui.gridLayout_lat->columnMinimumWidth(0)));
		g->setColumnMinimumWidth(1, ui.gridLayout_lat->columnMinimumWidth(1));
	}
// video
	ui.cbFullscreen->setChecked(conf.vid.fullScreen);
	fullscreenTip(ui.cbFullscreen);
	setRFIndex(ui.cbFit, !conf.vid.keepRatio ? FIT_STRETCH : conf.vid.intScale ? FIT_INT : FIT_KEEP);
	fillToUi();
	fillTake();
	bezelToUi();
	bezelTake();
	ui.cbVSync->setChecked(conf.vid.vsync);
	ui.cbFrameSkip->setChecked(conf.vid.frameSkip);
#if !defined(__WIN32) && !defined(__APPLE__)
	// the swaps are the tick here, and only a GL context made with them waiting has them
	ui.cbVSync->setEnabled(conf.vid.gl);
	ui.cbVSync->setToolTip(conf.vid.gl ? "No tearing or judder. Needs a restart" : "Needs OpenGL");
#endif
	setRFIndex(ui.cbScale, conf.vid.scale, 1);	// x2 if the file says something odd
	ui.sldNoflic->setValue(noflic); chaflc();
	ui.cbNoflicMode->setCurrentIndex(noflicMode);
	ui.cbNoflicAhead->setChecked(noflicAhead);
	// the Next's frames cost too much to run more of them than the machine needs
	bool next = (conf.zx->hw->id == HW_ZXNEXT);
	ui.cbNoflicAhead->setEnabled(!next);
	ui.cbNoflicAhead->setToolTip(next ? tr("Running frames ahead is too slow on the ZX Spectrum Next")
		: tr("In adaptive modes, runs ahead to catch flicker as it begins"));
	ui.sbNoflicGamma->setValue(noflicGamma);
	ui.grayscale->setChecked(greyScale);
//	ui.cbScanlines->setChecked(scanlines);
	ui.border4T->setChecked(comp->vid->brdstep & 0x06);
	ui.contMem->setChecked(comp->flgCNTM);
	ui.contIO->setChecked(comp->flgCNTI);
	setRFIndex(ui.cbContPattern, comp->vid->ula->conttype);
	setRFIndex(ui.cbEarBack, comp->earback);
	setRFIndex(ui.cbFloatBus, comp->fbus);
	ui.cbEarlyTiming->setChecked(comp->vid->ula->early);
	ui.cbSnow->setChecked(xm_snow_user());
	ui.cbSnowCrash->setChecked(comp->flgSNOWX);
	ui.cbBeepMic->setChecked(comp->beep->mic);
	chasnow();
	ui.bszsld->setValue(conf.vid.border);
	// the setting is global and stays as it was; only this machine ignores it
	ui.bszsld->setEnabled(comp->vid->brdmin < VID_BRD_OVERSCAN);
	ui.bszsld->setToolTip(ui.bszsld->isEnabled() ? QString() : tr("Set in View > Border for this machine"));
	chabsz();
	ui.pathle->setText(QString::fromStdString(conf.scrShot.dir));
	ui.ssfbox->setCurrentIndex(ui.ssfbox->findData(QString::fromStdString(conf.scrShot.format)));
	ui.scntbox->setValue(conf.scrShot.count);
	ui.sintbox->setValue(conf.scrShot.interval);
	ui.ssNoBord->setChecked(conf.scrShot.noBorder);
	setRFIndex(cbShotSrc, conf.vid.gl ? conf.scrShot.source : VREC_SRC_PICTURE);
	setRFIndex(cbShotScale, conf.scrShot.scale);
	showShotSize();
	leShotName->setText(QString::fromStdString(conf.scrShot.name));
	fillRecording();
	ui.geombox->clear();
	foreach(xLayout lay, conf.layList) {
		ui.geombox->addItem(QString::fromLocal8Bit(lay.name.c_str()));
	}
	ui.geombox->setCurrentIndex(ui.geombox->findText(QString::fromLocal8Bit(conf.layName.c_str())));
	ui.ulaPlus->setChecked(comp->vid->ula->enabled);
	ui.cbDDp->setChecked(comp->flgDDP);
	lookToUi();
	lookTake();
	palPending.clear();		// what a Cancel left behind
	fillPalettes();
// sound
	gsBox->setCurrentIndex(xm_gs_of(comp));
	gsrbox->setChecked(comp->gs->reset);
	ngsPick = QString::fromUtf8(conf.ngsFile.c_str());
	rom_box_pick(ngsRomBox, ngsPick);
	gsRomStack->setCurrentIndex((xm_gs_of(comp) == MAC_GS_NEOGS) ? 1 : 0);
	divBox->setCurrentIndex(comp->div->model ? SD_BOARD_DIVMMC : comp->zc->on ? SD_BOARD_ZC : SD_BOARD_NONE);
	divRamBox->setCurrentIndex((comp->div->pages > 16) ? 1 : 0);
	divWrBox->setChecked(comp->div->eeWrite);
	fillDivFirmware();

	sdrvBox->setCurrentIndex(sdrvBox->findData(comp->sdrv->type));

	saaBox->setCurrentIndex(comp->saa->enabled ? 1 : 0);
	clockBox->setCurrentIndex(comp->flgGLUK ? MAC_CLOCK_GLUK : MAC_CLOCK_NONE);
	zifiBox->setCurrentIndex(comp->zifi->on ? MAC_ZIFI_ESP : MAC_ZIFI_NONE);
	shadowBox->setCurrentIndex(comp->flgSHDW ? MAC_SHADOW_ROBIK : MAC_SHADOW_NONE);
	brightBox->setCurrentIndex(comp->vid->allBright ? 0 : 1);
	edgesBox->setCurrentIndex(comp->vid->cellEdge ? 1 : 0);

	chkSndOn->setChecked(conf.snd.enabled);
	soundPageOn(conf.snd.enabled);
	chkLowCut->setChecked(conf.snd.vol.dc);
	{
		QSignalBlocker qb(cbBoard), ql(cbPsgLay);	// sndOwnShow once, with the machine's own
		setRFIndex(cbBoard, conf.snd.all.board, 0);
		setRFIndex(cbPsgLay, conf.snd.all.lay, 0);
	}
	sldSep->setValue(conf.snd.sep);
	ui.outbox->setCurrentIndex(ui.outbox->findText(QString::fromLocal8Bit(sndOutput->name)));
	// Auto keeps conf.snd.rate as the rate actually in use, so the box says
	// which one that turned out to be rather than leaving the user guessing.
	// It is also where a rate that is no longer offered falls back to.
	int autoIdx = ui.ratbox->findData(0);
	ui.ratbox->setItemText(autoIdx,
		conf.snd.rateauto ? QString("Auto (%1)").arg(conf.snd.rate) : QString("Auto"));
	setRFIndex(ui.ratbox, conf.snd.rateauto ? 0 : conf.snd.rate, autoIdx);
	ui.sldSndLatency->setRange(SND_LATENCY_MIN, SND_LATENCY_MAX);	// the block size sets the floor, keep the two together
	ui.sldSndLatency->setValue(conf.snd.latency);
	ui.chkSndLatAuto->setChecked(conf.snd.latauto);
	chkHighCut->setChecked(conf.snd.filter);
	chasndlat();

	sldMasterVol->setValue(conf.snd.vol.master);
	chkMasterOn->setChecked(!conf.snd.mute);
	sldMasterVol->setEnabled(!conf.snd.mute);	// a box that did not change gives no toggled
	for (int i = 0; i < SND_CH_COUNT; i++) {
		sldChVol[i]->setValue(conf.snd.lev[i]);
		chkChOn[i]->setChecked(conf.snd.heard[i]);
		sldChVol[i]->setEnabled(conf.snd.heard[i]);
	}
	chkDriveOn->setChecked(conf.snd.drive.on);
	fdaTakenOff = false;
	driveVolEnable();
	sldDriveVol->setValue(conf.snd.drive.vol);
	sndClipShow();

	int psg = (comp->ts->type == TS_ZXNEXT) ? PSG_NEXT : (comp->ts->type == TS_NEDOPC) ? PSG_TS
		: (comp->ts->type == TS_FULLER) ? PSG_FULLER : PSG_ONE;
	if (comp->ts->chipA->type == SND_YM2203) psg = PSG_TSFM;
	if (comp->ts->chipA->type == SND_NONE) psg = PSG_NONE;
	setRFIndex(cbPsgCount, psg);
	setRFIndex(cbPsgType, (comp->ts->chipA->type == SND_NONE) ? SND_AY : comp->ts->chipA->type);
	boxChip = (psg == PSG_FULLER) ? SND_AY : -1;	// chapsg(), run by the pick above, noted the chip of the machine shown before
	// the machine's own picks set quietly, then shown once; Machine spec stands on the marked value
	sndOthersRead();
	{
		QSignalBlocker ql(cbOwnLay), qb(cbOwnBoard);
		int spec = comp->ts->chipA->stereo;
		own_mark_spec(cbOwnLay, spec, psg_lay_name, NULL);
		own_mark_spec(cbOwnBoard, comp->beepType, board_type_name, board_type_tip);
		setRFIndex(cbOwnLay, snd_heard(conf.snd.own.lay, spec), 0);
		setRFIndex(cbOwnBoard, snd_heard(conf.snd.own.board, comp->beepType), 0);
	}
	sndOwnShow();
	chapsg();				// the presets at this chip's clock first
	opt_set_psg_frq(cbPsgFrq, comp->ts->frq * psgFrqMul);	// 0 picks Auto
// input
	buildkeylist();
	setRFIndex(cbScanTab, comp->keyb->pcmode);
	setRFIndex(ui.typingBox, conf.kbdTyping ? 1 : 0);
	setRFIndex(cbBasicType, conf.kbdBasic ? 1 : 0);
	setRFIndex(cbGhost, conf.kbdGhost);
	mouseBox->setCurrentIndex(comp->mouse->enable ? 1 : 0);
	nxMouseOn->setChecked(comp->mouse->enable);
	ratWheel->setChecked(comp->mouse->hasWheel);
	cbSwapButtons->setChecked(comp->mouse->swapButtons);
	sldSensitivity->setValue(comp->mouse->sensitivity * 1000.0f);
	joyRows(true);
	padSummary();
	cbPadFiles->setChecked(conf.gpctrl->gameOn);
// flp
	diskTypeBox->setCurrentIndex(diskTypeBox->findData(comp->dif->cfg));
	bdtbox->setChecked(fdcFlag & FDC_FAST);
	ui.mempaths->setChecked(conf.storePaths);
	ui.cbMediaSave->setChecked(conf.mediaSave);
	ui.cbCheatOffer->setChecked(conf.cheatOffer);
	setRFIndex(ui.cbAutorun, conf.autorun);
	ftbox->fill();
	int fitted = 0;
	while ((fitted < 4) && comp->dif->flp[fitted]->fitted) fitted++;
	setRFIndex(drvCountBox, qMax(1, fitted));
	setRFIndex(cbBoot, conf.boot);
	bootColor = conf.bootColor;
	bootFile = QString::fromUtf8(conf.bootFile.c_str());
	showBoot();
	setRFIndex(cbFlpInterleave, flp_get_interleave());
	QCheckBox* trk80[4] = {a80box, b80box, c80box, d80box};
	QCheckBox* sides[4] = {adsbox, bdsbox, cdsbox, ddsbox};
	for (int i = 0; i < 4; i++) {
		const int kind = flp_own_kind(comp->dif->flp[i]);	// not a netplay host's
		trk80[i]->setChecked(kind & FLP_80);
		sides[i]->setChecked(kind & FLP_DS);
	}
	for (int i = 0; i < 4; i++)
		setRFIndex(cbDrvSnd[i], ds_code(conf.snd.drive.drv[i]));
// hdd
	hiface->setCurrentIndex(hiface->findData(comp->ide->cfg));

	hm_type->setCurrentIndex(hm_type->findData(comp->ide->master->type));

	hs_type->setCurrentIndex(hm_type->findData(comp->ide->slave->type));
// tape
	cbTapeAuto->setChecked(conf.tape.autostart);
	cbTapeFast->setChecked(conf.tape.fast);
	cbTapeFlash->setChecked(conf.tape.flash);
	cbTapeEdge->setChecked(conf.tape.edge);
	cbTapeFlash->setEnabled(conf.tape.fast);
	cbTapeEdge->setEnabled(conf.tape.fast);
	cbTapeRewind->setChecked(conf.tape.rewind);
	cbTapeSet->setChecked(conf.tape.setNext);
	cbTapeSet->setEnabled(conf.tape.rewind);
	sldTapeSpeed->setValue(comp->tape->speed);	// the readout follows in the slot
	showDevRows();
// tools
	ui.cbControl->setChecked(conf.control.on);
	ui.sbPort->setValue(conf.control.port);
	ui.sbPort->setEnabled(conf.control.on);
	ui.cbDezog->setChecked(conf.dezog.on);
	ui.sbDezogPort->setValue(conf.dezog.port);
	ui.sbDezogPort->setEnabled(conf.dezog.on);
	ui.cbUpdCheck->setCurrentIndex(upd_period());
	ui.cbUpdChannel->setCurrentIndex(upd_channel());
	ui.cbConfexit->setChecked(conf.confexit);
	ui.cbSingle->setChecked(conf.single);
	cbPauseInactive->setChecked(conf.pauseInactive);
	cbPauseMenu->setChecked(conf.pauseMenu);
	cbPauseResume->setChecked(conf.pauseResume);
// leds
	ui.cbMouseLed->setChecked(conf.led.mouse);
	ui.cbJoyLed->setChecked(conf.led.joy);
	ui.cbKeysLed->setChecked(conf.led.keys);
	ui.cbTapeLed->setChecked(conf.led.tape);
	ui.cbDiskLed->setChecked(conf.led.disk);
	ui.cbMessage->setChecked(conf.led.message);
	ui.cbSnowNote->setChecked(conf.led.snowNotice);
	ui.cbFadeLed->setChecked(conf.led.fade);
	setRFIndex(ui.cbOsdIcons, conf.osdIcons, 0);
	ui.cbFpsLed->setChecked(conf.led.fps);
	ui.cbHaltLed->setChecked(conf.led.halt);
	ui.cbClockLed->setChecked(conf.led.clock);
// debuga
	ui.sbDbSize->setValue(conf.dbg.dbsize);
	ui.sbDwSize->setValue(conf.dbg.dwsize);
	ui.sbTextSize->setValue(conf.dbg.dmsize);
	ui.sbDbgStackOfs->setValue(conf.dbg.stackofs);
	ui.cbDbgNumbers->setCurrentIndex(ui.cbDbgNumbers->findData(conf.dbg.numfmt));
	ui.cbDbgNumTips->setChecked(conf.dbg.numtips);
	ui.cbDbgMemmap->setChecked(conf.dbg.showmmap);
	ui.cbDbgPorts->setChecked(conf.dbg.showports);
	ui.cbDbgSignals->setChecked(conf.dbg.showsig);
	ui.cbDbgFrame->setChecked(conf.dbg.showfrm);
	ui.cbDbgRay->setChecked(conf.dbg.showray);
	ui.cbImgLabels->setChecked(conf.dbg.imglabels);
	ui.cbSessMachine->setChecked(conf.dbg.sessmac);
	ui.cbSessImages->setChecked(conf.dbg.sessimg);
	ui.cbRomLabels->setChecked(conf.dbg.romlabels);
	ui.cbSysVars->setChecked(conf.dbg.sysvars);
	portwid->setPorts(getWatchPorts(conf.zx));
	dbgfnt = conf.dbg.font;
	ui.leDbgFont->setText(QString("%0, %1 pt").arg(dbgfnt.family()).arg(dbgfnt.pointSize()));
	ui.leDbgFont->setFont(dbgfnt);
// palette
	fillDbgPalette();
	noteShown();
}

// what Apply sets only if it moves, as the page shows it now
void SetupWin::noteShown() {
	shown.cpu = xcpu_frq_parse(ui.cbCpuFrq->currentText(), conf.zx->cpuFrq);
	shown.psg = opt_get_psg_frq(cbPsgFrq) / psgFrqMul;
	shown.mem = getRFIData(ui.mszbox);
}

// widths that follow the font and style: on fill and after a style is applied
void SetupWin::fitWidths() {
	int wid = machColMin;
	for (xSideButton* btn : {ui.pbAdvMachine, ui.pbResetMachine, ui.pbSaveMachine, ui.pbDelMachine, btnRecAdv})
		wid = qMax(wid, btn->sizeHint().width());
	for (QWidget* col : {ui.machButtons, ui.picRight, ui.afRight, ui.ssRight, boxRecAdv})
		col->setFixedWidth(wid);
	ui.lookButtons->setFixedWidth(qMax(wid, ui.pbIndicators->sizeHint().width()));	// its name whole
	// the shader's warning button stands alone, in no column: as wide as its words and
	// sign take inside the frame this style draws
	{
		xSideButton* btn = ui.pbShaderErr;
		const QSize hint = btn->sizeHint();
		QStyleOptionButton opt;
		opt.initFrom(btn);
		opt.rect = QRect(QPoint(0, 0), hint);
		const int room = btn->style()->subElementRect(QStyle::SE_PushButtonContents, &opt, btn).width();
		const int need = btn->fontMetrics().horizontalAdvance(btn->text()) + 12 + btn->iconSize().width();
		btn->setFixedWidth(hint.width() + qMax(0, need - room));
		// it comes in the gear's place: its room is the cell's at all times, so the page
		// does not move when it comes
		ui.gridLayout_2->setColumnMinimumWidth(2, btn->width());
		// Picture's right column is a layout of its own: rows as high and as far apart as
		// the grid's, so each stands by the row it belongs to (Flat screen by Display,
		// Grayscale by Palette)
		int high = hint.height();
		for (QWidget* w : {(QWidget*)ui.cbFit, (QWidget*)ui.tbSideFill, (QWidget*)ui.cbScale})
			high = qMax(high, w->sizeHint().height());
		for (int row = 0; row < ui.gridLayout_2->rowCount(); row++)
			ui.gridLayout_2->setRowMinimumHeight(row, high);
		for (QWidget* w : {(QWidget*)ui.cbScale, (QWidget*)ui.cbFullscreen, (QWidget*)ui.cbVSync, (QWidget*)ui.cbFlatScreen,
				(QWidget*)ui.cbFrameSkip, (QWidget*)ui.grayscale})
			w->setFixedHeight(high);
		int rows = ui.gridLayout_2->verticalSpacing();
		ui.verticalLayout_23->setSpacing((rows < 0) ? ui.gridLayout_2->spacing() : rows);
	}
	// Style's icon in the check boxes' column: where their box is, Style where their names are
	QStyleOptionButton opt;
	opt.initFrom(ui.cbToolBar);
	opt.text = ui.cbToolBar->text();
	QStyle* sty = ui.cbToolBar->style();
	QRect ind = sty->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, ui.cbToolBar);
	QRect txt = sty->subElementRect(QStyle::SE_CheckBoxContents, &opt, ui.cbToolBar);
	for (QLabel* ico : {ui.icoStyle, ui.icoOsdFont}) {
		ico->setContentsMargins(ind.left(), 0, 0, 0);
		ico->setFixedWidth(qMax(txt.left(), ind.left() + LED_ICON_SIZE));
	}
	for (QCheckBox* cb : {ui.cbOnTop, ui.cbPtrHide, ui.cbMenuBar, ui.cbToolBar, ui.cbStatusBar})	// rows as high as the Indicators'
		cb->setMinimumHeight(ui.cbKeysLed->sizeHint().height());
	// the indicators' boxes end past their icon, a hair of room so none is cut
	foreach(QCheckBox* cb, ui.gbIndicators->findChildren<QCheckBox*>()) {
		QStyleOptionButton led;
		led.initFrom(cb);
		led.icon = cb->icon();
		led.iconSize = cb->iconSize();
		QRect con = cb->style()->subElementRect(QStyle::SE_CheckBoxContents, &led, cb);
		cb->setFixedWidth(con.left() + cb->iconSize().width() + 2);
	}
	// the descriptions farther from the names than the names from the icons
	ui.gridLayout_23->setColumnMinimumWidth(1, 0);
	ui.gridLayout_23->setColumnMinimumWidth(1, gridColWidth(ui.gridLayout_23, 1) + 8);
	// Screenshots' column is a layout of its own: rows as high and as far apart as
	// the grid's keep it level with the grid
	int rowH = 0;
	for (QWidget* w : {(QWidget*)ui.ssfbox, (QWidget*)ui.pathle, (QWidget*)ui.pathtb, (QWidget*)cbShotSrc, (QWidget*)ui.scntbox})
		rowH = qMax(rowH, w->sizeHint().height());
	ui.ssNoBord->setFixedHeight(rowH);
	labShotSize->setFixedHeight(rowH);
	int gap = ui.gridLayout_3->verticalSpacing();
	ui.ssColumn->setSpacing((gap < 0) ? ui.gridLayout_3->spacing() : gap);
	wid = appColMin;
	for (xSideButton* btn : {ui.pbFavorites, ui.pbCfgExport, ui.pbCfgImport, ui.pbCfgReset})
		wid = qMax(wid, btn->sizeHint().width());
	ui.appButtons->setFixedWidth(wid);
	wid = 0;
	for (int m = conf.zx->vid->brdmin; m <= VID_BRD_OVERSCAN; m++)
		wid = qMax(wid, ui.bszlab->fontMetrics().horizontalAdvance(borderText(m)));
	ui.bszlab->setMinimumWidth(wid);
}

void SetupWin::apply() {
	ui.tvHotkeys->commit();
	if (!inBench) conf_retell();	// before the first of its files is written
	np_settle_host();		// a netplay host's machine changes below
	x_input_bump();			// the machine changed from outside: frames run ahead go
	// the rewind history holds the machine as it was: it goes only if the
	// machine or the history's own settings change
	std::string macWas = xm_signature();
	int rwStep = conf.emu.rewind.step;
	int rwSecs = conf.emu.rewind.secs;
	// R/O stops the folders in use from changing at once; R/W is taken at the next read
	int foldRw = getRFIData(cbFolderWrite) ? 1 : 0;
	if (conf.fold.rw && !foldRw) {
		emu_lock();
		fold_read_only(conf.zx, "made read-only in Options");
		emu_unlock();
	}
	conf.fold.rw = foldRw;
	conf.fold.trash = getRFIData(cbFolderTrash) ? 1 : 0;
	applySaves();
	applyNetwork();
	int row = cbStart->currentIndex();
	int ms = (row == 0) ? MS_LAST : (row == 1) ? MS_ASK : (row == 2) ? MS_RESUME : MS_THIS;
	// unset shows as Last, and stays unset - the first start still asks - until changed
	if ((conf.macStart != MS_UNSET) || (ms != MS_LAST)) conf.macStart = ms;
	if (ms == MS_THIS) conf.macStartId = getRFSData(cbStart).toLocal8Bit().data();
	// another machine is not this page with different values in it: it has its
	// own, so load it and show them rather than writing these over it. What the
	// pages hold for the emulator itself still goes in, onto the new machine.
	std::string mid = std::string(getRFSData(ui.machbox).toLocal8Bit().data());
	bool another = !mid.empty() && (mid != conf.macId);
	// the NeoGS flash is every machine's, so it goes in before a switch builds the
	// new machine; a NeoGS reads it when it is the card and the file is new to it
	conf.ngsFile = std::string(ngsPick.toUtf8().data());
	// the machine switched under the open window (a netplay session's end): the page holds
	// the old one's values, not this one's to take - unless a third machine was picked in it
	const bool stale = (pagesMac != conf.macId) || (pagesBorrowed != xm_borrowed()) || (pagesGuest && !np_sync_guest());
	if (np_sync_guest()) {
		another = false;	// the host's (start() leaves the page off)
	} else if (stale && ((mid == pagesMac) || (mid == conf.macId))) {
		another = true;		// left as it is, the pages filled again below
	} else if (another) {
		xm_choose(mid);
	} else {
		applyMachine();
	}
	applyGlobal(!another && !stale);
	if (another) {
		// the window as it was, or as big as the new machine's page needs
		QSize was = size();
		fillPages();		// the new machine's own values on the pages
		machPageState();
		QTimer::singleShot(0, this, [this, was]() {resize(was.expandedTo(minimumSizeHint()));});
		emit s_prf_changed();
	} else {
		// the machine carries what the page put in it: into its own file, so it is
		// still there after a switch away and back
		if (!inBench) xm_save_over();
		if ((xm_signature() != macWas) || (conf.emu.rewind.step != rwStep) || (conf.emu.rewind.secs != rwSecs))
			rewind_clear();
		// The machine changed under a recording: it ends with the frames before
		// the change, which is all the log holds of them
		if (xm_signature() != macWas) {
			emu_lock();
			rzxr_stop(conf.zx);
			emu_unlock();
		}
		updateMachineButtons();
		mach_box_names(ui.machbox);		// the mark on the machine may have just appeared or gone
	}

	fullscreenTip(ui.cbFullscreen);		// the Hotkeys page may have moved it
	if (scaleMoved) emit s_scale();
	scaleMoved = false;
	emit s_apply();
	fitWidths();		// a style just applied pads the buttons its own way

	if (!inBench) {
		layouts_save();
		saveConfig();
	}
}

// What the pages hold for this machine. What it set itself stays: the clocks, the
// layout and the sound chips are set only when the page has them otherwise.
void SetupWin::applyMachine() {
	Computer* comp = conf.zx;
	// the Next sets these itself: what the hidden rows show is not put back on it
	bool own = (comp->hw->id == HW_ZXNEXT);
	bool cmos = comp_has_cmos(comp);
	bool smuc = ide_is_smuc(comp->ide->cfg);
// machine
	emu_lock();		// roms and memory size are rebuilt below
	xm_set_roms(roms);
	xm_set_reset(resTarget);
	int msz = getRFIData(ui.mszbox);
	double frq = own ? comp->cpuFrq : xcpu_frq_parse(ui.cbCpuFrq->currentText(), comp->cpuFrq);
	if (msz != shown.mem) xm_set_ram(msz);
	if ((msz != shown.mem) || (frq != shown.cpu)) {
		compSetBaseFrq(comp, frq);
		ts_bus_anew(comp);
	}
	if (!own) xm_turbo_set(comp, getRFSData(cbCpuTurbo).toStdString());
	comp->flgGLUK = xm_gluk_fitted(comp, xm_find(conf.macId), clockBox->currentIndex());
	xm_zifi_set(comp, zifiBox->currentIndex());
	if (ui.sldSpeed->value() != xspeed_get())
		xspeed_set(ui.sldSpeed->value());
	if (!own) comp->flgEM1 = ui.scrpwait->isChecked();
	if (comp->hw->id == HW_ZX48) comp->mem->ramMask = MEM_128K - 1;		// TODO: find a better way
	if (comp->hw->id == HW_ROBIK) {
		comp->flgSHDW = (shadowBox->currentIndex() == MAC_SHADOW_ROBIK);
		comp->vid->allBright = brightBox->currentIndex() ? 0 : 1;
		comp->vid->cellEdge = edgesBox->currentIndex() ? 1 : 0;
		comp->hw->mapMem(comp);		// the page out, if the shadow RAM went
	}
	// NextZXOS finds the memory at power-on, by a test of its own: off and on again.
	// A Robik taken to 128K or back is another board, its ROMs too: the same
	bool robik128 = (comp->hw->id == HW_ROBIK) && ((msz >= MEM_128K) != (shown.mem >= MEM_128K));
	if ((msz != shown.mem) && (own || robik128)) xm_power_cycle();
	emu_unlock();
// video
	if (!own) {
		comp->vid->brdstep = ui.border4T->isChecked() ? 7 : 1;
		comp_set_cont(comp, ui.contMem->isChecked());
		comp->flgCNTI = ui.contIO->isChecked() ? 1 : 0;
		comp_set_cont_pattern(comp, getRFIData(ui.cbContPattern));
		comp->earback = getRFIData(ui.cbEarBack);
		comp->fbus = getRFIData(ui.cbFloatBus);
		comp->vid->ula->early = ui.cbEarlyTiming->isChecked();
		xm_snow_set(comp, ui.cbSnow->isChecked() ? 1 : 0);
		comp->flgSNOWX = ui.cbSnowCrash->isChecked() ? 1 : 0;
		// the MIC level in the beeper or out of it, at once; left alone, the levels stay
		// as the machine set them
		int mic = ui.cbBeepMic->isChecked() ? 1 : 0;
		if (comp->beep->mic != mic) {
			comp->beep->mic = mic;
			bc_out(comp->beep, comp->beep->lev, comp->tape->levRec);
		}
		// The ula type also picks the screen drawer. The reset above ran before this
		// line and saw the old type, so it has to be redone here - but only while a
		// plain zx screen is up: a machine sitting in one of its own modes keeps it
		// and gets the drawer at its next reset.
		if ((comp->vid->vmode == VID_NORMAL) || (comp->vid->vmode == VID_ULA_SCR))
			zx_set_vmode(comp);
		comp->vid->ula->enabled = ui.ulaPlus->isChecked() ? 1 : 0;
		comp->flgDDP = ui.cbDDp->isChecked() ? 1 : 0;
		// another layout than the machine has, or this one edited - in the editor at
		// any time, Cancel or not (the border size goes on top of it in applyGlobal())
		std::string lay = getRFText(ui.geombox);
		xLayout* nlay = findLayout(lay);
		if (nlay && ((lay != conf.layName) || memcmp(&nlay->lay, &conf.layGeom, sizeof(vLayout))))
			xm_set_layout(lay);
	}
// sound
	if (!own) {
		int psg = getRFIData(cbPsgCount);
		int chips = (psg == PSG_NEXT) ? 3 : ((psg == PSG_TS) || (psg == PSG_TSFM)) ? 2 : (psg == PSG_NONE) ? 0 : 1;
		int chtype = (psg == PSG_TSFM) ? SND_YM2203 : getRFIData(cbPsgType);
		if ((psg != PSG_TSFM) && (chtype == SND_YM2203)) chtype = SND_YM;
		double psgFrq = opt_get_psg_frq(cbPsgFrq) / psgFrqMul;	// 0: Auto
		int tsType = (psg == PSG_FULLER) ? TS_FULLER : (chips > 2) ? TS_ZXNEXT : (chips > 1) ? TS_NEDOPC : TS_NONE;
		bool chipsNew = (comp->ts->type != tsType);
		aymChip* chip[3] = {comp->ts->chipA, comp->ts->chipB, comp->ts->chipC};
		for (int i = 0; i < 3; i++) {			// one setting for all the chips
			int type = (i < chips) ? chtype : SND_NONE;
			if (chip[i]->type != type) {
				chip_set_type(chip[i], type);
				chipsNew = true;
			}
		}
		if (chipsNew && (comp->ts->curChip->type == SND_NONE)) comp->ts->curChip = comp->ts->chipA;	// the one selected has gone
		// a chip of another type takes its clock here too (a YM2203 runs at twice the AY's)
		if (chipsNew || (psgFrq != shown.psg)) {
			comp->ts->type = tsType;
			ts_set_frq(comp->ts, psgFrq, comp->cpuFrq);
			comp->sndSeed = 1;		// the chips the sound thread mixes take all of it
		}
		xm_set_gs(comp, gsBox->currentIndex());
		conf.snd.own = ownPicks();
		comp->sdrv->type = getRFIData(sdrvBox);
		comp->saa->enabled = saaBox->currentIndex() ? 1 : 0;
	}
// input
	comp->keyb->pcmode = getRFIData(cbScanTab);
	comp->mouse->enable = own ? (nxMouseOn->isChecked() ? 1 : 0) : mouseBox->currentIndex();
	if (!own) {
		comp->mouse->hasWheel = ratWheel->isChecked() ? 1 : 0;
		joyRows(false);		// a player's pick may have switched one on since the rows were filled
		const int joy = joyBox->currentIndex();
		const int joy2 = joy2Box->currentIndex();
		if (joy == JOYROW_FULLER) xm_joy_set(comp, MAC_JOY_NONE, MAC_JOY2_FULLER);
		else xm_joy_set(comp, joy, (joy == MAC_JOY_NONE) ? int(MAC_JOY2_NONE) : joy2);
		joyRows(true);
		padSummary();		// the joystick a player has goes by the machine's
	}
// flp
	if (!own) {
		difSetHW(comp->dif, getRFIData(diskTypeBox));
		// a drive taken off the cable takes its disk with it: a changed one is
		// saved first, or the drive stays
		int fit = getRFIData(drvCountBox);
		if (getRFIData(diskTypeBox) == DIF_P3DOS) fit = qMin(fit, 2);
		for (int i = 3; i >= fit; i--) {
			Floppy* dflp = comp->dif->flp[i];
			if (dflp->fitted && dflp->insert && dflp->changed && (saveChangedDisk(comp, i) != ERR_OK))
				fit = i + 1;
		}
		difSetDrives(comp->dif, fit);
	}
// hdd
	if (!own) {
		emu_lock();		// the machine never sees the interface without its folder
		ide_set_type(comp->ide, getRFIData(hiface));
		ide_read_pending(comp->ide);
		emu_unlock();
	}
	// what is mounted is the Drives menu's, a folder read again only with the power off
// sd card board: one put on, off or given other RAM powers the machine off and on
	int board = sdBoard();
	int divModel = (board == SD_BOARD_DIVMMC) ? DIV_MMC : DIV_NONE;
	int divPages = divRamBox->currentIndex() ? DIV_PAGES_MAX : 16;
	bool boardPower = (divModel != comp->div->model) || (divModel && (divPages != comp->div->pages));
	if (boardPower)
		div_set_model(comp->div, divModel, divPages);
	int zcOn = (board == SD_BOARD_ZC) ? 1 : 0;
	if (zcOn != comp->zc->on) boardPower = true;	// its card is read by the power cycle below
	emu_lock();
	comp->zc->on = zcOn;
	comp_board_storage(comp);
	emu_unlock();
	comp->div->eeWrite = divWrBox->isChecked() ? 1 : 0;
	div_map(comp->div);
	// a chip written outside the machine goes back in with the power off too
	if (applyDivFirmware() && divModel) boardPower = true;
	fillDivFirmware();
// debuga
	setWatchPorts(comp, portwid->getPorts());
	if (boardPower) {
		emu_lock();
		xm_power_cycle();
		emu_unlock();
	}
	fillNextGroup();	// a power cycle above set the nextregs back
	noteShown();		// for the next Apply with the window still open
	if (cmos && !comp_has_cmos(comp)) xm_save_cmos();	// a clock taken out keeps what it was told
	if (smuc && !ide_is_smuc(comp->ide->cfg)) xm_save_smuc();
}

// The emulator's own settings, and the user's that live on the machine (mouse,
// PSG separation, GS reset, drives' 80/DS, HDD types, tape speed): these go
// onto whichever machine is in now.
// pagesOwn: the pages hold this machine's values, not those of one switched away from
void SetupWin::applyGlobal(bool pagesOwn) {
	Computer* comp = conf.zx;
	// a guest's machine and the session's settings on it are the host's: left as they are
	// (pagesGuest: the session ended meanwhile, and the pages still hold them)
	const bool guest = np_sync_guest() || pagesGuest;
	for (int i = 0; i < 2; i++) {
		QString txt = uartBox[i]->currentText().trimmed();
		int k = uartBox[i]->findText(txt);
		QString port = (k >= 0) ? uartBox[i]->itemData(k).toString() : txt;
		if (port != serial_name(i)) serial_set(i, port, true);		// else a --uart-* stays
	}
	conf.next.espLan = cbEspLan->isChecked() ? 1 : 0;		// cbZifiLan follows it
// emulation
	conf.vid.lowLatency = ui.cbLowLat->isChecked() ? 1 : 0;
	conf.emu.runahead = getRFIData(ui.cbRunAhead);
	conf.emu.slowDiv = getRFIData(ui.cbSlowmo);
	conf.emu.ffMul = getRFIData(ui.cbFfwd);
	conf.emu.slowHold = getRFIData(ui.cbSlowmoKey);
	conf.emu.ffHold = getRFIData(ui.cbFfwdKey);
	conf.emu.fastHold = getRFIData(ui.cbFastKey);
	conf.emu.fastFps = fast_fps_valid(ui.cbFastFps->currentText().toInt());
	conf.emu.fastPic = getRFIData(ui.cbFastPic);
	conf.emu.rewind.on = ui.cbRewind->isChecked() ? 1 : 0;
	conf.emu.rewind.step = ui.sbRewStep->value();
	conf.emu.rewind.secs = ui.sbRewSecs->value();
// video
	conf.vid.fullScreen = ui.cbFullscreen->isChecked() ? 1 : 0;
	conf.vid.keepRatio = fitKeep();
	conf.vid.intScale = fitInt();
	fillSet(getRFIData(ui.cbSideFill));
	fillTake();		// the pop-up's values are in conf already: now they stay
	bezelTake();
	conf.vid.vsync = ui.cbVSync->isChecked() ? 1 : 0;
	conf.vid.frameSkip = ui.cbFrameSkip->isChecked() ? 1 : 0;
	if (getRFIData(ui.cbScale) != conf.vid.scale) scaleMoved = true;
	conf.vid.scale = getRFIData(ui.cbScale);
	emu_lock();		// the emulation thread mixes frames by them
	noflic = ui.sldNoflic->value();
	noflicMode = ui.cbNoflicMode->currentIndex();
	noflicAhead = ui.cbNoflicAhead->isChecked() ? 1 : 0;
	noflicGamma = ui.sbNoflicGamma->value();
	const bool bootNew = (conf.bootColor != bootColor);
	conf.bootColor = bootColor;
	int greyWas = greyScale;
	vid_set_grey(ui.grayscale->isChecked() ? 1 : 0);
//	scanlines = ui.cbScanlines->isChecked() ? 1 : 0;
	// a screen dump breakpoint names its file from the emulation thread
	conf.scrShot.dir = ui.pathle->text().toStdString();		// UTF-8, as shot_dir() reads it
	conf.scrShot.format = getRFSData(ui.ssfbox).toStdString();
	conf.scrShot.count = ui.scntbox->value();
	conf.scrShot.interval = ui.sintbox->value();
	conf.scrShot.noBorder = ui.ssNoBord->isChecked() ? 1 : 0;
	// greyed with no GL view, Screen is kept for a run that has one
	if (conf.vid.gl) conf.scrShot.source = getRFIData(cbShotSrc);
	conf.scrShot.scale = getRFIData(cbShotScale);
	conf.scrShot.name = leShotName->text().trimmed().toStdString();
	emu_unlock();
	applyRecording();
	vid_set_border_mode(ui.bszsld->value());
	lookTake();		// the look and its knobs are in place since they were picked: now they stay
	look_store_save();
	std::string pal = getRFSData(ui.cbPalPreset).toStdString();		// empty: the built-in one
	bool palNew = (pal != conf.palette) || !palPending.isEmpty();
	conf.palette = pal;
	// the edited palettes go into the user's folder now, over a shipped one of the same name
	for (auto it = palPending.cbegin(); it != palPending.cend(); ++it) {
		if (saveColors(it.key().toStdString(), it.value()) != ERR_OK)
			shitHappens("Could not write the palette file");
	}
	palPending.clear();
	if (palNew) loadPalette();
	palButtons();
	if (palNew || (greyScale != greyWas) || bootNew) emit s_palette();
// sound
	conf.snd.enabled = chkSndOn->isChecked() ? 1 : 0;
	conf.snd.vol.dc = chkLowCut->isChecked() ? 1 : 0;
	conf.snd.all.board = getRFIData(cbBoard);
	conf.snd.all.lay = getRFIData(cbPsgLay);
	conf.snd.sep = sldSep->value();

	conf.snd.vol.master = sldMasterVol->value();
	conf.snd.mute = chkMasterOn->isChecked() ? 0 : 1;
	for (int i = 0; i < SND_CH_COUNT; i++) {
		conf.snd.lev[i] = sldChVol[i]->value();
		conf.snd.heard[i] = chkChOn[i]->isChecked() ? 1 : 0;
	}
	snd_vol_heard();
	conf.snd.drive.on = chkDriveOn->isChecked() ? 1 : 0;
	conf.snd.drive.vol = sldDriveVol->value();
	ds_apply();

	std::string nname = getRFText(ui.outbox);
	// 0 is the Auto item. The rate it finds goes into conf.snd.rate like any
	// other, so everything downstream keeps reading one setting.
	int rate = getRFIData(ui.ratbox);
	int rateauto = (rate == 0) ? 1 : 0;
	if (rateauto) rate = conf.snd.rate;		// re-read from the device on open
	// the auto mode writes its findings back into the same setting, so the
	// slider shows what the emulator settled on and is still the way to nudge
	// it by hand
	conf.snd.latauto = ui.chkSndLatAuto->isChecked() ? 1 : 0;
	conf.snd.filter = chkHighCut->isChecked() ? 1 : 0;
	int latency = ui.sldSndLatency->value();
	// reopen on a changed latency too: the pacer would creep to the new target
	// over tens of seconds, refilling the ring gets there at once
	if (!inBench && ((rate != conf.snd.rate) || (rateauto != conf.snd.rateauto) ||
		(latency != conf.snd.latency) || (nname != sndGetName()))) {
		conf.snd.rate = rate;
		conf.snd.rateauto = rateauto;
		conf.snd.latency = latency;
		setOutput(nname.c_str());
	}

	xm_snd_apply();		// Global under the machine's own picks
	emu_lock();
	if (!guest) comp->gs->reset = gsrbox->isChecked() ? 1 : 0;
// input
	comp->mouse->swapButtons = cbSwapButtons->isChecked() ? 1 : 0;
	comp->mouse->sensitivity = sldSensitivity->value() * 0.001f;
	conf.kbdBasic = getRFIData(cbBasicType) ? 1 : 0;
	emu_unlock();
	QString kmap = ui.keyMapBox->currentData().toString();
	conf.kmapBymac = (kmap == KMAP_MACHINE) ? 1 : 0;
	if (!conf.kmapBymac)
		conf.kmapName = kmap.toUtf8().constData();	// none: the built-in one
	conf.kbdTyping = getRFIData(ui.typingBox) ? 1 : 0;
	xm_ghost_pick(getRFIData(cbGhost));
	loadKeys();
	conf.gpctrl->gameOn = cbPadFiles->isChecked();
	if (!conf.gpctrl->gameOn) conf.gpctrl->gameRevert();	// own bindings back now
// flp
	conf.boot = getRFIData(cbBoot);
	conf.bootFile = bootFile.toUtf8().constData();
	boot_apply_options();
	conf.storePaths = ui.mempaths->isChecked() ? 1 : 0;
	conf.mediaSave = ui.cbMediaSave->isChecked() ? 1 : 0;
	conf.cheatOffer = ui.cbCheatOffer->isChecked() ? 1 : 0;
	conf.autorun = getRFIData(ui.cbAutorun);
	ftbox->apply();
	// how the drives sound: no part of what the machine does, so a guest sets it too; but
	// the machine's, so not taken over onto another one
	if (pagesOwn) {
		emu_lock();		// the emulation thread reads them (ds_poll)
		for (int i = 0; i < 4; i++) conf.snd.drive.drv[i] = ds_of_code(getRFIData(cbDrvSnd[i]));
		emu_unlock();
	}
	if (!guest) {
		setFlagBit(bdtbox->isChecked(),&fdcFlag,FDC_FAST);
		flp_set_interleave(getRFIData(cbFlpInterleave));
		QCheckBox* trk80[4] = {a80box, b80box, c80box, d80box};
		QCheckBox* ds[4] = {adsbox, bdsbox, cdsbox, ddsbox};
		for (int i = 0; i < 4; i++) {
			Floppy* flp = comp->dif->flp[i];
			const int kind = (trk80[i]->isChecked() ? FLP_80 : 0) | (ds[i]->isChecked() ? FLP_DS : 0);
			// what was changed, no more: a netplay host's disk may still be in a drive of its kind
			flp_user_kind(flp, (kind ^ flp_own_kind(flp)) & (FLP_80 | FLP_DS), kind);
		}
// hdd
		comp->ide->master->type = getRFIData(hm_type);
		comp->ide->slave->type = getRFIData(hs_type);
// tape
		conf.tape.autostart = cbTapeAuto->isChecked() ? 1 : 0;
		conf.tape.fast = cbTapeFast->isChecked() ? 1 : 0;
		conf.tape.flash = cbTapeFlash->isChecked() ? 1 : 0;
		conf.tape.edge = cbTapeEdge->isChecked() ? 1 : 0;
		conf.tape.rewind = cbTapeRewind->isChecked() ? 1 : 0;
		conf.tape.setNext = cbTapeSet->isChecked() ? 1 : 0;
		tape_set_speed(comp->tape, sldTapeSpeed->value());
		tape_apply_options(comp->tape);
	}
// tools
	conf.control.on = ui.cbControl->isChecked() ? 1 : 0;
	conf.control.port = ui.sbPort->value() & 0xffff;
	conf.dezog.on = ui.cbDezog->isChecked() ? 1 : 0;
	conf.dezog.port = ui.sbDezogPort->value() & 0xffff;
	// a build's default stays unset until changed, so a later build may change it
	if (ui.cbUpdCheck->currentIndex() != upd_period()) conf.upd.check = ui.cbUpdCheck->currentIndex();
	if (ui.cbUpdChannel->currentIndex() != upd_channel()) conf.upd.channel = ui.cbUpdChannel->currentIndex();
	conf.confexit = ui.cbConfexit->isChecked() ? 1 : 0;
	conf.single = ui.cbSingle->isChecked() ? 1 : 0;
	conf.pauseInactive = cbPauseInactive->isChecked() ? 1 : 0;
	conf.pauseMenu = cbPauseMenu->isChecked() ? 1 : 0;
	conf.pauseResume = cbPauseResume->isChecked() ? 1 : 0;
// leds
	conf.led.mouse = ui.cbMouseLed->isChecked() ? 1 : 0;
	conf.led.joy = ui.cbJoyLed->isChecked() ? 1 : 0;
	conf.led.keys = ui.cbKeysLed->isChecked() ? 1 : 0;
	conf.led.tape = ui.cbTapeLed->isChecked() ? 1 : 0;
	conf.led.disk = ui.cbDiskLed->isChecked() ? 1 : 0;
	conf.led.message = ui.cbMessage->isChecked() ? 1 : 0;
	conf.led.snowNotice = ui.cbSnowNote->isChecked() ? 1 : 0;
	conf.led.fade = ui.cbFadeLed->isChecked() ? 1 : 0;
	conf.osdIcons = getRFIData(ui.cbOsdIcons);
	conf.led.fps = ui.cbFpsLed->isChecked() ? 1 : 0;
	conf.led.halt = ui.cbHaltLed->isChecked() ? 1 : 0;
	conf.led.clock = ui.cbClockLed->isChecked() ? 1 : 0;
// debuga
	conf.dbg.dbsize = ui.sbDbSize->value();
	conf.dbg.dwsize = ui.sbDwSize->value();
	conf.dbg.dmsize = ui.sbTextSize->value();
	// the step is 2, but a typed-in value can still land odd
	conf.dbg.stackofs = ui.sbDbgStackOfs->value() & ~1;
	dbg_set_numfmt(ui.cbDbgNumbers->currentData().toInt());
	conf.dbg.numtips = ui.cbDbgNumTips->isChecked() ? 1 : 0;
	conf.dbg.font = dbgfnt;
	conf.dbg.showports = ui.cbDbgPorts->isChecked() ? 1 : 0;
	conf.dbg.showsig = ui.cbDbgSignals->isChecked() ? 1 : 0;
	conf.dbg.showfrm = ui.cbDbgFrame->isChecked() ? 1 : 0;
	conf.dbg.showray = ui.cbDbgRay->isChecked() ? 1 : 0;
	conf.dbg.imglabels = ui.cbImgLabels->isChecked() ? 1 : 0;
	conf.dbg.sessmac = ui.cbSessMachine->isChecked() ? 1 : 0;
	conf.dbg.sessimg = ui.cbSessImages->isChecked() ? 1 : 0;
	if (!conf.dbg.imglabels) labels_image(QString());	// the set from before is back now
	if (conf.dbg.romlabels != (ui.cbRomLabels->isChecked() ? 1 : 0)) {
		conf.dbg.romlabels = ui.cbRomLabels->isChecked() ? 1 : 0;
		labels_touch();
	}
	if (conf.dbg.sysvars != (ui.cbSysVars->isChecked() ? 1 : 0)) {
		conf.dbg.sysvars = ui.cbSysVars->isChecked() ? 1 : 0;
		labels_touch();
	}
	if (!ui.cbMenuBar->isHidden())
		conf.win.menubar = ui.cbMenuBar->isChecked() ? 1 : 0;
	conf.win.toolbar = ui.cbToolBar->isChecked() ? 1 : 0;
	conf.win.statusbar = ui.cbStatusBar->isChecked() ? 1 : 0;
	conf.win.onTop = ui.cbOnTop->isChecked() ? 1 : 0;
	conf.win.ptrHide = ui.cbPtrHide->isChecked() ? 1 : 0;
	conf.osdFont = osdFnt;
	QString name = getRFSData(ui.cbStyleSheet);
	std::string style = name.isEmpty() ? std::string() : name.toStdString();
	if (style != conf.style) {
		conf.style = style;
		// the debugger colours follow the style: the built-in ones first, then
		// whatever the new style ships next to it - "System" ends up with the
		// defaults, and a .pal that names only a few colours leaves no leftovers
		// from the style before. Only on a change: anything edited by hand
		// afterwards is the user's and stays
		dbgPaletteDefaults();
		loadStylePalette(conf.style);
		fillDbgPalette();
		ui.leDbgFont->setFont(dbgfnt);		// the new style sheet resets it
		showOsdFont();
	}
	applyLogPage();
}

// LOG

// The page sets the log going and picks one level for the lot. Per-group levels
// are a bug-hunting tool and stay where the bug hunter already is: --log-groups
// and the groups line in config.conf.
void SetupWin::fillLogPage() {
	ui.cbLogEnable->setChecked(conf.log.enabled);
	ui.cbLogConsole->setChecked(conf.log.console);
	setRFIndex(ui.cbxLogLevel, conf.log.level);
	ui.leLogDir->setText(QString::fromStdString(conf.log.dir));
	ui.leLogFile->setText(log_file());
}

void SetupWin::applyLogPage() {
	// the page has spoken, so whatever the command line asked for stops
	// standing on top of it - and a group set apart stays where it was put
	log_args_clear();
	conf.log.enabled = ui.cbLogEnable->isChecked() ? 1 : 0;
	conf.log.console = ui.cbLogConsole->isChecked() ? 1 : 0;
	conf.log.level = getRFIData(ui.cbxLogLevel);
	conf.log.dir = ui.leLogDir->text().toStdString();
	log_apply();
	ui.leLogFile->setText(log_file());
}

void SetupWin::selLogDir() {
	QString dir = QFileDialog::getExistingDirectory(this, "Where logs/ goes", ui.leLogDir->text());
	if (!dir.isEmpty()) ui.leLogDir->setText(dir);
}

void SetupWin::openLogDir() {
	QString dir = log_dir();
	if (dir.isEmpty()) return;
	QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void SetupWin::reject() {
	fillPut();		// shown while it was set, and not applied
	bezelPut();
	lookPut();
	hide();
	emit closed();
}

// LAYOUTS

void SetupWin::layNameCheck(QString nam) {
	layUi.okButton->setEnabled(!layUi.layName->text().isEmpty());
/*
	for (int i = 0; i < conf.layList.size(); i++) {
		if ((QString(conf.layList[i].name.c_str()) == nam) && (eidx != i)) {
			layUi.okButton->setEnabled(false);
		}
	}
*/
}

void SetupWin::editLayout() {
	layUi.lineBox->setValue(nlay.lay.full.x);
	layUi.rowsBox->setValue(nlay.lay.full.y);
	layUi.hsyncBox->setValue(nlay.lay.blank.x);
	layUi.vsyncBox->setValue(nlay.lay.blank.y);
	layUi.brdLBox->setValue(nlay.lay.bord.x);
	layUi.brdUBox->setValue(nlay.lay.bord.y);
	layUi.intRowBox->setValue(nlay.lay.intpos.y);
	layUi.intPosBox->setValue(nlay.lay.intpos.x);
	layUi.intLenBox->setValue(nlay.lay.intSize);
	layUi.sbScrW->setValue(nlay.lay.scr.x);
	layUi.sbScrH->setValue(nlay.lay.scr.y);
	layUi.okButton->setDisabled(eidx == 0);
	layUi.layWidget->setDisabled(eidx == 0);
	layUi.layName->setText(nlay.name.c_str());
	layeditor->show();
	layeditor->setFixedSize(layeditor->minimumSize());
}

void SetupWin::edLayout() {
	eidx = ui.geombox->currentIndex();
	nlay = conf.layList[eidx];
	editLayout();
}

void SetupWin::delLayout() {
	int eidx = ui.geombox->currentIndex();
	if (eidx < 0) return;
	const xLayout* shp = layout_shipped(conf.layList[eidx].name);
	if (shp) {
		if (!areSure("Reset this layout to its original state?")) return;
		conf.layList[eidx] = *shp;
		return;
	}
	if (areSure("Do you really want to delete this layout?")) {
		conf.layList.erase(conf.layList.begin() + eidx);
		ui.geombox->removeItem(eidx);
	}
}

void SetupWin::addNewLayout() {
	eidx = -1;
	nlay = conf.layList[0];
	nlay.name = "";
	editLayout();
}

void SetupWin::layEditorChanged() {
	layUi.showField->setFixedSize(layUi.lineBox->value(),layUi.rowsBox->value());
	QPixmap pix(layUi.lineBox->value(),layUi.rowsBox->value());
	QPainter pnt;
	pnt.begin(&pix);
	pnt.fillRect(0,0,pix.width(),pix.height(),Qt::black);
	// visible screen = full - blank
	pnt.fillRect(layUi.hsyncBox->value(),layUi.vsyncBox->value(),
			layUi.lineBox->value() - layUi.hsyncBox->value(),
			layUi.rowsBox->value() - layUi.vsyncBox->value(),
			Qt::blue);
	// main screen area
	pnt.fillRect(layUi.brdLBox->value()+layUi.hsyncBox->value(), layUi.brdUBox->value()+layUi.vsyncBox->value(),
			layUi.sbScrW->value(),layUi.sbScrH->value(),
			Qt::gray);
	// INT signal
	pnt.setPen(Qt::red);
	pnt.drawLine(layUi.intPosBox->value(),
			layUi.intRowBox->value(),
			layUi.intPosBox->value() + layUi.intLenBox->value(),
			layUi.intRowBox->value());
	pnt.end();
	layUi.showField->setPixmap(pix);
	layeditor->setFixedSize(layeditor->minimumSize());
}

void SetupWin::layEditorOK() {
	QString nm = layUi.layName->text();
	std::string name = std::string(nm.toLocal8Bit().data());
	xLayout* exlay = findLayout(name);
	vLayout vlay;
	int ok = 1;
	vlay.full.x = layUi.lineBox->value();
	vlay.full.y = layUi.rowsBox->value();
	vlay.bord.x = layUi.brdLBox->value();
	vlay.bord.y = layUi.brdUBox->value();
	vlay.blank.x = layUi.hsyncBox->value();
	vlay.blank.y = layUi.vsyncBox->value();
	vlay.intpos.x = layUi.intPosBox->value();
	vlay.intpos.y = layUi.intRowBox->value();
	vlay.intSize = layUi.intLenBox->value();
	vlay.scr.x = layUi.sbScrW->value();
	vlay.scr.y = layUi.sbScrH->value();
	if (eidx < 0) {						// new layout
		if (exlay == NULL) {				// new name
			addLayout(name, vlay);
			fill_layout_list(ui.geombox, nm);
		} else {					// existing name
			ok = areSure("Replace existing layout?");
			if (ok) exlay->lay = vlay;
			fill_layout_list(ui.geombox, nm);
		}
	} else {
		std::string onm = conf.layList[eidx].name;
		if (onm != name) {				// name changed
			if (exlay == NULL) {			// no existing layout with new name
				conf.layList[eidx].name = name;
				conf.layList[eidx].lay = vlay;
				if (conf.layName == onm) conf.layName = name;
				fill_layout_list(ui.geombox, nm);
			} else {
				ok = areSure("Replace existing layout?");
				if (ok) {
					if (conf.layName == onm) conf.layName = name;
					exlay->lay = vlay;		// replace new-name layout
					rmLayout(onm);
					fill_layout_list(ui.geombox, nm);
				}
			}
		} else {					// name doesn't changed, replace old layout
			conf.layList[eidx].lay = vlay;
		}
	}
	if (ok) layeditor->hide();
}

// A box taken out of the page, in a window of its own with OK and Cancel, which
// wear the icons the main dialog's do. OK keeps what the box shows for the main
// dialog's Apply; Cancel (Esc, the close box) puts back what it showed when it
// opened. The window only edits the page, so either way nothing reaches the
// machine before Apply.
//
// Modal, so the page it came from cannot be closed out from under it.

// what a sheet's fields hold, to put back on Cancel
struct xSheetState {
	QList<QPair<QPointer<QWidget>, QVariant> > vals;
	xRomset roms;		// the ROM pickers write the page's set as they go
	int resTarget;
};

class xSheetWin : public QDialog {
	public:
		xSheetWin(QWidget* par) : QDialog(par) {}
		std::function<void()> onOpen;
		std::function<void()> onCancel;
	protected:
		void showEvent(QShowEvent* ev) override {
			if (!ev->spontaneous() && onOpen) onOpen();
			QDialog::showEvent(ev);
		}
	public:
		void reject() override {
			if (isVisible() && onCancel) onCancel();
			QDialog::reject();
		}
};

static QVariant sheet_value(QWidget* w) {
	if (QComboBox* cb = qobject_cast<QComboBox*>(w)) {
		QVariantList v;
		v << cb->currentIndex() << cb->currentData() << cb->currentText();
		return v;
	}
	if (QAbstractButton* ab = qobject_cast<QAbstractButton*>(w))
		return ab->isCheckable() ? QVariant(ab->isChecked()) : QVariant();
	if (QAbstractSlider* sl = qobject_cast<QAbstractSlider*>(w)) return sl->value();
	if (QSpinBox* sb = qobject_cast<QSpinBox*>(w)) return sb->value();
	if (QDoubleSpinBox* ds = qobject_cast<QDoubleSpinBox*>(w)) return ds->value();
	// an editable combo's own line is the combo's
	if (QLineEdit* le = qobject_cast<QLineEdit*>(w))
		return qobject_cast<QComboBox*>(le->parentWidget()) ? QVariant() : QVariant(le->text());
	return QVariant();
}

static void sheet_put(QWidget* w, const QVariant& val) {
	if (QComboBox* cb = qobject_cast<QComboBox*>(w)) {
		QVariantList v = val.toList();
		int idx = v[0].toInt();
		// the list may have been filled again: the item goes by its data then
		if ((idx >= cb->count()) || (cb->itemData(idx) != v[1]) || (cb->itemText(idx) != v[2])) {
			int alt = v[1].isValid() ? cb->findData(v[1]) : cb->findText(v[2].toString());
			if (alt >= 0) idx = alt;
		}
		if (idx < cb->count()) cb->setCurrentIndex(idx);
		if (cb->isEditable()) cb->setEditText(v[2].toString());
	} else if (QAbstractButton* ab = qobject_cast<QAbstractButton*>(w)) {
		ab->setChecked(val.toBool());
	} else if (QAbstractSlider* sl = qobject_cast<QAbstractSlider*>(w)) {
		sl->setValue(val.toInt());
	} else if (QSpinBox* sb = qobject_cast<QSpinBox*>(w)) {
		sb->setValue(val.toInt());
	} else if (QDoubleSpinBox* ds = qobject_cast<QDoubleSpinBox*>(w)) {
		ds->setValue(val.toDouble());
	} else if (QLineEdit* le = qobject_cast<QLineEdit*>(w)) {
		le->setText(val.toString());
	}
}

QDialog* SetupWin::popOut(QWidget* box, const char* title) {
	xSheetWin* win = new xSheetWin(this);
	win->setModal(true);
	win->setWindowTitle(title);
	QVBoxLayout* lay = new QVBoxLayout(win);
	lay->addWidget(box);
	QDialogButtonBox* bbox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, win);
	bbox->button(QDialogButtonBox::Ok)->setIcon(QIcon(":/images/ok-apply.png"));
	bbox->button(QDialogButtonBox::Cancel)->setIcon(QIcon(":/images/cancel.png"));
	lay->addWidget(bbox);
	connect(bbox, SIGNAL(accepted()), win, SLOT(accept()));
	connect(bbox, SIGNAL(rejected()), win, SLOT(reject()));
	QSharedPointer<xSheetState> st(new xSheetState);
	win->onOpen = [this, box, st]() {
		st->vals.clear();
		foreach(QWidget* w, box->findChildren<QWidget*>()) {
			QVariant v = sheet_value(w);
			if (v.isValid()) st->vals << qMakePair(QPointer<QWidget>(w), v);
		}
		st->roms = roms;
		st->resTarget = resTarget;
	};
	win->onCancel = [this, st]() {
		roms = st->roms;
		resTarget = st->resTarget;
		rsmodel->fill(&roms);
		fillRomSlots();		// the slot rows are made from the set: new ones, already right
		for (int i = 0; i < st->vals.size(); i++) {
			if (st->vals[i].first) sheet_put(st->vals[i].first, st->vals[i].second);
		}
	};
	return win;
}

#define	RSLOT_GS	-1
#define	RSLOT_FONT	-2
#define	RSLOT_NGS	-3	// the NeoGS flash: not the romset's, every machine's

#define	TRDOS_ROM	"trdos504t.rom"		// what a Beta Disk gets when its slot is empty


// THE MACHINE'S DEVICES
//
// One row per device on the Machine page: its name, the choice, and a button
// for the rest. The widgets are the ones the other pages had, moved here, so
// what reads and writes them stays as it is.

static QComboBox* devCombo(QStringList items) {
	QComboBox* box = new QComboBox;
	box->addItems(items);
	return box;
}

// Which machine a start takes is the application's business, not the machine's
void SetupWin::buildStart() {
	cbStart = new QComboBox;
	QLabel* lab = new QLabel(tr("Machine at start"));
	lab->setToolTip(tr("Which machine the emulator starts with"));
	ui.gridLayout_6->addWidget(lab, 0, 0);
	ui.gridLayout_6->addWidget(cbStart, 0, 1);
}

// the gear that pops a sheet out; greyed with nothing to pop
QToolButton* SetupWin::sheetButton(QWidget* body, const char* title) {
	QToolButton* btn = new QToolButton;
	btn->setIcon(QIcon(":/images/settings.png"));
	if (body) {
		QDialog* win = popOut(body, title);
		btn->setToolTip(tr("More settings"));
		connect(btn, &QToolButton::released, win, [win]() {sheet_open(win);});
	} else {
		btn->setEnabled(false);
	}
	return btn;
}

QToolButton* SetupWin::devRow(QGridLayout* grid, const QString& name, QWidget* choice, QWidget* body, const char* title) {
	int row = grid->rowCount();
	QLabel* lab = new QLabel(name);
	QToolButton* btn = sheetButton(body, title);
	grid->addWidget(lab, row, 0);
	// the widths it had on its old page mean nothing here
	choice->setMinimumWidth(0);
	choice->setMaximumWidth(QWIDGETSIZE_MAX);
	grid->addWidget(choice, row, 1);
	grid->addWidget(btn, row, 2);
	return btn;
}

// a group in the page's grid: Storage and Sound in row 0, as tall as each other,
// Input and Board in row 1, at the top
static QGridLayout* devGroup(QGridLayout* page, int row, int col, const char* icon, const QString& title) {
	xIconGroup* box = new xIconGroup(icon, title);
	QGridLayout* grid = new QGridLayout(box);
	grid->setColumnStretch(1, 1);
	if (row) page->addWidget(box, row, col, Qt::AlignTop);
	else page->addWidget(box, row, col);
	page->setColumnStretch(col, 1);
	page->setRowStretch(2, 1);
	return grid;
}

// once the rows are in: one name width a column, so the choices line up from group
// to group; the row 0 groups' rows at their top
static void finishGroups(QGridLayout* page) {
	for (int c = 0; c < 2; c++) {
		QList<QWidget*> labs;		// a label, or a check box as the Next's Mouse
		for (int r = 0; r < 2; r++) {
			QLayoutItem* box = page->itemAtPosition(r, c);
			QGridLayout* g = (box && box->widget()) ? qobject_cast<QGridLayout*>(box->widget()->layout()) : NULL;
			if (!g) continue;
			for (int row = 0; row < g->rowCount(); row++) {
				QLayoutItem* itm = g->itemAtPosition(row, 0);
				QWidget* w = itm ? itm->widget() : NULL;
				if (qobject_cast<QLabel*>(w) || qobject_cast<QCheckBox*>(w)) labs << w;
			}
			if (r == 0) g->setRowStretch(g->rowCount(), 1);
		}
		int wid = 0;
		foreach(QWidget* lab, labs) wid = qMax(wid, lab->sizeHint().width());
		foreach(QWidget* lab, labs) lab->setMinimumWidth(wid);
	}
}

void SetupWin::buildDevices() {
	QWidget* area = new QWidget;
	QGridLayout* cols = new QGridLayout(area);	// Storage | Sound over Input | Board (devGroup)
	cols->setContentsMargins(0, 0, 0, 0);
	QToolButton* btn;

	QGridLayout* grid = devGroup(cols, 0, 0, ":/images/fdd_disk.png", tr("Storage"));
	tapeSum = new QLabel;
	xOptSheet tape;
	tape.field(tr("Playback speed"), fieldPair(sldTapeSpeed, labTapeSpeedVal, true),
		tr("Percent of normal speed. Some tapes made on machines with an odd clock load only a little above or below 100"));
	tape.line();
	tape.check(cbTapeAuto, tr("Auto play / stop"), tr("Start the tape when a loader asks for it, stop it between blocks"), true);
	tape.check(cbTapeRewind, tr("Rewind at end"), tr("At the end, Play or a load rewinds the tape. If off, it stays there"), true);
	tape.check(cbTapeSet, tr("Next tape of a set"), tr("With Rewind at end, a load moves to the next tape of the set (Side B). If off, the same tape plays again, for loading levels"), true);
	tape.check(cbTapeFast, tr("Fast loading"), tr("Loads at full speed, with the sound off and the picture paused"), true);
	tape.check(cbTapeFlash, tr("Flash loading"), tr("With fast loading, ROM blocks go straight to memory"), true);
	tape.check(cbTapeEdge, tr("Edge detection"), tr("With fast loading, skips the wait for each tape pulse. Faster, but less exact"), true);
	QToolButton* tapeGear = devRow(grid, tr("Tape"), tapeSum, tape.body, "Machine: Tape");
	foreach(QCheckBox* cb, QList<QCheckBox*>() << cbTapeAuto << cbTapeRewind << cbTapeFast << cbTapeFlash << cbTapeEdge)
		connect(cb, &QCheckBox::toggled, this, &SetupWin::fillDevSummary);

	xOptSheet disk;
	disk.check(bdtbox, tr("Fast disk access"), tr("Skips drive and DOS delays"), true);
	disk.line();
	dosRomBox = new QComboBox;
	dosRomBtn = new QToolButton;
	dosRomBtn->setIcon(QIcon(":/images/fileopen.png"));
	dosRomBtn->setToolTip(tr("Pick a ROM file"));
	connect(dosRomBox, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
		romSlotPick(hw_reset_bank(conf.zx->hw->id, RES_DOS), dosRomBox->itemData(idx).toString());
		fillRomSlots();
	});
	connect(dosRomBtn, &QToolButton::released, this, [this]() {
		romSlotFile(dosRomBox, hw_reset_bank(conf.zx->hw->id, RES_DOS));
		fillRomSlots();
	});
	disk.field(tr("TR-DOS ROM"), fieldPair(dosRomBox, dosRomBtn, false), tr("Same as the TR-DOS slot in the ROM window"));
	// a Beta Disk put on a machine with nothing in that slot would not boot
	connect(diskTypeBox, QOverload<int>::of(&QComboBox::activated), this, [this]() {
		int bank = hw_reset_bank(conf.zx->hw->id, RES_DOS);
		if ((getRFIData(diskTypeBox) == DIF_BDI) && (bank >= 0) && romSlotFileName(bank).isEmpty()) {
			romSlotPick(bank, TRDOS_ROM);
			fillRomSlots();
		}
		fillDosRom();
	});
	disk.field(tr("Interleave"), cbFlpInterleave,
		tr("Sector order on each track of a TRD or SCL image, set on opening. TR-DOS formats 1, 9, 2, 10..."));
	cbBoot->addItem(tr("Show a file menu"), TDB_MENU);
	cbBoot->addItem(QString(), TDB_FILE);		// named by its file: showBoot()
	cbBoot->addItem(tr("Off"), TDB_OFF);
	cbBoot->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	bootBtn = new QToolButton;
	connect(bootBtn, &QToolButton::released, this, &SetupWin::pickBoot);
	connect(cbBoot, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showBoot);
	disk.field(tr("Disk with no boot file"), fieldPair(cbBoot, bootBtn, false), tr("Starts a disk's only program, unless Off"));
	// how many drives are on the cable, and what each is; the disk in one is
	// the Drives menu's
	drvCountBox = new QComboBox;
	drvCountBox->addItem(QString::fromUtf8("×1 - A"), 1);
	drvCountBox->addItem(QString::fromUtf8("×2 - A, B"), 2);
	drvCountBox->addItem(QString::fromUtf8("×3 - A, B, C"), 3);
	drvCountBox->addItem(QString::fromUtf8("×4 - A, B, C, D"), 4);
	drvCountBox->setItemDelegate(new xTwoPartDelegate(drvCountBox));
	new xTwoPartPainter(drvCountBox);
	connect(drvCountBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {showDriveRows();});
	disk.field(tr("Number of drives"), drvCountBox, tr("Drives above this number are not connected"));
	QWidget* drvs = new QWidget;
	QGridLayout* dgrid = new QGridLayout(drvs);
	dgrid->setContentsMargins(0, 0, 0, 0);
	dgrid->addWidget(new QLabel(tr("80 cylinders")), 0, 1);
	dgrid->addWidget(new QLabel(tr("Double side")), 0, 2);
	QLabel* sndHead = new QLabel(tr("Sound"));
	sndHead->setToolTip(tr("Sets how the drive sounds with Drive Sound on"));
	dgrid->addWidget(sndHead, 0, 3);
	QCheckBox* cyl[4] = {a80box, b80box, c80box, d80box};
	QCheckBox* dsd[4] = {adsbox, bdsbox, cdsbox, ddsbox};
	for (int i = 0; i < 4; i++) {
		QLabel* lab = new QLabel;
		lab->setPixmap(QIcon(QString(":/images/fdd_disk_%0.png").arg(QChar('A' + i))).pixmap(16, 16));
		lab->setToolTip(QString("Drive %0").arg(QChar('A' + i)));
		cyl[i]->setText(QString());
		dsd[i]->setText(QString());
		cbDrvSnd[i] = new QComboBox;
		cbDrvSnd[i]->setObjectName(QString("cbDrvSnd%0").arg(QChar('A' + i)));
		cbDrvSnd[i]->addItem(tr("5.25\" bare"), ds_code({DS_KIND_525, 0}));
		cbDrvSnd[i]->addItem(tr("5.25\" in a case"), ds_code({DS_KIND_525, 1}));
		cbDrvSnd[i]->addItem(tr("3.5\" bare"), ds_code({DS_KIND_35, 0}));
		cbDrvSnd[i]->addItem(tr("3.5\" in a case"), ds_code({DS_KIND_35, 1}));
		cbDrvSnd[i]->setToolTip(sndHead->toolTip());
		dgrid->addWidget(lab, i + 1, 0);
		dgrid->addWidget(cyl[i], i + 1, 1, Qt::AlignHCenter);
		dgrid->addWidget(dsd[i], i + 1, 2, Qt::AlignHCenter);
		dgrid->addWidget(cbDrvSnd[i], i + 1, 3);
		// a +3 has two drives
		drvRow[i] << lab << cyl[i] << dsd[i] << cbDrvSnd[i];
	}
	dgrid->setColumnStretch(4, 1);
	disk.field(tr("Drives"), drvs);
	btn = devRow(grid, tr("Floppy disk"), diskTypeBox, disk.body, "Machine: Floppy Disk");
	diskRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << diskTypeBox << btn;

	// the images and what is in them are the Drives menu's
	xOptSheet hdd;
	hdd.field(tr("Master"), hm_type);
	hdd.field(tr("Slave"), hs_type);
	btn = devRow(grid, tr("Hard disk"), hiface, hdd.body, "Machine: Hard Disk");
	hddRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << hiface << btn;

	sdSum = new QLabel;
	sdSum->setTextFormat(Qt::PlainText);
	btn = devRow(grid, tr("SD card"), sdSum, NULL, NULL);
	sdRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << sdSum << btn;

	// an SD card board, one at a time: a divMMC on the edge connector, or a Z-Controller
	// on ZX-BUS (its card is the SD Card menu's); the items are SD_BOARD_*, the ones
	// the machine cannot take are hidden (showDevRows)
	divBox = devCombo(QStringList() << tr("None") << tr("divMMC") << tr("Z-Controller"));
	divBox->setObjectName("divBox");
	xOptSheet dv;
	divRamBox = devCombo(QStringList() << tr("128K") << tr("512K"));
	divRamBox->setObjectName("divRamBox");
	dv.field(tr("RAM"), divRamBox);
	divWrBox = new QCheckBox;
	divWrBox->setObjectName("divWrBox");
	dv.check(divWrBox, tr("EEPROM writable"), tr("For flashing. The firmware does not run"));
	dv.line();
	divFwBox = new QComboBox;
	divFwBox->setObjectName("divFwBox");
	QToolButton* fwBtn = new QToolButton;
	fwBtn->setIcon(QIcon(":/images/fileopen.png"));
	fwBtn->setToolTip(tr("Pick a firmware file"));
	connect(fwBtn, &QToolButton::released, this, &SetupWin::divFirmwareFile);
	dv.field(tr("Firmware"), fieldPair(divFwBox, fwBtn, false), tr("The EEPROM's firmware. Apply writes it"));
	btn = devRow(grid, tr("SD card"), divBox, dv.body, "Machine: divMMC");
	btn->setObjectName("divGear");
	divRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << divBox << btn;
	qobject_cast<QLabel*>(divRow[0])->setText(tr("SD card (!)"));	// measured so (finishGroups)
	connect(divBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {showBoardStorage();});

	slotSum = new QLabel;
	slotSum->setTextFormat(Qt::PlainText);
	btn = devRow(grid, tr("Cartridge"), slotSum, NULL, NULL);
	slotRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << slotSum << btn;

	grid = devGroup(cols, 1, 0, ":/images/joystick.png", tr("Input"));
	joyBox = devCombo(QStringList() << tr("None") << tr("Kempston 5-bit") << tr("Kempston 8-bit") << tr("Fuller (port 127)"));
	joyBox->setObjectName("joyBox");	// for the control port
	devRow(grid, tr("Joystick 1"), joyBox, NULL, NULL);
	joyLabel = qobject_cast<QLabel*>(grid->itemAtPosition(grid->rowCount() - 1, 0)->widget());
	joy2Box = devCombo(QStringList() << tr("None") << tr("Kempston 5-bit (port 55)") << tr("Kempston 8-bit (port 55)") << tr("Fuller (port 127)"));
	joy2Box->setObjectName("joy2Box");	// for the control port
	btn = devRow(grid, tr("Joystick 2"), joy2Box, NULL, NULL);
	joy2Row << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << joy2Box << btn;
	connect(joyBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {showJoy2Row();});
	connect(cbPsgCount, QOverload<int>::of(&QComboBox::activated), this, [this]() {boxJoyPick();});
	mouseBox = devCombo(QStringList() << tr("None") << tr("Kempston mouse"));
	xOptSheet mouse;
	mouse.field(tr("Sensitivity"), fieldPair(sldSensitivity, NULL, true),
		tr("How fast the pointer moves. In the middle it matches your mouse"));
	mouse.line();
	mouse.check(ratWheel, tr("Wheel"), tr("The wheel is read too, as on the extended Kempston mouse"));
	mouse.check(cbSwapButtons, tr("Swap buttons"), tr("Swaps the left and right buttons"));
	QToolButton* mouseGear = devRow(grid, tr("Mouse"), mouseBox, mouse.body, "Machine: Mouse");
	btn = devRow(grid, tr("PC keyboard"), cbScanTab, NULL, NULL);
	kbdRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << cbScanTab << btn;

	grid = devGroup(cols, 0, 1, ":/images/speaker.png", tr("Sound"));
	// the board filter this machine is heard through: the Sound page's, its board's own or
	// another; no sheet, so the list takes the gear's place too. Its note under it
	grid->addWidget(new QLabel(tr("Board filter")), 0, 0);
	grid->addWidget(cbOwnBoard, 0, 1, 1, 2);
	grid->addWidget(ownBoardNote, 1, 1, 1, 2);
	xOptSheet psg;
	psg.field(tr("Chip"), cbPsgType);
	psg.field(tr("Clock"), fieldPair(cbPsgFrq, labPsgMhz, false),
		tr("Auto follows the CPU clock"));
	labPsgAuto = psg.note;		// chapsg()'s
	psg.field(tr("Stereo"), fieldPair(cbOwnLay, NULL, false));
	psg.row(QString(), ownLayNote);
	devRow(grid, tr("PSG"), cbPsgCount, psg.body, "Machine: PSG");
	devRow(grid, tr("DAC"), sdrvBox, NULL, NULL);
	gsBox = devCombo(QStringList() << tr("None") << tr("Original") << tr("NeoGS"));	// MAC_GS_*
	xOptSheet gs;
	// a card's ROM: the list and the folder button, a pick going to its slot
	auto romPair = [this](QComboBox*& box, int slot) -> QWidget* {
		box = new QComboBox;
		QToolButton* btn = new QToolButton;
		btn->setIcon(QIcon(":/images/fileopen.png"));
		btn->setToolTip(tr("Pick a ROM file"));
		QComboBox* b = box;
		connect(b, QOverload<int>::of(&QComboBox::activated), this, [this, b, slot](int idx) {
			romSlotPick(slot, b->itemData(idx).toString());
		});
		connect(btn, &QToolButton::released, this, [this, b, slot]() {romSlotFile(b, slot);});
		return fieldPair(b, btn, false);
	};
	// the ROM row holds the card's own file: the original one's in the romset,
	// the NeoGS flash one for every machine
	gsRomStack = new QStackedWidget;
	gsRomStack->addWidget(romPair(gsRomBox, RSLOT_GS));
	gsRomStack->addWidget(romPair(ngsRomBox, RSLOT_NGS));
	connect(gsBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
		gsRomStack->setCurrentIndex((idx == MAC_GS_NEOGS) ? 1 : 0);
	});
	gs.field(tr("ROM"), gsRomStack);
	gs.line();
	gs.check(gsrbox, tr("Reset"), tr("The card is reset with the machine"));
	devRow(grid, tr("General Sound"), gsBox, gs.body, "Machine: General Sound");
	saaBox = devCombo(QStringList() << tr("Off") << tr("On"));
	devRow(grid, tr("SAA1099"), saaBox, NULL, NULL);

	grid = devGroup(cols, 1, 1, ":/images/grp-board.png", tr("Board features"));
	devRow(grid, tr("Turbo"), cbCpuTurbo, NULL, NULL);
	clockBox = devCombo(QStringList() << tr("None") << tr("Gluk"));	// MAC_CLOCK_*
	btn = devRow(grid, tr("Clock"), clockBox, NULL, NULL);
	clockRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << clockBox << btn;
	clockRow[0]->setToolTip(tr("Mr Gluk's clock on ports #EFF7, #DFF7, #BFF7. It tells your computer's time"));
	// the Evo's Wi-Fi: an ESP-01 on the AVR's ZiFi ports
	const QString lanTip = tr("Other computers can connect to the module's server (AT+CIPSERVER) and its UDP ports. If off, only this computer can (127.0.0.1), and a UDP link hears only the address it sent to");
	zifiBox = devCombo(QStringList() << tr("Not connected") << tr("ESP-01 (emulated)"));	// MAC_ZIFI_*
	zifiBox->setObjectName("zifiBox");
	cbZifiLan = new QCheckBox;
	xOptSheet zifi;
	zifi.check(cbZifiLan, tr("Server on the network"), lanTip, true);
	btn = devRow(grid, tr("ZiFi"), zifiBox, zifi.body, "Machine: ZiFi");
	zifiRow << grid->itemAtPosition(grid->rowCount() - 1, 0)->widget() << zifiBox << btn;
	zifiRow[0]->setToolTip(tr("The Wi-Fi module on the ZiFi ports, #xxEF. It reaches the network through this computer"));
	// the Robik's own
	auto robikRow = [this, grid](const QString& name, QComboBox* box, const QString& tip) {
		QToolButton* b = devRow(grid, name, box, NULL, NULL);
		QWidget* lab = grid->itemAtPosition(grid->rowCount() - 1, 0)->widget();
		lab->setToolTip(tip);
		box->setToolTip(tip);
		robikRows << lab << box << b;
	};
	shadowBox = devCombo(QStringList() << tr("Off") << tr("Port #0F (Robik)"));	// MAC_SHADOW_*
	robikRow(tr("Shadow RAM"), shadowBox, tr("16K of RAM at the ROM's addresses and how it is\n"
		"switched in. Port #0F (Robik): any IN or OUT on\n"
		"port 15 swaps ROM and RAM. Writes to the ROM's\n"
		"addresses go to the RAM. Not every board has it"));
	// a board taken to 128K has none here: page 3 is 128K software's, and how such a
	// board switched one nobody wrote down
	QString shadowTip = shadowBox->toolTip();
	QWidget* shadowLab = robikRows[robikRows.size() - 3];
	connect(ui.mszbox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, shadowTip, shadowLab, was = -1](int) mutable {
		int now = getRFIData(ui.mszbox);
		bool fits = now < MEM_128K;
		// the user taking the Robik to 128K or back: the other board boots its own ROM,
		// the 128 menu or 48 BASIC (the page filling the list is no such change)
		bool robik = conf.zx && (conf.zx->hw->id == HW_ROBIK);
		if (robik && memArmed && (was >= 0) && (now >= 0) && ((was < MEM_128K) != fits))
			resTarget = fits ? RES_48 : RES_128;
		was = now;
		QString tip = fits ? shadowTip : shadowTip + "\n\n" + tr("Not with 128 KB. It is not known\nhow those boards switched it");
		shadowBox->setEnabled(fits);
		shadowLab->setEnabled(fits);
		shadowBox->setToolTip(tip);
		shadowLab->setToolTip(tip);
		if (robik)
			fillRomSlots();		// which ROM boots goes with the size
	});
	brightBox = devCombo(QStringList() << tr("All bright") << tr("Two levels"));
	robikRow(tr("BRIGHT"), brightBox, tr("All bright: every color bright, as on the factory board.\n"
		"Two levels: as a 48K, with the jumper owners fitted"));
	edgesBox = devCombo(QStringList() << tr("Off") << tr("On"));
	robikRow(tr("Cell edges"), edgesBox, tr("A thin line where a character cell's colors change,\n"
		"as most boards show it"));
	finishGroups(cols);
	qobject_cast<QLabel*>(divRow[0])->setText(tr("SD card"));

	// THE NEXT'S OWN: NextZXOS's settings in its menu's words, this computer's for the Next among them
	nxArea = new QWidget;
	QVBoxLayout* nv = new QVBoxLayout(nxArea);
	nv->setContentsMargins(0, 0, 0, 0);
	QHBoxLayout* head = new QHBoxLayout;
	QLabel* logo = new QLabel;
	logo->setPixmap(QIcon(":/images/next.png").pixmap(24, 24));
	QLabel* title = new QLabel(tr("ZX Spectrum Next"));
	QFont tf = title->font();
	tf.setBold(true);
	title->setFont(tf);
	nxCore = new QLabel;
	QLabel* whose = new QLabel(tr("(the gray ones are set by NextZXOS)"));
	whose->setToolTip(tr("NextZXOS sets these in its NMI menu\n(Settings). Changes apply when the\nmenu closes"));
	QFrame* rule = hline();
	head->addWidget(logo);
	head->addWidget(title);
	head->addWidget(nxCore);
	head->addWidget(whose);
	head->addWidget(rule, 1);
	nv->addLayout(head);
	QGridLayout* ncols = new QGridLayout;		// as the usual groups (devGroup)
	nv->addLayout(ncols);
	// NextZXOS's values grayed: a field (as wide as its column's widest, lineUp) or a check box
	auto field = [this](const char* name, const QStringList& vals, const QString& tip) {
		QLineEdit* f = new QLineEdit;
		f->setEnabled(false);
		f->setFocusPolicy(Qt::NoFocus);
		int w = 0;
		foreach(const QString& v, vals) w = qMax(w, f->fontMetrics().horizontalAdvance(v));
		f->setFixedWidth(w + 12);		// the frame and the text margins
		f->setToolTip(tip);
		nxText[name] = f;
		return f;
	};
	auto lineUp = [](QGridLayout* g) {
		for (int c = 1; c < 4; c++) {
			QList<QLineEdit*> fs;
			for (int r = 0; r < g->rowCount(); r++) {
				QLayoutItem* itm = g->itemAtPosition(r, c);
				QLineEdit* f = itm ? qobject_cast<QLineEdit*>(itm->widget()) : NULL;
				if (f) fs << f;
			}
			int w = 0;
			foreach(QLineEdit* f, fs) w = qMax(w, f->minimumWidth());
			foreach(QLineEdit* f, fs) f->setFixedWidth(w);
		}
	};
	// a few check boxes in one cell
	auto pack = [](const QList<QWidget*>& ws) {
		QWidget* box = new QWidget;
		QHBoxLayout* hl = new QHBoxLayout(box);
		hl->setContentsMargins(0, 0, 0, 0);
		foreach(QWidget* w, ws) hl->addWidget(w);
		hl->addStretch(1);
		return box;
	};
	auto flag = [this](const char* name, const QString& text, const QString& tip) {
		QCheckBox* c = new QCheckBox(text);
		c->setEnabled(false);
		c->setToolTip(tip);
		nxFlag[name] = c;
		return c;
	};
	// a group's grid: the name, up to three values, room, a gear
	auto nxGroup = [ncols](int row, int col, const char* icon, const QString& title) {
		QGridLayout* g = devGroup(ncols, row, col, icon, title);
		g->setColumnStretch(1, 0);
		g->setColumnStretch(4, 1);
		g->setHorizontalSpacing(4);		// pairs of values in a row: a little closer
		return g;
	};
	// a row of such a grid; `span`: the last widget takes the room too; with no
	// name the row starts in the name's column
	auto line = [](QGridLayout* g, const QString& name, const QList<QWidget*>& ws, QToolButton* gearBtn, bool span) {
		int row = g->rowCount();
		int col = name.isEmpty() ? 0 : 1;
		if (col) g->addWidget(new QLabel(name), row, 0);
		for (int i = 0; i < ws.size(); i++) {
			bool last = (i == ws.size() - 1);
			g->addWidget(ws[i], row, col + i, 1, (last && span) ? 5 - col - i : 1);
		}
		if (gearBtn) g->addWidget(gearBtn, row, 5);
	};
	// a gear that opens a sheet of the usual groups
	auto gear = [this](QToolButton* sheet) {
		QToolButton* btn = sheetButton(NULL, NULL);
		btn->setEnabled(true);
		btn->setToolTip(tr("More settings"));
		connect(btn, &QToolButton::released, sheet, &QToolButton::click);
		return btn;
	};
	QString joyTip = tr("Sinclair 2, Kempston 1, Cursor, Sinclair 1,\nKempston 2, MD 1, MD 2 or Keyjoy");
	QStringList joys = QStringList() << tr("L: Kempston 2") << tr("R: Kempston 2");

	grid = nxGroup(0, 0, ":/images/fdd_disk.png", tr("Storage"));
	nxSdSum = new xElideLabel;
	line(grid, tr("SD card"), QList<QWidget*>() << nxSdSum, sheetButton(NULL, NULL), true);
	line(grid, "NextZXOS", QList<QWidget*>() << field("NextZXOS", QStringList() << "v2.09.99" << tr("not started"),
		tr("The NextZXOS the machine runs, from its card")), NULL, false);
	nxTapeSum = new QLabel;
	line(grid, tr("Tape"), QList<QWidget*>() << nxTapeSum, gear(tapeGear), true);

	grid = nxGroup(1, 0, ":/images/joystick.png", tr("Input"));
	line(grid, tr("Joystick"), QList<QWidget*>() << field("Joystick L", joys, tr("The left joystick:\n") + joyTip)
		<< field("Joystick R", joys, tr("The right joystick:\n") + joyTip), NULL, false);
	line(grid, tr("Mouse"), QList<QWidget*>() << field("Mouse DPI", QStringList() << tr("Standard DPI") << tr("Medium DPI"),
			tr("Low, Standard, Medium or High DPI"))
		<< field("Mouse Btn", QStringList() << tr("Right/Left"), tr("Left/Right, or swapped\nas Right/Left")), gear(mouseGear), false);
	// the row's name is this computer's switch: the mouse in use, DPI and buttons NextZXOS's
	nxMouseOn = new QCheckBox(tr("Mouse"));
	nxMouseOn->setToolTip(tr("Your mouse works as the Next's mouse.\nClick in the window to grab the pointer"));
	QLayoutItem* mlab = grid->itemAtPosition(grid->rowCount() - 1, 0);
	delete mlab->widget();
	grid->addWidget(nxMouseOn, grid->rowCount() - 1, 0);
	line(grid, tr("Keyboard"), QList<QWidget*>() << field("Keyboard", QStringList() << tr("Issue 3"),
		tr("Issue 3 or 2 sets what bit 6 of #FE\nreads with no tape playing")), NULL, false);
	lineUp(grid);

	// by device: the PSG, its chips' mono, the DACs, the beeper
	grid = nxGroup(0, 1, ":/images/speaker.png", tr("Sound"));
	line(grid, tr("PSG"), QList<QWidget*>()
		<< field("Audiochip", QStringList() << QString::fromUtf8("×3 ZXN-8950"),
			tr("YM, AY, ZXN-8950 or Off. x3 plays all three\n(TurboSound), x1 only the selected one"))
		<< field("Stereo", QStringList() << "ACB", tr("ABC or ACB, channels from left to right")), NULL, false);
	QString monoTip = tr("All three channels on both sides");
	line(grid, tr("AY mono"), QList<QWidget*>() << pack(QList<QWidget*>() << flag("AY0 Mono", "0", monoTip)
		<< flag("AY1 Mono", "1", monoTip) << flag("AY2 Mono", "2", monoTip)), NULL, true);
	line(grid, tr("DAC"), QList<QWidget*>() << flag("Covox", tr("Covox"), tr("The Covox, Soundrive and SpecDrum\nDAC ports")), NULL, true);
	line(grid, tr("Beeper"), QList<QWidget*>()
		<< field("BEEPer", QStringList() << tr("Speaker only") << tr("All outputs"), tr("All outputs, or the internal speaker only"))
		<< flag("Int. speaker", tr("Int. speaker"), tr("The internal speaker")), NULL, false);
	lineUp(grid);

	grid = nxGroup(1, 1, ":/images/grp-board.png", tr("Board features"));
	line(grid, tr("Timing"), QList<QWidget*>()
		<< field("CPU speed", QStringList() << "3.5 MHz" << "28 MHz", tr("CPU speed: 3.5, 7, 14 or 28 MHz,\nas programs set it"))
		<< field("Frequency", QStringList() << "50 Hz", tr("Frames: 50 or 60 Hz"))
		<< field("Timings", QStringList() << "Next (+3)" << "Pentagon", tr("48K, 128K, Next (+3) or Pentagon, with\nthat machine's frame and contention")), NULL, false);
	line(grid, QString(), QList<QWidget*>() << pack(QList<QWidget*>()
		<< flag("Contention", tr("Contention"), tr("The CPU is slowed down in the screen\nbanks (at 3.5 MHz)"))
		<< flag("Timex RD", tr("Timex RD"), tr("Port #FF reads back the Timex screen\nmode"))
		<< flag("ULAplus", tr("ULAplus"), tr("64 colors, when the program asks for them"))), NULL, true);
	cbEspLan = new QCheckBox;
	xOptSheet esp;
	esp.check(cbEspLan, tr("Server on the network"), lanTip, true);
	connect(cbEspLan, &QCheckBox::toggled, cbZifiLan, &QCheckBox::setChecked);	// one setting
	connect(cbZifiLan, &QCheckBox::toggled, cbEspLan, &QCheckBox::setChecked);
	for (int i = 0; i < 2; i++) {
		uartBox[i] = new QComboBox;
		uartBox[i]->setObjectName(i ? "uartPi" : "uartEsp");
		uartBox[i]->setEditable(true);
		uartBox[i]->setInsertPolicy(QComboBox::NoInsert);
		uartBox[i]->setToolTip(i ? tr("The serial port of this computer the Pi UART is wired to")
			: tr("The Wi-Fi module, emulated or a real one on a serial port of this computer"));
		uartBox[i]->setMinimumWidth(0);
		line(grid, i ? tr("Pi UART") : tr("ESP UART"), QList<QWidget*>() << uartBox[i],
			i ? sheetButton(NULL, NULL) : sheetButton(esp.body, "Machine: ESP UART"), true);
	}
	finishGroups(ncols);
	QWidget* page = new QWidget;
	QVBoxLayout* pv = new QVBoxLayout(page);
	pv->setContentsMargins(0, 0, 0, 0);
	pv->addWidget(area);
	pv->addWidget(nxArea);
	devArea = area;
	ui.verticalLayout_39->insertWidget(1, page);
	tidySoundPage();
}

// What the Next has set, in NextZXOS's words, as the machine has it now (Options
// stops the machine while it is open).
void SetupWin::fillNextGroup() {
	Computer* comp = conf.zx;
	if (comp->hw->id != HW_ZXNEXT) return;
	emu_lock();		// Options pauses the machine, but does not wait for it
	auto rd = [comp](int r) {return next_nr_peek(comp, r);};
	// the menu calls the +3 timing the Next's own
	static const char* const tim[4] = {"48K", "128K", "Next (+3)", "Pentagon"};
	static const char* const dpi[4] = {QT_TR_NOOP("Low"), QT_TR_NOOP("Standard"), QT_TR_NOOP("Medium"), QT_TR_NOOP("High")};
	static const char* const chip[4] = {"YM", "AY", "ZXN-8950", QT_TR_NOOP("Off")};
	static const char* const joy[8] = {"Sinclair 2", "Kempston 1", "Cursor", "Sinclair 1", "Kempston 2", "MD 1", "MD 2",
		QT_TR_NOOP("Keyjoy")};
	static const char* const mhz[4] = {"3.5", "7", "14", "28"};
	int r05 = rd(0x05), r06 = rd(0x06), r08 = rd(0x08), r09 = rd(0x09), r0a = rd(0x0a);
	QMap<QString, QString> v;
	QMap<QString, bool> f;
	v["Joystick L"] = tr("L: ") + tr(joy[(((r05 >> 3) & 1) << 2) | ((r05 >> 6) & 3)]);
	v["Joystick R"] = tr("R: ") + tr(joy[(((r05 >> 1) & 1) << 2) | ((r05 >> 4) & 3)]);
	v["Keyboard"] = (r08 & 0x01) ? tr("Issue 2") : tr("Issue 3");
	v["Mouse DPI"] = tr("%0 DPI").arg(tr(dpi[r0a & 3]));
	v["Mouse Btn"] = (r0a & 0x08) ? tr("Right/Left") : tr("Left/Right");
	v["Stereo"] = (r08 & 0x20) ? "ACB" : "ABC";
	v["BEEPer"] = (r06 & 0x40) ? tr("Speaker only") : tr("All outputs");
	v["Audiochip"] = QString::fromUtf8((r08 & 0x02) ? "×3 " : "×1 ") + tr(chip[r06 & 3]);
	v["CPU speed"] = QString("%0 MHz").arg(mhz[(rd(0x07) >> 4) & 3]);
	v["Frequency"] = (r05 & 0x04) ? "60 Hz" : "50 Hz";		// the one in use: a read merges it in
	v["Timings"] = tim[comp->next->timing & 3];
	char os[16];
	next_os_version(comp, os, sizeof(os));
	v["NextZXOS"] = os[0] ? QString(os) : tr("not started");
	int core = rd(0x01);
	nxCore->setText(tr("core %0.%1.%2").arg(core >> 4).arg(core & 15, 2, 10, QChar('0')).arg(rd(0x0e), 2, 10, QChar('0')));
	f["Int. speaker"] = r08 & 0x10;
	f["Covox"] = r08 & 0x08;
	f["AY0 Mono"] = r09 & 0x20;
	f["AY1 Mono"] = r09 & 0x40;
	f["AY2 Mono"] = r09 & 0x80;
	f["Contention"] = !(r08 & 0x40);
	f["Timex RD"] = r08 & 0x04;
	f["ULAplus"] = rd(0x85) & 0x01;
	emu_unlock();
	for (auto it = nxText.begin(); it != nxText.end(); ++it) it.value()->setText(v.value(it.key()));
	for (auto it = nxFlag.begin(); it != nxFlag.end(); ++it) it.value()->setChecked(f.value(it.key()));
}

// The volumes, named the way the devices are, with the master set apart.

// the drives' volume, there to set while they are heard
void SetupWin::driveVolEnable() {
	sldDriveVol->setEnabled(chkDriveOn->isChecked());
}

// Master's percent red if the output clipped in the seconds before Options opened (it
// pauses the machine, so nothing clips while it is up)
#define SND_CLIP_RECENT_MS	10000
void SetupWin::sndClipShow() {
	long long age = snd_clip_age_ms();
	bool recent = (age >= 0) && (age < SND_CLIP_RECENT_MS);
	sldMasterVol->mark(recent);
	sldMasterVol->label()->setToolTip(recent ? tr("Clipped %0 s ago. The mix was too loud").arg((age + 999) / 1000) : QString());
}

// Volumes: a row a channel - its box, named, a slider of one length, the percent
void SetupWin::tidySoundPage() {
	QGridLayout* grid = ui.gridLayout_14;
	int row = 0;
	auto line = [grid, &row](const QString& name) {
		QFrame* frm = hline();
		if (name.isEmpty()) {
			grid->addWidget(frm, row++, 0, 1, 3);
			return;
		}
		QHBoxLayout* head = new QHBoxLayout;
		head->addWidget(new QLabel(name));
		head->addWidget(frm, 1);
		grid->addLayout(head, row++, 0, 1, 3);
	};
	auto add = [grid, &row](QWidget* name, xMixSlider* sld) {
		grid->addWidget(name, row, 0);
		grid->addWidget(sld, row, 1);
		grid->addWidget(sld->label(), row, 2);
		row++;
	};
	// Master: the box is the toolbar's Mute, the speakers' alone
	chkMasterOn = new QCheckBox(tr("Master"));
	sldMasterVol = new xMixSlider(SND_VOL_NORM, SND_VOL_NORM);
	connect(chkMasterOn, &QCheckBox::toggled, sldMasterVol, &QWidget::setEnabled);
	add(chkMasterOn, sldMasterVol);
	line(QString());
	// the devices, in SND_CH_* order: unticked, out of the mix, recordings too
	QString names[SND_CH_COUNT] = {tr("Beeper"), tr("Tape"), tr("PSG"), tr("General Sound"), tr("DAC"), tr("SAA1099")};
	static const int order[SND_CH_COUNT] = {SND_CH_BEEP, SND_CH_TAPE, SND_CH_AY, SND_CH_SDRV, SND_CH_GS, SND_CH_SAA};
	for (int ch : order) {
		chkChOn[ch] = new QCheckBox(names[ch]);
		sldChVol[ch] = new xMixSlider(SND_VOL_MAX, SND_VOL_DEF);
		connect(chkChOn[ch], &QCheckBox::toggled, sldChVol[ch], &QWidget::setEnabled);
		add(chkChOn[ch], sldChVol[ch]);
	}
	// the drives last, apart: not the machine's sound but the mechanisms' own (what each drive
	// sounds like is the Floppy disk sheet's)
	line(tr("Mechanics"));
	chkDriveOn = new QCheckBox(tr("Floppy drives"));
	chkDriveOn->setToolTip(tr("The drives' head, motor and disk sounds"));
	sldDriveVol = new xMixSlider(SND_VOL_MAX, SND_VOL_DRIVE_DEF);
	connect(chkDriveOn, &QCheckBox::toggled, this, &SetupWin::driveVolEnable);
	// ticked with Fast Disk Access on: turn it off on the Floppy disk sheet, applied with OK
	connect(chkDriveOn, &QCheckBox::clicked, this, [this](bool on) {
		if (on && bdtbox->isChecked() && !np_sync_guest() && fdaTurnOff(this)) {
			bdtbox->setChecked(false);
			fdaTakenOff = true;
		} else if (!on && fdaTakenOff) {
			bdtbox->setChecked(true);
			fdaTakenOff = false;
		}
	});
	connect(bdtbox, &QCheckBox::clicked, this, [this]() {fdaTakenOff = false;});	// the player's own
	add(chkDriveOn, sldDriveVol);
	grid->setColumnStretch(1, 1);
	// the gaps that stood above GS reset and under the output rows
	foreach(QLayout* lay, QList<QLayout*>() << ui.gridLayout_5) {
		for (int i = lay->count() - 1; i >= 0; i--) {
			if (lay->itemAt(i)->spacerItem())
				delete lay->takeAt(i);
		}
	}
	// the groups keep their height, the page's spare room goes under them
	ui.verticalLayout_43->addStretch(1);
}

// what the rows with no choice of their own show
void SetupWin::fillDevSummary() {
	QStringList tape;
	if (cbTapeFast->isChecked()) {
		tape << tr("fast");
		if (cbTapeFlash->isChecked()) tape << tr("flash");
		if (cbTapeEdge->isChecked()) tape << tr("edge");
	}
	if (cbTapeAuto->isChecked()) tape << tr("auto");
	tapeSum->setText(tape.isEmpty() ? tr("plain") : tape.join(", "));
	nxTapeSum->setText(tapeSum->text());
	Computer* comp = conf.zx;
	QString sd = comp->sdc->image ? QString::fromLocal8Bit(comp->sdc->image) : QString();
	QString slot = comp->slot->path ? QString::fromLocal8Bit(comp->slot->path) : QString();
	sdSum->setText(sd.isEmpty() ? tr("(no card)") : QFileInfo(sd).fileName());
	nxSdSum->setFull(sd.isEmpty() ? tr("(no card)") : QDir::toNativeSeparators(sd));
	slotSum->setText(slot.isEmpty() ? tr("(empty)") : QFileInfo(slot).fileName());
}

// THE divMMC's FIRMWARE
//
// The combo shows what the EEPROM holds, told by its bytes: a bundled esxDOS
// release, erased, or something else - flashed in the machine or loaded from a
// file. A choice is written by Apply, so opening and closing Options never
// touches the chip.

#define	DIVFW_ESX	"@esx:"		// and the release
#define	DIVFW_ERASED	"@erased"
#define	DIVFW_CHIP	"@chip"		// keep what the chip has

// what the EEPROM would hold after a choice; empty if it can't be read
static QByteArray div_fw_bytes(const QString& choice) {
	QString path = choice;
	if (choice == DIVFW_ERASED) return QByteArray(DIV_EE_SIZE, (char)0xff);
	if (choice.startsWith(DIVFW_ESX))
		path = QString::fromLocal8Bit(div_esx_rom(choice.mid(strlen(DIVFW_ESX)).toStdString()).c_str());
	QFile file(path);
	if (!file.open(QFile::ReadOnly)) return QByteArray();
	QByteArray res = file.read(DIV_EE_SIZE);
	if (res.isEmpty()) return res;
	res.append(QByteArray(DIV_EE_SIZE - res.size(), (char)0xff));	// a shorter file leaves the rest erased
	return res;
}

static QByteArray div_chip_bytes() {
	return QByteArray((const char*)conf.zx->div->data, DIV_EE_SIZE);
}

// the esxDOS banner in an image ("v0.8.8-DivMMC"), to tell one custom firmware from another
static QString div_fw_banner(const QByteArray& img) {
	QRegularExpressionMatch m = QRegularExpression("v\\d+\\.\\d+\\.\\d+-Div\\w+").match(QString::fromLatin1(img));
	return m.hasMatch() ? m.captured(0) : QString();
}

void SetupWin::fillDivFirmware() {
	QByteArray chip = div_chip_bytes();
	divFwBox->clear();
	for (int i = 0; div_esx_releases[i]; i++)
		divFwBox->addItem(QString("esxDOS %0").arg(div_esx_releases[i]), QString(DIVFW_ESX) + div_esx_releases[i]);
	divFwBox->addItem(tr("(erased)"), DIVFW_ERASED);
	std::string rel = div_esx_release_of(conf.zx->div->data);
	if (!rel.empty()) {
		divFwBox->setCurrentIndex(divFwBox->findData(QString(DIVFW_ESX) + rel.c_str()));
	} else if (chip == div_fw_bytes(DIVFW_ERASED)) {
		divFwBox->setCurrentIndex(divFwBox->findData(DIVFW_ERASED));
	} else {
		QString ban = div_fw_banner(chip);
		divFwBox->addItem(ban.isEmpty() ? tr("Custom") : tr("Custom: %0").arg(ban), DIVFW_CHIP);
		divFwBox->setItemData(divFwBox->count() - 1, tr("What the EEPROM holds now"), Qt::ToolTipRole);
		divFwBox->setCurrentIndex(divFwBox->count() - 1);
	}
}

void SetupWin::divFirmwareFile() {
	QString path = QFileDialog::getOpenFileName(this, tr("Firmware"), "", tr("Images (*.bin *.rom);;All files (*)"), NULL, QFileDialog::DontUseNativeDialog);
	if (path.isEmpty()) return;
	if (div_fw_bytes(path).isEmpty()) {
		shitHappens("Can't read that file");
		return;
	}
	int idx = divFwBox->findData(path);
	if (idx < 0) {
		divFwBox->addItem(tr("Custom: %0").arg(QFileInfo(path).fileName()), path);
		idx = divFwBox->count() - 1;
		divFwBox->setItemData(idx, plainTip(path), Qt::ToolTipRole);
	}
	divFwBox->setCurrentIndex(idx);
}

// The choice into the chip, if it changes what the chip holds. A firmware that is
// only in the chip is not replaced without asking. Returns true if it wrote.
bool SetupWin::applyDivFirmware() {
	QString choice = divFwBox->currentData().toString();
	if (choice == DIVFW_CHIP) return false;
	QByteArray img = div_fw_bytes(choice);
	QByteArray chip = div_chip_bytes();
	if (img.isEmpty() || (img == chip)) return false;
	bool known = !div_esx_release_of(conf.zx->div->data).empty() || (chip == div_fw_bytes(DIVFW_ERASED));
	if (!known && !areSure("The firmware in the EEPROM will be lost. Replace it?")) return false;
	DivMMC* div = conf.zx->div;
	emu_lock();
	memcpy(div->data, img.constData(), DIV_EE_SIZE);
	div->eeDirty = 1;
	div_map(div);
	emu_unlock();
	return true;
}

// the rows of the drives that are fitted; a +3 has two at most
void SetupWin::showDriveRows() {
	int max = (getRFIData(diskTypeBox) == DIF_P3DOS) ? 2 : 4;
	QStandardItemModel* cnts = qobject_cast<QStandardItemModel*>(drvCountBox->model());
	for (int i = 0; i < 4; i++) {
		if (cnts) cnts->item(i)->setEnabled(i < max);
		foreach(QWidget* w, drvRow[i]) w->setVisible(i < qMin(max, getRFIData(drvCountBox)));
	}
}

// rows only some cores have
void SetupWin::showDevRows() {
	int hw = conf.zx->hw->id;
	bool sd = hw_has_sd(conf.zx->hw);
	bool slot = (hw == HW_ZX48) || (hw == HW_ALF);
	// only these read PC scancodes
	bool kbd = (hw == HW_ATM2) || (hw == HW_PENTEVO) || (hw == HW_TSLAB);
	foreach(QWidget* w, sdRow) w->setVisible(sd);
	bool takesDiv = hw_takes_divmmc(conf.zx->hw);
	bool takesZc = hw_takes_zc(conf.zx->hw);
	foreach(QWidget* w, divRow) w->setVisible(takesDiv || takesZc);
	comboRow(divBox, SD_BOARD_DIVMMC, takesDiv);
	comboRow(divBox, SD_BOARD_ZC, takesZc);
	QString divTip = takesDiv ? tr("Floppy and hard disk controllers are\nunavailable while divMMC is enabled") : QString();
	divRow[0]->setToolTip(divTip);
	divBox->setToolTip(divTip);
	foreach(QWidget* w, slotRow) w->setVisible(slot);
	foreach(QWidget* w, kbdRow) w->setVisible(kbd);
	foreach(QWidget* w, clockRow) w->setVisible(hw_takes_gluk(conf.zx->hw));
	foreach(QWidget* w, zifiRow) w->setVisible(hw_takes_zifi(conf.zx->hw));
	foreach(QWidget* w, robikRows) w->setVisible(hw == HW_ROBIK);
	showDriveRows();
	showBoardStorage();
	// the Next sets itself up, by its nextregs: its own groups in place of the usual
	bool next = (hw == HW_ZXNEXT);
	// the one going away first: both shown for a moment would stretch the window
	(next ? devArea : nxArea)->hide();
	(next ? nxArea : devArea)->show();
	ratWheel->setEnabled(!next);		// always read on the Next
	ui.gbCpu->setEnabled(!next);
	ui.gbUla->setEnabled(!next);
	ui.gbBoard->setEnabled(!next);
	// the Next sets these itself, by its NextZXOS settings
	ui.pbAdvMachine->setEnabled(!next);
	if (next) advWin->hide();
	fillNextGroup();
	QString fixed = tr("Built into this board");
	// ALF reads its two joysticks its own way, on #1F and #FE
	joyBox->setEnabled(hw != HW_ALF);
	joyBox->setToolTip((hw == HW_ALF) ? fixed : QString());
	const bool fuller = hw_takes_fuller(conf.zx->hw);
	comboRow(cbPsgCount, cbPsgCount->findData(PSG_FULLER), hw_takes_fuller_box(conf.zx->hw));
	comboRow(joyBox, JOYROW_FULLER, fuller);
	comboRow(joy2Box, MAC_JOY2_FULLER, fuller);
	showJoy2Row();
	QStandardItemModel* joys = qobject_cast<QStandardItemModel*>(joyBox->model());
	if (joys) {
		bool k8 = hw_kempston8(conf.zx->hw);
		joys->item(MAC_JOY_KEMPSTON8)->setEnabled(k8);
		joys->item(MAC_JOY_KEMPSTON8)->setToolTip(k8 ? QString() : tr("This board's joystick port has no Fire 2 to Fire 4"));
	}
	// the +2A and +3 never page TR-DOS in
	QStandardItemModel* difs = qobject_cast<QStandardItemModel*>(diskTypeBox->model());
	int bdi = diskTypeBox->findData(DIF_BDI);
	if (difs && (bdi >= 0)) difs->item(bdi)->setEnabled((hw != HW_PLUS2A) && (hw != HW_PLUS3));
	fillDosRom();
	fillDevSummary();
}

// The Floppy disk and Hard disk rows: a controller on the board is not swapped out, and
// with the divMMC set on both are out of the machine - they keep what they say,
// for when it goes. Follows the SD card row before Apply.
void SetupWin::showBoardStorage() {
	const xMachine* mac = xm_find(conf.macId);
	int bi = mac ? mac->builtin : 0;
	int sd = sdBoard();
	bool board = (sd == SD_BOARD_DIVMMC);
	// the gear's sheet is the divMMC's: nothing to set up for a Z-Controller
	divRow[2]->setEnabled(hw_takes_divmmc(conf.zx->hw) && (sd != SD_BOARD_ZC));
	QString fixed = tr("Built into this board");
	QString out = tr("Unavailable while divMMC is enabled");
	foreach(QWidget* w, diskRow) w->setEnabled(!board);
	foreach(QWidget* w, hddRow) w->setEnabled(!board);
	diskTypeBox->setEnabled(!board && !(bi & MAC_BI_DISK));
	diskTypeBox->setToolTip(board ? out : (bi & MAC_BI_DISK) ? fixed : QString());
	hiface->setEnabled(!board && !(bi & MAC_BI_IDE));
	hiface->setToolTip(board ? out : (bi & MAC_BI_IDE) ? fixed : QString());
	clockBox->setEnabled(!(bi & MAC_BI_CLOCK));
	clockBox->setToolTip((bi & MAC_BI_CLOCK) ? fixed : QString());
	// the board on takes the disk controllers out (comp_board_storage): its name marks it
	QLabel* divName = qobject_cast<QLabel*>(divRow.value(0));
	if (divName) divName->setText(board ? tr("SD card (!)") : tr("SD card"));
}

// the SD card row's choice, of the boards this machine takes
int SetupWin::sdBoard() {
	int idx = divBox->currentIndex();
	if ((idx == SD_BOARD_DIVMMC) && hw_takes_divmmc(conf.zx->hw)) return SD_BOARD_DIVMMC;
	if ((idx == SD_BOARD_ZC) && hw_takes_zc(conf.zx->hw)) return SD_BOARD_ZC;
	return SD_BOARD_NONE;
}

// THE WHOLE CONFIGURATION, IN AND OUT
//
// One text file with the settings, the layouts and the machines of your own.
// Importing one or going back to the defaults reads the configuration again
// under the running machine, so the page has to be filled from scratch after.

#define	CFG_FILTER	"Xpeccy+ settings (*.conf);;All files (*)"
#define	CFG_NAME	"xpeccy-settings.conf"

void SetupWin::cfgExport() {
	QString path = QFileDialog::getSaveFileName(this, tr("Export settings"),
		QString::fromLocal8Bit(conf.path.confDir.c_str()) + SLASH CFG_NAME,
		tr(CFG_FILTER));
	if (path.isEmpty()) return;
	apply();				// what is written is what the page shows
	if (!xconf_export(path))
		shitHappens("Could not write the settings file");
}

void SetupWin::cfgLoaded() {
	start();
	emit s_apply();
	fitWidths();		// the style of the settings just read
	emit s_prf_changed();
}

void SetupWin::cfgImport() {
	if (np_sync_refuse()) return;
	QString path = QFileDialog::getOpenFileName(this, tr("Import settings"),
		QString::fromLocal8Bit(conf.path.confDir.c_str()) + SLASH CFG_NAME,
		tr(CFG_FILTER));
	if (path.isEmpty()) return;
	if (!areSure("Load the settings from this file?\n"
		"All your settings are replaced, this machine included.")) return;
	if (np_sync_refuse()) return;		// a join may end while it asks
	if (!xconf_import(path)) {
		shitHappens("Could not read the settings file");
		return;
	}
	cfgLoaded();
}

void SetupWin::cfgReset() {
	if (np_sync_refuse()) return;
	if (!areSure("Reset to the emulator's default settings?\nYour own machines are kept.")) return;
	if (np_sync_refuse()) return;
	if (!xconf_reset()) {
		shitHappens("Could not read the settings");
		return;
	}
	cfgLoaded();
}

// A machine of the user's own: this one, under a name of its own, inheriting
// the machine it was made from. What was changed on that machine is already its
// own file, so it is left as it is.

// what the two buttons may do with the machine that is up

void SetupWin::updateMachineButtons() {
	ui.pbDelMachine->setEnabled(xm_is_users(conf.macId));
	ui.pbResetMachine->setEnabled(xm_is_changed(conf.macId));
}

void SetupWin::saveMachine() {
	const xMachine* mac = xm_find(conf.macId);
	if (!mac) return;
	bool ok = false;
	QString name = QInputDialog::getText(this, "Save as new machine",
		"Name for the new machine:", QLineEdit::Normal,
		QString::fromLocal8Bit(mac->name.c_str()) + " (mine)", &ok);
	name = name.trimmed();
	if (!ok || name.isEmpty()) return;
	std::string nam = std::string(name.toLocal8Bit().data());
	if (!xm_name_free(nam)) {
		shitHappens("This name is already taken.\nGive this one another name.");
		return;
	}
	// what is saved is what the page shows, so the page goes in first
	std::string was = conf.macId;
	apply();
	if (conf.macId != was) return;		// that was a machine switch, not a save
	std::string id = xm_free_id(nam);
	if (!xm_save_as(id, nam)) {
		shitHappens("Could not write the machine file");
		return;
	}
	xm_choose(id);
	start();
	emit s_prf_changed();
}

void SetupWin::delMachine() {
	if (!xm_is_users(conf.macId)) {
		shitHappens("This is a built-in machine, so it cannot be deleted.\n"
			"Restore machine undoes your changes to it.");
		return;
	}
	if (!areSure("Delete this machine?")) return;
	const xMachine* mac = xm_find(conf.macId);
	std::string id = conf.macId;
	std::string back = mac ? mac->parent : std::string();
	if (!xm_delete(id)) {
		shitHappens("Could not delete the machine file");
		return;
	}
	// a machine of the user's is gone for good: on to the one it was made from
	id = back;
	if (!xm_find(id)) id = xm_list().isEmpty() ? std::string() : xm_list().first().id;
	conf.macId.clear();		// nothing to save into a machine that is gone
	if (!id.empty()) xm_set(id);
	start();
	emit s_prf_changed();
}

void SetupWin::resetMachine() {
	if (!areSure(xm_is_users(conf.macId)
		? "Undo all your changes and go back to the machine this one was copied from?"
		: "Restore this machine's original settings, undoing all your changes?")) return;
	xm_reset_over();
	start();
	emit s_prf_changed();
}

void SetupWin::romPreset() {
	const xMachine* mac = xm_find(conf.macId);
	if (!mac) return;
	roms = mac->roms;
	rsmodel->fill(&roms);
	fillRomSlots();
}

// THE SET AS THE MACHINE WEARS IT
//
// One row per slot, with the files to put in it. Where a file starts, how much
// of it is read and where it lands are in the window behind Expert settings.


static QStringList rom_files() {
	QDir dir(QString::fromLocal8Bit(conf.path.romDir.c_str()));
	QStringList res;
	QDirIterator it(dir.absolutePath(), QStringList() << "*.rom" << "*.bin",
			QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		it.next();
		res << dir.relativeFilePath(it.filePath());
	}
	res.sort(Qt::CaseInsensitive);
	return res;
}

void SetupWin::showRomFiles() {
	romWin->show();
	romWin->raise();
}

void SetupWin::fillRomSlots() {
	QLayoutItem* itm;
	while ((itm = ui.gridRomSlots->takeAt(0)) != NULL) {
		delete itm->widget();
		delete itm;
	}
	const xMachine* mac = xm_find(conf.macId);
	if (!mac) return;
	QStringList files = rom_files();
	QVector<int> from = xm_rom_cover(roms, mac->romBanks);
	int hw = conf.zx->hw->id;
	bool resets = false;
	int row = 0;
	// what boots goes with the size as picked here (the Robik's own ROM at 48 KB)
	int ram = getRFIData(ui.mszbox);
	for (int i = 0; i < mac->romBanks; i++) {
		xRomRole role = hw_rom_role_ram(hw, (ram > 0) ? ram : conf.zx->mem->ramSize, i);
		QString name = QString("ROM %0").arg(i);
		if (role.name) name += QString(" (%0)").arg(role.name);
		QRadioButton* rb = NULL;
		if (role.res >= 0) {
			rb = new QRadioButton;
			rb->setToolTip(tr("Boot from this ROM"));
			rb->setEnabled(!romSlotFileName(i).isEmpty() || (from[i] >= 0));
			rb->setChecked(role.res == resTarget);
			resGroup->addButton(rb, role.res);
			ui.gridRomSlots->addWidget(rb, row, 0);
			resets = true;
		}
		addRomSlot(row, name, i, files, true, from[i], rb);
		row++;
	}
	// only a machine with a text mode draws from a font rom
	addRomSlot(row++, "Font", RSLOT_FONT, files, !mac->roms.fntFile.empty(), -1);
	// spare height under the rows, so they do not spread out
	ui.gridRomSlots->addItem(new QSpacerItem(20, 0, QSizePolicy::Minimum,
		QSizePolicy::Expanding), row, 0);
	ui.labResetHint->setVisible(resets);
	fillGsRom(files);
	fillDosRom();
	fillRomSummary();
}

// the page's one button: the files in the banks, in bank order

void SetupWin::fillRomSummary() {
	QStringList names;
	const xMachine* mac = xm_find(conf.macId);
	int banks = mac ? mac->romBanks : 4;
	for (int i = 0; i < banks; i++) {
		QString nam = romSlotFileName(i);
		if (!nam.isEmpty())
			names.append(QFileInfo(nam).completeBaseName());
	}
	QString txt = names.isEmpty() ? tr("(none)") : names.join(", ");
	ui.pbRomSet->setText(txt);		// the button cuts it short itself
	ui.pbRomSet->setToolTip(names.isEmpty() ? tr("The ROM files this machine runs") : plainTip(names.join("\n")));
}

// the TR-DOS ROM, which the Beta Disk's window picks; on a machine whose
// firmware carries it, or with no Beta Disk, there is nothing to pick

void SetupWin::fillDosRom() {
	int bank = hw_reset_bank(conf.zx->hw->id, RES_DOS);
	bool bdi = (getRFIData(diskTypeBox) == DIF_BDI);
	dosRomBox->clear();
	if (bank < 0) {
		dosRomBox->addItem(tr("(in the firmware)"), QString());
	} else {
		dosRomBox->addItem(tr("(empty)"), QString());
		foreach(QString f, rom_files()) dosRomBox->addItem(f, f);
		QString cur = romSlotFileName(bank);
		if (!cur.isEmpty() && (dosRomBox->findData(cur) < 0)) dosRomBox->insertItem(1, cur, cur);
		dosRomBox->setCurrentIndex(qMax(0, dosRomBox->findData(cur)));
	}
	dosRomBox->setEnabled(bdi && (bank >= 0));
	dosRomBtn->setEnabled(bdi && (bank >= 0));
}

// the General Sound's ROM and the NeoGS flash, which its own window picks

void SetupWin::fillGsRom(const QStringList& files) {
	foreach(QComboBox* box, QList<QComboBox*>() << gsRomBox << ngsRomBox) {
		box->clear();
		box->addItem(tr("(empty)"), QString());
		foreach(QString f, files) box->addItem(f, f);
	}
	rom_box_pick(gsRomBox, romSlotFileName(RSLOT_GS));
	rom_box_pick(ngsRomBox, ngsPick);
}

// the file in a slot, or an empty string when there is none

QString SetupWin::romSlotFileName(int slot) {
	std::string res;
	if (slot == RSLOT_GS) {
		res = roms.gsFile;
	} else if (slot == RSLOT_NGS) {
		return ngsPick;
	} else if (slot == RSLOT_FONT) {
		res = roms.fntFile;
	} else {
		foreach(xRomFile rf, roms.roms) {
			if (rf.roffset == slot * 16) res = rf.name;
		}
	}
	return QString::fromUtf8(res.c_str());		// rom names are UTF-8
}

// boot: the slot's radio, which its name picks while it can be picked; else the name is its list's
void SetupWin::addRomSlot(int row, QString name, int slot, const QStringList& files, bool has, int from, QRadioButton* boot) {
	QLabel* lab = new QLabel(name);
	lab->setEnabled(has);
	QComboBox* box = new QComboBox;
	box->setMinimumWidth(200);
	box->setMaximumWidth(200);
	QString none = has ? tr("(empty)") : tr("(not fitted)");
	if (from >= 0) none = tr("(from ROM %0)").arg(from);
	box->addItem(none, QString());
	foreach(QString f, files) {
		box->addItem(f, f);
	}
	QString cur = romSlotFileName(slot);
	// a file that is missing, or one of the user's own from elsewhere
	if (!cur.isEmpty() && (box->findData(cur) < 0)) box->insertItem(1, cur, cur);
	box->setCurrentIndex(qMax(0, box->findData(cur)));
	box->setEnabled(has);
	connect(box, QOverload<int>::of(&QComboBox::activated), this, [=](int idx){
		romSlotPick(slot, box->itemData(idx).toString());
	});
	QToolButton* btn = new QToolButton;
	btn->setIcon(QIcon(":/images/fileopen.png"));
	btn->setToolTip(tr("Pick a ROM file"));
	btn->setEnabled(has);
	connect(btn, &QToolButton::released, this, [=](){ romSlotFile(box, slot); });
	label_for(lab, (boot && boot->isEnabled()) ? (QWidget*)boot : (QWidget*)box);
	ui.gridRomSlots->addWidget(lab, row, 1);
	ui.gridRomSlots->addWidget(box, row, 2);
	ui.gridRomSlots->addWidget(btn, row, 3);
}

// a file from anywhere, which is kept as the path it is

void SetupWin::romSlotFile(QComboBox* box, int slot) {
	QString dir = QString::fromLocal8Bit(conf.path.romDir.c_str());
	QString file = QFileDialog::getOpenFileName(this, tr("ROM file"), dir,
		tr("ROM images (*.rom *.bin);;All files (*)"));
	if (file.isEmpty()) return;
	QFile test(file);
	if (!test.open(QFile::ReadOnly)) {
		shitHappens(QString("Can't read that file:\n%0")
			.arg(QDir::toNativeSeparators(file)).toUtf8().constData());
		return;
	}
	test.close();
	QString rel = QDir(dir).relativeFilePath(file);
	if (!rel.startsWith("..")) file = rel;	// under the rom directory
	if (box->findData(file) < 0) box->insertItem(1, file, file);
	box->setCurrentIndex(box->findData(file));
	romSlotPick(slot, file);
}

void SetupWin::romSlotPick(int slot, const QString& file) {
	std::string name = std::string(file.toUtf8().data());
	if (slot == RSLOT_GS) {
		roms.gsFile = name;
	} else if (slot == RSLOT_NGS) {
		ngsPick = file;
		return;			// not the romset's
	} else if (slot == RSLOT_FONT) {
		roms.fntFile = name;
	} else {
		xm_rom_set_file(roms, slot, name);
	}
	rsmodel->fill(&roms);
	fillRomSummary();
}

void SetupWin::addRom() {
	xRomFile f;
	f.name[0] = 0;
	f.foffset = 0;
	f.fsize = 0;
	f.roffset = 0;
	eidx = -1;
	rseditor->edit(f);
}

void SetupWin::delRom() {
	QModelIndexList qmil = ui.tvRomset->selectionModel()->selectedRows();
	int row = (qmil.size() > 0) ? qmil.first().row() : -1;
	if (row < 0) return;
	int sz = roms.roms.size();
	if (row < sz) {
		roms.roms.erase(roms.roms.begin() + row);
	} else if (row == sz) {
		roms.gsFile.clear();
	} else if (row == sz+1) {
		roms.fntFile.clear();
	}
	rsmodel->fill(&roms);
	fillRomSlots();
}

void SetupWin::editRom() {
	QModelIndexList qmil = ui.tvRomset->selectionModel()->selectedRows();
	int row = (qmil.size() > 0) ? qmil.first().row() : -1;
	if (row < 0) return;
	xRomFile f;
	f.foffset = 0;
	f.fsize = 0;
	f.roffset = 0;
	int sz = roms.roms.size();
	if (row < sz) {
		f = roms.roms[row];
	} else if (row == sz) {
		f.name = roms.gsFile;
	} else if (row == sz+1) {
		f.name = roms.fntFile;
	}
	eidx = row;
	rseditor->edit(f);
}

void SetupWin::setRom(xRomFile f) {
	int sz = roms.roms.size();
	if (eidx < 0) {
		roms.roms.push_back(f);
	} else if (eidx < sz) {
		roms.roms[eidx] = f;
	} else if (eidx == sz) {
		roms.gsFile = f.name;
	} else if (eidx == sz+1) {
		roms.fntFile = f.name;
	}
	rsmodel->fill(&roms);
	fillRomSlots();
}

// lists

void SetupWin::buildkeylist() {
	ui.keyMapBox->clear();
	ui.keyMapBox->addItem(tr("By machine"), KMAP_MACHINE);
	for (const auto& km : keymap_list())
		ui.keyMapBox->addItem(km.first, km.second);
	// a picked file that is gone reads as the built-in one, next after By machine
	setRFIndex(ui.keyMapBox, conf.kmapBymac ? QString(KMAP_MACHINE) : QString::fromUtf8(conf.kmapName.c_str()), conf.kmapBymac ? 0 : 1);
}

// the core's mask bit, and the size it stands for (768K has no bit of its own)
struct xMemName {
	int mask;
	int size;
	const char* name;
};

static xMemName memNameTab[] = {
	{MEM_16K, MEM_16K, "16 KB"},
	{MEM_32K, MEM_32K, "32 KB"},
	{MEM_64K, MEM_64K, "64 KB"},
	{MEM_128K, MEM_128K, "128 KB"},
	{MEM_256K, MEM_256K, "256 KB"},
	{MEM_512K, MEM_512K, "512 KB"},
	{MEM_768K, MEM_512K + MEM_256K, "768 KB"},
	{MEM_1M, MEM_1M, "1024 KB"},
	{MEM_2M, MEM_2M, "2048 KB"},
	{MEM_4M, MEM_4M, "4096 KB"},
	{-1, 0, ""}
};

void SetupWin::setmszbox(int idx) {
	// the size that machine comes up with, not the one the last machine had:
	// switching machines loads the new one, it does not carry this page over
	int t = 0;
	int size = xm_ram_size(std::string(ui.machbox->itemData(idx).toString().toLocal8Bit().data()), &t);
	if (!t) return;
	bool armed = memArmed;		// the list refilled is not the user's pick
	memArmed = false;
	ui.mszbox->clear();
	idx = 0;
	while (memNameTab[idx].mask > 0) {
		// a core whose 64K is 48K of RAM, the rest ROM: shown as what it has
		bool is48 = (memNameTab[idx].mask == MEM_64K) && (t & MEM_48K);
		if (t & memNameTab[idx].mask)
			ui.mszbox->addItem(is48 ? "48 KB" : memNameTab[idx].name, memNameTab[idx].size);
		idx++;
	}
	ui.mszbox->setCurrentIndex(ui.mszbox->findData(size));
	memArmed = armed;
}

// hobeta header crc = ((105 + 257 * std::accumulate(data, data + 15, 0u)) & 0xffff))

// video

// the label beside the slider says what the mode gives on this machine - the
// fixed sizes are the same everywhere, overscan is not, and a machine whose own
// screen modes need more border shows that much whatever the slider says
void SetupWin::chabsz() {
	Computer* comp = conf.zx;
	int mode = ui.bszsld->value();
	if (mode < comp->vid->brdmin) mode = comp->vid->brdmin;
	ui.bszlab->setText(borderText(mode));
}

// a border size's name and the frame it gives on this machine
QString SetupWin::borderText(int mode) {
	vCoord sz = vid_crop_size(conf.zx->vid, mode);
	return QString("%0 (%1×%2)").arg(brd_mode_name(mode)).arg(sz.x).arg(sz.y);
}

// the label beside the overclock slider says what the cpu ends up on - the board's
// own turbo is not in this number, the clock indicator is where the whole truth is
void SetupWin::chaspd() {
	Computer* comp = conf.zx;
	int pos = ui.sldSpeed->value();
	ui.labSpeed->setText(xspeed_name(pos) + QString(" (%0 MHz)").arg(comp->cpuFrq * xspeed_mult(pos), 0, 'g', 6));
}

void SetupWin::chaflc() {
	int val = ui.sldNoflic->value() * 2;
	ui.labNoflic->setText(val == 0 ? "0% (off)" : QString("%0%").arg(val));
}

void SetupWin::chapsg() {
	int psg = getRFIData(cbPsgCount);
	int on = (psg != PSG_NONE);
	int fm = (psg == PSG_TSFM);
	const bool box = (psg == PSG_FULLER);
	// the Box is an AY; the chip before it comes back after it
	if (box && (boxChip < 0)) {
		boxChip = getRFIData(cbPsgType);
	} else if (!box && (boxChip >= 0)) {
		setRFIndex(cbPsgType, boxChip);
		boxChip = -1;
	}
	// TurboSound FM is two YM2203 and nothing else; the others never are
	QStandardItemModel* types = qobject_cast<QStandardItemModel*>(cbPsgType->model());
	int fmrow = cbPsgType->findData(SND_YM2203);
	if (types && (fmrow >= 0)) types->item(fmrow)->setEnabled(fm);
	if (fm) setRFIndex(cbPsgType, SND_YM2203);
	else if (box) setRFIndex(cbPsgType, SND_AY);
	else if (getRFIData(cbPsgType) == SND_YM2203) setRFIndex(cbPsgType, SND_YM);
	cbPsgType->setEnabled(on && !fm && !box);
	cbPsgFrq->setEnabled(on);
	labPsgAuto->setText(box ? tr("Auto is the Box's own clock") : tr("Auto follows the CPU clock"));
	// the clock is shown as the chip's own, and set as an AY's
	int mul = chip_frq_mul(getRFIData(cbPsgType));
	double ay = opt_get_psg_frq(cbPsgFrq) / psgFrqMul;	// 0: Auto
	bool moved = (mul != psgFrqMul);
	psgFrqMul = mul;
	double base = xcpu_frq_parse(ui.cbCpuFrq->currentText(), conf.zx->cpuFrq);
	QStringList txt(QString("Auto - %0").arg(box ? FULLER_AY_MHZ : base / 2 * mul, 0, 'g', 7));
	for (const auto& p : psgFrqTab)
		txt << QString("%0 - %1").arg(p.frq * mul, 0, 'g', 7).arg(p.name);
	for (int i = 0; i < txt.size(); i++) {
		if (cbPsgFrq->itemText(i) == txt[i]) continue;
		cbPsgFrq->setItemText(i, txt[i]);
		moved = true;
	}
	if (moved)		// renaming the current item wipes a figure typed in
		opt_set_psg_frq(cbPsgFrq, ay * mul);
	sndGroupTitles();		// no PSG, no order to name
}

// the crash is a property of the snow, not a setting of its own: it says nothing
// while the snow is off, so it greys out with it and keeps what it was set to
void SetupWin::chasnow() {
	bool on = ui.cbSnow->isChecked();
	ui.cbSnowCrash->setEnabled(on);
	ui.nam_cbSnowCrash->setEnabled(on);
	ui.lab_cbSnowCrash->setEnabled(on);
}

void SetupWin::chasndlat() {
	ui.labSndLatency->setText(QString("%0 ms").arg(ui.sldSndLatency->value()));
}

void SetupWin::selsspath() {
	QString fpath = QFileDialog::getExistingDirectory(this,"Screenshots folder",QString::fromStdString(conf.scrShot.dir),QFileDialog::ShowDirsOnly);
	if (fpath!="") ui.pathle->setText(fpath);
}

// the item data keeps the file name
void SetupWin::fillPalettes() {
	ui.cbPalPreset->blockSignals(true);
	fillComboBox(ui.cbPalPreset, "palettes", QStringList() << "*.txt" << "*.pal", PAL_DEFAULT_NAME, conf.palette.c_str());
	for (int i = 1; i < ui.cbPalPreset->count(); i++)
		ui.cbPalPreset->setItemText(i, palette_title(ui.cbPalPreset->itemText(i)));
	ui.cbPalPreset->blockSignals(false);
	palButtons();
}

// Edit is for a palette in a file; Restore for the user's own copy of one that
// ships, saved or still waiting for Apply
void SetupWin::palButtons() {
	QString nam = getRFSData(ui.cbPalPreset);
	bool ships = !nam.isEmpty() && QFile::exists(xres_root("palettes") + "/" + nam);
	bool own = palPending.contains(nam) || QFile::exists(palette_own_file(nam));
	ui.tbPalEdit->setEnabled(!nam.isEmpty());
	ui.tbPalRestore->setVisible(ships && own);
}

void SetupWin::paledit() {
	QString str = getRFSData(ui.cbPalPreset);
	if (str.isEmpty()) return;			// the built-in one is no file
	editpal = palPending.contains(str) ? palPending.value(str) : loadColors(str.toStdString());
	while (editpal.size() < 16) editpal.append(Qt::black);
	paleditor->edit(&editpal);
}

void SetupWin::palchoosecol(QPoint p) {
}

// held until Apply, so Cancel drops it
void SetupWin::palstore() {
	palPending[getRFSData(ui.cbPalPreset)] = editpal.mid(0, 16);	// the editor is modal: still the one picked
	palButtons();
}

void SetupWin::palRestore() {
	QString nam = getRFSData(ui.cbPalPreset);
	if (nam.isEmpty() || !areSure("Undo your changes and restore the original palette?")) return;
	palPending.remove(nam);
	QFile::remove(palette_own_file(nam));
	if (nam == QString::fromStdString(conf.palette)) {
		loadPalette();
		emit s_palette();
	}
	palButtons();
}

// a second joystick only beside a Kempston, and where the board has a place for one;
// without it the first has no number
void SetupWin::showJoy2Row() {
	const int joy = joyBox->currentIndex();
	const bool on = ((joy == MAC_JOY_KEMPSTON) || (joy == MAC_JOY_KEMPSTON8)) && hw_takes_joy2(conf.zx->hw);
	foreach(QWidget* w, joy2Row) w->setVisible(on);
	joyLabel->setText(on ? tr("Joystick 1") : tr("Joystick"));
}

// the joysticks the machine has; all: rows the user changed too
void SetupWin::joyRows(bool all) {
	QComboBox* row[2] = {joyBox, joy2Box};
	int now[2];
	joyRowsOf(conf.zx, now);
	const bool put = (joyBox->currentIndex() == boxJoyPut[0]) && (joy2Box->currentIndex() == boxJoyPut[1]);
	// Fuller is picked here but not applied, and Gamepads has switched a Kempston on since: keep both
	if (!all && (joyBox->currentIndex() == JOYROW_FULLER) && (joyShown[0] == MAC_JOY_NONE)
			&& ((now[0] == MAC_JOY_KEMPSTON) || (now[0] == MAC_JOY_KEMPSTON8))) {
		joyBox->setCurrentIndex(now[0]);
		joy2Box->setCurrentIndex(MAC_JOY2_FULLER);
	}
	for (int i = 0; i < 2; i++) {
		if (all || (row[i]->currentIndex() == joyShown[i])) row[i]->setCurrentIndex(now[i]);
		if (boxJoyWas[i] == joyShown[i]) boxJoyWas[i] = now[i];		// the Box's way back goes by the machine too
		joyShown[i] = now[i];
		if (put) boxJoyPut[i] = row[i]->currentIndex();
	}
	if (all) boxJoyNote();
}

// the rows as a Fuller Box picked from here on finds them
void SetupWin::boxJoyNote() {
	boxOn = (getRFIData(cbPsgCount) == PSG_FULLER);
	boxJoyWas[0] = boxJoyPut[0] = joyBox->currentIndex();
	boxJoyWas[1] = boxJoyPut[1] = joy2Box->currentIndex();
}

// The PSG picked by hand: the Fuller Box brings its joystick, where there is a free place; left
// before Apply (the wheel and the arrows pass it) it takes the joystick back
void SetupWin::boxJoyPick() {
	const bool on = (getRFIData(cbPsgCount) == PSG_FULLER);
	if (on == boxOn) return;
	if (!on) {
		boxOn = false;
		if ((joyBox->currentIndex() != boxJoyPut[0]) || (joy2Box->currentIndex() != boxJoyPut[1])) return;
		joyBox->setCurrentIndex(boxJoyWas[0]);
		joy2Box->setCurrentIndex(boxJoyWas[1]);
		return;
	}
	boxJoyNote();
	if (joyBox->currentIndex() == MAC_JOY_NONE) joyBox->setCurrentIndex(JOYROW_FULLER);
	else if ((joyBox->currentIndex() != JOYROW_FULLER) && (joy2Box->currentIndex() == MAC_JOY2_NONE)) joy2Box->setCurrentIndex(MAC_JOY2_FULLER);
	boxJoyPut[0] = joyBox->currentIndex();
	boxJoyPut[1] = joy2Box->currentIndex();
}

// what each player's pad is and what it stands for, as the window has it
void SetupWin::padSummary() {
	xGamepad* pad[2] = {conf.gpctrl->gpada, conf.gpctrl->gpadb};
	for (int i = 0; i < 2; i++) {
		QString dev = pad[i]->padId().title();
		if (pad[i]->isKeyboard()) {
			dev = pad_kbd_name(pad[i]->keyboard());
		} else if (dev.isEmpty()) {
			padSum[i]->setText(tr("None"));
			continue;
		} else if (!pad[i]->isOpened()) {
			dev += tr(" (not connected)");
		}
		padSum[i]->setText(QString("%0 - %1").arg(dev, pad[i]->schemeName()));
	}
}

// the font over the picture, by its name; the field keeps its size
void SetupWin::showOsdFont() {
	QFont fnt = ui.labOsdFont->font();
	QString text("Terminus Bold");
	QFont own;
	const bool picked = OsdFont::readFont(osdFnt, &own);
	if (picked) {
		text = QString("%0, %1 pt").arg(own.family()).arg(own.pointSize());
		if (own.bold()) text += ", bold";
		if (own.italic()) text += ", italic";
		fnt.setFamily(own.family());
		fnt.setBold(own.bold());
		fnt.setItalic(own.italic());
	}
	ui.leOsdFont->setText(text);
	ui.leOsdFont->setFont(fnt);
	ui.tbOsdFontDef->setEnabled(picked);
}

void SetupWin::selectOsdFont() {
	QFont fnt("DejaVu Sans Mono", 10, QFont::Bold);		// about Terminus' size
	OsdFont::readFont(osdFnt, &fnt);
	bool ok;
	fnt = QFontDialog::getFont(&ok, fnt, this, "Select font",
		QFontDialog::DontUseNativeDialog | QFontDialog::MonospacedFonts | QFontDialog::ScalableFonts);
	if (!ok) return;
	osdFnt = fnt.toString();
	if (OsdFont::readFont(osdFnt, &fnt)) osdFnt = fnt.toString();		// no larger than the largest
	showOsdFont();
}

void SetupWin::selectDbgFont() {
	bool ok;
	dbgfnt = QFontDialog::getFont(&ok, dbgfnt, this, "Select font", QFontDialog::DontUseNativeDialog);
	ui.leDbgFont->setText(QString("%0, %1 pt").arg(dbgfnt.family()).arg(dbgfnt.pointSize()));
	ui.leDbgFont->setFont(dbgfnt);
}

// the boot file's name in the list, and the button of what is picked there
void SetupWin::showBoot() {
	const QString own = QString::fromLocal8Bit(conf.path.boot.c_str());
	const QString path = bootFile.isEmpty() ? own : bootFile;
	const QString name = cbBoot->fontMetrics().elidedText(QFileInfo(path).fileName(), Qt::ElideMiddle, 120);
	cbBoot->setItemText(cbBoot->findData(TDB_FILE), tr("Start %0").arg(name));
	const int kind = getRFIData(cbBoot);
	bootBtn->setVisible(kind != TDB_OFF);
	if (kind == TDB_MENU) {
		bootBtn->setIcon(color_icon(bootColor));
		bootBtn->setToolTip(tr("Menu color"));
	} else {
		bootBtn->setIcon(QIcon(":/images/fileopen.png"));
		bootBtn->setToolTip(tr("Boot file (BASIC in Hobeta, up to 32 sectors)"));
	}
}

void SetupWin::pickBoot() {
	if (getRFIData(cbBoot) == TDB_MENU) {
		QColor col = QColorDialog::getColor(bootColor, this, tr("Menu color"), QColorDialog::DontUseNativeDialog);
		if (col.isValid()) bootColor = col;
	} else {
		const QString own = QString::fromLocal8Bit(conf.path.boot.c_str());
		QString file = QFileDialog::getOpenFileName(this, tr("Boot file"), bootFile.isEmpty() ? own : bootFile,
			tr("Hobeta files (*.$b *.$B);;All files (*)"));
		if (file.isEmpty()) return;
		bootFile = (QFileInfo(file) == QFileInfo(own)) ? QString() : file;	// empty: the config folder's
	}
	showBoot();
}

// debuga palette

void SetupWin::selectColor() {
	QToolButton* obj = (QToolButton*)sender();
	QString cn = obj->property("colorName").toString();
	QString dn = obj->property("defaultColor").toString();
	if (cn.isEmpty()) return;
	QColor col = QColorDialog::getColor(conf.pal[cn], this, "Select color", QColorDialog::DontUseNativeDialog);
	if (!col.isValid()) return;
	conf.pal[cn] = col;
	setToolButtonColor(obj, cn, dn);
}

void SetupWin::triggerColor() {
	QToolButton* obj = (QToolButton*)sender();
	QString cn = obj->property("colorName").toString();
	QString dn = obj->property("defaultColor").toString();
	if (cn.isEmpty()) return;
	if (dn.isEmpty()) {
		conf.pal.remove(cn);
	} else {
		QColor col(dn);
		if (col.isValid())
			conf.pal[cn] = col;
	}
	setToolButtonColor(obj, cn, dn);
}

// VIDEO RECORDING
//
// The group on the Video page holds what changes from one video to the next;
// how FFmpeg encodes it is in a pop-up of its own. The tooltips name the FFmpeg
// options a control sets, and the pop-up ends with the command lines in full.

static const int recBitrates[] = {128, 192, 256, 320, 0};

static QToolButton* rec_button(const char* icon, const QString& tip) {
	QToolButton* btn = new QToolButton;
	btn->setIcon(QIcon(icon));
	btn->setToolTip(tip);
	return btn;
}

// Folder as a disk, under Speed and rewind: whether a folder mounted as a card or a disk
// takes the machine's writes, and where a file the machine deletes there goes. Laid out
// as Speed and rewind is: a short list first, a mode in the keys' column
void SetupWin::buildFolders() {
	QGroupBox* box = new QGroupBox(tr("Folder as a disk"));
	gridFolders = new QGridLayout(box);
	gridFolders->setHorizontalSpacing(12);
	gridFolders->setVerticalSpacing(8);
	gridFolders->setColumnStretch(2, 1);
	cbFolderWrite = new QComboBox;
	cbFolderWrite->addItem(tr("R/O"), 0);
	cbFolderWrite->setItemData(0, tr("Read-only. After Apply, the folder stays as is"), Qt::ToolTipRole);
	cbFolderWrite->addItem(tr("R/W"), 1);
	cbFolderWrite->setItemData(1, tr("Read/write. From the next Hard Reset,\nthe machine's writes change the folder"), Qt::ToolTipRole);
	cbFolderTrash = new QComboBox;
	cbFolderTrash->addItem(tr("Move to trash"), 1);
	cbFolderTrash->addItem(tr("Delete permanently"), 0);
	auto label = [](QComboBox* cb, const QString& name, const QString& tip) {
		QLabel* lab = new QLabel(name);
		lab->setBuddy(cb);
		cb->setToolTip(tip);
		lab->setToolTip(tip);
		return lab;
	};
	QLabel* note = new QLabel(tr("Lets the machine save into a folder used as a disk or card"));
	QFont font = note->font();
	font.setItalic(true);
	note->setFont(font);
	gridFolders->addWidget(cbFolderWrite, 0, 0);
	gridFolders->addWidget(label(cbFolderWrite, tr("Folders"),
		tr("R/O: read-only. After Apply, the folder\nstays as is\nR/W: read/write. From the next Hard Reset,\nthe machine's writes change the folder")), 0, 1);
	gridFolders->addWidget(note, 0, 2);
	gridFolders->addWidget(label(cbFolderTrash, tr("Deleted files"),
		tr("Where files the machine deletes in such\na folder go. If the trash refuses a file,\nit stays in the folder")), 1, 1);
	gridFolders->addWidget(cbFolderTrash, 1, 2, Qt::AlignLeft);
	ui.verticalLayout_16->insertWidget(ui.verticalLayout_16->indexOf(ui.gbRewind) + 1, box);
}

// when the machine stops and goes on by itself: after Speed and rewind
void SetupWin::buildPause() {
	// the rows of the page: the switch, its name, what it does in italics
	QGroupBox* box = new QGroupBox(tr("Pause"));
	gridPause = new QGridLayout(box);
	gridPause->setHorizontalSpacing(12);
	gridPause->setVerticalSpacing(8);
	gridPause->setColumnStretch(2, 1);
	int r = 0;
	auto row = [this, &r](const QString& name, const QString& note, const QString& tip) {
		QCheckBox* cb = new QCheckBox;
		QLabel* lab = new QLabel(name);
		lab->setBuddy(cb);
		QLabel* what = new QLabel(note);
		QFont font = what->font();
		font.setItalic(true);
		what->setFont(font);
		for (QWidget* w : {(QWidget*)cb, (QWidget*)lab, (QWidget*)what})
			w->setToolTip(tip);
		gridPause->addWidget(cb, r, 0);
		gridPause->addWidget(lab, r, 1);
		gridPause->addWidget(what, r++, 2);
		return cb;
	};
	cbPauseInactive = row(tr("Pause when inactive"), tr("While another program has the focus"),
		tr("Stop the machine while another\nprogram has the focus"));
	cbPauseMenu = row(tr("Pause in menus"), tr("While a menu of this window is open"),
		tr("Stop the machine while a menu\nof this window is open"));
	cbPauseResume = row(tr("Resume by input"), tr("A key, a click or a pad ends your pause"),
		tr("Pause ends on a key, a click in the picture,\nthe on-screen keyboard or a pad"));
	ui.verticalLayout_16->insertWidget(ui.verticalLayout_16->indexOf(ui.gbRewind) + 1, box);
}

// The Saves page, after Emulation: where quick saves and autosaves go and how
// many of them stay. Its groups are laid out as Emulation's: a control, its
// name, and a line saying what it does.
static QLabel* savesHint(const QString& text) {
	QLabel* lab = new QLabel(text);
	QFont font = lab->font();
	font.setItalic(true);
	lab->setFont(font);
	return lab;
}

static QGridLayout* savesGroup(QVBoxLayout* page, const char* icon, const QString& title) {
	xIconGroup* box = new xIconGroup(icon, title);
	QGridLayout* grid = new QGridLayout(box);
	grid->setHorizontalSpacing(12);
	grid->setVerticalSpacing(8);
	grid->setColumnStretch(2, 1);
	page->addWidget(box);
	return grid;
}

// a row: the control, its name and what it does; the tip on all three
static void savesRow(QGridLayout* grid, QWidget* ctl, const QString& name, const QString& hint, const QString& tip) {
	int row = grid->rowCount();
	QLabel* lab = new QLabel(name);
	lab->setBuddy(ctl);
	ctl->setToolTip(tip);
	lab->setToolTip(tip);
	grid->addWidget(ctl, row, 0, Qt::AlignLeft);		// a check box as wide as it looks
	grid->addWidget(lab, row, 1);
	if (!hint.isEmpty()) grid->addWidget(savesHint(hint), row, 2);
}

void SetupWin::buildSaves() {
	QWidget* page = new QWidget;
	QVBoxLayout* lay = new QVBoxLayout(page);

	QGridLayout* grid = gridSaves[3] = savesGroup(lay, ":/images/save-as.png", tr("Snapshots"));
	cbSnapEmbed = new QCheckBox;
	savesRow(grid, cbSnapEmbed, tr("Embed media"), tr("If off, only links to files"),
		tr("File > Save puts the tape and disks into\nthe snapshot as they are. Until set here,\nthe first save asks"));
	connect(cbSnapEmbed, &QCheckBox::toggled, this, [this]() { snapTouched = true; });
	cbSnapLoad = new QCheckBox;
	savesRow(grid, cbSnapLoad, tr("Load media"), tr("If off, the tape and drives stay as is"),
		tr("Opening a snapshot puts its tape and disks in.\nA quick load always does"));

	grid = gridSaves[0] = savesGroup(lay, ":/images/floppy.png", tr("Quick saves"));
	cbSavePerGame = new QCheckBox;
	savesRow(grid, cbSavePerGame, tr("Saves per game"), tr("Each game keeps its own saves"),
		tr("On: a folder for each game opened\nOff: one for each machine"));
	sbQuickKeep = new QSpinBox;
	sbQuickKeep->setRange(1, 99);
	savesRow(grid, sbQuickKeep, tr("Quick saves kept"), tr("Past this number, the oldest is deleted"),
		tr("Quick saves each folder keeps"));
	cbSaveEmbed = new QCheckBox;
	savesRow(grid, cbSaveEmbed, tr("Embed media"), tr("If off, only links to files"),
		tr("Quick saves and autosaves hold the tape\nand disks, so they load even if the\noriginal files are gone"));

	grid = gridSaves[1] = savesGroup(lay, ":/images/grp-auto.png", tr("Autosaves"));
	cbExitSave = new QCheckBox;
	savesRow(grid, cbExitSave, tr("Autosave on exit"), tr("File > Resume Last Session goes back to it"),
		tr("Saves the machine on exit"));
	sbExitKeep = new QSpinBox;
	sbExitKeep->setRange(1, 99);
	savesRow(grid, sbExitKeep, tr("Exit autosaves kept"), tr("In the game's folder, or the machine's"),
		tr("Exit autosaves each folder keeps"));
	sbTimedMin = new QSpinBox;
	sbTimedMin->setRange(0, 60);
	sbTimedMin->setSpecialValueText(tr("Off"));
	savesRow(grid, sbTimedMin, tr("Autosave every"), tr("Minutes, counted while the machine runs"),
		tr("An autosave every so many minutes.\nA pause or the Debugger stops the count"));
	sbTimedKeep = new QSpinBox;
	sbTimedKeep->setRange(1, 99);
	savesRow(grid, sbTimedKeep, tr("Timed autosaves kept"), tr("Kept apart from the saves made on exit"),
		tr("Timed autosaves each folder keeps"));

	grid = gridSaves[2] = savesGroup(lay, ":/images/fileopen.png", tr("Folder and clean-up"));
	leSaveDir = new QLineEdit;
	// empty: the config folder's, named in words as the log's folder is
	leSaveDir->setPlaceholderText(tr("saves, in the config folder"));
	leSaveDir->setToolTip(QDir::toNativeSeparators(QDir(QString::fromLocal8Bit(conf.path.confDir.c_str())).filePath("saves")));
	QToolButton* pick = new QToolButton;
	pick->setIcon(QIcon(":/images/fileopen.png"));
	pick->setToolTip(tr("Pick the folder"));
	connect(pick, &QToolButton::clicked, this, [this]() {
		QString dir = QFileDialog::getExistingDirectory(this, tr("Saves folder"),
			leSaveDir->text().isEmpty() ? leSaveDir->toolTip() : leSaveDir->text());
		if (!dir.isEmpty()) leSaveDir->setText(QDir::toNativeSeparators(dir));
	});
	{
		int row = grid->rowCount();
		QLabel* lab = new QLabel(tr("Saves folder"));
		lab->setBuddy(leSaveDir);
		lab->setToolTip(tr("Where saves go. If empty, the config folder"));
		QHBoxLayout* dirRow = new QHBoxLayout;
		dirRow->addWidget(leSaveDir, 1);
		dirRow->addWidget(pick);
		grid->addWidget(lab, row, 1);
		grid->addLayout(dirRow, row, 2);
	}
	sbCleanDays = new QSpinBox;
	sbCleanDays->setRange(0, 999);
	sbCleanDays->setSpecialValueText(tr("Off"));
	savesRow(grid, sbCleanDays, tr("Delete saves older than"), tr("In days, for every game"),
		tr("Old saves are deleted at each start.\nFile > Save History does it by hand"));
	cbKeepOne = new QCheckBox;
	savesRow(grid, cbKeepOne, tr("Keep at least one save"), tr("A game's newest save stays, however old"),
		tr("Here and in File > Save History"));

	lay->addStretch(1);
	int at = ui.pages->indexOf(ui.tabEmulation) + 1;
	ui.pages->insertWidget(at, page);
	QListWidgetItem* item = new QListWidgetItem(QIcon(":/images/floppy.png"), tr("Saves"));
	ui.pageList->insertItem(at, item);
}

void SetupWin::fillSaves() {
	cbSavePerGame->setChecked(conf.saves.perGame);
	sbQuickKeep->setValue(conf.saves.quickKeep);
	cbSaveEmbed->setChecked(conf.saves.carry);
	cbSnapEmbed->setChecked(conf.saves.snapMedia != SNAP_MEDIA_LINKS);
	snapTouched = false;
	cbSnapLoad->setChecked(conf.saves.snapLoad);
	cbExitSave->setChecked(conf.saves.exitOn);
	sbExitKeep->setValue(conf.saves.exitKeep);
	sbTimedMin->setValue(conf.saves.timedOn ? conf.saves.timedMin : 0);
	sbTimedKeep->setValue(conf.saves.timedKeep);
	sbCleanDays->setValue(conf.saves.cleanOn ? conf.saves.cleanDays : 0);
	cbKeepOne->setChecked(conf.saves.keepOne);
	leSaveDir->setText(QDir::toNativeSeparators(conf.saves.dir));
}

void SetupWin::applySaves() {
	conf.saves.perGame = cbSavePerGame->isChecked() ? 1 : 0;
	conf.saves.quickKeep = sbQuickKeep->value();
	conf.saves.carry = cbSaveEmbed->isChecked() ? 1 : 0;
	// left as it was, the first snapshot still asks
	if (snapTouched) conf.saves.snapMedia = cbSnapEmbed->isChecked() ? SNAP_MEDIA_CARRY : SNAP_MEDIA_LINKS;
	conf.saves.snapLoad = cbSnapLoad->isChecked() ? 1 : 0;
	conf.saves.exitOn = cbExitSave->isChecked() ? 1 : 0;
	conf.saves.exitKeep = sbExitKeep->value();
	// off keeps the number it had, for when it is on again
	conf.saves.timedOn = (sbTimedMin->value() > 0) ? 1 : 0;
	if (conf.saves.timedOn) conf.saves.timedMin = sbTimedMin->value();
	conf.saves.timedKeep = sbTimedKeep->value();
	conf.saves.cleanOn = (sbCleanDays->value() > 0) ? 1 : 0;
	if (conf.saves.cleanOn) conf.saves.cleanDays = sbCleanDays->value();
	conf.saves.keepOne = cbKeepOne->isChecked() ? 1 : 0;
	conf.saves.dir = QDir::fromNativeSeparators(leSaveDir->text().trimmed());
}

// The Network page, after Saves, laid out as Saves: an icon or a control, its name, its value
// or what it does. Netplay: what every session takes; Hosting: what the Host window starts
// with (it changes the same settings); Servers: the lobbies Host and Join list
void SetupWin::buildNetwork() {
	QWidget* page = new QWidget;
	QVBoxLayout* lay = new QVBoxLayout(page);
	std::vector<QLabel*> names;		// every group's names, one width...
	std::vector<QGridLayout*> grids;	// ...after one first column
	auto icon = [](const char* path) {
		QLabel* pic = new QLabel;
		pic->setPixmap(QIcon(path).pixmap(16, 16));
		return pic;
	};
	// a field: its icon, its name, the field - a line of text at one width, a list as wide as it
	// needs; the tip on all three
	auto field = [&names, icon](QGridLayout* grid, const char* pic, const QString& name, QWidget* ed, const QString& tip) {
		const int row = grid->rowCount();
		QLabel* lab = new QLabel(name);
		lab->setBuddy(ed);
		lab->setToolTip(tip);
		ed->setToolTip(tip);
		ed->setFixedWidth(qobject_cast<QComboBox*>(ed) ? ed->sizeHint().width() : NET_FIELD_W);
		if (pic) grid->addWidget(icon(pic), row, 0);
		grid->addWidget(lab, row, 1);
		grid->addWidget(ed, row, 2, Qt::AlignLeft);
		names.push_back(lab);
	};
	// a check or a short list, Saves' way, its name counted with the rest
	auto row = [&names](QGridLayout* grid, QWidget* ctl, const QString& name, const QString& hint, const QString& tip) {
		savesRow(grid, ctl, name, hint, tip);
		names.push_back(qobject_cast<QLabel*>(grid->itemAtPosition(grid->rowCount() - 1, 1)->widget()));
	};

	QGridLayout* grid = savesGroup(lay, ":/images/netplay.png", tr("Netplay"));
	grids.push_back(grid);
	leNetName = net_name_edit();
	leNetName->setObjectName("optNetName");
	field(grid, ":/images/profile.png", tr("Your name"), leNetName, tr("What the other players see"));
	cbNetMarksShot = new QCheckBox;
	cbNetMarksShot->setObjectName("optNetMarksShot");
	row(grid, cbNetMarksShot, tr("Marks in shots"), tr("Pointers and marks in screenshots and video"),
		tr("Otherwise only in the window"));
	cbNetEnd = new QComboBox;
	cbNetEnd->setObjectName("optNetEnd");
	cbNetEnd->addItem(tr("Host's machine"), 0);
	cbNetEnd->addItem(tr("My machine"), 1);
	field(grid, ":/images/model-zx48-16.png", tr("On session end"), cbNetEnd,
		tr("If you joined, keep the host's machine (unsaved),\nor get yours back and lose the game"));
	cbNetDelay = new QComboBox;
	cbNetDelay->setObjectName("optNetDelay");
	// the figures alone, so the list is as narrow as Saves' counters; the unit is in the note
	for (int ms : NET_TEST_DELAYS) cbNetDelay->addItem(ms ? QString::number(ms) : tr("Off"), ms);
	row(grid, cbNetDelay, tr("Test delay"), tr("Milliseconds, like a slow link. Off at each start"),
		tr("For tests. Delays your packets\nby this much"));

	grid = savesGroup(lay, ":/images/globe-network.png", tr("Hosting"));
	grids.push_back(grid);
	leNetSession = new QLineEdit;
	leNetSession->setMaxLength(40);
	leNetSession->setPlaceholderText(tr("The machine's name"));
	leNetSession->setObjectName("optNetSession");
	field(grid, ":/images/label.png", tr("Session name"), leNetSession, tr("In the session list"));
	cbNetRelay = new QCheckBox;
	cbNetRelay->setObjectName("optNetRelay");
	row(grid, cbNetRelay, tr("Relay only"), tr("Guests never see your address"), tr("Everything goes through the server's relay"));
	cbNetGuestPause = net_guest_pause_box();
	cbNetGuestPause->setObjectName("optNetGuestPause");
	field(grid, ":/images/time-pause-16.png", tr("Guests' Pause"), cbNetGuestPause, tr("What a guest's Pause does"));
	cbNetLost = new QComboBox;
	cbNetLost->setObjectName("optNetLost");
	cbNetLost->addItem(tr("Continue"), NPLW_GO);
	cbNetLost->addItem(tr("Wait for players"), NPLW_PLAYERS);
	cbNetLost->addItem(tr("Wait for anyone"), NPLW_ANY);
	// and how long, beside it
	cbNetLostFor = new QComboBox;
	cbNetLostFor->setObjectName("optNetLostFor");
	for (int s : NPLW_SECONDS)
		cbNetLostFor->addItem(!s ? tr("No limit") : (s < 60) ? tr("%0 s").arg(s) : tr("%0 min").arg(s / 60), s);
	QWidget* lost = new QWidget;
	QHBoxLayout* lostRow = new QHBoxLayout(lost);
	lostRow->setContentsMargins(0, 0, 0, 0);
	lostRow->addWidget(cbNetLost);
	lostRow->addWidget(cbNetLostFor);
	field(grid, ":/images/clock.png", tr("On disconnect"), lost,
		tr("If a guest drops, the game goes on\nor waits for them to rejoin"));
	lost->setFixedWidth(lost->sizeHint().width());
	cbNetLost->setToolTip(lost->toolTip());
	cbNetLostFor->setToolTip(tr("How long to wait for them. No limit\nwaits until you click Continue"));
	connect(cbNetLost, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
		cbNetLostFor->setEnabled(cbNetLost->currentData().toInt() != NPLW_GO);
	});
	cbNetUnasked = new QCheckBox;
	cbNetUnasked->setObjectName("optNetUnasked");
	row(grid, cbNetUnasked, tr("Without asking"), tr("Guests with the password come straight in"),
		tr("Without a password, anyone can join"));
	cbNetHostStart = new QCheckBox;
	cbNetHostStart->setObjectName("optNetHostStart");
	row(grid, cbNetHostStart, tr("Host at start"), tr("Hosts a session as set here"),
		tr("With no password set, --password gives one"));

	grid = savesGroup(lay, ":/images/servers.png", tr("Servers"));
	grids.push_back(grid);
	lwNetLobby = new QListWidget;
	lwNetLobby->setObjectName("optNetLobby");
	lwNetLobby->setFixedHeight(lwNetLobby->fontMetrics().lineSpacing() * 4 + 2 * lwNetLobby->frameWidth() + 4);
	lwNetLobby->setToolTip(tr("Servers for Host and Join. The first are built in"));
	QToolButton* lobbyAdd = new QToolButton;
	QToolButton* lobbyDel = new QToolButton;
	lobbyAdd->setObjectName("optNetLobbyAdd");		// the manual frames the list with its buttons
	lobbyDel->setObjectName("optNetLobbyDel");
	lobbyAdd->setIcon(QIcon(":/images/add.png"));
	lobbyDel->setIcon(QIcon(":/images/cancel.png"));
	lobbyAdd->setToolTip(tr("Add a server"));
	lobbyDel->setToolTip(tr("Remove selected server"));
	QVBoxLayout* side = new QVBoxLayout;
	side->addWidget(lobbyAdd);
	side->addWidget(lobbyDel);
	side->addStretch(1);
	QHBoxLayout* lobbies = new QHBoxLayout;
	lobbies->addWidget(lwNetLobby, 1);
	lobbies->addLayout(side);
	grid->addLayout(lobbies, 0, 1, 1, 2);		// from the names' edge
	// how to run one: the manual's part, which points on to the server's README
	QLabel* own = new QLabel(QString("<a href=\"#\">%0</a>").arg(tr("Run your own server")));
	own->setObjectName("optNetOwnServer");
	connect(own, &QLabel::linkActivated, this, []() {QDesktopServices::openUrl(manual_url("netplay.html", "a-server-of-your-own"));});
	grid->addWidget(own, 1, 1, 1, 2);
	connect(lobbyAdd, &QToolButton::clicked, this, [this]() {
		QListWidgetItem* it = new QListWidgetItem("https://", lwNetLobby);
		it->setFlags(it->flags() | Qt::ItemIsEditable);
		lwNetLobby->setCurrentItem(it);
		lwNetLobby->editItem(it);
	});
	connect(lobbyDel, &QToolButton::clicked, this, [this]() {
		QListWidgetItem* it = lwNetLobby->currentItem();
		if (it && (it->flags() & Qt::ItemIsEditable)) delete it;
	});

	int nameW = 0;
	for (QLabel* l : names) if (l) nameW = qMax(nameW, l->sizeHint().width());
	for (QLabel* l : names) if (l) l->setMinimumWidth(nameW);
	int ctlW = 0;
	for (QGridLayout* g : grids)
		for (int r = 0; r < g->rowCount(); r++)
			if (QLayoutItem* it = g->itemAtPosition(r, 0)) ctlW = qMax(ctlW, it->sizeHint().width());
	for (QGridLayout* g : grids) g->setColumnMinimumWidth(0, ctlW);

	lay->addStretch(1);
	int at = ui.pages->indexOf(ui.tabEmulation) + 2;		// after Saves
	ui.pages->insertWidget(at, page);
	ui.pageList->insertItem(at, new QListWidgetItem(QIcon(":/images/netplay.png"), tr("Network")));
}

void SetupWin::fillNetwork() {
	leNetName->setText(QString::fromStdString(net_name()));
	leNetSession->setText(QString::fromStdString(conf.netplay.session));
	cbNetRelay->setChecked(conf.netplay.relayOnly);
	cbNetGuestPause->setCurrentIndex(qMax(0, cbNetGuestPause->findData((int)conf.netplay.guestPause)));
	cbNetLost->setCurrentIndex(qMax(0, cbNetLost->findData((int)conf.netplay.lostWait)));
	cbNetLostFor->setCurrentIndex(qMax(0, cbNetLostFor->findData(conf.netplay.lostWaitS)));
	cbNetLostFor->setEnabled(conf.netplay.lostWait != NPLW_GO);
	cbNetMarksShot->setChecked(conf.netplay.marksShot);
	cbNetUnasked->setChecked(conf.netplay.admitAll);
	netUnaskedShown = cbNetUnasked->isChecked();
	cbNetEnd->setCurrentIndex(conf.netplay.endOwn ? 1 : 0);
	cbNetHostStart->setChecked(conf.netplay.hostAtStart);
	lwNetLobby->clear();
	for (const QString& s : net_build_servers()) {
		QListWidgetItem* it = new QListWidgetItem(s, lwNetLobby);
		it->setFlags(Qt::ItemIsEnabled);		// built in: neither edited nor removed
		it->setForeground(palette().brush(QPalette::Disabled, QPalette::Text));
		it->setToolTip(tr("Built in"));
	}
	// an older config's one lobby (netplay.server) is the list's too
	std::vector<std::string> mine = conf.netplay.servers;
	const std::string last = conf.netplay.server;
	if (!last.empty() && !net_build_servers().contains(QString::fromStdString(last))
			&& (std::find(mine.begin(), mine.end(), last) == mine.end())) mine.push_back(last);
	for (const std::string& s : mine) {
		QListWidgetItem* it = new QListWidgetItem(QString::fromStdString(s), lwNetLobby);
		it->setFlags(it->flags() | Qt::ItemIsEditable);
	}
	const int at = cbNetDelay->findData(np_test_delay_ms());
	cbNetDelay->setCurrentIndex(at < 0 ? 0 : at);
	netDelayShown = cbNetDelay->currentIndex();
}

void SetupWin::applyNetwork() {
	net_name_keep(leNetName);
	conf.netplay.session = leNetSession->text().trimmed().toStdString();
	conf.netplay.relayOnly = cbNetRelay->isChecked() ? 1 : 0;
	conf.netplay.guestPause = cbNetGuestPause->currentData().toInt();
	conf.netplay.lostWait = cbNetLost->currentData().toInt();
	conf.netplay.lostWaitS = cbNetLostFor->currentData().toInt();
	conf.netplay.marksShot = cbNetMarksShot->isChecked() ? 1 : 0;
	// only a change made here: the Netplay menu or its key may have switched it since
	if (cbNetUnasked->isChecked() != netUnaskedShown) conf.netplay.admitAll = cbNetUnasked->isChecked() ? 1 : 0;
	netUnaskedShown = cbNetUnasked->isChecked();
	conf.netplay.endOwn = cbNetEnd->currentData().toInt() ? 1 : 0;
	conf.netplay.hostAtStart = cbNetHostStart->isChecked() ? 1 : 0;
	// the user's lobbies, cleaned: one that is no address, or one twice, goes
	const QStringList own = net_build_servers();
	QStringList kept;
	for (int i = 0; i < lwNetLobby->count(); i++) {
		if (!(lwNetLobby->item(i)->flags() & Qt::ItemIsEditable)) continue;
		const QString url = net_lobby_url(lwNetLobby->item(i)->text());
		if (!url.isEmpty() && !own.contains(url) && !kept.contains(url)) kept << url;
	}
	conf.netplay.servers.clear();
	for (const QString& s : kept) conf.netplay.servers.push_back(s.toStdString());
	// the one used last, removed here: the build's own again
	const QString last = QString::fromStdString(conf.netplay.server);
	if (!kept.contains(last) && !own.contains(last)) conf.netplay.server.clear();
	// only a pick of the user's: a --np-delay with jitter stays as it was
	if (cbNetDelay->currentIndex() != netDelayShown) np_test_delay(cbNetDelay->currentData().toInt(), 0);
}

void SetupWin::buildRecording() {
	QGridLayout* grid = new QGridLayout;
	ui.verticalLayout_rec->addLayout(grid);

	// the picture: three lists and the button after them
	cbRecSrc = src_box(tr("RAW frame: the machine's picture, no shader or indicators\nScreen: the window as you see it"));
	cbRecScale = scale_box(VREC_SCALE_MAX, "-vf scale=W:H:flags=neighbor");
	cbRecFps = new QComboBox;
	cbRecFps->addItem(tr("Real FPS"), VREC_FPS_MACHINE);
	cbRecFps->addItem(tr("50 FPS"), VREC_FPS_50);
	cbRecFps->addItem(tr("60 FPS"), VREC_FPS_60);
	cbRecFps->addItem(tr("50/60 FPS"), VREC_FPS_NOMINAL);
	cbRecFps->setToolTip(tr("-framerate: the machine's real rate, or 50 or 60 with the sound adjusted. 50/60: the nearer one"));
	foreach(QComboBox* box, QList<QComboBox*>() << cbRecSrc << cbRecScale << cbRecFps) {
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showRecSize);
	}
	connect(cbRecSrc, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::recEnables);
	labRecSrc = new QLabel(tr("Source"));
	grid->addWidget(labRecSrc, 0, 0);
	grid->addWidget(cbRecSrc, 0, 1);
	grid->addWidget(cbRecScale, 0, 2);
	grid->addWidget(cbRecFps, 0, 3);

	// where to and where from, ending under the last list
	leRecDir = new QLineEdit;
	leRecDir->setToolTip(tr("Folder videos are saved in"));
	QToolButton* btn = rec_button(":/images/fileopen.png", tr("Pick the folder"));
	connect(btn, &QToolButton::released, this, [this]() {
		QString dir = leRecDir->text();
		if (dir.isEmpty()) dir = leRecDir->placeholderText();
		dir = QFileDialog::getExistingDirectory(this, tr("Videos folder"), dir, QFileDialog::ShowDirsOnly);
		if (!dir.isEmpty()) leRecDir->setText(QDir::toNativeSeparators(dir));
	});
	labRecOut = new QLabel(tr("Output"));
	grid->addWidget(labRecOut, 1, 0);
	grid->addWidget(fieldPair(leRecDir, btn, true), 1, 1, 1, 3);

	leRecFfmpeg = new QLineEdit;
	btn = rec_button(":/images/fileopen.png", tr("Pick the program"));
	connect(btn, &QToolButton::released, this, [this]() {
		QString path = QFileDialog::getOpenFileName(this, tr("FFmpeg"), QFileInfo(leRecFfmpeg->text()).path(),
#ifdef _WIN32
			"ffmpeg.exe (ffmpeg.exe);;Programs (*.exe)"
#else
			QString()
#endif
		);
		if (path.isEmpty()) return;
		leRecFfmpeg->setText(QDir::toNativeSeparators(path));
		showFfmpeg();
	});
	connect(leRecFfmpeg, &QLineEdit::editingFinished, this, &SetupWin::showFfmpeg);
	// shown while there is no FFmpeg to run
	btnRecGet = rec_button(":/images/arrow-down.png", tr("Get FFmpeg"));
	connect(btnRecGet, &QToolButton::released, this, [this]() {
		if (!ffmpeg_get(this)) return;
		leRecFfmpeg->clear();		// as the settings now are: Auto, which finds it
		showFfmpeg();
	});
	QWidget* ffBtns = new QWidget;
	QHBoxLayout* ffLay = new QHBoxLayout(ffBtns);
	ffLay->setContentsMargins(0, 0, 0, 0);
	ffLay->addWidget(btnRecGet);
	ffLay->addWidget(btn);
	labRecFfm = new QLabel(tr("FFmpeg"));
	grid->addWidget(labRecFfm, 2, 0);
	grid->addWidget(fieldPair(leRecFfmpeg, ffBtns, true), 2, 1, 1, 3);

	// what the video comes out as, after where it goes
	labRecSize = new QLabel;
	labRecSize->setToolTip(tr("The video's frame and rate, with the border and scale set on this page"));
	grid->addWidget(labRecSize, 1, 4, Qt::AlignCenter);
	labRecFmt = new QLabel;
	grid->addWidget(labRecFmt, 2, 4, Qt::AlignCenter);
	// the lists share the width up to the button, which keeps to the right edge
	for (int i = 1; i <= 3; i++)
		grid->setColumnStretch(i, 1);
	// the page's own settings move it too
	connect(ui.bszsld, &QSlider::valueChanged, this, &SetupWin::showRecSize);
	connect(ui.cbScale, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showRecSize);
	connect(ui.cbFullscreen, &QCheckBox::toggled, this, &SetupWin::showRecSize);

	// the rest, in a pop-up laid out as Machine: advanced settings
	cbRecCodec = new QComboBox;
	// the list is filled by showFfmpeg(), which knows what the program can do
	cbRecCodec->setToolTip(tr("-c:v x264, x265, SVT-AV1, NVENC, AMF, QSV or FFV1. AMF, QSV and AV1 write 4:2:0"));
	cbRecChroma = new QComboBox;
	cbRecChroma->addItem(tr("Auto"), VREC_CH_AUTO);
	cbRecChroma->addItem("4:2:0", VREC_CH_420);
	cbRecChroma->addItem("4:4:4", VREC_CH_444);
	cbRecChroma->setToolTip(tr("Auto: 4:2:0, and 4:4:4 at an odd scale or for the screen"));
	cbRecBox = new QComboBox;
	cbRecBox->addItem("MP4", VREC_MP4);
	cbRecBox->addItem("MKV", VREC_MKV);
	sbRecCrf = new QSpinBox;
	sbRecCrf->setRange(0, 51);
	sbRecCrf->setToolTip(tr("-crf, NVENC -qp: lower is better, 18 looks lossless"));
	cbRecPreset = new QComboBox;
	for (int i = 0; vrecPresets[i]; i++)
		cbRecPreset->addItem(vrecPresets[i], vrecPresets[i]);
	cbRecPreset->setToolTip(tr("-preset, AMF -quality: slower gives smaller\nfiles, but may slow the machine down"));
	cbRecAbr = new QComboBox;
	for (int i = 0; recBitrates[i]; i++)
		cbRecAbr->addItem(QString("%0 kbps").arg(recBitrates[i]), recBitrates[i]);
	cbRecAbr->setToolTip("-b:a");
	cbRecAcodec = new QComboBox;
	cbRecAcodec->addItem(tr("Auto"), VREC_AUDIO_AUTO);
	cbRecAcodec->addItem("AAC", VREC_AAC);
	cbRecAcodec->addItem("Opus", VREC_OPUS);
	cbRecAcodec->setToolTip(tr("-c:a. Auto is AAC in MP4, Opus in MKV"));
	leRecExtra = new QLineEdit;
	leRecExtra->setToolTip(tr("Added to the encoder's options, as typed"));
	// empty, each shows what it would stand in for
	leRecVOver = new QLineEdit;
	leRecVOver->setToolTip(tr("Replaces the picture options (from -vf on)"));
	leRecSOver = new QLineEdit;
	leRecSOver->setToolTip(tr("Replaces the sound options when recorded"));
	cbRec60 = new QCheckBox;
	cbRecPitch = new QCheckBox;
	leRecName = new QLineEdit;
	leRecName->setPlaceholderText(VREC_NAME_DEF);
	leRecName->setToolTip(name_tip(QString()));
	teRecCmd = new QTextEdit;
	teRecCmd->setAcceptRichText(false);
	teRecCmd->setReadOnly(true);
	teRecCmd->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	// a part to a line, broken again only where it does not fit, and the box
	// as tall as what is in it
	teRecCmd->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
	teRecCmd->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	teRecCmd->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	// a QTextEdit, not a plain one: that one lays out only what is in view, so
	// the lines it counts under the edge are short of the wrapped ones
	connect(teRecCmd->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this, [this](const QSizeF& sz) {
		teRecCmd->setFixedHeight(int(sz.height() + 0.5) + 2 * teRecCmd->frameWidth());
	});
	xOptSheet adv;
	adv.group(tr("Video"), 0, ":/images/video.png");
	adv.row(tr("Container"), cbRecBox);
	adv.row(tr("Codec"), cbRecCodec);
	adv.row(tr("Preset"), cbRecPreset);
	adv.row(tr("Quality (CRF)"), sbRecCrf);
	adv.row(tr("Color"), cbRecChroma);
	// one piece, so the frame is no wider than its lists
	cbRec60->setText(tr("Blend up to 60 fps"));
	adv.wide(cbRec60);
	adv.group(tr("Sound"), 1, ":/images/speaker.png");
	QWidget* sndBox = new QWidget;
	QHBoxLayout* sndLay = new QHBoxLayout(sndBox);
	sndLay->setContentsMargins(0, 0, 0, 0);
	sndLay->addWidget(cbRecAcodec);
	sndLay->addWidget(cbRecAbr);
	adv.row(tr("Codec"), sndBox);
	cbRecPitch->setText(tr("Keep pitch at 50/60 FPS"));
	adv.wide(cbRecPitch);
	// the frame takes the column's width from Sound, and neither the template
	// nor what it gives asks for more: a longer name must not move the frames
	adv.group(tr("File name template"), 1, ":/images/grp-filename.png");
	leRecName->setMinimumWidth(0);
	leRecName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	adv.wide(leRecName);
	labRecName = new xElideLabel;
	QFont nfnt = labRecName->font();
	nfnt.setItalic(true);
	labRecName->setFont(nfnt);
	labRecName->setAlignment(Qt::AlignCenter);
	adv.wide(labRecName);
	// Across the sheet, the start and the stop side by side, each condition
	// right after its switch. Code in ram serves a plain 48K/128K; a firmware
	// that runs from ram, as Scorpion's does, needs the program's own address.
	adv.group(tr("Auto recording"), -1, ":/images/grp-auto.png");
	cbRecStart = new QCheckBox(tr("Autostart at"));
	cbRecStart->setToolTip(tr("Armed at each reset, starting with the next one"));
	cbRecStartAt = new QComboBox;
	cbRecStartAt->setToolTip(tr("Command line: --video-autostart ram | ==#6000"));
	leRecStartAt = new QLineEdit;
	cbRecStop = new QCheckBox(tr("Autostop at"));
	cbRecStop->setToolTip(tr("Ends any recording, even a manual one"));
	cbRecStopAt = new QComboBox;
	cbRecStopAt->setToolTip(tr("Command line: --video-autostop reset | ==#0000"));
	leRecStopAt = new QLineEdit;
	QToolButton* hlp = new QToolButton;
	hlp->setText("?");
	hlp->setToolTip(tr("Command line"));
	// a child of the pop-up, which is modal: one of the setup window would be
	// shut out until the pop-up closes
	connect(hlp, &QToolButton::clicked, this, [this, hlp]() {
		help_window(hlp->window(), &recHelpWin, ":/res/help/rec-cli.html", "Recording: Command Line");
	});
	QWidget* autoRow = new QWidget;
	QHBoxLayout* autoLay = new QHBoxLayout(autoRow);
	autoLay->setContentsMargins(0, 0, 0, 0);
	autoLay->addWidget(recCondBox(cbRecStart, cbRecStartAt, leRecStartAt, tr("Code in RAM")), 1);
	autoLay->addWidget(recCondBox(cbRecStop, cbRecStopAt, leRecStopAt, tr("Reset")), 1);
	autoLay->addWidget(hlp);
	adv.wide(autoRow);
	adv.group("FFmpeg", -1, ":/images/grp-ffmpeg.png");
	adv.row(tr("Extra options"), leRecExtra);
	adv.row(tr("Video override"), leRecVOver);
	adv.row(tr("Sound override"), leRecSOver);
	adv.wide(teRecCmd);
	// the checkboxes lose their tooltips to the sheet, their names keep one
	cbRec60->setToolTip("framerate=fps=60");
	cbRecPitch->setToolTip(tr("-af atempo: the sound's speed changes, not its pitch"));
	connect(cbRecCodec, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
		bool lossy = getRFIData(cbRecCodec) != VREC_FFV1;
		// FFV1 goes into MKV only, and the choice made for the others is kept
		if (!lossy && cbRecBox->isEnabled()) recBoxKeep = getRFIData(cbRecBox);
		setRFIndex(cbRecBox, lossy ? recBoxKeep : VREC_MKV);
		recEnables();
	});
	foreach(QComboBox* box, QList<QComboBox*>() << cbRecBox << cbRecCodec << cbRecPreset << cbRecAcodec << cbRecAbr << cbRecChroma)
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::showRecCmd);
	connect(cbRecChroma, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::recEnables);
	connect(sbRecCrf, QOverload<int>::of(&QSpinBox::valueChanged), this, &SetupWin::showRecCmd);
	connect(leRecExtra, &QLineEdit::textChanged, this, &SetupWin::showRecCmd);
	foreach(QLineEdit* led, QList<QLineEdit*>() << leRecVOver << leRecSOver) {
		connect(led, &QLineEdit::textChanged, this, &SetupWin::recEnables);
		connect(led, &QLineEdit::textChanged, this, &SetupWin::showRecCmd);
	}
	connect(cbRecPitch, &QCheckBox::toggled, this, &SetupWin::showRecCmd);
	connect(cbRecFps, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::recEnables);
	connect(leRecName, &QLineEdit::textChanged, this, &SetupWin::showRecCmd);
	connect(cbRec60, &QCheckBox::toggled, this, &SetupWin::showRecSize);
	QDialog* win = popOut(adv.body, "Recording: Advanced Settings");
	xSideButton* adb = new xSideButton;
	adb->setIcon(QIcon(":/images/settings.png"));
	adb->setText(tr("Advanced settings"));
	adb->setToolTip(tr("Codec, quality, sound, and the FFmpeg command"));
	// as wide as Machine: advanced settings, the other pop-up of this size
	connect(adb, &QPushButton::released, win, [this, win]() {
		win->adjustSize();
		int wid = advWin->sizeHint().width();
		if (win->width() < wid) win->resize(wid, win->height());
		win->show();
		win->raise();
		// the command is wrapped to its box only once shown, and may take a line more
		QTimer::singleShot(0, win, [win]() {win->adjustSize();});
	});
	// as wide as the Machine page's buttons: a box of their width (fitWidths), which
	// the style sheet's min-width on a push button cannot override
	QWidget* adbox = new QWidget;
	btnRecAdv = adb;
	boxRecAdv = adbox;
	QVBoxLayout* adlay = new QVBoxLayout(adbox);
	adlay->setContentsMargins(0, 0, 0, 0);
	adlay->addWidget(adb);
	grid->addWidget(adbox, 0, 4);
}

// The side fill's settings, in the order of the pop-up's rows
static int* fill_val(int i) {
	int* vals[5] = {&conf.vid.fillBlur, &conf.vid.fillDim, &conf.vid.fillFade, &conf.vid.fillEdge, &conf.vid.fillStretch};
	return vals[i];
}

// The side fill's strength: a name and a slider each, the ranges being short and
// fixed. Every move goes to conf and the window at once, so it can be judged.
void SetupWin::makeFillPopup() {
	static const xSliderRow rows[5] = {
		{nullptr, "Blur", "How soft the fill is, up to a wide glow. If off, Stretched Edges repeats edge pixels sharply, through the shader", SFILL_BLUR_MIN, SFILL_BLUR_MAX, 1, 1, SFILL_BLUR_DEF},
		{nullptr, "Brightness", "How bright the fill is beside the picture", SFILL_DIM_MIN, 100, 5, 10, SFILL_DIM_DEF},
		{nullptr, "Fade", "How much darker it gets toward the screen's edge", 0, 100, 5, 10, SFILL_FADE_DEF},
		{nullptr, "Edge", "How softly the edge blends into the fill", 0, SFILL_EDGE_MAX, 1, 4, SFILL_EDGE_DEF},
		{nullptr, "Stretch", "How far the Mirror reflection reaches toward the edge", 0, 100, 5, 10, SFILL_STRETCH_DEF},
	};
	fillPop = new QFrame(this, Qt::Popup);
	fillPop->setFrameShape(QFrame::StyledPanel);
	fillPop->setAutoFillBackground(true);
	QGridLayout* lay = new QGridLayout(fillPop);
	for (int i = 0; i < 5; i++) {
		// Blur's first step is Off, named on a row of its own under it
		xSlider* sld = slider_row(lay, (i == 0) ? 0 : i + 1, rows[i]);
		if (i == 0) {
			fillOff = new QLabel(tr("Off"));
			fillOff->setToolTip(sld->toolTip());
			lay->addWidget(fillOff, 1, 1, Qt::AlignLeft | Qt::AlignTop);
		}
		sldFill[i] = sld;
		connect(sld, &QSlider::valueChanged, this, [this, i](int val) {
			*fill_val(i) = val;
			emit s_fill();
		});
	}
	slider_defaults(lay, 6, "fillDefaults", rows, sldFill, 5);
	connect(ui.tbSideFill, &QToolButton::released, this, [this]() {
		fillPop->adjustSize();
		fillPop->move(ui.tbSideFill->mapToGlobal(QPoint(0, ui.tbSideFill->height())));
		fillPop->show();
	});
	connect(ui.cbSideFill, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
		fillSet(getRFIData(ui.cbSideFill));
		ui.tbSideFill->setEnabled(conf.vid.gl && (conf.vid.sideFill != SFILL_BLACK));
		fillModeToUi();
		emit s_fill();
	});
}

// The plain picture has black only: the border first or not is taken, the fill
// stays for a run with OpenGL.
void SetupWin::fillSet(int item) {
	if (conf.vid.gl) {
		sfill_set(item);
	} else {
		conf.vid.fillBorder = (item & SFILL_BORDER) ? 1 : 0;
	}
}

// The sliders the chosen fill has: Off is Stretched Edges' alone - the others' Blur starts at
// 1, and a 0 kept for Edges shows there as 1 without being changed
void SetupWin::fillModeToUi() {
	const bool edges = (conf.vid.sideFill == SFILL_EDGES);
	sldFill[0]->blockSignals(true);
	sldFill[0]->setMinimum(edges ? SFILL_BLUR_MIN : SFILL_BLUR_LOW);
	sldFill[0]->setValue(conf.vid.fillBlur);
	sldFill[0]->blockSignals(false);
	fillOff->setVisible(edges);
	sldFill[4]->setEnabled(conf.vid.sideFill == SFILL_MIRROR);
}

void SetupWin::fillToUi() {
	QStandardItemModel* mdl = qobject_cast<QStandardItemModel*>(ui.cbSideFill->model());
	for (int i = 0; mdl && (i < ui.cbSideFill->count()); i++) {
		QVariant dat = ui.cbSideFill->itemData(i);
		if (dat.isValid() && ((dat.toInt() & ~SFILL_BORDER) != SFILL_BLACK))
			mdl->item(i)->setEnabled(conf.vid.gl);
	}
	ui.cbSideFill->blockSignals(true);
	setRFIndex(ui.cbSideFill, conf.vid.gl ? sfill_item() : (sfill_item() & SFILL_BORDER));
	ui.cbSideFill->blockSignals(false);
	ui.tbSideFill->setEnabled(conf.vid.gl && (conf.vid.sideFill != SFILL_BLACK));
	for (int i = 0; i < 5; i++) {
		sldFill[i]->blockSignals(true);
		sldFill[i]->setValue(*fill_val(i));
		sldFill[i]->blockSignals(false);
	}
	fillModeToUi();
}

void SetupWin::fillTake() {
	fillWas[0] = conf.vid.sideFill;
	for (int i = 0; i < 5; i++)
		fillWas[i + 1] = *fill_val(i);
	fillWas[6] = conf.vid.fillBorder;
}

void SetupWin::fillPut() {
	bool same = (conf.vid.sideFill == fillWas[0]) && (conf.vid.fillBorder == unsigned(fillWas[6]));
	for (int i = 0; i < 5; i++)
		same = same && (*fill_val(i) == fillWas[i + 1]);
	if (same) return;
	conf.vid.sideFill = fillWas[0];
	conf.vid.fillBorder = fillWas[6] ? 1 : 0;
	for (int i = 0; i < 5; i++)
		*fill_val(i) = fillWas[i + 1];
	emit s_fill();
}

namespace {

// tells a list's change made by a key or the wheel, the list closed, from a pick in the
// open list
class xKeyMark : public QObject {
public:
	bool keyed = false;
	xKeyMark(QObject* par) : QObject(par) {}
protected:
	bool eventFilter(QObject*, QEvent* ev) override {
		if ((ev->type() == QEvent::KeyPress) || (ev->type() == QEvent::Wheel)) {
			keyed = true;
			QTimer::singleShot(0, this, [this]() {keyed = false;});
		}
		return false;
	}
};

} // anonymous namespace

// The cabinet: a list of the skins and a pop-up of its sheet of sliders, shown in the
// window at once as the side fill's are.
void SetupWin::makeBezelPopup() {
	bezelTip = ui.cbBezel->toolTip();
	bezelList();
	xKeyMark* keys = new xKeyMark(ui.cbBezel);
	ui.cbBezel->installEventFilter(keys);
	bezelPop = new QFrame(this, Qt::Popup);
	bezelPop->setFrameShape(QFrame::StyledPanel);
	bezelPop->setAutoFillBackground(true);
	QVBoxLayout* lay = new QVBoxLayout(bezelPop);
	lay->setContentsMargins(0, 0, 0, 0);
	bezelSheet = new xBezelSheet(bezelPop);
	lay->addWidget(bezelSheet);
	// (the window has taken the cabinet in by the time s_fill() is back: the sizes by it)
	connect(bezelSheet, &xBezelSheet::s_change, this, [this]() {
		emit s_fill();
		showShotSize();
		showRecSize();
	});
	connect(ui.tbBezel, &QToolButton::released, this, [this]() {
		bezelSheet->load();
		bezelPop->adjustSize();
		bezelPop->move(ui.tbBezel->mapToGlobal(QPoint(0, ui.tbBezel->height())));
		bezelPop->show();
	});
	// (an overlay removed or renamed: none may be on now)
	connect(bezelSheet, &xBezelSheet::s_skins, this, [this]() {
		bezelList();
		bezelEnable();
	});
	connect(ui.cbBezel, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, keys]() {
		auto changed = [this]() {
			emit s_fill();
			showShotSize();
			showRecSize();
		};
		if (ui.cbBezel->currentData().toString() == bezelAddItem) {
			// Your overlay: one asked for, placed and on; none: the one of before stays
			// (arrowed to: back on that one, no dialog)
			if (!keys->keyed) overlay_add(this, changed);
			bezelList();
		} else {
			// with its own settings
			bezel_pick(ui.cbBezel->currentData().toString());
		}
		bezelSheet->load();
		bezelEnable();
		changed();
	});
}

// the skins there are, Your overlay last; the one on picked
void SetupWin::bezelList() {
	const QSignalBlocker hold(ui.cbBezel);
	ui.cbBezel->clear();
	ui.cbBezel->addItem(tr("None"), QString());
	foreach(const QString& nam, bezel_names())
		ui.cbBezel->addItem(bezel_title(nam), nam);
	ui.cbBezel->addItem(tr("Your overlay..."), bezelAddItem);
	const int at = ui.cbBezel->findData(QString::fromStdString(conf.vid.bezel));
	ui.cbBezel->setCurrentIndex((at < 0) ? 0 : at);
}

void SetupWin::bezelToUi() {
	bezelList();
	bezelEnable();
	bezelSheet->load();
}

// the plain picture has no cabinet, nor an old one-pass look: the choice stays for one that has
void SetupWin::bezelEnable() {
	const bool old = conf.vid.gl && look_old();
	ui.cbBezel->setEnabled(conf.vid.gl && !old);
	ui.cbBezel->setToolTip(old ? look_old_bezel() : bezelTip);
	ui.tbBezel->setEnabled(conf.vid.gl && !old && !conf.vid.bezel.empty());
}

void SetupWin::bezelTake() {
	bezelWas = conf.vid.bezel;
	bezelWasInside = (conf.vid.bezelInside != 0);
	bezelWasDark = (conf.vid.bezelDark != 0);
	bezelWasBackdrop = conf.vid.bezelBackdrop;
	bezelWasLight = conf.vid.bezelLight;
	for (int i = 0; i < xBezelSheet::Count; i++)
		bezelWasVal[i] = *xBezelSheet::value(i);
	bezelKept = bezel_store_take();
	bezel_files_mark();		// a picture picked from here on is put back if cancelled, an overlay added deleted
}

void SetupWin::bezelPut() {
	bezel_store_put(bezelKept);
	const bool files = bezel_files_undo();
	// (an overlay removed is gone for good: none on)
	if (!bezelWas.empty() && !bezel_names().contains(QString::fromStdString(bezelWas))) bezelWas.clear();
	if (files) bezelList();
	bool same = !files && (conf.vid.bezel == bezelWas) && ((conf.vid.bezelInside != 0) == bezelWasInside)
		&& ((conf.vid.bezelDark != 0) == bezelWasDark) && (conf.vid.bezelBackdrop == bezelWasBackdrop) && (conf.vid.bezelLight == bezelWasLight);
	for (int i = 0; i < xBezelSheet::Count; i++)
		same = same && (*xBezelSheet::value(i) == bezelWasVal[i]);
	if (same) return;
	conf.vid.bezel = bezelWas;
	conf.vid.bezelInside = bezelWasInside ? 1 : 0;
	conf.vid.bezelDark = bezelWasDark ? 1 : 0;
	conf.vid.bezelBackdrop = bezelWasBackdrop;
	conf.vid.bezelLight = bezelWasLight;
	for (int i = 0; i < xBezelSheet::Count; i++)
		*xBezelSheet::value(i) = bezelWasVal[i];
	emit s_fill();
}

// the first column of the Video page's groups, one width for all of them
void SetupWin::alignVideoLabels() {
	QList<QLabel*> col = QList<QLabel*>() << ui.label_3 << ui.labFit << ui.labPalPreset << ui.labShader << ui.labSideFill << ui.labBezel
		<< ui.label_12 << ui.antiflickerModeLabel << ui.label_13 << ui.label_5
		<< labRecSrc << labRecOut << labRecFfm;
	// Picture sets its column in the .ui, a label may be wider in a bigger font
	int wid = ui.gridLayout_2->columnMinimumWidth(0);
	foreach(QLabel* lab, col) {
		lab->setMinimumWidth(0);
		lab->ensurePolished();
		wid = qMax(wid, lab->sizeHint().width());
	}
	foreach(QLabel* lab, col)
		lab->setMinimumWidth(wid);
}

// integerscale as the Fit list leaves it: Stretch keeps it, as View > Integer Scale grayed does
int SetupWin::fitInt() {
	int fit = getRFIData(ui.cbFit);
	return (fit == FIT_STRETCH) ? conf.vid.intScale : (fit == FIT_INT) ? 1 : 0;
}

// keepratio as the Fit list sets it
int SetupWin::fitKeep() {
	return (getRFIData(ui.cbFit) != FIT_STRETCH) ? 1 : 0;
}

// where the picture goes in the main window with this page's settings, the cabinet round it
vidFit SetupWin::pageFit() {
	int fill = getRFIData(ui.cbSideFill);
	const bool full = ui.cbFullscreen->isChecked();
	return vid_fit_cab(conf.zx->vid, ui.bszsld->value(), vid_room(full), full ? 0 : getRFIData(ui.cbScale),
		fitKeep(), fitInt(), (fill & SFILL_BORDER) ? 1 : 0, conf.zx->hw->xscale,
		main_dpr(this));
}

// the pictures handed to FFmpeg and the video made of them, as the page is set now
void SetupWin::recSizes(QSize* in, QSize* out) {
	vCoord sze = vid_crop_size(conf.zx->vid, ui.bszsld->value());
	if (getRFIData(cbRecSrc) == VREC_SRC_SCREEN) {
		vidFit f = pageFit();
		qreal r = main_dpr(this);
		*in = QSize(int(f.roomW * r + 0.5) & ~1, int(f.roomH * r + 0.5) & ~1);
		*out = *in;
	} else {
		int n = getRFIData(cbRecScale);
		*in = QSize(sze.x * 2, sze.y);
		*out = QSize((sze.x * n) & ~1, (sze.y * n) & ~1);
	}
}

void SetupWin::showRecSize() {
	QSize in;
	QSize out;
	recSizes(&in, &out);
	int ns = conf.zx->vid->nsPerFrame;
	int nominal = vrec_fps_of(getRFIData(cbRecFps), ns);
	QString fps = cbRec60->isChecked() ? QString("60") : nominal ? QString::number(nominal) : QString::number(1e9 / ns, 'f', 2);
	labRecSize->setText(QString("%0%1%2 @ %3 fps").arg(out.width()).arg(QChar(0xd7)).arg(out.height()).arg(fps));
	showRecCmd();
}

// What a screenshot comes out as with this page's settings. SCR and Hobeta are
// the screen's memory, and the rest of the line has nothing to say about them.
void SetupWin::showShotSize() {
	QString fmt = getRFSData(ui.ssfbox);
	bool mem = (fmt == "scr") || (fmt == "hobeta");
	bool screen = (getRFIData(cbShotSrc) == VREC_SRC_SCREEN);
	cbShotSrc->setEnabled(!mem);
	cbShotScale->setEnabled(!mem && !screen);
	ui.ssNoBord->setEnabled(!mem);
	if (mem) {
		labShotSize->setText(QString("%0, %1 bytes").arg(ui.ssfbox->currentText()).arg(SCR_SIZE + ((fmt == "scr") ? 0 : HOB_HEAD_SIZE)));
		labShotSize->setToolTip(tr("The screen's memory"));
		return;
	}
	Video* vid = conf.zx->vid;
	bool nob = ui.ssNoBord->isChecked();
	QSize out;
	if (!screen) {
		vCoord sze = vid_crop_size(vid, ui.bszsld->value());
		QSize pic(nob ? vid->scrn.x : sze.x, nob ? vid->scrn.y : sze.y);
		out = pic * getRFIData(cbShotScale);
		labShotSize->setToolTip(tr("A hi-res picture comes out twice as big,\nwith all its pixels"));
	} else {
		// as MainWin::grabPicture() reads it
		vidFit f = pageFit();
		int fill = getRFIData(ui.cbSideFill);
		// a fill drawn beside the picture, as MainWin::fillWanted() has it
		bool room = (f.x > 0) || (f.y > 0) || (f.x + f.w < f.roomW) || (f.y + f.h < f.roomH);
		if (fitInt())
			room = (f.px > 0) || (f.py > 0) || (f.px + f.pw < f.devW) || (f.py + f.ph < f.devH);
		bool beside = conf.vid.gl && (((fill & ~SFILL_BORDER) != SFILL_BLACK) || vid_bezel_room()) && room;
		if (nob) {
			out = QSize(int(vid->scrn.x * (double)f.pw / f.crop.x + 0.5), int(vid->scrn.y * (double)f.ph / f.crop.y + 0.5));
		} else if (beside) {
			out = QSize(f.devW, f.devH);
		} else {
			out = QSize(shown_span(f.px, f.pw, f.devW), shown_span(f.py, f.ph, f.devH));
		}
		labShotSize->setToolTip(tr("As big as the picture in the window,\nwith the side fill beside it"));
	}
	labShotSize->setText(QString("%0, %1%2%3").arg(ui.ssfbox->currentText()).arg(out.width()).arg(QChar(0xd7)).arg(out.height()));
}

// a control is live only while it changes what is recorded: an override stands
// in for what the ones it covers make, and the pitch is kept or not only at 50 FPS
void SetupWin::recEnables() {
	int codec = getRFIData(cbRecCodec);
	int chroma = getRFIData(cbRecChroma);
	bool lossy = codec != VREC_FFV1;
	bool video = leRecVOver->text().trimmed().isEmpty();
	bool sound = leRecSOver->text().trimmed().isEmpty();
	cbRecScale->setEnabled((getRFIData(cbRecSrc) == VREC_SRC_PICTURE) && video);
	// 4:2:0, the codec's or the one asked for: an odd scale puts two dots'
	// colours in one, so those are off and one that was picked goes up to the next
	bool even = vrec_420_only(codec, chroma);
	QStandardItemModel* sm = qobject_cast<QStandardItemModel*>(cbRecScale->model());
	for (int i = 0; sm && (i < sm->rowCount()); i++)
		sm->item(i)->setEnabled(!even || !(cbRecScale->itemData(i).toInt() & 1));
	int sc = getRFIData(cbRecScale);
	int fit = vrec_scale_for(codec, chroma, sc);
	if (fit != sc) setRFIndex(cbRecScale, fit);
	// the cards, AV1 and FFV1 have one format of their own
	cbRecChroma->setEnabled(lossy && video && !vrec_420_only(codec, VREC_CH_AUTO));
	cbRecBox->setEnabled(lossy);
	sbRecCrf->setEnabled(lossy && video);
	cbRecPreset->setEnabled(lossy && video);
	cbRec60->setEnabled(video);
	cbRecAcodec->setEnabled(lossy && sound);
	cbRecAbr->setEnabled(lossy && sound);
	cbRecPitch->setEnabled((getRFIData(cbRecFps) != VREC_FPS_MACHINE) && sound);
	cbRecStartAt->setEnabled(cbRecStart->isChecked());
	leRecStartAt->setEnabled(cbRecStart->isChecked() && (getRFIData(cbRecStartAt) != VREC_AT_OWN));
	cbRecStopAt->setEnabled(cbRecStop->isChecked());
	leRecStopAt->setEnabled(cbRecStop->isChecked() && (getRFIData(cbRecStopAt) != VREC_AT_OWN));
}

// a switch and its condition: its own case (code in ram, a reset) or the pc
// against an address
QWidget* SetupWin::recCondBox(QCheckBox* cb, QComboBox* at, QLineEdit* adr, const QString& own) {
	at->addItem(own, VREC_AT_OWN);
	at->addItem("PC ==", VREC_AT_EQ);
	at->addItem("PC >=", VREC_AT_GE);
	at->addItem("PC <=", VREC_AT_LE);
	adr->setPlaceholderText("#0000");
	adr->setFixedWidth(adr->fontMetrics().horizontalAdvance("#00000") + 12);
	QWidget* box = new QWidget;
	QHBoxLayout* lay = new QHBoxLayout(box);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->addWidget(cb);
	lay->addWidget(at);
	lay->addWidget(adr);
	lay->addStretch(1);
	connect(cb, &QCheckBox::toggled, this, &SetupWin::recEnables);
	connect(at, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SetupWin::recEnables);
	return box;
}

// an address that does not read keeps the one before
static void rec_cond_read(QComboBox* at, QLineEdit* adr, int* op, int* val) {
	*op = getRFIData(at);
	int o;
	int a;
	if ((*op != VREC_AT_OWN) && vrec_auto_parse(adr->text(), &o, &a)) *val = a;
}

void SetupWin::showFfmpeg() {
	QString prog = leRecFfmpeg->text().trimmed();
	if (prog.isEmpty()) {
		// Auto: what it finds goes straight into the field
		prog = vrec_ffmpeg_auto();
		if (!prog.isEmpty()) leRecFfmpeg->setText(QDir::toNativeSeparators(prog));
	}
	askFfmpeg(QDir::cleanPath(prog));
}

// what the program can do: from the settings while they are about this very
// file, else asked; one running already sees the program changed and asks again
void SetupWin::askFfmpeg(const QString& prog) {
	recProbeFor = prog;
	vrecProbe res;
	if (prog.isEmpty() || vrec_probe_known(prog, &res)) {
		showProbe(res);
	} else if (!recProbing) {
		probeFfmpeg();
	}
}

// On the way out: a probe still running is told to stop after the FFmpeg run
// it is in, and waited for, or it would outlive the log it writes to
void SetupWin::stopProbe() {
	recProbeStop = true;
	if (recProbeThr) recProbeThr->wait(25000);
}

// Soon after the start, so Options finds the answer ready: once for each new
// FFmpeg, and the emulation, a thread of its own, goes on meanwhile
void SetupWin::prewarmFfmpeg() {
	QString prog = QDir::cleanPath(vrec_ffmpeg());
	if (!prog.isEmpty()) askFfmpeg(prog);
}

// Asking FFmpeg what it can do runs it a dozen times, so it is done on a thread
// of its own and Options opens meanwhile, with the codecs that need no asking
void SetupWin::probeFfmpeg() {
	QString prog = recProbeFor;
	recProbing = true;
	leRecFfmpeg->setToolTip(tr("Checking what it can do"));
	btnRecGet->hide();
	fillCodecs(0);
	showRecCmd();
	vrecProbe* res = new vrecProbe;
	xRecord rec = conf.rec;		// a copy: the thread must not read what the GUI writes
	std::atomic<bool>* stop = &recProbeStop;
	QThread* thr = QThread::create([prog, rec, res, stop]() { *res = vrec_probe(prog, rec, stop); });
	recProbeThr = thr;
	connect(thr, &QThread::finished, this, [this, thr, prog, res]() {
		thr->deleteLater();
		recProbeThr = NULL;
		vrecProbe got = *res;
		delete res;
		recProbing = false;
		if (recProbeStop) return;		// cut short, so not an answer
		if (!got.version.isEmpty()) vrec_probe_keep(prog, got);
		if (prog != recProbeFor) {
			showFfmpeg();		// the field was changed meanwhile
		} else {
			showProbe(got);
			showRecCmd();
		}
	});
	thr->start();
}

void SetupWin::showProbe(const vrecProbe& res) {
	btnRecGet->setVisible(res.version.isEmpty());
	if (!res.version.isEmpty()) {
		leRecFfmpeg->setToolTip("FFmpeg " + vrec_ffmpeg_release(res.version));
	} else if (recProbeFor.isEmpty()) {
		leRecFfmpeg->setPlaceholderText(tr("Not found. Pick ffmpeg"));
		leRecFfmpeg->setToolTip(tr("Not in the config folder or on PATH"));
	} else {
		leRecFfmpeg->setToolTip(tr("This does not run as FFmpeg"));
	}
	fillCodecs(res.works);
}

// The codecs, the cards' only where this program runs them here. The pick
// stays; while nobody knows yet, it stays listed as well.
void SetupWin::fillCodecs(unsigned works) {
	int cur = cbRecCodec->count() ? getRFIData(cbRecCodec) : conf.rec.codec;
	cbRecCodec->clear();
	cbRecCodec->addItem("H.264", VREC_H264);
	cbRecCodec->addItem("H.265", VREC_H265);
	static const struct {int id; const char* name;} probed[] = {
		{VREC_AV1, "AV1"},
		{VREC_H264_NVENC, "NVENC H.264"}, {VREC_H265_NVENC, "NVENC H.265"}, {VREC_AV1_NVENC, "NVENC AV1"},
		{VREC_H264_AMF, "AMF H.264"}, {VREC_H265_AMF, "AMF H.265"}, {VREC_AV1_AMF, "AMF AV1"},
		{VREC_H264_QSV, "QSV H.264"}, {VREC_H265_QSV, "QSV H.265"}, {VREC_AV1_QSV, "QSV AV1"},
	};
	for (const auto& enc : probed)
		if ((works & (1u << enc.id)) || (recProbing && (enc.id == cur))) cbRecCodec->addItem(enc.name, enc.id);
	cbRecCodec->addItem(tr("FFV1, lossless"), VREC_FFV1);
	int idx = cbRecCodec->findData(cur);
	cbRecCodec->setCurrentIndex(idx < 0 ? 0 : idx);
}

// the settings as the controls have them, for the command shown
xRecord SetupWin::recFromUi() {
	xRecord rec = conf.rec;
	rec.ffmpeg = std::string(leRecFfmpeg->text().trimmed().toLocal8Bit().data());
	rec.dir = std::string(leRecDir->text().trimmed().toLocal8Bit().data());
	rec.source = getRFIData(cbRecSrc);
	rec.scale = getRFIData(cbRecScale);
	rec.fps = getRFIData(cbRecFps);
	rec.container = getRFIData(cbRecBox);
	rec.codec = getRFIData(cbRecCodec);
	rec.chroma = getRFIData(cbRecChroma);
	if (rec.codec == VREC_FFV1) rec.container = recBoxKeep;	// the list says MKV, the choice stays
	rec.crf = sbRecCrf->value();
	rec.preset = getRFSData(cbRecPreset).toStdString();
	rec.acodec = getRFIData(cbRecAcodec);
	rec.abitrate = getRFIData(cbRecAbr);
	rec.extra = std::string(leRecExtra->text().trimmed().toLocal8Bit().data());
	rec.videoOver = std::string(leRecVOver->text().trimmed().toLocal8Bit().data());
	rec.soundOver = std::string(leRecSOver->text().trimmed().toLocal8Bit().data());
	rec.fps60 = cbRec60->isChecked() ? 1 : 0;
	rec.keepPitch = cbRecPitch->isChecked() ? 1 : 0;
	rec.autoStart = cbRecStart->isChecked() ? 1 : 0;
	rec.autoStop = cbRecStop->isChecked() ? 1 : 0;
	rec_cond_read(cbRecStartAt, leRecStartAt, &rec.autoStartOp, &rec.autoStartAdr);
	rec_cond_read(cbRecStopAt, leRecStopAt, &rec.autoStopOp, &rec.autoStopAdr);
	rec.name = std::string(leRecName->text().trimmed().toLocal8Bit().data());
	return rec;
}

void SetupWin::showRecCmd() {
	if (recFilling) return;
	xRecord rec = recFromUi();
	QSize in;
	QSize out;
	recSizes(&in, &out);
	// what the file will be called, with the image in use now; the file names
	// alone, and none of the options that only keep FFmpeg quiet
	QString name = vrec_file_name(leRecName->text(), media_image_name(), QDateTime::currentDateTime());
	vrecCmd cmd = vrec_command(rec, in.width(), in.height(), conf.zx->vid->nsPerFrame, conf.snd.rate, pacing_lock_speed(), name, false);
	labRecName->setFull(cmd.out);
	// the colour resolution the video is written in, under its size
	if (recProbing) {
		labRecFmt->setText(tr("checking FFmpeg..."));
		labRecFmt->setToolTip(tr("Encoders this FFmpeg has; checked once per FFmpeg file"));
	} else if (!rec.videoOver.empty()) {
		labRecFmt->setText(tr("format: custom"));
		labRecFmt->setToolTip(tr("Video override sets it"));
	} else switch (vrec_chroma(rec)) {
		case VREC_RGB:
			labRecFmt->setText(tr("format RGB"));
			labRecFmt->setToolTip(tr("FFV1 keeps every pixel as it is"));
			break;
		case VREC_444:
			labRecFmt->setText(tr("format 4:4:4 (*)"));
			labRecFmt->setToolTip((rec.chroma == VREC_CH_444) ? tr("Some players and editors cannot open it")
				: tr("An odd scale or a shader needs full color\nper pixel. Some players cannot open it"));
			break;
		default:
			labRecFmt->setText(tr("format 4:2:0"));
			labRecFmt->setToolTip(tr("Plays everywhere"));
			break;
	}
	leRecVOver->setPlaceholderText(vrec_args_line(cmd.video));
	leRecSOver->setPlaceholderText(vrec_args_line(cmd.sound));
	teRecCmd->setPlainText(vrec_command_line(cmd.enc, true) + "\n\n" + vrec_command_line(cmd.mux, true));
}

void SetupWin::fillRecording() {
	recFilling = true;
	leRecFfmpeg->setText(QString::fromLocal8Bit(conf.rec.ffmpeg.c_str()));
	leRecDir->setText(QString::fromLocal8Bit(conf.rec.dir.c_str()));
	leRecDir->setPlaceholderText(QDir::toNativeSeparators(vrec_dir_auto()));
	showFfmpeg();
	setRFIndex(cbRecSrc, conf.rec.source);
	setRFIndex(cbRecScale, conf.rec.scale);
	setRFIndex(cbRecFps, conf.rec.fps);
	setRFIndex(cbRecBox, conf.rec.container);
	recBoxKeep = conf.rec.container;
	setRFIndex(cbRecCodec, conf.rec.codec);
	setRFIndex(cbRecChroma, conf.rec.chroma);
	sbRecCrf->setValue(conf.rec.crf);
	int idx = cbRecPreset->findData(QString::fromStdString(conf.rec.preset));
	cbRecPreset->setCurrentIndex(idx < 0 ? 2 : idx);
	setRFIndex(cbRecAcodec, conf.rec.acodec);
	// the codec and the bitrate as wide as the wider, measured here as the
	// Emulation page's lists are: a style or a font would outgrow a width set once
	int sndw = qMax(comboFitWidth(cbRecAcodec), comboFitWidth(cbRecAbr));
	cbRecAcodec->setFixedWidth(sndw);
	cbRecAbr->setFixedWidth(sndw);
	idx = cbRecAbr->findData(conf.rec.abitrate);
	cbRecAbr->setCurrentIndex(idx < 0 ? 1 : idx);
	leRecExtra->setText(QString::fromLocal8Bit(conf.rec.extra.c_str()));
	leRecVOver->setText(QString::fromLocal8Bit(conf.rec.videoOver.c_str()));
	leRecSOver->setText(QString::fromLocal8Bit(conf.rec.soundOver.c_str()));
	cbRec60->setChecked(conf.rec.fps60);
	cbRecPitch->setChecked(conf.rec.keepPitch);
	cbRecStart->setChecked(conf.rec.autoStart);
	setRFIndex(cbRecStartAt, conf.rec.autoStartOp);
	leRecStartAt->setText("#" + gethexword(conf.rec.autoStartAdr));
	cbRecStop->setChecked(conf.rec.autoStop);
	setRFIndex(cbRecStopAt, conf.rec.autoStopOp);
	leRecStopAt->setText("#" + gethexword(conf.rec.autoStopAdr));
	leRecName->setText(QString::fromLocal8Bit(conf.rec.name.c_str()));
	recFilling = false;
	recEnables();
	showRecSize();
	alignVideoLabels();
}

void SetupWin::applyRecording() {
	xRecord rec = recFromUi();
	emu_lock();		// the emulation thread looks for the automatic start and stop
	conf.rec = rec;
	vrec_auto_settings();
	emu_unlock();
}
