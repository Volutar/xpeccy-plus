#include <QAbstractTableModel>
#include <QApplication>
#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QKeyEvent>
#include <QLocale>
#include <QSignalBlocker>
#include <QScrollBar>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>
#include <algorithm>

#include "libpic.h"
#include "libwin.h"
#include "xgui.h"
#include "../xcore/fileput.h"
#include "../xcore/library.h"
#include "../xcore/log.h"
#include "../xcore/npsync.h"
#include "../xcore/xcore.h"

enum {LC_TITLE = 0, LC_YEAR, LC_PUBLISHER, LC_TYPE, LC_MACHINE, LC_SCORE, LC_COUNT};
enum {LF_NAME = 0, LF_RELEASE, LF_NOTE, LF_SIZE, LF_COUNT};

#define LIB_FILE_MAX	(64LL << 20)	// the largest in the list is a 38 MB recording

#define LIB_PIC_MAX	(1 << 20)	// a picture of the list is no larger
#define LIB_TIP_WIDTH	270
#define LIB_PIC_WAIT	5000		// ms a slow picture may keep the next program's waiting

// the newest list, made weekly by .github/workflows/library.yml; 1 is its format
// (FORMAT in tools/zxdb_index.py)
#define LIB_NEWS_URL	"https://github.com/dotkoval/xpeccy-plus/releases/download/library/zxdb-1"
#define LIB_LIST_MAX	(16 << 20)	// it is 1.5 MB
#define LIB_WEEK	(7 * 86400)
#define LIB_DAY		86400

#define ART_WAIT	5000		// ms a slow answer about files may keep the next program's waiting

// a tip of plain text, broken into lines
static QString lib_tip(const QString& text) {
	const QFontMetrics fm(QToolTip::font());
	QStringList out;
	for (const QString& para : text.split('\n')) {
		QString line;
		for (const QString& word : para.split(' ')) {
			if (!line.isEmpty() && (fm.horizontalAdvance(line + ' ' + word) > LIB_TIP_WIDTH)) {
				out << line;
				line.clear();
			}
			line += line.isEmpty() ? word : ' ' + word;
		}
		out << line;
	}
	return plainTip(out.join('\n'));
}

// ------------------------------------------------------------------ the programs found

class xLibModel : public QAbstractTableModel {
	public:
		xLibModel(const zxdbList* l, QObject* p) : QAbstractTableModel(p), list(l) {}
		void set(const zxdbList* l, const std::vector<int>& found, bool groups = false) {
			beginResetModel();
			list = l;
			art = groups;
			rows = found;
			endResetModel();
		}
		int entry(int row) const {return ((row >= 0) && (row < (int)rows.size())) ? rows[row] : -1;}
		int rowCount(const QModelIndex& par = QModelIndex()) const override {return par.isValid() ? 0 : (int)rows.size();}
		int columnCount(const QModelIndex& par = QModelIndex()) const override {return par.isValid() ? 0 : LC_COUNT;}
		QVariant headerData(int col, Qt::Orientation dir, int role) const override {
			static const char* names[LC_COUNT] = {"Title", "Year", "Publisher", "Type", "Machine", "Score"};
			if ((dir != Qt::Horizontal) || (col < 0) || (col >= LC_COUNT)) return QVariant();
			if (role == Qt::DisplayRole) return QString((art && (col == LC_PUBLISHER)) ? "Group or publisher" : names[col]);
			if (role == Qt::TextAlignmentRole) return align(col);
			if ((role == Qt::ToolTipRole) && (col == LC_SCORE)) return QString("How World of Spectrum users rated it");
			return QVariant();
		}
		QVariant data(const QModelIndex& idx, int role) const override {
			const int num = entry(idx.row());
			if (num < 0) return QVariant();
			if (role == Qt::TextAlignmentRole) return align(idx.column());
			if (role != Qt::DisplayRole) return QVariant();
			return cell(num, idx.column());
		}
		// a column's order in place of the best match first
		void sort(int col, Qt::SortOrder order) override {
			if ((col < 0) || (col >= LC_COUNT)) return;
			const std::vector<int> was = rows;
			emit layoutAboutToBeChanged();
			const bool down = (order == Qt::DescendingOrder);
			if ((col == LC_YEAR) || (col == LC_SCORE)) {
				auto num = [this, col](int idx) {return (col == LC_YEAR) ? list->at(idx).year : list->at(idx).score;};
				std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) {
					const int na = num(a), nb = num(b);
					if (!na || !nb) return na && !nb;	// not known: at the foot either way
					return down ? (na > nb) : (na < nb);
				});
			} else {
				std::vector<QString> keys(list->size());
				for (int idx : rows) keys[idx] = cell(idx, col).toString().toLower();
				std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) {
					return down ? (keys[b] < keys[a]) : (keys[a] < keys[b]);
				});
			}
			// the selection goes with its program
			std::vector<int> place(list->size());
			for (size_t i = 0; i < rows.size(); i++) place[rows[i]] = (int)i;
			foreach(const QModelIndex& idx, persistentIndexList())
				changePersistentIndex(idx, index(place[was[idx.row()]], idx.column()));
			emit layoutChanged();
		}
	private:
		const zxdbList* list;
		bool art = false;	// ZXArt's
		std::vector<int> rows;
		static QVariant align(int col) {
			return int(((col == LC_YEAR) || (col == LC_SCORE)) ? (Qt::AlignRight | Qt::AlignVCenter) : (Qt::AlignLeft | Qt::AlignVCenter));
		}
		QVariant cell(int num, int col) const {
			const zxdbEntry& ent = list->at(num);
			switch (col) {
				case LC_TITLE: return lib_str(ent.title);
				case LC_YEAR: return ent.year ? QString::number(ent.year) : QString();
				case LC_PUBLISHER: return lib_str(ent.publisher);
				case LC_TYPE: return lib_str(list->genreName(ent.genre));
				case LC_MACHINE: return lib_str(list->machineName(ent.machine));
				case LC_SCORE: return ent.score ? QString::number(ent.score / 100.0, 'f', 1) : QString();
			}
			return QVariant();
		}
};

