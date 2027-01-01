#include "opt_fileassoc.h"
#include "../xgui.h"
#include "../../xcore/xcore.h"

#include <QDir>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

enum {
	FAC_FORMAT = 0,
	FAC_EXT,
	FAC_NOW
};

static const char* const fa_groups[FAG_COUNT] = {"Snapshots", "Tapes", "Disks", "Recordings and cheats", "Shared with other programs"};

// ticked: it opens here, or would if the user said so to Windows
static bool fa_ticked(const xFaState& st) {
	return (st.kind == FAS_OURS) || (st.put && ((st.kind == FAS_ASKS) || st.chosen));
}

static QString fa_now(const xFaState& st) {
	QString res = st.prog;
	switch (st.kind) {
		case FAS_NONE: return "Nothing";
		case FAS_ASKS: return "Windows will ask";
		case FAS_OURS: return "Xpeccy+";
		case FAS_COPY: res = QString("Xpeccy+ in %0").arg(st.prog); break;
	}
	return st.chosen ? res + " (your choice in Windows)" : res;
}

xFileAssocWin::xFileAssocWin(QWidget* par) : QDialog(par) {
	setWindowTitle("Open with Xpeccy+");
	setAttribute(Qt::WA_DeleteOnClose);
	QVBoxLayout* lay = new QVBoxLayout(this);
	QLabel* hint = new QLabel("Files that open in Xpeccy+ when you double-click them");
	QFont fnt = hint->font();
	fnt.setItalic(true);
	hint->setFont(fnt);
	lay->addWidget(hint);
	tree = new QTreeWidget;
	tree->setHeaderLabels({"Format", "Extension", "Opens with now"});
	tree->setSelectionMode(QAbstractItemView::NoSelection);
	tree->setRootIsDecorated(false);
	tree->setItemsExpandable(false);
	tree->setExpandsOnDoubleClick(false);
	tree->header()->setSectionsMovable(false);
	QTreeWidgetItem* groups[FAG_COUNT];
	for (int i = 0; i < FAG_COUNT; i++) {
		groups[i] = new QTreeWidgetItem(tree, {fa_groups[i]});
		QFont bold = groups[i]->font(0);
		bold.setBold(true);
		groups[i]->setFont(0, bold);
		groups[i]->setFlags(Qt::ItemIsEnabled);
		groups[i]->setFirstColumnSpanned(true);
	}
	for (const xFaType& type : fa_types()) {
		QTreeWidgetItem* item = new QTreeWidgetItem(groups[type.group], {type.name, QString(".") + type.ext});
		item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
		item->setCheckState(FAC_FORMAT, Qt::Unchecked);
		rows.append({type, xFaState(), false, item});
	}
	tree->expandAll();
	for (int i : {FAC_FORMAT, FAC_EXT}) tree->header()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
	lay->addWidget(tree, 1);
	note = new QLabel;
	note->setWordWrap(true);
	lay->addWidget(note);

	QHBoxLayout* line = new QHBoxLayout;
	QPushButton* all = new QPushButton("Select all");
	all->setToolTip("Tick every format except the shared ones");
	QPushButton* none = new QPushButton("Clear all");
	none->setToolTip("Clear every tick");
	btnSystem = new QPushButton("Windows settings...");
	btnSystem->setToolTip("Choose Xpeccy+ for the formats you gave\nto another program in Windows");
	btnSystem->hide();
	all->setObjectName("openAll");		// for the manual's picture
	line->addWidget(all);
	line->addWidget(none);
	line->addStretch(1);
	line->addWidget(btnSystem);
	lay->addLayout(line);
	auto tick = [this](bool on) {
		for (const Row& row : rows)
			if (!row.state.fixed && (!on || (row.type.group != FAG_SHARED)))
				row.item->setCheckState(FAC_FORMAT, on ? Qt::Checked : Qt::Unchecked);
	};
	connect(all, &QPushButton::released, this, [tick]() {tick(true);});
	connect(none, &QPushButton::released, this, [tick]() {tick(false);});
	connect(btnSystem, &QPushButton::released, this, []() {fa_settings();});

	// in the order Options has them
	QHBoxLayout* btns = new QHBoxLayout;
	QPushButton* ok = new QPushButton(QIcon(":/images/ok-apply.png"), "OK");
	QPushButton* now = new QPushButton("Apply");
	QPushButton* cancel = new QPushButton(QIcon(":/images/cancel.png"), "Cancel");
	now->setObjectName("openApply");
	ok->setDefault(true);
	connect(ok, &QPushButton::released, this, [this]() {if (apply()) accept();});
	connect(now, &QPushButton::released, this, [this]() {apply();});
	connect(cancel, &QPushButton::released, this, &QDialog::reject);
	btns->addStretch(1);
	for (QPushButton* btn : {ok, now, cancel}) btns->addWidget(btn);
	lay->addLayout(btns);
	ok->setFocus();
	resize(500, 660);
}

