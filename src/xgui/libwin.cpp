#include <QAbstractTableModel>
#include <QCoreApplication>
#include <QCryptographicHash>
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
#include <QStorageInfo>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

#include "libpic.h"
#include "libwin.h"
#include "xgui.h"
#include "../xcore/arcpath.h"
#include "../xcore/fileput.h"
#include "../xcore/log.h"
#include "../xcore/npsync.h"
#include "../xcore/xcore.h"

enum {LC_TITLE = 0, LC_YEAR, LC_PUBLISHER, LC_TYPE, LC_MACHINE, LC_SCORE, LC_COUNT};
enum {LF_NAME = 0, LF_RELEASE, LF_NOTE, LF_SIZE, LF_COUNT};

#define LIB_FILE_MAX	(64LL << 20)	// the largest in the list is a 38 MB recording

#define LIB_PIC_MAX	(1 << 20)	// a picture of the list is no larger
#define LIB_TIP_WIDTH	270

// the newest list, made weekly by .github/workflows/library.yml; 1 is its format
// (FORMAT in tools/zxdb_index.py)
#define LIB_NEWS_URL	"https://github.com/dotkoval/xpeccy-plus/releases/download/library/zxdb-1"
#define LIB_LIST_MAX	(16 << 20)	// it is 1.5 MB
#define LIB_WEEK	(7 * 86400)
#define LIB_DAY		86400

static QString lib_str(const std::string& txt) {
	return QString::fromUtf8(txt.data(), (int)txt.size());
}

// the list downloaded, beside the cache folder: that one may be deleted
static QString lib_newer() {
	return QFileInfo(library_cache()).path() + "/zxdb.txt.gz";
}

// a list of a day to come would never give way to a later one; the clock may be a little off
static bool lib_ahead(const std::string& date) {
	const QDate day = QDate::fromString(lib_str(date), Qt::ISODate);
	return !day.isValid() || (day > QDate::currentDate().addDays(3));
}

static std::string lib_sum(const zxdbList& list) {
	const std::string& text = list.whole();
	return QCryptographicHash::hash(QByteArray::fromRawData(text.data(), (int)text.size()), QCryptographicHash::Sha256).toHex().toStdString();
}

// where a file of the list is kept, empty for a path that is no good
static QString lib_path(const std::string& path) {
	const QString local = lib_str(zxdb_local(path));
	return local.isEmpty() ? local : library_cache() + "/" + local;
}