// ------------------------------------------------------------------ the window

xLibWin::xLibWin(QWidget* p) : QDialog(p), feed(library_zxart().toStdString()) {
	setWindowTitle("Online Library");
	setObjectName("libraryWin");
	setWindowIcon(QIcon(":/images/search.png"));
	loading = asking = asked = fresh = feedAsked = why = false;
	artAsked = artOpen = artShown = 0;
	src = conf.dbg.libsrc;

	boxSource = new QComboBox;
	boxSource->setObjectName("libSource");
	boxSource->addItem("ZXDB");		// LIB_* order
	boxSource->addItem("ZXArt");
	boxSource->setCurrentIndex(src);
	boxSource->setToolTip("Where the programs are from");
	find = new QLineEdit;
	find->setObjectName("libFind");
	find->setClearButtonEnabled(true);
	find->installEventFilter(this);
	boxGroup = new QComboBox;
	boxGroup->setObjectName("libGroup");
	boxGroup->addItem("All types", 0);
	boxGroup->addItem("Games", 'g');
	boxGroup->addItem("Demos", 'd');
	boxGroup->addItem("Programs", 'p');
	boxGroup->addItem("Magazines", 'm');
	boxGroup->addItem("Compilations", 'c');
	boxMachine = new QComboBox;
	boxMachine->setObjectName("libMachine");
	boxMachine->addItem("All machines", ZXM_ANY);
	boxMachine->addItem("16K and 48K", ZXM_48);
	boxMachine->addItem("128K, +2 and +3", ZXM_128);
	boxMachine->addItem("Pentagon, Scorpion, ATM", ZXM_PENTAGON);
	boxMachine->addItem("ZX Evolution", ZXM_EVO);
	boxMachine->addItem("ZX Spectrum Next", ZXM_NEXT);
	boxMachine->addItem("Timex", ZXM_TIMEX);
	QHBoxLayout* top = new QHBoxLayout;
	top->addWidget(boxSource);
	top->addWidget(find, 1);
	top->addWidget(boxGroup);
	top->addWidget(boxMachine);

	view = new QTreeView;
	view->setObjectName("libList");
	model = new xLibModel(&list(), this);
	view->setModel(model);
	view->setRootIsDecorated(false);
	view->setUniformRowHeights(true);
	view->setAllColumnsShowFocus(true);
	view->setEditTriggers(QAbstractItemView::NoEditTriggers);
	view->setMinimumSize(420, 140);
	QHeaderView* head = view->header();
	head->setStretchLastSection(false);
	head->setSectionResizeMode(QHeaderView::Interactive);
	head->setSectionResizeMode(LC_TITLE, QHeaderView::Stretch);

	panGet = new QWidget;
	panGet->setMinimumSize(view->minimumSize());
	labGet = new QLabel;
	labGet->setObjectName("libGetText");
	labGet->setTextFormat(Qt::PlainText);
	labGet->setAlignment(Qt::AlignCenter);
	labGet->setWordWrap(true);
	btnGet = new QPushButton;
	btnGet->setObjectName("libGet");
	btnGet->setAutoDefault(false);
	btnGet->setStyleSheet("QPushButton {min-width: 160px; min-height: 28px;}");	// larger than the others; a style's own sheet has a size too
	QVBoxLayout* get = new QVBoxLayout(panGet);
	get->addStretch();
	get->addWidget(labGet);
	get->addSpacing(16);
	get->addWidget(btnGet, 0, Qt::AlignHCenter);
	get->addStretch();

	labEntry = new QLabel;
	labEntry->setObjectName("libEntry");
	labEntry->setTextFormat(Qt::PlainText);
	labEntry->setWordWrap(true);
	labEntry->setTextInteractionFlags(Qt::TextSelectableByMouse);
	labEntry->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	labEntry->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);	// it takes what the list leaves
	labScr = new QLabel;
	labScr->setObjectName("libScreen");
	labScr->setAlignment(Qt::AlignCenter);
	labScr->setFrameShape(QFrame::StyledPanel);
	labScr->setFixedSize(256 + 2 * labScr->frameWidth(), 192 + 2 * labScr->frameWidth());
	labScr->installEventFilter(this);
	labEntry->setMinimumWidth(labScr->width());		// with the screen hidden too

	tree = new QTreeWidget;
	tree->setObjectName("libFiles");
	tree->setColumnCount(LF_COUNT);
	tree->setHeaderLabels(QStringList() << "File" << "Release" << "Note" << "Size");
	tree->headerItem()->setTextAlignment(LF_SIZE, Qt::AlignRight | Qt::AlignVCenter);
	tree->setRootIsDecorated(false);
	tree->setUniformRowHeights(true);
	tree->setAllColumnsShowFocus(true);
	tree->header()->setStretchLastSection(false);
	tree->header()->setSectionResizeMode(LF_NAME, QHeaderView::Stretch);
	tree->setFixedHeight(tree->header()->sizeHint().height() + 6 * (tree->fontMetrics().height() + 4));

	labLine = new QLabel;
	labLine->setObjectName("libLine");
	labLine->setTextFormat(Qt::PlainText);
	labLine->setWordWrap(true);
	labLine->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);	// a long name does not widen the window
	bar = new QProgressBar;
	bar->setTextVisible(false);
	bar->setFixedWidth(120);
	bar->hide();
	btnPage = new QPushButton("Web Page");
	btnPage->setObjectName("libPage");
	btnPage->setToolTip("Open the program's page in the browser");
	btnMap = new QPushButton(QIcon(":/images/grp-picture.png"), "Map");
	btnMap->setObjectName("libMap");
	btnMap->setToolTip("Open the game's map on maps.speccy.cz");
	btnOpen = new QPushButton(QIcon(":/images/fileopen.png"), "Open");
	btnOpen->setObjectName("libOpen");
	QPushButton* btnClose = new QPushButton(QIcon(":/images/cancel.png"), "Close");
	foreach(QPushButton* btn, QList<QPushButton*>() << btnPage << btnMap << btnOpen << btnClose)
		btn->setAutoDefault(false);
	QHBoxLayout* bottom = new QHBoxLayout;
	bottom->addWidget(labLine, 1);
	bottom->addWidget(bar);
	bottom->addWidget(btnPage);
	bottom->addWidget(btnMap);
	bottom->addWidget(btnOpen);
	bottom->addWidget(btnClose);

	labFrom = new QLabel;
	labFrom->setObjectName("libFrom");
	labFrom->setMinimumWidth(1);		// a long error does not widen the window
	chkScr = new QCheckBox("Show loading screens");
	chkScr->setObjectName("libScreens");
	chkScr->setToolTip("Download the screen of the selected program");
	chkScr->setChecked(conf.dbg.libscr);
	QHBoxLayout* last = new QHBoxLayout;
	last->addWidget(labFrom, 1);
	last->addWidget(chkScr);

	feedBar = new QProgressBar;
	feedBar->setObjectName("libFeed");
	feedBar->setTextVisible(false);
	feedBar->setFixedHeight(4);
	QSizePolicy keep = feedBar->sizePolicy();
	keep.setRetainSizeWhenHidden(true);	// the window does not jump as it comes
	feedBar->setSizePolicy(keep);
	feedBar->hide();

	QVBoxLayout* about = new QVBoxLayout;
	about->addWidget(labScr);
	about->addWidget(labEntry, 1);
	QHBoxLayout* mid = new QHBoxLayout;
	mid->addWidget(view, 1);
	mid->addWidget(panGet, 1);
	mid->addLayout(about);

	QVBoxLayout* lay = new QVBoxLayout(this);
	lay->addLayout(top);
	lay->addLayout(mid, 1);
	lay->addWidget(tree);
	lay->addLayout(bottom);
	lay->addLayout(last);
	lay->addWidget(feedBar);

	connect(boxSource, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &xLibWin::setSource);
	connect(btnGet, &QPushButton::clicked, this, [this]() {
		if (feed.state().on) feed.stop();
		else feedStart(zxartFeed::MORE, true);
	});
	connect(find, &QLineEdit::textChanged, this, &xLibWin::search);
	connect(find, &QLineEdit::returnPressed, this, &xLibWin::openProgram);
	for (QComboBox* box : {boxGroup, boxMachine})
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &xLibWin::search);
	connect(view->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &xLibWin::entryPicked);
	// not activated: some desktops send it on a single click, and macOS not on Enter
	view->installEventFilter(this);
	tree->installEventFilter(this);
	connect(view, &QTreeView::doubleClicked, this, &xLibWin::openProgram);
	connect(tree, &QTreeWidget::itemDoubleClicked, this, &xLibWin::openPicked);
	connect(btnPage, &QPushButton::clicked, this, [this]() {
		const int id = pickedId();
		if (id) QDesktopServices::openUrl(QUrl(lib_str(art() ? zxart_page(id) : zxdb_page(id))));
	});
	connect(btnMap, &QPushButton::clicked, this, [this]() {
		const int num = model->entry(view->currentIndex().row());
		const std::string map = (num >= 0) ? list().map(num) : std::string();
		if (!map.empty()) QDesktopServices::openUrl(QUrl(lib_str(zxdb_map(map))));
	});
	connect(tree, &QTreeWidget::currentItemChanged, this, &xLibWin::pickScreen);
	scrWait.setSingleShot(true);
	scrWait.setInterval(500);
	connect(&scrWait, &QTimer::timeout, this, &xLibWin::fetchScreen);
	artWait.setSingleShot(true);
	artWait.setInterval(500);
	connect(&artWait, &QTimer::timeout, this, &xLibWin::artFetch);
	feedTick.setInterval(200);
	connect(&feedTick, &QTimer::timeout, this, &xLibWin::feedLook);
	connect(chkScr, &QCheckBox::toggled, this, [this](bool on) {
		conf.dbg.libscr = on ? 1 : 0;
		scrBad.clear();
		showScreen();
	});
	connect(btnOpen, &QPushButton::clicked, this, [this]() {
		if (loading) dl.cancel();
		else openPicked();
	});
	connect(btnClose, &QPushButton::clicked, this, &QDialog::close);
	connect(labFrom, &QLabel::linkActivated, this, [this](const QString& link) {
		if (link == "update") askNews(true);
		else if (link == "more") feedStart(zxartFeed::MORE, true);
		else if (link == "again") feedStart(zxartFeed::AGAIN, true);
		else if (link == "stop") feed.stop();
		else QDesktopServices::openUrl(QUrl(link));
	});
	showSource();
}

