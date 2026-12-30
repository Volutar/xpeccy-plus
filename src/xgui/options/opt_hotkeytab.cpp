#include "opt_hotkeytab.h"
#include "../../xcore/xcore.h"

#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFont>
#include <QMenu>
#include <QMessageBox>
#include <QSet>
#include <QStyledItemDelegate>

// PortableText, not NativeText: NativeText follows Qt's own Ctrl/Meta convention,
// which is inverted from ours on macOS and swaps the symbols.
static QString shortcutText(const QKeySequence& seq) {
	QString str = seq.toString();
#ifdef __APPLE__
	str.replace("Meta", "Cmd");
#endif
	return str;
}

static const char* presetTitles[HKP_COUNT] = {"Modern", "Classic", "Custom"};

// A key typed into the search in another layout is the Latin key in its place:
// F5 typed with a Cyrillic layout on comes out as its own letter and a 5.
static QString latinKeys(const QString& txt) {
	QString res;
	for (QChar ch : txt) {
		if (ch.unicode() >= 0x400) {
			int lat = key2qid(qKey2id(ch.toUpper().unicode()));
			if ((lat > 0x20) && (lat < 0x7f)) ch = QChar(lat);
		}
		res += ch;
	}
	return res;
}

// model

// The sections are mostly the menus', so a key is found where its command is, in
// the menu's order; the RZX player sits with the RZX recording, Netplay's keys
// together. The debugger's own keys go by the part of it they work in.
enum {HK_FILE = 0, HK_MACHINE, HK_TIME, HK_TAPE, HK_CAPTURE, HK_RZX, HK_VIEW, HK_INPUT, HK_TOOLS, HK_NETPLAY,
	HK_DEBUGGER, HK_DISASM, HK_DUMP, HK_OTHER, HK_COUNT};
static const char* hk_names[HK_COUNT] = {"File", "Machine", "Time", "Tape", "Capture", "RZX", "View", "Input", "Tools",
	"Netplay", "Debugger", "Disassembler", "Memory dump", "Other"};