// the file is there, and not a piece of something
static bool lib_kept(const QString& path) {
	const qint64 size = QFileInfo(path).size();
	return lib_is_scr(path) ? (size == SCR_SIZE) : (size > 0);
}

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
		void set(const std::vector<int>& found) {
			beginResetModel();
			rows = found;
			endResetModel();
		}
		int entry(int row) const {return ((row >= 0) && (row < (int)rows.size())) ? rows[row] : -1;}
		int rowCount(const QModelIndex& par = QModelIndex()) const override {return par.isValid() ? 0 : (int)rows.size();}
		int columnCount(const QModelIndex& par = QModelIndex()) const override {return par.isValid() ? 0 : LC_COUNT;}
		QVariant headerData(int col, Qt::Orientation dir, int role) const override {
			static const char* names[LC_COUNT] = {"Title", "Year", "Publisher", "Type", "Machine", "Score"};
			if ((dir != Qt::Horizontal) || (col < 0) || (col >= LC_COUNT)) return QVariant();
			if (role == Qt::DisplayRole) return QString(names[col]);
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

xLibWin::xLibWin(QWidget* p) : QDialog(p) {
	setWindowTitle("Online Library");
	setObjectName("libraryWin");
	setWindowIcon(QIcon(":/images/search.png"));
	loading = asking = asked = fresh = false;

	find = new QLineEdit;
	find->setObjectName("libFind");
	find->setPlaceholderText("Title, author, publisher or year");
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
	top->addWidget(find, 1);
	top->addWidget(boxGroup);
	top->addWidget(boxMachine);

	view = new QTreeView;
	view->setObjectName("libList");
	model = new xLibModel(&list, this);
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
	btnPage = new QPushButton(QIcon(":/images/spectrum-computing.png"), "Web Page");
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
	showDate();
	chkScr = new QCheckBox("Show loading screens");
	chkScr->setObjectName("libScreens");
	chkScr->setToolTip("Download the screen of the selected program");
	chkScr->setChecked(conf.dbg.libscr);
	QHBoxLayout* last = new QHBoxLayout;
	last->addWidget(labFrom, 1);
	last->addWidget(chkScr);

	QVBoxLayout* about = new QVBoxLayout;
	about->addWidget(labScr);
	about->addWidget(labEntry, 1);
	QHBoxLayout* mid = new QHBoxLayout;
	mid->addWidget(view, 1);
	mid->addLayout(about);

	QVBoxLayout* lay = new QVBoxLayout(this);
	lay->addLayout(top);
	lay->addLayout(mid, 1);
	lay->addWidget(tree);
	lay->addLayout(bottom);
	lay->addLayout(last);

	connect(find, &QLineEdit::textChanged, this, &xLibWin::search);
	connect(find, &QLineEdit::returnPressed, this, &xLibWin::openPicked);
	for (QComboBox* box : {boxGroup, boxMachine})
		connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &xLibWin::search);
	connect(view->selectionModel(), &QItemSelectionModel::currentRowChanged, this, &xLibWin::entryPicked);
	// not activated: some desktops send it on a single click, and macOS not on Enter
	view->installEventFilter(this);
	tree->installEventFilter(this);
	connect(view, &QTreeView::doubleClicked, this, &xLibWin::openPicked);
	connect(tree, &QTreeWidget::itemDoubleClicked, this, &xLibWin::openPicked);
	connect(btnPage, &QPushButton::clicked, this, [this]() {
		const int num = model->entry(view->currentIndex().row());
		if (num >= 0) QDesktopServices::openUrl(QUrl(lib_str(zxdb_page(list.at(num).id))));
	});
	connect(btnMap, &QPushButton::clicked, this, [this]() {
		const int num = model->entry(view->currentIndex().row());
		const std::string map = (num >= 0) ? list.map(num) : std::string();
		if (!map.empty()) QDesktopServices::openUrl(QUrl(lib_str(zxdb_map(map))));
	});
	connect(tree, &QTreeWidget::currentItemChanged, this, &xLibWin::pickScreen);
	scrWait.setSingleShot(true);
	scrWait.setInterval(500);
	connect(&scrWait, &QTimer::timeout, this, &xLibWin::fetchScreen);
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
		else QDesktopServices::openUrl(QUrl(link));
	});
}