void xLibWin::say(const QString& text) {
	why = false;
	QString line = text;
	labLine->setText(line.replace(QDir::separator(), QString(QDir::separator()) + QChar(0x200b)));	// a path may wrap there
}

// The widths, on the first show: only then do the headers keep them
void xLibWin::columns() {
	const QFontMetrics fm = view->fontMetrics();
	auto width = [&fm](const char* text, int gap = 14) {return fm.horizontalAdvance(text) + gap;};
	QHeaderView* head = view->header();
	head->resizeSection(LC_YEAR, width("Year", 28));
	head->resizeSection(LC_PUBLISHER, width("Electric Dreams Ltd"));
	head->resizeSection(LC_TYPE, width("Puzzle: Problem-Solving"));
	head->resizeSection(LC_MACHINE, width("ZX Spectrum Next"));
	head->resizeSection(LC_SCORE, width("Score", 28));
	head = tree->header();
	head->resizeSection(LF_RELEASE, width("Firebird Software Ltd, 1987"));
	head->resizeSection(LF_NOTE, width("Cracked to bypass the lock"));
	head->resizeSection(LF_SIZE, width("0000 KB"));
}

// the list again; the program selected and the order stay
void xLibWin::read() {
	fresh = false;
	zxdbList got;
	QString err;
	library_read(&got, &err);
	replace(std::move(got));
	if (list().empty()) say(err);
}