static const struct {int sec; int id;} hk_place[] = {
	{HK_FILE, XCUT_LOAD}, {HK_FILE, XCUT_LIBRARY}, {HK_FILE, XCUT_SLIDES}, {HK_FILE, XCUT_RECENT}, {HK_FILE, XCUT_RELOAD}, {HK_FILE, XCUT_SIDE_NEXT}, {HK_FILE, XCUT_SIDE_PREV},
	{HK_FILE, XCUT_CARD_EJECT}, {HK_FILE, XCUT_CARD_REFRESH}, {HK_FILE, XCUT_DISK_DOOR}, {HK_FILE, XCUT_FAVORITE},
	{HK_FILE, XCUT_SAVE}, {HK_FILE, XCUT_FASTSAVE},
	{HK_FILE, XCUT_QUICKSAVE}, {HK_FILE, XCUT_QUICKLOAD}, {HK_FILE, XCUT_QUICKUNDO}, {HK_FILE, XCUT_RESUME}, {HK_FILE, XCUT_SAVEHIST},
	{HK_MACHINE, XCUT_RESET}, {HK_MACHINE, XCUT_RES_48}, {HK_MACHINE, XCUT_RES_128}, {HK_MACHINE, XCUT_RES_DOS},
	{HK_MACHINE, XCUT_RES_SERVICE}, {HK_MACHINE, XCUT_RES_HARD}, {HK_MACHINE, XCUT_DIVMMC}, {HK_MACHINE, XCUT_NMI}, {HK_MACHINE, XCUT_TURBO},
	{HK_MACHINE, XCUT_SPEED_UP}, {HK_MACHINE, XCUT_SPEED_DOWN}, {HK_MACHINE, XCUT_MUTE}, {HK_MACHINE, XCUT_VOL_UP}, {HK_MACHINE, XCUT_VOL_DOWN},
	{HK_TIME, XCUT_PAUSE}, {HK_TIME, XCUT_FAST}, {HK_TIME, XCUT_SLOWMO}, {HK_TIME, XCUT_FFWD}, {HK_TIME, XCUT_TIME_SLOWER}, {HK_TIME, XCUT_TIME_FASTER},{HK_TIME, XCUT_REWIND},
	{HK_TAPE, XCUT_TAPWIN}, {HK_TAPE, XCUT_TAPLAY}, {HK_TAPE, XCUT_TAPREC}, {HK_TAPE, XCUT_TAPE_START},
	{HK_CAPTURE, XCUT_SCRSHOT}, {HK_CAPTURE, XCUT_SCRCOPY}, {HK_CAPTURE, XCUT_COMBOSHOT}, {HK_CAPTURE, XCUT_VIDREC}, {HK_CAPTURE, XCUT_WAV_OUT},
	{HK_RZX, XCUT_RZXWIN}, {HK_RZX, XCUT_RZXREC}, {HK_RZX, XCUT_RZXCONT}, {HK_RZX, XCUT_RZXMARK}, {HK_RZX, XCUT_RZXBACK},
	{HK_RZX, XCUT_RZXFINAL}, {HK_RZX, XCUT_RZXFINFILE},
	{HK_VIEW, XCUT_SIZEX1}, {HK_VIEW, XCUT_SIZEX2}, {HK_VIEW, XCUT_SIZEX3}, {HK_VIEW, XCUT_SIZEX4},
	{HK_VIEW, XCUT_SIZEX5}, {HK_VIEW, XCUT_SIZEX6}, {HK_VIEW, XCUT_FULLSCR}, {HK_VIEW, XCUT_BORDERLESS}, {HK_VIEW, XCUT_RATIO}, {HK_VIEW, XCUT_INTSCALE}, {HK_VIEW, XCUT_SMALLTEXT},
	{HK_VIEW, XCUT_NOFLICK}, {HK_VIEW, XCUT_RELOAD_SHD}, {HK_VIEW, XCUT_MENUBAR}, {HK_VIEW, XCUT_KEYBOARD}, {HK_VIEW, XCUT_WATCHOSD}, {HK_VIEW, XCUT_OSD},
	{HK_INPUT, XCUT_GRABKBD}, {HK_INPUT, XCUT_BASICTYPE}, {HK_INPUT, XCUT_MOUSE}, {HK_INPUT, XCUT_PADWIN},
	{HK_TOOLS, XCUT_CHEATS}, {HK_TOOLS, XCUT_DEBUG}, {HK_TOOLS, XCUT_SCRWIN}, {HK_TOOLS, XCUT_SNDWIN},
	{HK_TOOLS, XCUT_HEATWIN}, {HK_TOOLS, XCUT_CONSOLE}, {HK_TOOLS, XCUT_DOTADDR},
	{HK_TOOLS, XCUT_OPTIONS}, {HK_TOOLS, XCUT_HOTKEYS},
	{HK_NETPLAY, XCUT_NP_HOST}, {HK_NETPLAY, XCUT_NP_JOIN}, {HK_NETPLAY, XCUT_NP_PLAYERS}, {HK_NETPLAY, XCUT_NP_DRAW}, {HK_NETPLAY, XCUT_NP_OBSERVE_ALL},
	{HK_NETPLAY, XCUT_NP_OPEN}, {HK_NETPLAY, XCUT_NP_UNASKED}, {HK_NETPLAY, XCUT_NP_LEAVE},
};

// a key nobody placed yet goes under Other: seen, not lost under View
static int hk_section(const xShortcut& cut) {
	if (!(cut.grp & SCG_MAIN)) {
		if (cut.grp & SCG_DISASM) return HK_DISASM;
		if (cut.grp & SCG_DUMP) return HK_DUMP;
		return HK_DEBUGGER;
	}
	return HK_OTHER;
}