void xFileAssocWin::open() {
	read(true);
	QDialog::open();
}

// the user may be back from the system's own settings
void xFileAssocWin::changeEvent(QEvent* ev) {
	if ((ev->type() == QEvent::ActivationChange) && isActiveWindow() && isVisible()) read(false);
	QDialog::changeEvent(ev);
}

void xFileAssocWin::read(bool ticks) {
	bool asks = false, other = false;
	const QList<xFaState> states = fa_states(fa_types());
	for (int i = 0; i < rows.size(); i++) {
		Row& row = rows[i];
		row.state = states[i];
		const bool on = fa_ticked(row.state);
		// a tick the user has moved meanwhile stays as they left it
		if (ticks || ((row.item->checkState(FAC_FORMAT) == Qt::Checked) == row.was))
			row.item->setCheckState(FAC_FORMAT, on ? Qt::Checked : Qt::Unchecked);
		row.was = on;
		const QString now = fa_now(row.state);
		row.item->setText(FAC_NOW, now);
		row.item->setToolTip(FAC_NOW, plainTip(now));
		row.item->setFlags(row.state.fixed ? Qt::ItemIsUserCheckable : (Qt::ItemIsEnabled | Qt::ItemIsUserCheckable));
		row.item->setToolTip(FAC_FORMAT, row.state.fixed ? "Xpeccy+ was set for it in Windows,\nso it can only be changed there" : "");
		asks |= row.state.put && (row.state.kind == FAS_ASKS);
		other |= row.state.put && row.state.chosen && (row.state.kind != FAS_OURS);
	}
	QStringList text;
	if (asks) text << "Windows will ask about some formats when you open one. Choose Xpeccy+ and Always.";
	if (other) text << "You gave some formats to another program in Windows. Only you can change that, in Windows settings.";
	note->setText(text.join("\n"));
	note->setVisible(!text.isEmpty());
	btnSystem->setVisible(other);
}

bool xFileAssocWin::apply() {
	QList<xFaType> on, off;
	for (const Row& row : rows) {
		const bool ticked = (row.item->checkState(FAC_FORMAT) == Qt::Checked);
		if (ticked && !row.was) on.append(row.type);
		if (!ticked && (row.state.put || row.was)) off.append(row.type);
	}
	const QString err = fa_apply(on, off);
	read(true);
	if (err.isEmpty()) return true;
	plainBox(QMessageBox::Warning, this, windowTitle(), err, QMessageBox::Ok, QMessageBox::Ok);
	return false;
}

void fa_ask_gone(QWidget* parent) {
	const QString gone = fa_gone(conf.assocKept);
	if (gone.isEmpty()) return;
	const QString text = QString("Your files still open with the Xpeccy+ that was here:\n%0\n\nIt is not there any more. Open them with this copy?")
		.arg(QDir::toNativeSeparators(gone));
	if (plainBox(QMessageBox::Question, parent, "Open with Xpeccy+", text, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes) {
		conf.assocKept.append(gone);		// not asked about that one again
		saveConfig();
		return;
	}
	const QString err = fa_repair(gone);
	if (!err.isEmpty()) plainBox(QMessageBox::Warning, parent, "Open with Xpeccy+", err, QMessageBox::Ok, QMessageBox::Ok);
}