void xLibWin::replace(zxdbList&& got) {
	const int id = pickedId();
	const int num = tree->indexOfTopLevelItem(tree->currentItem());
	const std::string file = ((num >= 0) && (num < files.size())) ? files[num].path : std::string();
	const int top = view->verticalScrollBar()->value();
	const bool seen = view->viewport()->rect().intersects(view->visualRect(view->currentIndex()));
	const int column = list().empty() ? -1 : view->header()->sortIndicatorSection();	// before the first search it is Qt's own
	const Qt::SortOrder order = view->header()->sortIndicatorOrder();
	model->set(&list(), std::vector<int>(), art());		// its rows are the old list's
	list() = std::move(got);
	showDate();
	showGet();
	const bool ok = !list().empty();
	foreach(QWidget* wid, QList<QWidget*>() << find << boxGroup << boxMachine << view << tree)
		wid->setEnabled(ok);
	if (!ok) {
		entryPicked();
		return;
	}
	search();
	if ((column >= 0) && (column < LC_COUNT)) view->sortByColumn(column, order);
	for (int row = 0; id && (row < model->rowCount()); row++) {
		if (list().at(model->entry(row)).id != id) continue;
		view->setCurrentIndex(model->index(row, 0));
		if (art()) view->verticalScrollBar()->setValue(top);
		if (seen || !art()) view->scrollTo(view->currentIndex());	// not from under the user's eyes
		for (int i = 0; i < files.size(); i++)
			if (files[i].path == file) tree->setCurrentItem(tree->topLevelItem(i));
		return;
	}
	if (art() && !id) view->verticalScrollBar()->setValue(top);
}

// ------------------------------------------------------------------ the source

void xLibWin::setSource(int num) {
	if ((num < 0) || (num >= LIB_SOURCES) || (num == src)) return;
	if (loading) dl.cancel();
	scrOpen.clear();
	artOpen = 0;
	scrWait.stop();
	artWait.stop();
	const QString text = find->text();
	{
		const QSignalBlocker quiet(find);	// the old rows are not the new list's
		model->set(&lists[num], std::vector<int>(), num == LIB_ZXART);
		src = conf.dbg.libsrc = num;
		find->setText(text);
	}
	{
		const QSignalBlocker quiet(boxSource);
		boxSource->setCurrentIndex(num);
	}
	showSource();
	if (isVisible()) enter();
}

// what differs between the two
void xLibWin::showSource() {
	find->setPlaceholderText(art() ? "Title, group, publisher or year" : "Title, author, publisher or year");
	boxMachine->setVisible(!art());
	btnMap->setVisible(!art());
	btnPage->setIcon(QIcon(art() ? ":/images/zxart.png" : ":/images/spectrum-computing.png"));
	view->setColumnHidden(LC_MACHINE, art());
	view->setColumnHidden(LC_SCORE, art());
	showDate();
	showGet();
}

// the source's list on the screen, read if it was not yet
void xLibWin::enter() {
	if (art() && list().empty()) {
		zxdbList got;
		QFile file(library_zxart());
		std::string bad;
		if (file.open(QFile::ReadOnly)) {
			const QByteArray data = file.readAll();
			if (!got.load(data.constData(), (size_t)data.size(), &bad)) xlog(XLG_NET, XLL_WARN, "zxart: %s: %s", file.fileName().toUtf8().constData(), bad.c_str());
		}
		replace(std::move(got));
		if (list().empty()) say(QString());
	} else if (!art() && (list().empty() || fresh)) {
		read();
	} else if (!model->rowCount()) {
		foreach(QWidget* wid, QList<QWidget*>() << find << boxGroup << boxMachine << view << tree)
			wid->setEnabled(true);
		search();
	} else {
		showScreen();
		artLook();
	}
	askNews(false);
}

// in place of ZXArt's list, until the first of it is here
void xLibWin::showGet() {
	const bool none = art() && list().empty();
	(none ? (QWidget*)view : panGet)->hide();	// first: the two side by side would widen the window
	(none ? panGet : (QWidget*)view)->show();
	if (!none) return;
	const bool on = feed.state().on;
	labGet->setText(on ? "Downloading the list. The first programs will be here in a few seconds."
		: "The list of ZXArt's programs is not on this computer yet.\n"
		"Xpeccy+ downloads it from zxart.ee once: 2.3 MB, about 4 minutes.\n"
		"Demos come first, and you can use the window meanwhile.");
	btnGet->setText(on ? "Cancel" : "Download list");
	btnGet->setIcon(QIcon(on ? ":/images/cancel.png" : ":/images/arrow-down.png"));
}

void xLibWin::feedStart(int what, bool click) {
	if (feed.state().on) return;
	artLate.clear();
	feedAsked = click;
	conf.dbg.artnext = QDateTime::currentSecsSinceEpoch() + LIB_DAY;
	feed.start(what);
	feedTick.start();
	showDate();
	showGet();
}

void xLibWin::feedLook() {
	const zxartFeed::xState st = feed.state();	// before take(): the last list is there once it is off
	const bool free = idle() || !art();		// the list may be changed now
	if (free) {
		std::unique_ptr<zxdbList> got = feed.take();
		if (got && art()) replace(std::move(*got));
		else if (got) lists[LIB_ZXART] = std::move(*got);
	}
	if (free && !st.on) {
		feedTick.stop();
		artLate = lib_str(st.error);
		if (art() && feedAsked) {
			if (!st.error.empty()) say(artLate);
			else if (st.stopped) say("Canceled");
			else if (!list().empty() && !zxart_is_part(list()))
				say(QString("The list is up to date: %0 programs").arg(QLocale(QLocale::English).toString(list().size())));
		}
	}
	if (art()) {
		showDate();
		showGet();
	}
}