xHotkeyModel::xHotkeyModel(const xHotkeySet* s, QObject* p):xTableModel(p) {
	set = s;
	QVector<xRow> sec[HK_COUNT];
	xShortcut* tab = shortcut_tab();
	// "Debugger: Step in" under Debugger is "Step in", "RZX: Record" under RZX is "Record",
	// "Netplay: Leave" under Netplay is "Leave"
	auto row = [tab](int i, int sc) {
		QString txt(tab[i].text);
		int col = txt.indexOf(": ");
		if (((sc == HK_RZX) || (sc == HK_NETPLAY) || !(tab[i].grp & SCG_MAIN)) && (col > 0)) txt = txt.mid(col + 2);
		return xRow{i, txt};
	};
	QSet<int> placed;
	for (const auto& pl : hk_place) {
		for (int i = 0; tab[i].text; i++) {
			if ((tab[i].id != pl.id) || !(tab[i].grp & SCG_MAIN)) continue;
			sec[pl.sec].append(row(i, pl.sec));
			placed.insert(i);
			break;
		}
	}
	for (int i = 0; tab[i].text; i++) {
		if (placed.contains(i)) continue;
		int sc = hk_section(tab[i]);
		sec[sc].append(row(i, sc));
	}
	for (int s = 0; s < HK_COUNT; s++) {
		if (sec[s].isEmpty()) continue;
		list.append({-1, QString(hk_names[s])});
		list += sec[s];
	}
}

// a heading is a label, not a row to pick
Qt::ItemFlags xHotkeyModel::flags(const QModelIndex& idx) const {
	return (cut(idx.row()) < 0) ? Qt::ItemIsEnabled : xTableModel::flags(idx);
}

// and the pointer passing over it lights nothing
class xHotkeyItem : public QStyledItemDelegate {
	public:
		xHotkeyItem(QObject* p) : QStyledItemDelegate(p) {}
	protected:
		void initStyleOption(QStyleOptionViewItem* opt, const QModelIndex& idx) const override {
			QStyledItemDelegate::initStyleOption(opt, idx);
			if (!(idx.flags() & Qt::ItemIsSelectable))
				opt->state &= ~(QStyle::State_MouseOver | QStyle::State_HasFocus);
		}
};

int xHotkeyModel::cut(int row) const {
	return ((row < 0) || (row >= list.size())) ? -1 : list[row].tab;
}

QString xHotkeyModel::rowText(int row) const {
	return ((row < 0) || (row >= list.size())) ? QString() : list[row].text;
}

int xHotkeyModel::columnCount(const QModelIndex&) const {
	return 4;
}

int xHotkeyModel::rowCount(const QModelIndex&) const {
	return list.size();
}

QVariant xHotkeyModel::headerData(int sec, Qt::Orientation ori, int role) const {
	if ((ori != Qt::Horizontal) || (role != Qt::DisplayRole)) return QVariant();
	static const char* names[4] = {"Action", "Key", "Alternate", "Mouse"};
	return ((sec >= 0) && (sec < 4)) ? QString(names[sec]) : QVariant();
}

// built-in header colors are for a light ground; dark System takes the palette's
static QColor headingColor(bool ground) {
	const char* name = ground ? "dbg.header.bg" : "dbg.header.txt";
	QColor col = conf.pal.value(name);
	if (!conf.style.empty() || (col != QColor(dbgPaletteDefault(name)))) return col;
	QPalette pal = QApplication::palette();
	if (pal.color(QPalette::Window).lightness() >= 128) return col;
	if (!ground) return pal.color(QPalette::Text);
	QColor base = pal.color(QPalette::Base);
	QColor acc = pal.color(QPalette::Highlight);
	return QColor((acc.red() + 2 * base.red()) / 3, (acc.green() + 2 * base.green()) / 3, (acc.blue() + 2 * base.blue()) / 3);
}