void xLibWin::say(const QString& text) {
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

// The list: of the one that came with the program and the one downloaded since, the later,
// or the other if that is no good. The program selected and the order stay.
void xLibWin::read() {
	fresh = false;
	QStringList paths;
	paths << library_dir() + "/zxdb.txt.gz" << lib_newer();
	QByteArray data[2];
	std::string date[2];
	QString err;		// about the program's own
	for (int i = 0; i < 2; i++) {
		QFile file(paths[i]);
		if (file.open(QFile::ReadOnly)) data[i] = file.readAll();
		else if (i == 0) err = file.errorString();
		date[i] = zxdb_date(data[i].constData(), (size_t)data[i].size());
	}
	const int first = (!lib_ahead(date[1]) && (date[1] >= date[0])) ? 1 : 0;	// of one day: made again since
	zxdbList got;
	for (int i : {first, 1 - first}) {
		std::string bad;
		if (data[i].isEmpty()) continue;
		if (got.load(data[i].constData(), (size_t)data[i].size(), &bad)) break;
		if (i == 0) err = lib_str(bad);
	}
	const int num = model->entry(view->currentIndex().row());
	const int id = (num >= 0) ? list.at(num).id : 0;
	const int column = list.empty() ? -1 : view->header()->sortIndicatorSection();	// before the first search it is Qt's own
	const Qt::SortOrder order = view->header()->sortIndicatorOrder();
	model->set(std::vector<int>());		// its rows are the old list's
	list = std::move(got);
	showDate();
	const bool ok = !list.empty();
	foreach(QWidget* wid, QList<QWidget*>() << find << boxGroup << boxMachine << view << tree)
		wid->setEnabled(ok);
	if (ok) {
		search();
		if ((column >= 0) && (column < LC_COUNT)) view->sortByColumn(column, order);
		for (int row = 0; id && (row < model->rowCount()); row++) {
			if (list.at(model->entry(row)).id != id) continue;
			view->setCurrentIndex(model->index(row, 0));
			view->scrollTo(view->currentIndex());
			break;
		}
	} else {
		entryPicked();
		say(QString("Cannot read %0: %1").arg(QDir::toNativeSeparators(paths[0]), err));
	}
}

// where all this is from, and of what day
void xLibWin::showDate() {
	QString text = "Data: <a href=\"https://github.com/zxdb/ZXDB\">ZXDB</a>";
	const QDate date = QDate::fromString(lib_str(list.date()), Qt::ISODate);
	if (date.isValid()) text += " of " + QLocale(QLocale::English).toString(date, "MMM d, yyyy");
	if (asking) text += " (checking...)";
	else text += " (<a href=\"update\">Update</a>" + (late.isEmpty() ? QString() : ": " + late.toHtmlEscaped()) + ")";
	labFrom->setText(text + ", files: <a href=\"https://spectrumcomputing.co.uk\">Spectrum Computing</a>");
}

// ------------------------------------------------------------------ a newer list

// by a click, or as the window opens: then once a week, and never with the program's own
// check for updates off
void xLibWin::askNews(bool click) {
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
	} else if ((date < list.date()) || ((date == list.date()) && (sha == lib_sum(list)))) {
		endNews("The list is up to date", false);
	} else if (lib_ahead(date)) {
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
	if ((got.date() != date) || (lib_sum(got) != sha)) {
		endNews("The new list does not match its checksum", true);
		return;
	}
	const QString path = lib_newer();
	if (!file_put(path, data)) {
		endNews("Cannot write " + QDir::toNativeSeparators(path), true);
		return;
	}
	// not under the user's hands: unless asked for, it waits for the next show
	fresh = true;
	const bool now = asked && idle();
	if (now) read();
	endNews(now ? QString("The list is updated: %0 programs").arg(QLocale(QLocale::English).toString(got.size()))
		: QString("Reopen the window for the new list"), false);
}

void xLibWin::endNews(const QString& text, bool bad) {
	xlog(XLG_NET, bad ? XLL_WARN : XLL_INFO, "online library: %s", text.toUtf8().constData());
	if (!bad) conf.dbg.libnext = QDateTime::currentSecsSinceEpoch() + LIB_WEEK;
	asking = false;
	if (asked && !idle()) late = text;
	showDate();
	if (asked && idle()) say(text);
}

void xLibWin::search() {
	zxdbQuery query;
	query.text = find->text().toUtf8().constData();
	query.machine = boxMachine->currentData().toInt();
	query.group = (char)boxGroup->currentData().toInt();
	const std::vector<int> found = list.find(query);
	// a new search is the best match first again
	view->setSortingEnabled(false);
	view->header()->setSortIndicator(-1, Qt::AscendingOrder);
	model->set(found);
	view->setSortingEnabled(true);
	if (found.empty()) {
		entryPicked();
		say("Nothing found. Programs whose owners do not allow downloads are not listed.");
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

void xLibWin::entryPicked() {
	const QSignalBlocker quiet(tree);	// one pickScreen() for it all, at the end
	files.clear();
	scrFirst.clear();
	tree->clear();
	const int num = model->entry(view->currentIndex().row());
	btnPage->setEnabled(num >= 0);
	btnMap->setEnabled((num >= 0) && !list.map(num).empty());
	if (num < 0) {
		labEntry->clear();
		labEntry->setToolTip(QString());
	} else {
		const zxdbEntry& ent = list.at(num);
		QStringList about;
		if (!ent.authors.empty()) about << "By " + lib_str(ent.authors);
		if (!ent.aliases.empty()) about << "Also known as " + lib_str(ent.aliases).split('|').join(", ");
		labEntry->setText(about.join(".\n"));
		labEntry->setToolTip(lib_tip(labEntry->text()));
		for (const zxdbFile& file : list.files(num)) {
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
		}
		tree->setCurrentItem(tree->topLevelItem(0));
	}
	if (!loading) btnOpen->setEnabled(!files.isEmpty());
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
	showScreen();
}

// from the cache at once, else asked for if the pick stands
void xLibWin::showScreen() {
	scrWait.stop();
	labScr->setVisible(conf.dbg.libscr);
	labScr->clear();
	labScr->setToolTip(QString());
	if (!conf.dbg.libscr) return;
	const QString path = lib_path(scrPath.toUtf8().constData());
	if (path.isEmpty()) {
		if (!files.isEmpty()) labScr->setText("No screen");
		return;
	}
	QFile file(path);
	QImage img;
	if (lib_kept(path) && file.open(QFile::ReadOnly)) img = lib_picture(path, file.read(LIB_PIC_MAX));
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
	if (!scrAsked.isEmpty() || loading || !isVisible() || !conf.dbg.libscr) return;	// one on: its end looks again
	const QString want = scrPath;
	scrAsked = want;
	dlScr.toMemory(lib_str(zxdb_url(want.toUtf8().constData())), lib_is_scr(want) ? 15 : 60, lib_is_scr(want) ? SCR_SIZE : LIB_PIC_MAX);
	dl_follow(this, &dlScr, NULL, NULL, [this, want](const dlStatus& st) {
		scrAsked.clear();
		const QByteArray scr = (st.state == DL_DONE) ? dlScr.data() : QByteArray();
		const QString path = lib_path(want.toUtf8().constData());
		if (lib_picture(path, scr).isNull() || !QDir().mkpath(QFileInfo(path).path()) || !file_put(path, scr)) scrBad.insert(want);
		showScreen();
		const bool wanted = (scrOpen == want);
		scrOpen.clear();
		if (wanted) openPicked();
	});
}

void xLibWin::busy(bool on) {
	loading = on;
	bar->setVisible(on);
	bar->setRange(0, 0);
	btnOpen->setText(on ? "Cancel" : "Open");
	btnOpen->setIcon(QIcon(on ? ":/images/cancel.png" : ":/images/fileopen.png"));
	btnOpen->setEnabled(on || !files.isEmpty());
}

void xLibWin::openPicked() {
	if (loading || np_sync_refuse()) return;	// a session may be joined with the window open
	const int num = tree->indexOfTopLevelItem(tree->currentItem());
	if ((num < 0) || (num >= files.size())) return;
	const zxdbFile file = files[num];
	const QString path = lib_path(file.path);
	if (path.isEmpty()) {
		say("This file has a wrong address in the list");
		return;
	}
	if (lib_kept(path)) {
		sayFound();		// in place of the last one's error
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
	busy(true);
	dl.toMemory(lib_str(zxdb_url(file.path)), 0, LIB_FILE_MAX);
	dl_follow(this, &dl, bar, NULL, [this, path, want](const dlStatus& st) {
		downloaded(st, path);
		if (!lib_kept(path)) scrBad.insert(want);
		showScreen();		// it waited for this one
	}, file.size);
}

// Something in the archive is whole. Three bad files are enough to say no: each may take
// a while. With nowhere to unpack to, or no room there, it cannot be told, and the archive
// is kept.
static bool lib_unpacks(const QString& path, QString* err) {
	const QVector<arcEntry>* in = arc_entries(path, err);
	if (!in) return false;
	QString none;
	const QString temp = arc_temp_file("check", &none);
	if (temp.isEmpty()) return true;
	const qint64 room = QStorageInfo(QFileInfo(temp).path()).bytesAvailable();
	*err = "The archive is empty";
	int bad = 0;
	for (const arcEntry& ent : QVector<arcEntry>(*in)) {
		if (ent.folder) continue;
		if (!arc_local(arc_join(path, ent.name), err).isEmpty()) return true;
		if ((room >= 0) && (ent.size + (1 << 20) > room)) return true;
		if (++bad == 3) break;
	}
	return false;
}

void xLibWin::downloaded(const dlStatus& st, const QString& path) {
	busy(false);
	if (st.state != DL_DONE) {
		say((st.state == DL_CANCEL) ? QString("Canceled") : st.error);
		return;
	}
	const QByteArray data = dl.data();
	const QString name = QFileInfo(path).fileName();
	const bool zip = arc_type(path) == ARC_ZIP;
	// a page saying something in place of the file
	if (data.isEmpty() || (zip ? !data.startsWith("PK") : lib_is_scr(path) ? (data.size() != SCR_SIZE) : data.trimmed().startsWith('<'))) {
		say(QString("The server sent something other than %0").arg(name));
		return;
	}
	if (!QDir().mkpath(QFileInfo(path).path()) || !file_put(path, data)) {
		say("Cannot write " + QDir::toNativeSeparators(path));
		return;
	}
	QString err;
	if (zip && !lib_unpacks(path, &err)) {
		QFile::remove(path);		// not kept: the next try downloads it again
		say(QString("%0 cannot be read: %1").arg(name, err));
		return;
	}
	sayFound();
	if (!isVisible()) return;		// closed as the last of it came: kept, not opened
	hide();
	if (open) open(path);
}

// Up and Down in the search line walk the list, Enter in a list opens
bool xLibWin::eventFilter(QObject* obj, QEvent* ev) {
	if (ev->type() == QEvent::KeyPress) {
		const int key = static_cast<QKeyEvent*>(ev)->key();
		if ((obj == view) || (obj == tree)) {
			if ((key == Qt::Key_Return) || (key == Qt::Key_Enter)) {
				openPicked();
				return true;
			}
		} else if (obj == find) switch (key) {
			case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_PageUp: case Qt::Key_PageDown:
				QCoreApplication::sendEvent(view, ev);
				return true;
		}
	}
	if ((obj == labScr) && (ev->type() == QEvent::MouseButtonDblClick)) {
		for (int i = 0; i < files.size(); i++) {
			if (lib_str(files[i].path) != scrPath) continue;
			tree->setCurrentItem(tree->topLevelItem(i));
			openPicked();
			break;
		}
		return true;
	}
	return QDialog::eventFilter(obj, ev);
}

void xLibWin::sync() {
	if (chkScr->isChecked() == bool(conf.dbg.libscr)) return;
	const QSignalBlocker quiet(chkScr);
	chkScr->setChecked(conf.dbg.libscr);
	scrBad.clear();
	showScreen();
}

void xLibWin::showWindow() {
	sync();
	place_window(this, QRect(conf.dbg.libpos, conf.dbg.libsiz), PW_CLIENT | ((conf.dbg.libpos == QPoint(-1, -1)) ? PW_NOPLACE : 0));
	show();
	raise();
	activateWindow();
	scrBad.clear();
	late.clear();
	showDate();
	if (list.empty()) {
		read();
		columns();
	} else if (fresh) {
		read();
	} else {
		showScreen();
	}
	askNews(false);
	find->setFocus();
	find->selectAll();
}

void xLibWin::hideEvent(QHideEvent* ev) {
	QDialog::hideEvent(ev);
	if (ev->spontaneous()) return;		// minimized
	scrWait.stop();
	if (!scrOpen.isEmpty()) sayFound();
	scrOpen.clear();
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