// where all this is from, and of what day
void xLibWin::showDate() {
	const QDate date = QDate::fromString(lib_str(list().date()), Qt::ISODate);
	if (art()) {
		const zxartFeed::xState st = feed.state();
		const QLocale loc(QLocale::English);
		const QString bad = artLate.isEmpty() ? QString() : ": " + artLate.toHtmlEscaped();
		QString text = "Data and files: <a href=\"https://zxart.ee\">ZXArt</a>";
		if (st.on && st.news) {
			text += " (checking...)";
		} else if (st.on) {
			text += st.demos ? ", downloading the demos" : ", downloading the list";
			if (st.total) text += QString(": %0 of %1").arg(loc.toString(st.done), loc.toString(st.total));
			text += " (<a href=\"stop\">Cancel</a>)";
		} else if (list().empty()) {
			text += bad;
		} else if (zxart_is_part(list())) {
			text += QString(", %0 programs so far (<a href=\"more\">Continue</a>%1)").arg(loc.toString(list().size()), bad);
		} else {
			if (date.isValid()) text += " of " + loc.toString(date, "MMM d, yyyy");
			text += " (<a href=\"update\">Update</a>, <a href=\"again\">Download again</a>" + bad + ")";
		}
		if (labFrom->text() != text) labFrom->setText(text);	// a link under the mouse stays one
		// from the start for the demos, and again for all
		feedBar->setRange(0, st.total);			// 0: not known yet
		feedBar->setValue(st.total ? st.done : -1);
		feedBar->setVisible(st.on && !st.news);
		return;
	}
	feedBar->hide();
	QString text = "Data: <a href=\"https://github.com/zxdb/ZXDB\">ZXDB</a>";
	if (date.isValid()) text += " of " + QLocale(QLocale::English).toString(date, "MMM d, yyyy");
	if (asking) text += " (checking...)";
	else text += " (<a href=\"update\">Update</a>" + (late.isEmpty() ? QString() : ": " + late.toHtmlEscaped()) + ")";
	labFrom->setText(text + ", files: <a href=\"https://spectrumcomputing.co.uk\">Spectrum Computing</a>");
}

// ------------------------------------------------------------------ a newer list

// by a click, or as the window opens: then once a week, and never with the program's own
// check for updates off
void xLibWin::askNews(bool click) {
	if (art()) {
		const qint64 now = QDateTime::currentSecsSinceEpoch();
		if (!click) {
			if (list().empty() || zxart_is_part(list())) return;
			if (conf.upd.off || (upd_period() == UPC_NEVER) || !dl_available()) return;
			if ((now < conf.dbg.artnext) && (conf.dbg.artnext <= now + LIB_DAY)) return;
		}
		feedStart(zxartFeed::NEWS, click);
		return;
	}
	if (asking) {
		asked |= click;
		return;
	}
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	if (click) {
		if (fresh && idle()) read();
	} else {
		if (conf.upd.off || (upd_period() == UPC_NEVER) || !dl_available()) return;
		if ((now < conf.dbg.libnext) && (conf.dbg.libnext <= now + LIB_WEEK)) return;	// further: the clock was set back
	}
	conf.dbg.libnext = now + LIB_DAY;	// a week once this one is done
	late.clear();
	asking = true;
	asked = click;
	showDate();
	dlNews.toMemory(LIB_NEWS_URL ".news", 30, 1024);
	dl_follow(this, &dlNews, NULL, NULL, [this](const dlStatus& st) {gotNews(st);});
}

void xLibWin::gotNews(const dlStatus& st) {
	std::string date, sha;
	if (st.state != DL_DONE) {
		endNews(st.error, true);
	} else if (!zxdb_news(dlNews.data().toStdString(), &date, &sha)) {
		endNews("The server sent something other than the list's date", true);
	} else if ((date < lists[LIB_ZXDB].date()) || ((date == lists[LIB_ZXDB].date()) && (sha == library_sum(lists[LIB_ZXDB])))) {
		endNews("The list is up to date", false);
	} else if (library_ahead(date)) {
		endNews("The new list has a date in the future", true);
	} else {
		dlNews.toMemory(LIB_NEWS_URL ".txt.gz", 300, LIB_LIST_MAX);
		dl_follow(this, &dlNews, NULL, NULL, [this, date, sha](const dlStatus& got) {gotList(got, date, sha);});
	}
}

void xLibWin::gotList(const dlStatus& st, const std::string& date, const std::string& sha) {
	if (st.state != DL_DONE) {
		endNews(st.error, true);
		return;
	}
	const QByteArray data = dlNews.data();
	std::string err;
	zxdbList got;
	if (!got.load(data.constData(), (size_t)data.size(), &err)) {
		endNews("The new list cannot be read: " + lib_str(err), true);
		return;
	}
	if ((got.date() != date) || (library_sum(got) != sha)) {
		endNews("The new list does not match its checksum", true);
		return;
	}
	const QString path = library_newer();
	if (!file_put(path, data)) {
		endNews("Cannot write " + QDir::toNativeSeparators(path), true);
		return;
	}
	// not under the user's hands: unless asked for, it waits for the next show
	fresh = true;
	const bool now = asked && idle() && !art();
	if (now) read();
	const QString count = QLocale(QLocale::English).toString(got.size());
	endNews(now ? QString("The list is updated: %0 programs").arg(count)
		: asked ? QString("Reopen the window for the new list") : QString("A new list: %0 programs").arg(count), false);
}