QVariant xHotkeyModel::data(const QModelIndex& idx, int role) const {
	QVariant var;
	if (!idx.isValid()) return var;
	int row = idx.row();
	int col = idx.column();
	if ((row < 0) || (row >= list.size())) return var;
	xShortcut* tab = shortcut_tab();
	int t = list[row].tab;
	QKeySequence keys[2];
	if ((t >= 0) && (col > 0) && (col < 3)) hotkeys_resolve(*set, tab[t].id, keys);
	// a key Custom has of its own, unlike its base; the mouse's only in the main window
	bool mouse = (col == 3);
	bool own = (t >= 0) && (set->preset == HKP_CUSTOM) && (mouse ? set->mouse.count(tab[t].id) : set->over.count(tab[t].id));
	switch (role) {
		case Qt::DisplayRole:
			if (col == 0) {
				var = list[row].text;
			} else if (mouse) {
				if ((t >= 0) && (tab[t].grp & SCG_MAIN)) var = mouse_gesture_text(hotkeys_mouse(*set, tab[t].id));
			} else if (t >= 0) {
				var = shortcutText(keys[col - 1]);
			}
			break;
		case Qt::FontRole:
			if ((t < 0) || (own && (col > 0))) {
				QFont fnt;
				fnt.setBold(true);
				var = fnt;
			}
			break;
		case Qt::ToolTipRole:
			if (own && mouse) {
				int base = hotkeys_mouse_default(tab[t].id);
				var = QString("%0: %1").arg(presetTitles[set->base]).arg(base ? mouse_gesture_text(base) : QString("none"));
			} else if (own && (col > 0)) {
				QKeySequence base[2];
				hotkeys_default(set->base, tab[t].id, base);
				var = QString("%0: %1").arg(presetTitles[set->base])
					.arg(base[col - 1].isEmpty() ? QString("none") : shortcutText(base[col - 1]));
			}
			break;
		// a heading: headingColor()
		case Qt::BackgroundRole:
		case Qt::ForegroundRole:
			if (t < 0) var = headingColor(role == Qt::BackgroundRole);
			break;
	}
	return var;
}

// table

xHotkeyTable::xHotkeyTable(QWidget* p):QTableView(p) {
	work = hotkeys_get();
	model = new xHotkeyModel(&work, this);
	edt = new xKeyEditor();		// a window of its own: as a child it never got the keys
	setModel(model);
	setItemDelegate(new xHotkeyItem(this));
	for (int r = 0; r < model->rowCount(); r++)
		if (model->cut(r) < 0) setSpan(r, 0, 1, 4);
	setContextMenuPolicy(Qt::CustomContextMenu);

	preset = new QComboBox;
	for (int i = 0; i < HKP_COUNT; i++)
		preset->addItem(presetTitles[i]);
	filter = new QLineEdit;
	filter->setPlaceholderText("Search an action or a key");
	filter->setClearButtonEnabled(true);
	reset = new QPushButton("Reset");
	reset->setToolTip("Reset Custom to the preset it came from");
	findKey = new QPushButton("Find key...");
	findKey->setToolTip("Press a key to see what it does");

	connect(this, &QTableView::doubleClicked, this, &xHotkeyTable::dbl_click);
	connect(this, &QWidget::customContextMenuRequested, this, &xHotkeyTable::rowMenu);
	connect(edt, &xKeyEditor::s_done, this, &xHotkeyTable::set_seq);
	connect(edt, &xKeyEditor::s_mouse, this, &xHotkeyTable::set_mouse);
	connect(preset, QOverload<int>::of(&QComboBox::activated), this, &xHotkeyTable::presetChanged);
	connect(filter, &QLineEdit::textChanged, this, &xHotkeyTable::filterChanged);
	connect(reset, &QPushButton::clicked, this, &xHotkeyTable::resetCustom);
	connect(findKey, &QPushButton::clicked, this, [this]() {edt->edit(-1, 0, "Find a key", QKeySequence());});
}