void xLibWin::endNews(const QString& text, bool bad) {
	xlog(XLG_NET, bad ? XLL_WARN : XLL_INFO, "online library: %s", text.toUtf8().constData());
	if (!bad) conf.dbg.libnext = QDateTime::currentSecsSinceEpoch() + LIB_WEEK;
	asking = false;
	const bool here = idle() && !art();
	if (asked && !here) late = text;
	showDate();
	if (asked && here) say(text);
}

void xLibWin::search() {
	zxdbQuery query;
	query.text = find->text().toUtf8().constData();
	query.machine = boxMachine->currentData().toInt();
	query.group = (char)boxGroup->currentData().toInt();
	if (art()) query.machine = ZXM_ANY;
	const std::vector<int> found = list().find(query);
	// a new search is the best match first again
	view->setSortingEnabled(false);
	view->header()->setSortIndicator(-1, Qt::AscendingOrder);
	model->set(&list(), found, art());
	view->setSortingEnabled(true);
	if (found.empty()) {
		entryPicked();
		say(!art() ? "Nothing found. Programs whose owners do not allow downloads are not listed."
			: zxart_is_part(list()) ? "Nothing found in the part of the list that is here." : "Nothing found.");
		return;
	}
	// nothing looked for yet: nothing picked, so no screen is asked for either
	if (query.text.empty()) entryPicked();
	else view->setCurrentIndex(model->index(0, 0));
	view->scrollToTop();
	sayFound();
}

void xLibWin::sayFound() {
	say(QString("%0 found").arg(QLocale(QLocale::English).toString(model->rowCount())));
}

int xLibWin::pickedId() {
	const int num = model->entry(view->currentIndex().row());
	return (num >= 0) ? list().at(num).id : 0;
}

void xLibWin::entryPicked() {
	artWait.stop();
	if (artOpen) sayFound();		// another one picked: the first is not to be opened
	artOpen = artShown = 0;
	const QSignalBlocker quiet(tree);	// one pickScreen() for it all, at the end
	files.clear();
	scrFirst.clear();
	tree->clear();
	const int num = model->entry(view->currentIndex().row());
	btnPage->setEnabled(num >= 0);
	btnMap->setEnabled((num >= 0) && !list().map(num).empty());
	if (num < 0) {
		labEntry->clear();
		labEntry->setToolTip(QString());
	} else {
		const zxdbEntry& ent = list().at(num);
		QStringList about;
		if (!ent.authors.empty()) about << "By " + lib_str(ent.authors);
		if (!ent.aliases.empty()) about << "Also known as " + lib_str(ent.aliases).split('|').join(", ");
		labEntry->setText(about.join(".\n"));
		labEntry->setToolTip(lib_tip(labEntry->text()));
		for (const zxdbFile& file : art() ? artList(ent.id) : list().files(num)) {
			if (file.screen && scrFirst.isEmpty()) scrFirst = lib_str(file.path);
			if (file.screen && !lib_is_scr(lib_str(file.path))) continue;	// the machine cannot show it
			files.append(file);
			QTreeWidgetItem* item = new QTreeWidgetItem(tree);
			const QString name = lib_str(file.path);
			item->setText(LF_NAME, name.mid(name.lastIndexOf('/') + 1));
			item->setText(LF_RELEASE, lib_str(file.release));
			item->setText(LF_NOTE, lib_str(file.note));
			if (file.size > 0) item->setText(LF_SIZE, QString("%0 KB").arg((file.size + 1023) / 1024));
			item->setTextAlignment(LF_SIZE, Qt::AlignRight | Qt::AlignVCenter);
			foreach(int col, QList<int>() << LF_NAME << LF_RELEASE << LF_NOTE)
				item->setToolTip(col, lib_tip(item->text(col)));
			if (!file.denied.empty()) item->setForeground(LF_NAME, palette().brush(QPalette::Disabled, QPalette::Text));
		}
		if (art() && artKnown.count(ent.id)) artShown = ent.id;
		if (art() && !artShown) {
			if (files.isEmpty()) new QTreeWidgetItem(tree, QStringList("Asking ZXArt for the files..."));
			artWait.start();
		} else if (art() && files.isEmpty()) {
			new QTreeWidgetItem(tree, QStringList("ZXArt has no files of it"));
		}
		tree->setCurrentItem(tree->topLevelItem(0));
	}
	pickScreen();
}

// the screen of the file picked, or the program's first
void xLibWin::pickScreen() {
	if (!scrOpen.isEmpty()) {		// another one picked: the first is not to be opened
		scrOpen.clear();
		sayFound();
	}
	const int row = tree->indexOfTopLevelItem(tree->currentItem());
	const bool own = (row >= 0) && (row < files.size()) && files[row].screen;
	scrPath = own ? lib_str(files[row].path) : scrFirst;
	const bool no = (row >= 0) && (row < files.size()) && !files[row].denied.empty();
	if (no && !loading) {
		say(lib_str(files[row].denied));
		why = true;
	} else if (why) {
		sayFound();
	}
	showOpen();
	showScreen();
}

void xLibWin::showOpen() {
	if (loading) return;
	const int row = tree->indexOfTopLevelItem(tree->currentItem());
	const int id = art() ? pickedId() : 0;
	btnOpen->setEnabled(((row >= 0) && (row < files.size()) && files[row].denied.empty()) || (files.isEmpty() && id && !artKnown.count(id)));
}

// from the cache at once, else asked for if the pick stands
void xLibWin::showScreen() {
	scrWait.stop();
	labScr->setVisible(conf.dbg.libscr);
	labScr->clear();
	labScr->setToolTip(QString());
	if (!conf.dbg.libscr) return;
	const QString path = library_path(scrPath.toUtf8().constData());
	if (path.isEmpty()) {
		if (!files.isEmpty() || (art() && artKnown.count(pickedId()))) labScr->setText("No screen");
		return;
	}
	QFile file(path);
	QImage img;
	if (library_kept(path) && file.open(QFile::ReadOnly)) img = lib_picture(path, file.read(LIB_PIC_MAX));
	if (!img.isNull()) {
		if (img.size() != QSize(256, 192)) {
			const qreal dpr = devicePixelRatioF();
			img = img.scaled(QSize(256, 192) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
			img.setDevicePixelRatio(dpr);
		}
		labScr->setPixmap(QPixmap::fromImage(img));
		if (lib_is_scr(path)) labScr->setToolTip("Double-click to open it in the machine");
	} else if (scrBad.contains(scrPath)) {
		labScr->setText("Screen not available");
	} else {
		scrWait.start();
	}
}

void xLibWin::fetchScreen() {
	if (loading || !isVisible() || !conf.dbg.libscr) return;
	if (!scrAsked.isEmpty()) {		// one on: its end looks again
		if (scrAsked == scrPath) return;
		if (scrSince.elapsed() < LIB_PIC_WAIT) scrWait.start();
		else dlScr.cancel();
		return;
	}
	const QString want = scrPath;
	scrAsked = want;
	scrSince.start();
	dlScr.toMemory(library_url(want.toUtf8().constData()), lib_is_scr(want) ? 15 : 60, lib_is_scr(want) ? SCR_SIZE : LIB_PIC_MAX);
	dl_follow(this, &dlScr, NULL, NULL, [this, want](const dlStatus& st) {
		scrAsked.clear();
		const QByteArray scr = (st.state == DL_DONE) ? dlScr.data() : QByteArray();
		const QString path = library_path(want.toUtf8().constData());
		QString err;
		if ((st.state != DL_CANCEL) && (lib_picture(path, scr).isNull() || !library_put(path, scr, &err))) scrBad.insert(want);
		showScreen();
		const bool wanted = (scrOpen == want);
		scrOpen.clear();
		if (wanted) openScreen(want);
		artLook();
	});
}

void xLibWin::busy(bool on) {
	loading = on;
	bar->setVisible(on);
	bar->setRange(0, 0);
	btnOpen->setText(on ? "Cancel" : "Open");
	btnOpen->setIcon(QIcon(on ? ":/images/cancel.png" : ":/images/fileopen.png"));
	btnOpen->setEnabled(on);
	showOpen();
}

// ------------------------------------------------------------------ ZXArt's files

static std::string art_kept(int id) {
	return "/zxart/prod/" + std::to_string(id) + ".json";
}

// what is known of a program's files: asked for since the start, or kept as it was opened
std::vector<zxdbFile> xLibWin::artList(int id) {
	const auto known = artKnown.find(id);
	if (known != artKnown.end()) return known->second.files;
	std::vector<zxdbFile> res;
	std::string err;
	QFile file(library_path(art_kept(id)));
	if (file.open(QFile::ReadOnly)) zxart_files(file.read(ZXART_REL_MAX).toStdString(), &res, &err);
	return res;
}

void xLibWin::artFetch() {
	const int id = pickedId();
	if (!art() || !isVisible() || !id || artKnown.count(id)) return;
	if (artAsked) {		// one on: its end looks again
		if (artAsked == id) return;
		if (artSince.elapsed() < ART_WAIT) artWait.start();
		else dlArt.cancel();
		return;
	}
	artAsked = id;
	artSince.start();
	dlArt.toMemory(lib_str(zxart_releases_url(id)), 30, ZXART_REL_MAX);
	dl_follow(this, &dlArt, NULL, NULL, [this, id](const dlStatus& st) {artGot(id, st);});
}

void xLibWin::artGot(int id, const dlStatus& st) {
	artAsked = 0;
	artProg got;
	std::string bad = st.error.toStdString();
	if (st.state == DL_DONE) {
		got.json = dlArt.data();
		if (zxart_files(got.json.toStdString(), &got.files, &bad)) artKnown[id] = got;
	}
	if (!art() || (id != pickedId())) {		// another one is waited for
		if (art() && pickedId() && !artKnown.count(pickedId()) && isVisible()) artWait.start();
		return;
	}
	if (st.state == DL_CANCEL) {		// left, and picked again before this came
		if (isVisible()) artWait.start();
		return;
	}
	const bool wanted = (artOpen == id);
	const bool had = !files.isEmpty();
	artOpen = 0;
	if (!artKnown.count(id)) {
		if (had) return;		// those kept will do
		const QSignalBlocker quiet(tree);
		tree->clear();
		new QTreeWidgetItem(tree, QStringList("The files are not known"));
		if (!loading) say(lib_str(bad));
		return;
	}
	artLook();
	if (wanted && !files.isEmpty()) {
		if (files[0].denied.empty()) openPicked();
	} else if (wanted) {
		sayFound();
	}
}

// The files of the program picked: shown if they are known, else asked for. Not under a file
// on its way: the end of that one looks again
void xLibWin::artLook() {
	const int id = art() ? pickedId() : 0;
	if (!id || (artShown == id) || loading || !scrOpen.isEmpty()) return;
	if (!artKnown.count(id)) {
		if (isVisible()) artWait.start();
		return;
	}
	const int row = tree->indexOfTopLevelItem(tree->currentItem());
	const std::string path = ((row >= 0) && (row < files.size())) ? files[row].path : std::string();
	const QString line = labLine->text();
	entryPicked();
	for (int i = 1; i < files.size(); i++)
		if (files[i].path == path) tree->setCurrentItem(tree->topLevelItem(i));
	if (!why) labLine->setText(line);
}

// a program opened opens with no network too
void xLibWin::artKeep(int id) {
	const auto known = artKnown.find(id);
	if (known == artKnown.end()) return;
	const QString path = library_path(art_kept(id));
	if (QDir().mkpath(QFileInfo(path).path())) file_put(path, known->second.json);
}

void xLibWin::openPicked() {
	if (art() && files.isEmpty() && pickedId() && !artKnown.count(pickedId())) {
		if (loading || np_sync_refuse()) return;
		artOpen = pickedId();
		say("Asking ZXArt for the files");
		artWait.stop();
		artFetch();
		return;
	}
	openFile(tree->indexOfTopLevelItem(tree->currentItem()));
}

void xLibWin::openProgram() {
	const int row = tree->indexOfTopLevelItem(tree->currentItem());
	int num = 0;
	if ((row >= 0) && (row < files.size()) && files[row].screen)
		while ((num < files.size()) && files[num].screen) num++;
	else num = -1;
	if ((num < 0) || (num >= files.size())) openPicked();	// a screen is all there is
	else openFile(num);
}

void xLibWin::openScreen(const QString& path) {
	for (int i = 0; i < files.size(); i++) {
		if (lib_str(files[i].path) != path) continue;
		openFile(i);
		break;
	}
}

void xLibWin::openFile(int num) {
	if (loading || np_sync_refuse()) return;	// a session may be joined with the window open
	if ((num < 0) || (num >= files.size())) return;
	if (!files[num].denied.empty()) {
		say(lib_str(files[num].denied));
		why = true;
		return;
	}
	const zxdbFile file = files[num];
	const QString path = library_path(file.path);
	if (path.isEmpty()) {
		say("This file has a wrong address in the list");
		return;
	}
	if (library_kept(path)) {
		sayFound();		// in place of the last one's error
		artKeep(art() ? pickedId() : 0);
		hide();
		if (open) open(path);
		return;
	}
	const QString want = lib_str(file.path);
	say(QString("Downloading %0").arg(QFileInfo(path).fileName()));
	if (scrAsked == want) {
		scrOpen = want;
		return;
	}
	scrOpen.clear();		// this one instead
	busy(true);
	dl.toMemory(library_url(file.path), 0, LIB_FILE_MAX);
	const int id = art() ? pickedId() : 0;		// another may be picked meanwhile
	dl_follow(this, &dl, bar, NULL, [this, path, want, id](const dlStatus& st) {
		downloaded(st, path, id);
		if (!library_kept(path)) scrBad.insert(want);
		showScreen();		// it waited for this one
		artLook();
	}, file.size);
}

void xLibWin::downloaded(const dlStatus& st, const QString& path, int id) {
	busy(false);
	if (st.state != DL_DONE) {
		say((st.state == DL_CANCEL) ? QString("Canceled") : st.error);
		return;
	}
	QString err;
	if (!library_put(path, dl.data(), &err)) {
		say(err);
		return;
	}
	artKeep(id);
	sayFound();
	if (!isVisible()) return;		// closed as the last of it came: kept, not opened
	hide();
	if (open) open(path);
}

// Up and Down in the search line walk the list, Enter in a list opens
bool xLibWin::eventFilter(QObject* obj, QEvent* ev) {
	if (obj == windowHandle()) {		// what closed a screen is not for this window
		switch (ev->type()) {
			case QEvent::KeyPress:
				held = held && static_cast<QKeyEvent*>(ev)->isAutoRepeat();
				return held;
			case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease: case QEvent::MouseButtonDblClick:
				return backAt.isValid() && (backAt.elapsed() <= QApplication::doubleClickInterval());
			default:
				return false;
		}
	}
	if (ev->type() == QEvent::KeyPress) {
		const int key = static_cast<QKeyEvent*>(ev)->key();
		if ((obj == view) || (obj == tree)) {
			if ((key == Qt::Key_Return) || (key == Qt::Key_Enter)) {
				if (obj == view) openProgram();
				else openPicked();
				return true;
			}
		} else if (obj == find) switch (key) {
			case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_PageUp: case Qt::Key_PageDown:
				QCoreApplication::sendEvent(view, ev);
				return true;
		}
	}
	if ((obj == labScr) && (ev->type() == QEvent::MouseButtonDblClick)) {
		openScreen(scrPath);
		return true;
	}
	return QDialog::eventFilter(obj, ev);
}

void xLibWin::sync() {
	if (conf.dbg.libsrc != src) setSource(conf.dbg.libsrc);
	if (chkScr->isChecked() == bool(conf.dbg.libscr)) return;
	const QSignalBlocker quiet(chkScr);
	chkScr->setChecked(conf.dbg.libscr);
	scrBad.clear();
	showScreen();
}

void xLibWin::showWindow(bool back) {
	held = back;
	if (back) backAt.start();
	else backAt.invalidate();
	sync();
	place_window(this, QRect(conf.dbg.libpos, conf.dbg.libsiz), PW_CLIENT | ((conf.dbg.libpos == QPoint(-1, -1)) ? PW_NOPLACE : 0));
	show();
	windowHandle()->installEventFilter(this);
	raise();
	activateWindow();
	scrBad.clear();
	late.clear();
	artLate.clear();
	showDate();
	if (!sized) columns();
	sized = true;
	enter();
	if (back) return;
	find->setFocus();
	find->selectAll();
}

void xLibWin::hideEvent(QHideEvent* ev) {
	QDialog::hideEvent(ev);
	if (ev->spontaneous()) return;		// minimized
	scrWait.stop();
	artWait.stop();
	if (!scrOpen.isEmpty() || artOpen) sayFound();
	scrOpen.clear();
	artOpen = 0;
	if (loading) dl.cancel();
}

// where the window is left is where it comes back
void xLibWin::moveEvent(QMoveEvent* ev) {
	QDialog::moveEvent(ev);
	if (isVisible()) conf.dbg.libpos = geometry().topLeft();
}

void xLibWin::resizeEvent(QResizeEvent* ev) {
	QDialog::resizeEvent(ev);
	if (isVisible()) conf.dbg.libsiz = geometry().size();
}