QWidget* xHotkeyTable::controls() {
	QWidget* wid = new QWidget;
	QHBoxLayout* lay = new QHBoxLayout(wid);
	lay->setContentsMargins(0, 0, 0, 0);
	lay->addWidget(new QLabel("Preset"));
	lay->addWidget(preset);
	lay->addWidget(reset);
	lay->addSpacing(12);
	lay->addWidget(filter, 1);
	lay->addWidget(findKey);
	return wid;
}

void xHotkeyTable::load() {
	// the .ui sets the header up after the constructor, so it is put right here
	horizontalHeader()->setVisible(true);
	horizontalHeader()->setStretchLastSection(false);
	horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
	horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
	// the names column fits every name, so it keeps its width while the search hides rows
	horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
	if (!filter->text().isEmpty()) filter->clear();
	resizeColumnToContents(0);
	work = hotkeys_get();
	updateControls();
	model->update();
}

void xHotkeyTable::commit() {
	hotkeys_set(work);
}

void xHotkeyTable::focusFilter() {
	filter->setFocus();
	filter->selectAll();
}

void xHotkeyTable::updateControls() {
	preset->setCurrentIndex(work.preset);
	reset->setEnabled((work.preset == HKP_CUSTOM) && work.own());
	preset->setItemText(HKP_CUSTOM, !work.own() ? QString(presetTitles[HKP_CUSTOM])
		: QString("%0 (from %1)").arg(presetTitles[HKP_CUSTOM]).arg(presetTitles[work.base]));
}

// Custom is kept while a preset is picked, so picking one back loses nothing
void xHotkeyTable::presetChanged(int idx) {
	work.preset = idx;
	updateControls();
	model->update();
}

void xHotkeyTable::resetCustom() {
	if (QMessageBox::question(this, "Hotkeys", QString("Clear your own keys and go back to %0?")
			.arg(presetTitles[work.base])) != QMessageBox::Yes) return;
	work.drop();
	updateControls();
	model->update();
}

// A row shows when its action, its section or one of its keys fits. A key is
// matched whole or as the last key of a combination, so F1 is not F10.
void xHotkeyTable::filterChanged(const QString& txt) {
	QString flt = txt.trimmed();
	QString kflt = latinKeys(flt);
	xShortcut* tab = shortcut_tab();
	int head = -1;
	bool headFits = false;
	bool any = false;
	for (int r = 0; r <= model->rowCount(); r++) {
		int t = model->cut(r);
		if ((t < 0) || (r == model->rowCount())) {		// a heading, or the end
			if (head >= 0) setRowHidden(head, !any);
			if (r == model->rowCount()) break;
			head = r;
			headFits = model->rowText(r).contains(flt, Qt::CaseInsensitive);
			any = false;
			continue;
		}
		bool fit = flt.isEmpty() || headFits || model->rowText(r).contains(flt, Qt::CaseInsensitive);
		QKeySequence keys[2];
		hotkeys_resolve(work, tab[t].id, keys);
		for (int s = 0; (s < 2) && !fit; s++) {
			QString key = shortcutText(keys[s]);
			if (key.isEmpty()) continue;
			fit = !key.compare(kflt, Qt::CaseInsensitive)
				|| key.endsWith("+" + kflt, Qt::CaseInsensitive)
				|| (kflt.contains('+') && key.contains(kflt, Qt::CaseInsensitive));
		}
		if (!fit && !kflt.isEmpty() && (tab[t].grp & SCG_MAIN)) {
			// a gesture as a key: whole, or by its click - "double" finds Ctrl+Double Click
			QString gest = mouse_gesture_text(hotkeys_mouse(work, tab[t].id));
			QString act = gest.section('+', -1);
			fit = !gest.isEmpty() && (!gest.compare(kflt, Qt::CaseInsensitive)
				|| ((kflt.size() > 2) && act.startsWith(kflt, Qt::CaseInsensitive))
				|| (kflt.contains('+') && gest.contains(kflt, Qt::CaseInsensitive)));
		}
		setRowHidden(r, !fit);
		any |= fit;
	}
}

// the key column edits the key, the alternate's the alternate, the mouse's the gesture
static int slotOf(const QModelIndex& idx) {
	return (idx.column() == 3) ? 2 : (idx.column() == 2) ? 1 : 0;
}

void xHotkeyTable::dbl_click(QModelIndex idx) {
	if (idx.isValid()) editSlot(idx.row(), slotOf(idx));
}

void xHotkeyTable::editSlot(int row, int slot) {
	int t = model->cut(row);
	if (t < 0) return;			// a heading
	xShortcut* tab = shortcut_tab();
	if (slot == 2) {
		if (tab[t].grp & SCG_MAIN) edt->editMouse(tab[t].id, model->rowText(row), hotkeys_mouse(work, tab[t].id));
		return;
	}
	QKeySequence keys[2];
	hotkeys_resolve(work, tab[t].id, keys);
	edt->edit(tab[t].id, slot, model->rowText(row), keys[slot]);
}

void xHotkeyTable::keyPressEvent(QKeyEvent* ev) {
	QModelIndex idx = currentIndex();
	switch (ev->key()) {
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if (idx.isValid()) editSlot(idx.row(), slotOf(idx));
			break;
		case Qt::Key_Delete:
		case Qt::Key_Backspace:
			if (idx.isValid() && (model->cut(idx.row()) >= 0)) {
				const xShortcut& sc = shortcut_tab()[model->cut(idx.row())];
				if (slotOf(idx) < 2) {
					set_seq(sc.id, slotOf(idx), QKeySequence());
				} else if (sc.grp & SCG_MAIN) {
					set_mouse(sc.id, 0);
				}
			}
			break;
		default:
			QTableView::keyPressEvent(ev);
			break;
	}
}

void xHotkeyTable::rowMenu(const QPoint& pos) {
	QModelIndex idx = indexAt(pos);
	int t = model->cut(idx.row());
	if (t < 0) return;
	int id = shortcut_tab()[t].id;
	int row = idx.row();
	QMenu menu(this);
	menu.addAction("Change key...", this, [this, row]() {editSlot(row, 0);});
	menu.addAction("Change alternate...", this, [this, row]() {editSlot(row, 1);});
	if (shortcut_tab()[t].grp & SCG_MAIN)
		menu.addAction("Change mouse...", this, [this, row]() {editSlot(row, 2);});
	menu.addAction("No keys", this, [this, id]() {
		QKeySequence none[2];
		if (!toCustom()) return;
		hotkeys_mouse_assign(work, id, 0);
		putKeys(id, none);
	});
	if ((work.preset == HKP_CUSTOM) && (work.over.count(id) || work.mouse.count(id))) {
		menu.addSeparator();
		menu.addAction(QString("As in %0").arg(presetTitles[work.base]), this, [this, id]() {
			work.over.erase(id);
			work.mouse.erase(id);
			hotkeys_mouse_assign(work, id, hotkeys_mouse(work, id));
			updateControls();
			model->update();
		});
	}
	menu.exec(viewport()->mapToGlobal(pos));
}

// A change is made in Custom. From a preset that Custom is not based on, with
// changes of its own, starting over loses them, so it asks.
bool xHotkeyTable::toCustom() {
	if (work.preset == HKP_CUSTOM) return true;
	if (work.own() && (work.base != work.preset)) {
		int ans = QMessageBox::question(this, "Hotkeys",
			QString("Your Custom keys were made from %0.\nStart Custom again from %1? Your changes will be lost.")
			.arg(presetTitles[work.base]).arg(presetTitles[work.preset]));
		if (ans != QMessageBox::Yes) return false;
		work.drop();
	}
	work.base = work.preset;
	work.preset = HKP_CUSTOM;
	return true;
}

void xHotkeyTable::putKeys(int id, const QKeySequence* keys) {
	hotkeys_put(work, id, keys);
	updateControls();
	model->update();
}

void xHotkeyTable::set_seq(int id, int slot, QKeySequence seq) {
	if (id < 0) {			// Find key: the key goes into the search
		filter->setText(shortcutText(seq));
		return;
	}
	QStringList names;
	for (int other : hotkeys_holders(work, id, seq))
		names.append(QString(find_shortcut_id(other)->text));
	if (!names.isEmpty()) {
		int ans = QMessageBox::question(this, "Hotkeys",
			QString("%0 is already %1.\nMove it here?").arg(shortcutText(seq)).arg(names.join(", ")));
		if (ans != QMessageBox::Yes) return;
	}
	if (!toCustom()) return;
	hotkeys_assign(work, id, slot, seq);
	updateControls();
	model->update();
	filterChanged(filter->text());
}

// a gesture put on an action, as a key is
void xHotkeyTable::set_mouse(int id, int g) {
	if (id < 0) {			// Find key: the gesture goes into the search
		filter->setText(mouse_gesture_text(g));
		return;
	}
	if (g == hotkeys_mouse(work, id)) return;		// as it was: no Custom made of it
	QStringList names;
	for (int other : hotkeys_mouse_holders(work, id, g))
		names.append(QString(find_shortcut_id(other)->text));
	if (!names.isEmpty()) {
		int ans = QMessageBox::question(this, "Hotkeys",
			QString("%0 is already %1.\nMove it here?").arg(mouse_gesture_text(g)).arg(names.join(", ")));
		if (ans != QMessageBox::Yes) return;
	}
	if (!toCustom()) return;
	hotkeys_mouse_assign(work, id, g);
	updateControls();
	model->update();
	filterChanged(filter->text());
}

// editor

xKeyEditor::xKeyEditor(QWidget* p):QDialog(p) {
	QVBoxLayout* lay = new QVBoxLayout;
	QHBoxLayout* hbx = new QHBoxLayout;
	lab.clear();
	but.setIcon(QIcon(":/images/ok-apply.png"));
	but.setText("Confirm");
	clr.setIcon(QIcon(":/images/cancel.png"));
	clr.setText("Clear");
	lab.setAlignment(Qt::AlignCenter);
	lab.setMinimumWidth(240);
	lay->addWidget(&lab);
	// what the mouse can do here, under the value, from the start: the window is that wide
#ifdef __APPLE__
	// (Ctrl with the left button is a right click there)
	hint.setText("Double Click, Middle Click, Wheel Up, Wheel Down\nLeft Click, Right Click with Cmd, Alt or Shift held");
#else
	hint.setText("Double Click, Middle Click, Wheel Up, Wheel Down\nLeft Click, Right Click with Ctrl, Alt or Shift held");
#endif
	hint.setAlignment(Qt::AlignCenter);
	hint.setForegroundRole(QPalette::PlaceholderText);
	lay->addWidget(&hint);
	lay->addSpacing(6);
	hbx->addWidget(&clr);
	hbx->addWidget(&but);
	lay->addLayout(hbx);
	setLayout(lay);
	setModal(true);
	connect(&clr, SIGNAL(released()), this, SLOT(clear()));
	connect(&but, SIGNAL(released()), this, SLOT(okay()));
}

void xKeyEditor::keyPressEvent(QKeyEvent* ev) {
	if (mouseOnly) {		// the Mouse column takes clicks alone; Esc leaves
		if (ev->key() == Qt::Key_Escape) reject();
		return;
	}
	gesture = 0;
	lab.setStyleSheet(QString());
	QString str;
	Qt::KeyboardModifiers mods = xNativeMods(ev->modifiers());
	if (mods & Qt::AltModifier) str += "Alt + ";
	if (mods & Qt::ControlModifier) str += "Ctrl + ";
	if (mods & Qt::ShiftModifier) str += "Shift + ";
#ifdef __APPLE__
	if (mods & Qt::MetaModifier) str += "Cmd + ";
#elif defined(__WIN32)
	if (mods & Qt::MetaModifier) str += "Win + ";	// unreachable: the shell grabs the Win key before Qt sees it
#else
	if (mods & Qt::MetaModifier) str += "Meta + ";
#endif
	int key = hotkey_key(ev);		// the key where it is, whatever the layout
	switch (key) {
		case Qt::Key_Alt:
		case Qt::Key_Multi_key:		// TODO: this is right-alt?
		case Qt::Key_Shift:
		case Qt::Key_Control:
		case Qt::Key_Meta:
			kseq = QKeySequence();
			break;
		default:
			str += QKeySequence(key).toString();
			kseq = QKeySequence(key | mods);
			break;
	}
	if (str.isEmpty()) str = QString("<press now>");
	lab.setText(str);
}

void xKeyEditor::keyReleaseEvent(QKeyEvent*) {
	if (!mouseOnly && !gesture && kseq.isEmpty())
		lab.setText("<press now>");
}

// The Mouse column's gesture, and Find a key's: what is done here with the mouse and what
// is held. A left or right click with nothing held is no gesture
void xKeyEditor::takeMouse(Qt::KeyboardModifiers mods, int act) {
	if (!mouseOnly && (foo >= 0)) return;
	int g = mouse_gesture(act, mods);
	if (!g) return;
	gesture = g;
	lab.setText(mouse_gesture_text(gesture));
	lab.setStyleSheet("font-weight: bold");
}

// the hint shown where the mouse counts, the window fitted to it
void xKeyEditor::showHint(bool on) {
	hint.setVisible(on);
	adjustSize();
}

void xKeyEditor::mousePressEvent(QMouseEvent* ev) {
	takeMouse(ev->modifiers(), mouse_button_act(ev->button()));
	QDialog::mousePressEvent(ev);
}

void xKeyEditor::wheelEvent(QWheelEvent* ev) {
	takeMouse(ev->modifiers(), mouse_wheel_act(ev->angleDelta()));
}

void xKeyEditor::mouseDoubleClickEvent(QMouseEvent* ev) {
	if (ev->button() == Qt::LeftButton) {
		takeMouse(ev->modifiers(), XMG_DBLCLICK);
	} else {
		QDialog::mouseDoubleClickEvent(ev);
	}
}

void xKeyEditor::edit(int f, int s, const QString& name, const QKeySequence& seq) {
	foo = f;
	slot = s;
	kseq = seq;
	mouseOnly = false;
	gesture = 0;
	setWindowTitle(QString("%0: %1").arg(name).arg(s ? "Alternate" : "Key"));
	lab.setText(kseq.isEmpty() ? "<no key>" : shortcutText(kseq));
	lab.setStyleSheet(QString());
	showHint(f < 0);		// Find a key takes the mouse too
	show();
	grabKeyboard();
}

void xKeyEditor::editMouse(int f, const QString& name, int g) {
	foo = f;
	slot = 2;
	kseq = QKeySequence();
	mouseOnly = true;
	gesture = g;
	setWindowTitle(QString("%0: Mouse").arg(name));
	lab.setText(g ? mouse_gesture_text(g) : QString("<none>"));
	lab.setStyleSheet(g ? QString("font-weight: bold") : QString());
	showHint(true);
	show();
	grabKeyboard();
}

void xKeyEditor::clear() {
	kseq = QKeySequence();
	gesture = 0;
	lab.setText(mouseOnly ? "<none>" : "<no key>");
	lab.setStyleSheet(QString());
}

void xKeyEditor::okay() {
	reject();
	if (mouseOnly || gesture) {
		emit s_mouse(foo, gesture);
	} else {
		emit s_done(foo, slot, kseq);
	}
}

void xKeyEditor::reject() {
	releaseKeyboard();
	hide();
}
