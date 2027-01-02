#include "filer.h"
#include "xcore/rzxrecord.h"
#include "xcore/xcore.h"
#include "xcore/autostart.h"
#include "xcore/vfat_scan.h"
#include "xcore/filemachine.h"
#include "xcore/cheats.h"
#include "xcore/sound.h"
#include "xcore/zxpic.h"
#include "xcore/arcpath.h"
#include "xcore/saves.h"
#include "xcore/watches.h"
#include "xcore/siblings.h"
#include "xcore/sysnext.h"
#include "xcore/npsync.h"
#include "xcore/npcard.h"
#include "xcore/szxmount.h"
#include "xcore/pathways.h"
#include "xcore/xthread.h"
#include "xcore/press.h"
#include "xcore/mediasave.h"
#include "libxpeccy/cpu/Z80/z80.h"
#include "libxpeccy/filetypes/szx.h"
#include "libxpeccy/xstate.h"
#include "xgui/xgui.h"
#include "xgui/dlglinks.h"

#include <QAbstractItemDelegate>
#include <QComboBox>
#include <QCompleter>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileSystemModel>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMessageBox>
#include <QMutex>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollBar>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTreeView>
#include <QTreeWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbt.h>
#include <QAbstractNativeEventFilter>
#include <QApplication>
#endif

static QFileDialog* fileDlg = nullptr;
static QWidget* fileDlgParent = nullptr;

// a run with no window (--bench) has nowhere to put a question or a notice
static int as_headless = 0;

// A drive the model made from a path has the info of "X:", its current folder: asked about as "X:/", it is a drive
static QFileInfo drive_root(const QFileInfo& fi) {
#ifdef _WIN32
	const QString path = fi.filePath();
	if ((path.size() == 2) && (path.at(1) == ':') && path.at(0).isLetter()) return QFileInfo(path + '/');
#endif
	return fi;
}

// Type by suffix: Qt 6 reads a file of an unknown suffix on the GUI thread to name its MIME type
class xFileTypes : public QFileIconProvider {
public:
	QString type(const QFileInfo& fi) const override {
		if (!fi.isFile()) return QFileIconProvider::type(drive_root(fi));
		QString ext = fi.suffix().toUpper();
		return ext.isEmpty() ? QString("File") : ext + " File";
	}
	// With an icon theme Qt picks a file's icon by its MIME type, read from the file: once per suffix
	QIcon icon(const QFileInfo& fi) const override {
		if (!fi.isFile() || QIcon::themeName().isEmpty()) return QFileIconProvider::icon(drive_root(fi));
		QString ext = fi.suffix().toLower();
		QMutexLocker lock(&mutex);
		auto it = icons.constFind(ext);
		if (it == icons.constEnd()) it = icons.insert(ext, QFileIconProvider::icon(fi));
		return *it;
	}
	QIcon icon(IconType type) const override {return QFileIconProvider::icon(type);}
private:
	mutable QMutex mutex;
	mutable QHash<QString, QIcon> icons;
};

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
// Qt 5 runs a regex per pattern per file on the GUI thread: its model gets no patterns, this keeps files by suffix
class xSuffixFilter : public QSortFilterProxyModel {
public:
	explicit xSuffixFilter(QObject* parent) : QSortFilterProxyModel(parent) {}
	// takes the patterns the dialog has just given its model
	void take() {
		QFileSystemModel* fsm = static_cast<QFileSystemModel*>(sourceModel());
		const QStringList pat = fsm->nameFilters();
		if (pat.isEmpty()) return;
		fsm->setNameFilters(QStringList());
		exts.clear();
		rest.clear();
		all = false;
		for (const QString& p : pat) {
			const QString ext = p.mid(2);
			bool plain = p.startsWith("*.") && !ext.isEmpty();	// one suffix, compared with the last one of a name
			for (QChar c : ext)
				plain &= (c != '*') && (c != '?') && (c != '[') && (c != '.');
			if (p == "*")
				all = true;
			else if (plain)
				exts.insert(ext.toLower());
			else
				rest.append(QRegularExpression(QRegularExpression::wildcardToRegularExpression(p), QRegularExpression::CaseInsensitiveOption));
		}
		invalidateFilter();
	}
	// the model's own order: folders first, names in natural order
	void sort(int column, Qt::SortOrder order) override {sourceModel()->sort(column, order);}
protected:
	bool filterAcceptsRow(int row, const QModelIndex& parent) const override {
		const QFileSystemModel* fsm = static_cast<const QFileSystemModel*>(sourceModel());
		if (all || !fsm->nameFilters().isEmpty()) return true;	// a pattern typed as the name: Qt filters
		const QModelIndex idx = fsm->index(row, 0, parent);
		if (fsm->isDir(idx)) return true;
		const QString name = fsm->fileName(idx);
		const int dot = name.lastIndexOf('.');
		if ((dot >= 0) && exts.contains(name.mid(dot + 1).toLower())) return true;
		for (const QRegularExpression& re : rest)
			if (re.match(name).hasMatch()) return true;
		return false;
	}
private:
	QSet<QString> exts;
	QList<QRegularExpression> rest;
	bool all = true;
};
#endif

// The places list's rows no wider than the list, so a long name is cut with "...":
// a list view widens a row to the view but never narrows it, and scrolls instead
class xSideRows : public QAbstractItemDelegate {
public:
	xSideRows(QAbstractItemDelegate* own, QListView* view) : QAbstractItemDelegate(view), own(own), view(view) {
		connect(own, &QAbstractItemDelegate::sizeHintChanged, this, &QAbstractItemDelegate::sizeHintChanged);
	}
	void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {own->paint(p, opt, idx);}
	bool editorEvent(QEvent* ev, QAbstractItemModel* model, const QStyleOptionViewItem& opt, const QModelIndex& idx) override {
		return own->editorEvent(ev, model, opt, idx);
	}
	bool helpEvent(QHelpEvent* ev, QAbstractItemView* v, const QStyleOptionViewItem& opt, const QModelIndex& idx) override {
		return own->helpEvent(ev, v, opt, idx);
	}
	QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
		QSize sz = own->sizeHint(opt, idx);
		if (!full) sz.setWidth(qMin(sz.width(), view->viewport()->width()));
		return sz;
	}
	bool full = false;	// the names' own widths, to fit the list to
private:
	QAbstractItemDelegate* own;	// Qt's, still owned by the list
	QListView* view;
};

// After every setNameFilter / selectNameFilter of ours: Qt 5's patterns go to the suffix filter
static void file_dialog_filtered(QFileDialog* dlg) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	if (xSuffixFilter* sf = dynamic_cast<xSuffixFilter*>(dlg->proxyModel())) sf->take();
#else
	Q_UNUSED(dlg)
#endif
}

// a save dialog opened at a name the program offers (own: the user's, taken as it is); its folder
// gone, or no name: at the last one used
static void file_dialog_offer(QFileDialog* dlg, const QString& name, bool own = false) {
	QString dir = name.isEmpty() ? QString() : QFileInfo(name).absolutePath();
	if (dir.isEmpty() || !QDir(dir).exists()) dir = QString(conf.lastDir.c_str());
	if (!name.isEmpty())			// the last save's name; selectFile() takes no empty one
		if (QLineEdit* le = dlg->findChild<QLineEdit*>("fileNameEdit")) le->clear();
	dlg->setDirectory(dir);
	if (name.isEmpty()) return;
	const QString there = dir + "/" + QFileInfo(name).fileName();
	dlg->selectFile(QFileInfo(own ? there : path_offer(there)).fileName());
}

// Must run after the views exist (a provider set before the model is dropped) and before the first listing.
// Uniform rows stop the views measuring every row; List View gets them only while hidden, as one width would cut names when shown.
static void file_dialog_tune(QFileDialog* dlg) {
	QTreeView* tree = dlg->findChild<QTreeView*>("treeView");
	if (!tree || dlg->property("xTuned").toBool()) return;	// native, or done
	dlg->setProperty("xTuned", true);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	if (!dlg->proxyModel() && dlg->findChild<QFileSystemModel*>()) {
		xSuffixFilter* sf = new xSuffixFilter(dlg);
		dlg->setProxyModel(sf);		// first: the views get it as their model
		sf->take();
		QObject::connect(dlg, &QFileDialog::filterSelected, sf, &xSuffixFilter::take);	// after Qt sets the user's pick
		// the completer given a proxy matches on the display name, "Local Disk (C:)" for C:, so no path completes
		QLineEdit* name = dlg->findChild<QLineEdit*>("fileNameEdit");
		if (name && name->completer())
			name->completer()->setCompletionRole(QFileSystemModel::FileNameRole);
	}
#endif
	static xFileTypes* types = new xFileTypes;	// never freed: a dialog may outlive any owner at exit
	dlg->setIconProvider(types);
	tree->setUniformRowHeights(true);
	// The user's sort and view, over the header state Qt restores
	tree->sortByColumn(conf.fdlg.sort, conf.fdlg.desc ? Qt::DescendingOrder : Qt::AscendingOrder);
	dlg->setViewMode(conf.fdlg.list ? QFileDialog::List : QFileDialog::Detail);
	QObject::connect(tree->header(), &QHeaderView::sortIndicatorChanged, tree, [](int col, Qt::SortOrder ord) {
		conf.fdlg.sort = qBound(0, col, 3);
		conf.fdlg.desc = (ord == Qt::DescendingOrder);
	});
	// Kept for every file dialog and the next run: the size, and the places list's width as dragged
	// (only a drag moves the splitter by this signal, not a width given to fit a smaller dialog)
	QSplitter* split = dlg->findChild<QSplitter*>("splitter");
	QListView* side = dlg->findChild<QListView*>("sidebar");
	if (split && side && (split->indexOf(side) == 0))
		QObject::connect(split, &QSplitter::splitterMoved, dlg, [](int pos, int index) {
			if (index == 1) conf.fdlg.side = qMax(pos, 0);
		});
	QObject::connect(dlg, &QDialog::finished, dlg, [dlg]() {
		if (!(dlg->windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen))) {
			conf.fdlg.w = dlg->width();
			conf.fdlg.h = dlg->height();
		}
	});
	if (side && side->itemDelegate()) {
		side->setItemDelegate(new xSideRows(side->itemDelegate(), side));
		side->setResizeMode(QListView::Adjust);		// rows laid out again for the list's new width
	}
	QListView* list = dlg->findChild<QListView*>("listView");
	QStackedWidget* views = dlg->findChild<QStackedWidget*>("stackedWidget");
	if (!list || !views) return;
	list->setLayoutMode(QListView::Batched);
	auto fit = [list, views]() {
		bool shown = (views->currentWidget() == list->parentWidget());
		list->setUniformItemSizes(!shown);
		conf.fdlg.list = shown;
	};
	QObject::connect(views, &QStackedWidget::currentChanged, list, fit);
	fit();
}

// On each show: the sort and view last picked in any file dialog; sorted again only if changed
static void file_dialog_recall(QFileDialog* dlg) {
	QTreeView* tree = dlg->findChild<QTreeView*>("treeView");
	if (!tree) return;
	const Qt::SortOrder ord = conf.fdlg.desc ? Qt::DescendingOrder : Qt::AscendingOrder;
	if ((tree->header()->sortIndicatorSection() != conf.fdlg.sort) || (tree->header()->sortIndicatorOrder() != ord))
		tree->sortByColumn(conf.fdlg.sort, ord);
	const QFileDialog::ViewMode mode = conf.fdlg.list ? QFileDialog::List : QFileDialog::Detail;
	if (dlg->viewMode() != mode) dlg->setViewMode(mode);
}

#ifdef _WIN32
// Qt lists the drives in one pass and shows none until each has answered, so a disconnected
// network drive held the local ones back for tens of seconds. These are asked for by path,
// which the model shows at once; network drives and CD/DVD still come with Qt's pass.

// Whether the drive is a local one that answers; off the GUI thread, as a sleeping disk may take seconds
static bool drive_answers(int letter) {
	const wchar_t root[] = {wchar_t(L'A' + letter), L':', L'\\', 0};
	const UINT type = GetDriveTypeW(root);
	if ((type != DRIVE_FIXED) && (type != DRIVE_REMOVABLE) && (type != DRIVE_RAMDISK)) return false;
	DWORD old = 0;
	SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old);	// no "insert a disk" box for an empty slot
	const bool res = (GetFileAttributesW(root) != INVALID_FILE_ATTRIBUTES);
	SetThreadErrorMode(old, nullptr);
	return res;
}

// The dialog's model takes the drives by path, and shows each at once
static void drives_show(QFileDialog* dlg, DWORD found) {
	QFileSystemModel* fsm = dlg->findChild<QFileSystemModel*>();
	if (!fsm) return;
	const int rows = fsm->rowCount(QModelIndex());
	DWORD old = 0;
	SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old);
	for (int i = 0; i < 26; i++)
		if (found & (1u << i)) fsm->index(QString(QChar('A' + i)) + ":/");
	SetThreadErrorMode(old, nullptr);
	// new rows are sorted only on a change of column: My Computer in view is sorted by another one and back
	QTreeView* tree = dlg->findChild<QTreeView*>("treeView");
	if (tree && !tree->rootIndex().isValid() && (fsm->rowCount(QModelIndex()) != rows)) {
		const int col = tree->header()->sortIndicatorSection();
		const Qt::SortOrder ord = tree->header()->sortIndicatorOrder();
		fsm->sort((col + 1) % fsm->columnCount(QModelIndex()), ord);
		fsm->sort(col, ord);
	}
}

static QObject* drivesHome = nullptr;	// the GUI thread's end of the workers; never freed, a worker may outlive the dialogs
static DWORD drivesBusy = 0;	// letters with a worker out
static DWORD drivesAsked = 0;	// letters asked for again while their worker was out
static DWORD drivesArrived = 0;

// A worker per letter, so a slow drive holds back none of the others; each visible file dialog of ours gets the ones that answer
static void drives_ask(DWORD mask) {
	drivesAsked |= mask & GetLogicalDrives();
	for (int i = 0; i < 26; i++) {
		const DWORD bit = 1u << i;
		if (!(drivesAsked & bit) || (drivesBusy & bit)) continue;
		drivesAsked &= ~bit;
		drivesBusy |= bit;
		xStdThread([i, bit]() {
			const bool found = drive_answers(i);
			if (QCoreApplication::closingDown()) return;
			QMetaObject::invokeMethod(drivesHome, [found, bit]() {
				drivesBusy &= ~bit;
				for (QWidget* w : QApplication::topLevelWidgets()) {
					QFileDialog* dlg = qobject_cast<QFileDialog*>(w);
					if (found && dlg && dlg->isVisible() && dlg->property("xTuned").toBool()) drives_show(dlg, bit);
				}
				drives_ask(0);
			}, Qt::QueuedConnection);
		}).detach();
	}
}

// A volume arriving comes to every top-level window: the letters are gathered for a moment, then
// asked for now and a few more times over 5 s, as a drive just plugged in may not answer yet
static void drives_arrived(DWORD mask) {
	if (!drivesArrived)
		QTimer::singleShot(50, drivesHome, []() {
			const DWORD mask = drivesArrived;
			drivesArrived = 0;
			drives_ask(mask);
			for (int ms : {500, 2000, 5000})
				QTimer::singleShot(ms, drivesHome, [mask]() {drives_ask(mask);});
		});
	drivesArrived |= mask;
}

class xDriveArrival : public QAbstractNativeEventFilter {
public:
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEventFilter(const QByteArray&, void* message, qintptr*) override {
#else
	bool nativeEventFilter(const QByteArray&, void* message, long*) override {
#endif
		const MSG* m = static_cast<const MSG*>(message);
		if ((m->message == WM_DEVICECHANGE) && (m->wParam == DBT_DEVICEARRIVAL) && m->lParam) {
			const DEV_BROADCAST_HDR* hdr = reinterpret_cast<const DEV_BROADCAST_HDR*>(m->lParam);
			if (hdr->dbch_devicetype == DBT_DEVTYP_VOLUME)
				drives_arrived(reinterpret_cast<const DEV_BROADCAST_VOLUME*>(hdr)->dbcv_unitmask);
		}
		return false;
	}
};

// On each show of a file dialog of ours: every local drive, and from now on any that arrives
static void file_dialog_drives() {
	if (!drivesHome) {
		drivesHome = new QObject;
		static xDriveArrival filter;
		QCoreApplication::instance()->installNativeEventFilter(&filter);
	}
	drives_ask((1u << 26) - 1);
}
#endif

// When a type is picked, Qt replaces whatever follows the last dot of the name with its
// extension. If that was no extension we know, as in "Elite 1.2", or one of the type's own, as
// a .trd is of a disk's, the name is put back
static void file_dialog_keep_name(QFileDialog* dlg, const QString& before) {
	QLineEdit* le = dlg->findChild<QLineEdit*>("fileNameEdit");
	if (!le || (dlg->acceptMode() != QFileDialog::AcceptSave) || before.isEmpty() || (le->text() == before)) return;
	bool keep = !file_known_ext(before);
	for (const QString& ext : dlg->selectedNameFilter().section('(', -1).remove(')').split(' '))
		keep |= before.endsWith(ext.mid(1), Qt::CaseInsensitive);	// "*.trd"
	if (!keep) return;
	// the name Qt made may be a file there, selected then, and a selected file is the one saved over
	if (QListView* list = dlg->findChild<QListView*>("listView")) list->clearSelection();
	le->setText(before);
}

// Built on first use, in the folder it is about to show: a Qt dialog built
// without one lists and watches the cwd on the GUI thread, and started from a
// 37k-file folder the window froze for seconds
static QFileDialog* file_dialog() {
	dialog_filter_shortcuts();
	if (fileDlg) return fileDlg;
	QString dir = QString::fromLocal8Bit(conf.lastDir.c_str());
	if (dir.isEmpty() || !QFileInfo(dir).isDir())
		dir = QString::fromLocal8Bit(conf.path.confDir.c_str());
	fileDlg = new QFileDialog(fileDlgParent, QString(), dir);
	fileDlg->setWindowIcon(QIcon(":/images/logo.png"));
	fileDlg->setWindowModality(Qt::ApplicationModal);
	fileDlg->setOption(QFileDialog::HideNameFilterDetails, false);
	fileDlg->setOption(QFileDialog::DontConfirmOverwrite, false);
	fileDlg->setOption(QFileDialog::DontUseNativeDialog, true);	// builds the views
	file_dialog_tune(fileDlg);
	QLineEdit* le = fileDlg->findChild<QLineEdit*>("fileNameEdit");
	QComboBox* types = fileDlg->findChild<QComboBox*>("fileTypeCombo");
	if (le && types) {
		// queued, so that when a type is picked `before` is still the name Qt has just changed
		static QString before;
		QObject::connect(le, &QLineEdit::textChanged, fileDlg, [le]() {before = le->text();}, Qt::QueuedConnection);
		QObject::connect(types, QOverload<int>::of(&QComboBox::activated), fileDlg, []() {file_dialog_keep_name(fileDlg, before);});
	}
	fileDlg->resize(700, 480);
	return fileDlg;
}

// new

typedef struct {
	int id;
	const char* defext;
	int drv;
	const char* name;
	xFileTypeInfo* fti;
	int child[32];
} xFileGroupInfo;

typedef struct {
	int id;
	int child[32];
} xFileHWInfo;

// Save takes the settings the export dialog holds, so the two roads to a wav
// do not write different files
static int save_wav(Computer* comp, const char* name, int drv) {
	return saveWAVopt(comp, name, &conf.tape.exp);
}

// The tape's file as it is can be carried in a save: one recorded onto since is
// not that file any more, and a wav of minutes is no thing to copy into every
// save. local: the file to read, empty when the bytes are in memory already.
static bool tape_carriable(Computer* comp, QString* local = nullptr) {
	Tape* tape = comp->tape;
	if (local) local->clear();
	if (!tape->path || !tape->blkCount || tape->changed) return false;
	QString path = QString::fromLocal8Bit(tape->path);
	if (!szx_carried_tape(path).isEmpty()) return true;
	QString err;
	const QString file = arc_local(path, &err);
	if (local) *local = file;
	QFileInfo inf(file);
	return !file.isEmpty() && inf.isFile() && (inf.size() <= (4 << 20));
}

static QByteArray carry_tape(Computer* comp, QString* ext) {
	QString local;
	if (!tape_carriable(comp, &local)) return QByteArray();
	if (local.isEmpty()) return szx_carried_tape(QString::fromLocal8Bit(comp->tape->path), ext);
	QFile file(local);
	if (!file.open(QIODevice::ReadOnly)) return QByteArray();
	QString entry;
	QString path = QString::fromLocal8Bit(comp->tape->path);
	*ext = QFileInfo(arc_split(path, nullptr, &entry) ? entry : path).suffix().toLower();
	return file.readAll();
}

// what an .szx saved now would carry, in words: "tape and disks", "" for nothing
static QString carry_words(Computer* comp) {
	bool tape = tape_carriable(comp);
	int disks = 0;
	int drives = !comp->dif ? 0 : (comp->dif->type == DIF_BDI) ? 4 : (comp->dif->type == DIF_P3DOS) ? 2 : 0;
	for (int i = 0; i < drives; i++)
		if (comp->dif->flp[i]->insert && comp->dif->flp[i]->path) disks++;
	QString d = (disks > 1) ? "disks" : "disk";
	if (tape && disks) return "tape and " + d;
	return tape ? QString("tape") : disks ? d : QString();
}

// A medium's name as the guests of a session get it: "<number>/<file name>", the folders are
// this side's business. Each path has a number of its own, so two files of one name differ;
// the first is random, so those of another run or host differ too
static QByteArray link_plain(const QString& path) {
	static const int first = QRandomGenerator::global()->bounded(1, 1000000000);
	static QMap<QString, int> seen;
	const QString name = QDir::fromNativeSeparators(path);
	if (!seen.contains(name)) seen.insert(name, first + seen.size());
	return QString("%1/%2").arg(seen.value(name)).arg(name.section('/', -1)).toLocal8Bit();
}

// A tape no file holds, for the guests as the deck has it (tape_pack): recorded on, edited,
// never saved, or another host's such one
static bool tape_deck_only(Computer* comp) {
	const Tape* tap = comp->tape;
	if (tap->rec) return true;
	if (!tap->blkCount) return false;
	if (tap->changed || !tap->path || !*tap->path) return true;
	return media_elsewhere(QString::fromLocal8Bit(tap->path)) && !tape_carriable(comp);
}

// the file in memory, with the images the machine has in linked by name; carry:
// the tape and the disks inside it too, the disks as the drives hold them; plain: no
// folder of this side's named
static int build_szx(Computer* comp, szxBuf* b, bool carry = false, bool plain = false) {
	QByteArray tape;
	QByteArray disk[4];
	const char* dptr[4];
	auto link = [plain](const char* raw) {
		const QString path = QString::fromLocal8Bit(raw);
		return (plain && !path.isEmpty()) ? link_plain(path) : QDir::toNativeSeparators(path).toLocal8Bit();
	};
	Tape* tap = comp->tape;
	const bool deck = plain && tape_deck_only(comp);
	if (tap->path && *tap->path && tap->blkCount)
		tape = link(tap->path);
	else if (deck)
		tape = link_plain("new tape.tap");
	for (int i = 0; i < 4; i++) {
		Floppy* flp = comp->dif->flp[i];
		if (flp->insert && flp->path)
			disk[i] = link(flp->path);
		else if (flp->insert && plain)		// made here and not saved yet: guests are to have it too
			disk[i] = link_plain((comp->dif->type == DIF_P3DOS) ? "new disk.dsk" : "new disk.trd");
		dptr[i] = disk[i].isEmpty() ? NULL : disk[i].constData();
	}
	QByteArray tbytes;
	szxCarry tc;
	szxCarry dc[4];
	memset(&tc, 0, sizeof(tc));
	memset(dc, 0, sizeof(dc));
	int foreign = 0;	// names a file from elsewhere gave: so they stay after a load of this one
	int nameless = 0;	// ...of those, made up here: with no file its link leads nowhere, so carried whatever is asked
	for (int slot = 0; slot < 5; slot++) {
		if (media_foreign(comp, slot)) foreign |= 1 << slot;
		if (media_nameless(comp, slot)) nameless |= 1 << slot;
	}
	if (carry || ((nameless >> 4) & 1)) {
		QString ext;
		if (deck) {
			size_t len = 0;
			unsigned char* raw = tape_pack(tap, &len);
			if (raw) tbytes = QByteArray((const char*)raw, (int)len);
			free(raw);
			ext = TAPE_DECK_EXT;
		} else if (!tape.isEmpty()) {
			tbytes = carry_tape(comp, &ext);
		}
		if (!tbytes.isEmpty()) {
			tc.data = (const unsigned char*)tbytes.constData();
			tc.size = tbytes.size();
			strncpy(tc.ext, ext.toLatin1().constData(), sizeof(tc.ext) - 1);
		}
	}
	int plus3 = comp->dif && (comp->dif->type == DIF_P3DOS);
	for (int i = 0; (i < 4) && comp->dif && ((comp->dif->type == DIF_BDI) || (plus3 && (i < 2))); i++) {
		if (!dptr[i] || !(carry || ((nameless >> i) & 1))) continue;
		Floppy* flp = comp->dif->flp[i];
		dc[i].data = plus3 ? dsk_build(flp, &dc[i].size)
			: udi_build_as(flp, plain ? flp_live_cyls(flp) : flp_save_cyls(flp), flp_save_sides(flp), &dc[i].size);
		strcpy(dc[i].ext, plus3 ? "dsk" : "udi");
	}
	szx_set_carry(&tc, dc);
	szx_set_links(tape.isEmpty() ? NULL : tape.constData(), dptr);
	szx_set_foreign(foreign, nameless);
	szx_set_machine(conf.macId.c_str());
	szx_set_plain_card(plain);
	int res = szx_build(comp, b);
	szx_set_plain_card(0);
	szx_set_links(NULL, NULL);
	szx_set_carry(NULL, NULL);
	szx_set_foreign(0, 0);
	for (int i = 0; i < 4; i++)
		free((void*)dc[i].data);
	return res;
}

// whether a snapshot saved through the table carries its media: save_file decides
static bool saveCarry = false;

static int save_szx(Computer* comp, const char* name, int drv) {
	szxBuf b;
	int res = build_szx(comp, &b, saveCarry);
	if (res == ERR_OK)
		res = szx_write(&b, name);
	return res;
}

// A .nex or .snx is started as on the machine: NextZXOS boots from the card, and on its
// command line .cd goes into the file's folder and NEXLOAD or SPECTRUM starts it - the
// program finds its own files, and an open file handle, where it expects them. Whatever
// card the user has in, image or folder, there or not, it starts on a card of its own:
// System/Next as its release has it (sn_system_dir), never written, with the program's
// folder put in its root - what the program saves there goes beside it on the host. A
// snapshot or a file out of a collection (PIN_MAX, pin_bytes()) goes alone, all of it in memory.
// a node of a folder card by its name, without case as the guest sees it; -1 if none
static int vf_child(vFat* vf, int dir, const char* name) {
	for (int i = (dir >= 0) ? vf->node[dir].child : -1; i >= 0; i = vf->node[i].next) {
		if (!QString::compare(QString::fromUtf8(vf->node[i].name), QString::fromUtf8(name), Qt::CaseInsensitive)) return i;
	}
	return -1;
}

// the card's 8.3 name of a node, as the guest lists it: NAME.EXT
static QString vf_short(vFat* vf, int i) {
	QString sn = QString::fromLatin1(vf->node[i].sname, 8).trimmed();
	QString ext = QString::fromLatin1(vf->node[i].sname + 8, 3).trimmed();
	return ext.isEmpty() ? sn : sn + "." + ext;
}

// a name as the keyboard types it, empty if it cannot be
static QByteArray nex_typed(const QString& name) {
	QByteArray own = name.toLatin1();
	return ((name.toUtf8() == own) && autostart_nex_word(own.constData())) ? own : QByteArray();
}

// The program is typed in by its names, read off the card made for it before that card goes
// in: each folder on the way and the file by its own where the keyboard types it, else by the
// card's 8.3 one (a space, a letter it has not got) - all by 8.3 when the long ones are too
// many keys. *cd: the path .cd takes from the card's root down rel to the program's folder,
// *file the name NEXLOAD (snx: SPECTRUM) takes there; rooted: cd starts with /. ERR_CANT_OPEN when a folder or the file
// is not on the card (a card cut short), ERR_NEX_NAME when no name of it can be typed
static int nex_names(vFat* vf, const QString& rel, bool rooted, const QFileInfo& inf, int snx, QByteArray* cd, QByteArray* file) {
	QStringList parts = rel.split('/', X_SkipEmptyParts);
	QByteArray want = inf.fileName().toUtf8();
	for (int shortOnly = 0; shortOnly < 2; shortOnly++) {
		int node = 0;
		cd->clear();
		foreach(QString part, parts) {
			node = vf_child(vf, node, part.toUtf8().constData());
			if (node < 0) return ERR_CANT_OPEN;
			QByteArray own = shortOnly ? QByteArray() : nex_typed(part);
			*cd += "/" + (own.isEmpty() ? vf_short(vf, node).toLatin1() : own);
		}
		if (cd->isEmpty()) *cd = "/";
		else if (!rooted) *cd = cd->mid(1);	// from the root, where NextZXOS starts
		// the file by its exact name, else without case (GAME.NEX given, game.nex on disk)
		int f = vf->node[node].child;
		while ((f >= 0) && (vf->node[f].isdir || (want != vf->node[f].name)))
			f = vf->node[f].next;
		for (int i = (f < 0) ? vf->node[node].child : -1; (i >= 0) && (f < 0); i = vf->node[i].next) {
			if (!vf->node[i].isdir && !QString::compare(QString::fromUtf8(vf->node[i].name), inf.fileName(), Qt::CaseInsensitive)) f = i;
		}
		if (f < 0) return ERR_CANT_OPEN;
		QString name = QString::fromUtf8(vf->node[f].name);
		QByteArray own = name.toLatin1();
		if (!shortOnly && (name.toUtf8() == own) && autostart_nex_can(cd->constData(), own.constData(), snx)) {
			*file = own;
			return ERR_OK;
		}
		*file = vf_short(vf, f).toLatin1();
		if (autostart_nex_can(cd->constData(), file->constData(), snx)) return ERR_OK;
	}
	return ERR_NEX_NAME;
}

// the System/Next folder the program's folder is in, in the program's spelling; empty if
// none. Any release counts (an older one, a junction to it): its files are never written.
// sysnext/ beside the program only as the one it starts from (sys): it may be the user's card
static QString nex_system_above(const QString& folder, const QString& sys) {
	QString sysReal = sys.isEmpty() ? QString() : vfat_real_dir(sys);
	QDir d(folder);
	do {
		QString p = d.absolutePath();
		if ((!sysReal.isEmpty() && (vfat_real_dir(p) == sysReal)) || sn_system_is(p, false)) return p;
	} while (d.cdUp());
	return QString();
}

// The folder goes with the program for what it reads beside it (res/, data/ and the like),
// but not a collection: one of more entries than PIN_MAX puts the program's file on alone, and
// on opening one of more bytes than pin_bytes(). A snapshot's whole folder stays whole
#define PIN_MAX		2000
#define PIN_BYTES	(128LL << 20)
#define PIN_LEAST	(64LL << 20)		// pin_bytes() is never less, however big System/Next is

// why dir's tree is too big to go whole, for the log; empty if it is not. The walk stops at
// the first limit passed. most: in bytes, 0 for no limit on them
static QString pin_huge(const QString& dir, qint64 most) {
	qint64 bytes = 0;
	int n = 0;
	vfat_walk(dir, [&](const vfatEntry& ent) {
		n++;
		if (!ent.dir) bytes += ent.size;
		return (n <= PIN_MAX) && (!most || (bytes <= most));
	});
	if (n > PIN_MAX) return QString("the folder holds over %0 entries").arg(PIN_MAX);
	if (most && (bytes > most)) return QString("the folder holds over %0 MB").arg(most >> 20);
	return QString();
}

// the most a program's folder may hold to go whole beside System/Next in sys: the card stays
// within the 256 MB netplay sends, less 16 MB for the FAT and for clusters part full
static qint64 pin_bytes(const QString& sys) {
	qint64 left = (qint64)NPC_PARTS_MAX * NPC_PART_BYTES - (16LL << 20);
	vfat_walk(sys, [&](const vfatEntry& ent) {
		if (!ent.dir) left -= (ent.size + 4095) & ~4095LL;	// whole 4K clusters
		return left > PIN_LEAST;
	});
	return qBound(PIN_LEAST, left, PIN_BYTES);
}

// dir put on the card as name, whole or with only that file of it (none if empty), and
// said in the log with why
static bool pin_put(Computer* comp, const QString& dir, const QString& name, const QString* only, const QString& why) {
	int n = 0;
	if (!sdc_mount_over(comp->sdc, dir, name, only, &n)) return false;
	QString what = !only ? QString("%0 put on the card as /%1, %2 entries").arg(dir, name, QString::number(n))
		: (only->isEmpty() || !n) ? QString("%0 put on the card as an empty /%1").arg(dir, name)
		: QString("%0 put on the card alone as /%1").arg(QDir(dir).filePath(*only), name);
	if (!why.isEmpty()) what += ": " + why;
	xlog(XLG_FILE, XLL_INFO, "next: %s", what.toUtf8().constData());
	return true;
}

// a Yes or No about what a file being opened names, No unless said otherwise
static bool file_ask(const char* title, const QString& text) {
	int held = pause_has(PR_FILE);
	pause_add(PR_FILE);
	QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Yes | QMessageBox::No, fileDlgParent);
	box.setTextFormat(Qt::PlainText);	// the names in it are the file's own
	box.setDefaultButton(QMessageBox::No);
	const bool yes = (box.exec() == QMessageBox::Yes);
	if (!held) pause_del(PR_FILE);
	return yes;
}

// A card or a folder the snapshot names goes on only if the user says so: a file from
// elsewhere may name any file or folder of theirs, and the program in it writes to the card.
// Asked once a load (asked: -1 not yet), of the card, the folder, or both; a run with no
// window, and a load not to ask of (ask), put them on
static bool card_ask(int* asked, bool ask, const QString& card, const QString& folder) {
	if (*asked < 0) {
		if (as_headless || !ask) {
			*asked = 1;
		} else {
			QString c = QDir::toNativeSeparators(card);
			QString f = QDir::toNativeSeparators(folder);
			QString text = card.isEmpty() ? QString("This snapshot adds the folder \"%0\" to the SD card.").arg(f)
				: folder.isEmpty() ? QString("This snapshot uses the SD card \"%0\".").arg(c)
				: QString("This snapshot uses the SD card \"%0\" and the folder \"%1\".").arg(c, f);
			text += "\nAllow it? The program in the snapshot can change the files there.";
			*asked = file_ask("SZX snapshot", text) ? 1 : 0;
		}
		if (!*asked) {
			QString what = card.isEmpty() ? "folder " + folder : folder.isEmpty() ? "card " + card : "card " + card + " and folder " + folder;
			xlog(XLG_FILE, XLL_INFO, "szx: the snapshot's %s left out, the user said no", what.toUtf8().constData());
		}
	}
	return *asked == 1;
}

static bool net_ask(const char* title, const char* what, const QString& path) {
	if (as_headless) return true;
	const QString name = QDir::toNativeSeparators(path);
	const bool yes = file_ask(title, QString("%0:\n%1\n\nOpen it? Choose Yes only if you know that computer.").arg(what, name));
	if (!yes) xlog(XLG_FILE, XLL_INFO, "%s: %s not opened, the user said no", title, name.toUtf8().constData());
	return yes;
}

bool szx_net_ask(const QString& path) {
	return net_ask("SZX snapshot", "This snapshot uses an image on another computer", path);
}

bool session_net_ask(const QString& path) {
	return net_ask("Debugger session", "This session uses an image on another computer", path);
}

bool script_net_ask(const QString& path) {
	return net_ask("Script", "This script opens a file on another computer", path);
}

static QSet<QString> rzxNetYes;		// the shares the user let recordings open snapshots from

static int rzx_name_ok(const char* rzx, const char* snap) {
	QString where;
	if (as_headless || szx_is_trusted()) return 1;
	const int verdict = szx_net_verdict(QString::fromLocal8Bit(snap), QString::fromLocal8Bit(rzx), &where);
	return (verdict == NETV_OPEN) || ((verdict == NETV_ASK) && rzxNetYes.contains(szx_net_share(where)));
}

static const bool rzxNameCheck = (rzx_set_name_check(rzx_name_ok), true);

static PathWays* diskWays = nullptr;		// on the window's thread, as every save from a disk

DiskSaving::DiskSaving(const QString& dir) : ways(dir) {
	diskWays = &ways;
}

DiskSaving::~DiskSaving() {
	diskWays = nullptr;
}

// a file saved from a disk is not written through a link of its name to a computer the user does not go to
static int disk_save_away(const char* dir, const char* path) {
	const QString file = QString::fromLocal8Bit(path);
	return diskWays ? diskWays->leftOut(file) : path_left_out(QString::fromLocal8Bit(dir), file);
}

static const bool diskHostCheck = (disk_set_host_check(disk_save_away), true);

// The file rzx.c would open for a snapshot's name, if the user is to be asked about it first:
// the name itself, or the one beside the recording. "" - nothing to ask
static QString rzx_net_which(const QString& rzx, const QString& name) {
	const QString beside = QFileInfo(rzx).dir().filePath(szx_last_part(name));
	auto okay = [&rzx](const QString& one) {return rzx_name_ok(rzx.toLocal8Bit().constData(), one.toLocal8Bit().constData()) != 0;};
	auto there = [](const QString& one) {return !szx_shortcut(one) && QFileInfo::exists(one);};
	if (!okay(name)) return (okay(beside) && there(beside)) ? QString() : name;
	return (there(name) || okay(beside)) ? QString() : beside;
}

bool rzx_net_ask(const QString& path) {
	if (!path.endsWith(".rzx", Qt::CaseInsensitive)) return true;
	QString err;
	const QString local = arc_local(path, &err);
	const QByteArray raw = local.toLocal8Bit();
	rzxInfo inf;
	bool ok = true;
	if (!local.isEmpty() && (rzx_info(raw.constData(), &inf, 0) == ERR_OK)) {
		for (int i = 0; (i < inf.count) && ok; i++) {
			const rzxBlock* blk = &inf.blk[i];
			if ((blk->id != 0x30) || !(blk->flags & 1)) continue;
			const QString name = rzx_net_which(local, QString::fromLocal8Bit(blk->text));
			if (name.isEmpty()) continue;
			QString where;
			if (szx_net_verdict(name, local, &where) == NETV_BROKEN) {
				xlog(XLG_FILE, XLL_WARN, "rzx: %s goes through a link that cannot be read, not opened", name.toUtf8().constData());
				continue;
			}
			ok = net_ask("RZX recording", "This recording uses a snapshot on another computer", where);
			if (ok) rzxNetYes.insert(szx_net_share(where));
		}
		rzx_info_free(&inf);
	}
	return ok;
}

// the card is not what it was when the snapshot was saved
static bool card_changed(Computer* comp, const szxCard* c) {
	bool changed = c->print && (sdc_dir_print(comp->sdc) != c->print);
	if (changed) xlog(XLG_FILE, XLL_WARN, "szx: the SD card is not as it was when the snapshot was saved");
	return changed;
}

// The Next's SD card a snapshot ran from: in, as the file names it, with the folder of a
// program from elsewhere put back on it under its name - a program's own card, System/Next
// with that folder, made again as opening the program makes it; then whether the card still
// reads as it did. NextZXOS keeps what it read of the card in memory - open files, where they
// are - so on another card, or one written since, the program may read the wrong things.
// Told on the screen, not refused and not in a box: the user may know better.
bool szx_card_put(Computer* comp, const szxCard* c, bool load, const QString& snap, bool ask) {
	if (!c->on) return false;
	QString path = QString::fromLocal8Bit(c->path);
	auto same = [comp, &path]() {
		return comp->sdc->image && (QFileInfo(QString::fromLocal8Bit(comp->sdc->image)).canonicalFilePath() == QFileInfo(path).canonicalFilePath());
	};
	int asked = -1;		// card_ask's answer
	const QString pinned = c->pins ? QString::fromUtf8(c->pin[0].host) : QString();
	if (ask && (szx_shortcut(path) || szx_shortcut(pinned))) {
		xlog(XLG_FILE, XLL_WARN, "szx: the SD card or its folder is a shortcut, not put in");
		return card_changed(comp, c);
	}
	if (ask && (arc_not_file(path) || arc_not_file(pinned))) {
		xlog(XLG_FILE, XLL_WARN, "szx: the SD card or its folder is a device, not put in");
		return card_changed(comp, c);
	}
	// a network name is not even looked at before the user says so
	// - in a save of ours either (no file: this machine as it was a moment ago)
	QString where, pinWhere;
	const int verdict = szx_net_verdict(path, snap, &where);
	const int pinVerdict = szx_net_verdict(pinned, snap, &pinWhere);
	if (ask || (!snap.isEmpty() && !szx_is_trusted())) {
		if ((verdict == NETV_BROKEN) || (pinVerdict == NETV_BROKEN)) {
			xlog(XLG_FILE, XLL_WARN, "szx: the SD card or its folder goes through a link that cannot be read, not put in");
			return card_changed(comp, c);
		}
		if (((verdict == NETV_ASK) || (pinVerdict == NETV_ASK)) && !(load && card_ask(&asked, true, where, pinWhere)))
			return card_changed(comp, c);
	}
	// a program's own card (said so since; before, a card with a folder put on in a release),
	// made again with the user's set aside: with the folder, or - a program inside System/Next
	// that ran on it with nothing put on - bare
	bool own = c->own || (c->pins && sn_system_is(path));
	bool sys = own && c->pins;
	bool bare = own && !c->pins;
	const bool baseFirst = c->baseFirst;
	vFat* in = comp->sdc->vfat;
	const bool laid = in && (!in->baseFirst == !baseFirst);		// the card in, as this one was laid out
	if (load && bare && !(same() && xm_next_launch_in() && laid && !in->home) && card_ask(&asked, ask, path, QString())) {
		if (xm_next_launch(QFileInfo(snap).fileName(), path, QString(), QString(), NULL, NULL, nullptr, baseFirst))
			xlog(XLG_FILE, XLL_INFO, "szx: the program's own card, System/Next from %s", c->path);
		else
			xlog(XLG_FILE, XLL_WARN, "szx: the program's own card could not be made, System/Next from %s", c->path);
	} else if (load && !same() && !sys) {
		if (QFileInfo::exists(path)) {
			// a folder card's program folder goes on with it (below): one question for both
			QString pin;
			if (c->pins && QFileInfo(path).isDir()) {
				QFileInfo hinf(QString::fromUtf8(c->pin[0].host));
				pin = hinf.isFile() ? hinf.absolutePath() : hinf.absoluteFilePath();
			}
			if (card_ask(&asked, ask, path, pin)) {
				xm_next_put_card(path);
				xlog(XLG_FILE, XLL_INFO, "szx: SD card %s", c->path);
			}
		} else {
			xlog(XLG_FILE, XLL_WARN, "szx: SD card %s not found", c->path);
		}
	}
	// the folder a program from elsewhere ran in, put on the card again by the same rule
	// (one at a time, as opening one does); one named by a file holds that file alone
	if (load && c->pins && (sys || (same() && comp->sdc->vfat))) {
		QFileInfo hinf(QString::fromUtf8(c->pin[0].host));
		QString name = QString::fromUtf8(c->pin[0].name);
		bool alone = hinf.isFile();
		QString dir = alone ? hinf.absolutePath() : hinf.absoluteFilePath();
		QString file = alone ? hinf.fileName() : QString();
		vFat* vf = comp->sdc->vfat;
		int node = (vf && same() && (!sys || (laid && xm_next_launch_in()))) ? vf_child(vf, 0, c->pin[0].name) : -1;
		bool there = (node >= 0) && vf->node[node].pinned && vf->node[node].hroot
			&& (QFileInfo(QString::fromUtf8(vf->node[node].hroot)).canonicalFilePath() == QFileInfo(dir).canonicalFilePath());
		// a folder is there as the rule put it, whole or empty; a file, with that file in it
		if (there) {
			int f = vfat_pin_file(vf, node);
			there = alone ? ((f >= 0) && (file == QString::fromUtf8(vf->node[f].name)))
				: (!vf->node[node].cut || (vf->node[node].child < 0));
		}
		bool gone = !there && !alone && !hinf.isDir();
		if (gone) xlog(XLG_FILE, XLL_WARN, "szx: %s, the program's folder or file, not found", c->pin[0].host);
		if (!there && (!gone || sys) && card_ask(&asked, ask, sys ? path : QString(), dir)) {
			QString why = (!alone && !gone) ? pin_huge(dir, 0) : QString();
			bool cut = alone || gone || !why.isEmpty();
			// System/Next with nothing of the program's when it is gone: an empty folder in its place
			bool ok = sys ? xm_next_launch(alone ? file : QFileInfo(dir).fileName(), path, dir, name, cut ? &file : NULL, NULL, nullptr, baseFirst)
				: pin_put(comp, dir, name, cut ? &file : NULL, why);
			if (!ok) xlog(XLG_FILE, XLL_WARN, "szx: the program's folder %s could not go on the card", c->pin[0].host);
			else if (sys) xlog(XLG_FILE, XLL_INFO, "szx: the program's own card, System/Next from %s", c->path);
		}
	}
	return card_changed(comp, c);
}

// mac: only asked, before the switch to that machine (empty: the one here): what it would be
// refused for, nothing put in
static int load_next(Computer* comp, const char* name, int snx, const std::string* mac = NULL) {
	if (!mac && (comp->hw->id != HW_ZXNEXT)) return ERR_NEX_HW;
	QFileInfo inf(QString::fromLocal8Bit(name));
	QString err;
	QString sys = sn_system_dir(&err, mac ? *mac : std::string());
	QString here = nex_system_above(inf.absolutePath(), sys);
	if (sys.isEmpty() && here.isEmpty()) {
		xlog(XLG_FILE, XLL_WARN, "next: %s", err.toUtf8().constData());
		return ERR_NEX_SYSTEM;
	}
	// The lines that start the program are found on the card made for it before that card goes
	// in: when they cannot be typed, the card in - and a program running from it - stays as it
	// is. Then off and on: the card changes under the machine, which a soft reset does not tell -
	// NextZXOS's disk layer keeps in memory what it read of the old one, and the program's folder
	// is not found ("No such file or dir").
	QByteArray cd, typed;
	int res = ERR_OK;		// ...what the card made said: ERR_OK when it was not asked (not read)
	bool asked = false;
	auto names = [&](const QString& rel, bool rooted) {
		return [&, rel, rooted](vFat* vf) {
			res = nex_names(vf, rel, rooted, inf, snx, &cd, &typed);
			asked = true;
			return !mac && (res == ERR_OK);
		};
	};
	auto refused = [&]() {
		if (res == ERR_NEX_NAME)
			xlog(XLG_FILE, XLL_WARN, "next: no name of %s or of its folders can be typed in NextZXOS; the card in stays",
				inf.absoluteFilePath().toUtf8().constData());
		else
			xlog(XLG_FILE, XLL_WARN, "next: %s is not on the card made for it; the card in stays", inf.absoluteFilePath().toUtf8().constData());
		return res;
	};
	auto start = [&]() {
		xm_power_cycle(false);
		vFat* vf = comp->sdc->vfat;
		// a card nobody has booted yet runs its welcome pages until they are turned off
		// with D, which this card does not keep
		int welcome = (vf_child(vf, vf_child(vf, 0, "nextzxos"), "autoexec.1st") >= 0) ? 1 : 0;
		return autostart_arm_nex(comp, cd.constData(), typed.constData(), welcome, snx, 1) ? ERR_OK : ERR_NEX_NAME;
	};
	// a program inside System/Next itself starts where it is, on that card with nothing of its
	// own put on: what it writes stays in memory, as System/Next is never written
	if (!here.isEmpty()) {
		QString rel = QDir(here).relativeFilePath(inf.absolutePath());
		if (rel == ".") rel.clear();
		// that card leaves out names with a dot first, unless it is laid out as before 2027.2
		const bool dot = ('/' + rel + '/' + inf.fileName()).contains("/.");
		if (!xm_next_launch(inf.fileName(), here, QString(), QString(), NULL, NULL, names(rel, true), !dot)) {
			if (res != ERR_OK) return refused();
			if (asked) return ERR_OK;
			xlog(XLG_FILE, XLL_WARN, "next: %s cannot be read", here.toUtf8().constData());
			return ERR_CANT_OPEN;
		}
		xlog(XLG_FILE, XLL_INFO, "next: a card of its own, System/Next from %s, the program in it at /%s (.cd %s)",
			here.toUtf8().constData(), rel.toUtf8().constData(), cd.constData());
		return start();
	}
	// the folder's name, as the keyboard types it, and one System/Next's root has not got
	QString base;
	foreach(QChar c, inf.absoluteDir().dirName().toLower()) {
		if (((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')) || (c == '_') || (c == '-')) base += c;
	}
	base = base.left(20);
	if (base.isEmpty()) base = "nex";
	QStringList taken = QDir(sys).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
	QString dir = base;
	for (int i = 2; taken.contains(dir, Qt::CaseInsensitive); i++)
		dir = base + QString::number(i);
	// a .sna or .z80 is loaded whole and reads nothing beside it
	QString ext = inf.suffix().toLower();
	QString file = inf.fileName();
	QString why = ((ext == "sna") || (ext == "z80")) ? QString("a snapshot reads nothing beside it")
		: pin_huge(inf.absolutePath(), pin_bytes(sys));
	int n = 0;
	if (!xm_next_launch(file, sys, inf.absolutePath(), dir, why.isEmpty() ? NULL : &file, &n, names(dir, false))) {
		if (res != ERR_OK) return refused();
		if (asked) return ERR_OK;
		xlog(XLG_FILE, XLL_WARN, "next: %s cannot be read", sys.toUtf8().constData());
		return ERR_CANT_OPEN;
	}
	QString what = why.isEmpty() ? QString("%0 put on as /%1, %2 entries").arg(inf.absolutePath(), dir, QString::number(n))
		: QString("%0 put on alone as /%1: %2").arg(inf.absoluteFilePath(), dir, why);
	xlog(XLG_FILE, XLL_INFO, "next: a card of its own, System/Next from %s; %s", sys.toUtf8().constData(), what.toUtf8().constData());
	return start();
}

static int load_nex(Computer* comp, const char* name, int drv) {
	return load_next(comp, name, 0);
}

// a .snx is a .sna that NextZXOS loads with the Next left as it is (no 48K/128K
// modes) and the file left open for the program
static int load_snx(Computer* comp, const char* name, int drv) {
	return load_next(comp, name, 1);
}

// a .sna or .z80 on the Next goes the same way: its power-on boots the firmware over
// anything put into memory, and SPECTRUM is how NextZXOS opens one
static int load_sna(Computer* comp, const char* name, int drv) {
	return (comp->hw->id == HW_ZXNEXT) ? load_next(comp, name, 1) : loadSNA(comp, name, drv);
}

static int load_z80(Computer* comp, const char* name, int drv) {
	return (comp->hw->id == HW_ZXNEXT) ? load_next(comp, name, 1) : loadZ80(comp, name, drv);
}

static xFileTypeInfo ft_tab[] = {
	{FL_SNA, 0, ".sna", "*.sna", load_sna, saveSNA, "SNA snapshot"},
	{FL_Z80, 0, ".z80", "*.z80", load_z80, saveZ80, "Z80 snapshot"},
	{FL_SZX, 0, ".szx", "*.szx", loadSZX, save_szx, "SZX snapshot"},
	{FL_SPG, 0, ".spg", "*.spg", loadSPG, NULL, "SPG snapshot"},
	{FL_NEX, 0, ".nex", "*.nex", load_nex, NULL, "NEX program"},
	{FL_SNX, 0, ".snx", "*.snx", load_snx, NULL, "SNX snapshot"},
	{FL_TAP, 0, ".tap", "*.tap", loadTAP, saveTAP, "TAP tape image"},
	{FL_TZX, 0, ".tzx", "*.tzx", loadTZX, NULL, "TZX tape image"},
	{FL_PZX, 0, ".pzx", "*.pzx", loadPZX, NULL, "PZX tape image"},
	{FL_WAV, 0, ".wav", "*.wav", loadWAV, save_wav, "WAV recording"},
	{FL_SCL, 1, ".scl", "*.scl", loadSCL, saveSCL, "SCL disk image"},
	{FL_TRD, 1, ".trd", "*.trd", loadTRD, saveTRD, "TRD disk image"},
	{FL_TD0, 1, ".td0", "*.td0", loadTD0, NULL, "TD0 disk image"},
	{FL_FDI, 1, ".fdi", "*.fdi", loadFDI, NULL, "FDI disk image"},
	{FL_UDI, 1, ".udi", "*.udi", loadUDI, saveUDI, "UDI disk image"},
	{FL_DSK, 1, ".dsk", "*.dsk", loadDSK, saveDSK, "DSK disk image"},
	{FL_HFE, 1, ".hfe", "*.hfe", loadHFE, saveHFE, "HFE disk image"},
	{FL_HOBETA, 0, ".$", "*.$?", loadHobeta, NULL, "Hobeta file"},
	{FL_SLT_ROM, 0, ".rom", "*.rom", loadSlot, NULL, "Cartridge image"},
	{FL_SLT_BIN, 0, ".bin", "*.bin", loadSlot, NULL, "Cartridge image"},
	{FL_IMA, 1, ".ima", "*.ima", load_ima, NULL, "1.44 FDD image"},
	{FL_PCIMG, 1, ".img", "*.img", load_ima, NULL, "1.44 FDD image"},
	{FL_RZX, 0, ".rzx", "*.rzx", loadRZX, NULL, "RZX playback"},
	{FL_SCR, 0, ".scr", "*.scr *.$c *.atr *.attr *.gsc *.ch$ *.ch- *.chr$ *.mlt *.mc", loadSCR, NULL, "ZX screen"},
	{FL_POK, 0, ".pok", "*.pok", NULL, NULL, "Cheats"},
	{FL_RAW, 0, NULL, "*", loadRaw, NULL, "RAW file to TR-DOS disk"},			// * for all files; *.* for all files that have extension
	{0, 0, NULL, NULL, NULL, NULL, NULL}
};

static xFileTypeInfo ft_sltraw = {FL_SLT_BIN, 0, NULL, NULL, loadSlot, NULL, "RAW cartridge image"};
static xFileTypeInfo ft_raw = {FL_RAW, 0, NULL, NULL, loadRaw, NULL, "RAW file to disk A"};
// picked as a screen: a .$c too
static xFileTypeInfo ft_scr = {FL_SCR, 0, NULL, NULL, loadSCR, NULL, "ZX screen"};
static xFileTypeInfo ft_dum = {FL_NONE, 0, NULL, NULL, NULL, NULL, "Dummy entry"};

#define DISK_TYPES FL_SCL, FL_TRD, FL_TD0, FL_FDI, FL_UDI, FL_DSK, FL_HFE, FL_IMA, FL_PCIMG, FL_HOBETA, 0

// 3rd parameter
// < 0 : allways on
// 0..3 : disk (must be inserted for save)
// 4 : tape (block count > 0)
static xFileGroupInfo fg_tab[] = {
	{FG_SNAPSHOT, ".szx", -1, "Snapshot", NULL, {FL_SZX, FL_SNA, FL_Z80, FL_SPG, FL_NEX, FL_SNX, 0}},
	{FG_TAPE, ".tap", 4, "Tape", NULL, {FL_TAP, FL_TZX, FL_PZX, FL_WAV, 0}},
	// before the drives: a filter's group is the last name it starts with
	{FG_DISKS, ".trd", 0, "Disk", NULL, {DISK_TYPES}},
	{FG_DISK_A, ".trd", 0, "Disk A", NULL, {DISK_TYPES}},
	{FG_DISK_B, ".trd", 1, "Disk B", NULL, {DISK_TYPES}},
	{FG_DISK_C, ".trd", 2, "Disk C", NULL, {DISK_TYPES}},
	{FG_DISK_D, ".trd", 3, "Disk D", NULL, {DISK_TYPES}},
	{FG_SCREEN, "", -1, "Screen", &ft_scr, {FL_SCR, 0}},
	{FG_RAW, "", 0, "RAW file to disk", &ft_raw, {FL_RAW, 0}},
	{FG_IF2_ROM, "", -1, "Cartridge image", &ft_sltraw, {FL_SLT_ROM, FL_SLT_BIN, 0}},
	{FG_RZX, "", -1, "RZX playback", NULL, {FL_RZX, 0}},
	{FG_POK, "", -1, "Cheats", NULL, {FL_POK, 0}},
	{0, "", -1, NULL, NULL, {0}}
};

static xFileGroupInfo fg_dum = {0, "", -1, NULL, NULL, {0}};

// a wav is a recording of the tape, not its image: saved only as an export
static bool ft_export(const xFileTypeInfo* inf) {
	return inf && (inf->id == FL_WAV);
}

static xFileHWInfo fh_tab[] = {
	{FH_SPECTRUM, {FG_SNAPSHOT, FG_TAPE, FG_DISKS, FG_DISK_A, FG_DISK_B, FG_DISK_C, FG_DISK_D, FG_SCREEN, FG_RAW, FG_RZX, FG_IF2_ROM, FG_POK, 0}},
	{FH_ALF, {FG_IF2_ROM, FG_SNAPSHOT, 0}},
	{FH_SLOTS, {FG_IF2_ROM, 0}},
	{FH_DRIVE_A, {FG_DISK_A, FG_RAW, 0}},
	{FH_DRIVE_B, {FG_DISK_B, FG_RAW, 0}},
	{FH_DRIVE_C, {FG_DISK_C, FG_RAW, 0}},
	{FH_DRIVE_D, {FG_DISK_D, FG_RAW, 0}},
	{0, {0}}
};

static xFileHWInfo hw_tab[] = {
	{FH_SPECTRUM, {HW_ATM1, HW_ATM2, HW_P1024, HW_PENT, HW_PENTEVO, HW_PHOENIX, HW_PLUS2A, HW_PLUS3, HW_PROFI, HW_PROFI3, HW_SCORP, HW_SCORPTP, HW_TSLAB, HW_ZX48, HW_ZX128, HW_ZXNEXT, HW_ROBIK, 0}},
	{FH_ALF, {HW_ALF, 0}},
	{0, {0}}
};

int detect_hw_id(int hwid) {
	int i = 0;
	int x;
	int id = 0;
	while (hw_tab[i].id > 0) {
		x = 0;
		while (hw_tab[i].child[x] > 0) {
			if (hw_tab[i].child[x] == hwid)
				id = hw_tab[i].id;
			x++;
		}
		i++;
	}
	return id;
}

xFileHWInfo* file_find_hw(int id) {
	int i = 0;
	while ((fh_tab[i].id > 0) && (fh_tab[i].id != id))
		i++;
	return &fh_tab[i];
}

xFileGroupInfo* file_find_group(int id) {
	int i = 0;
	while ((fg_tab[i].id > 0) && (fg_tab[i].id != id))
		i++;
	return &fg_tab[i];
}

xFileGroupInfo* file_detect_grp(QString flt) {
	int i = 0;
	xFileGroupInfo* inf = &fg_dum;
	while (fg_tab[i].id > 0) {
		if (flt.startsWith(fg_tab[i].name, Qt::CaseInsensitive))
			inf = &fg_tab[i];
		i++;
	}
	return inf;
}

xFileTypeInfo* file_find_type(int id) {
	int i = 0;
	while ((ft_tab[i].id > 0) && (ft_tab[i].id != id))
		i++;
	return &ft_tab[i];
}

xFileTypeInfo* file_detect_type(QString flt) {
	int i = 0;
	xFileTypeInfo* inf = &ft_dum;
	while (ft_tab[i].id > 0) {
		if (flt.startsWith(ft_tab[i].name, Qt::CaseInsensitive)) {
			inf = &ft_tab[i];
		}
		i++;
	}
	return inf;
}

// a type's file by the name's end; a Hobeta's is "$" and the type of its own
static bool ft_fits(const xFileTypeInfo* inf, const QString& path) {
	if (inf->id == FL_HOBETA) return QFileInfo(path).suffix().startsWith('$');
	if ((inf->id == FL_SCR) && zxpic_ext(path.toStdString())) return true;
	return inf->ext && path.endsWith(inf->ext, Qt::CaseInsensitive);
}

bool file_known_ext(const QString& name) {
	for (const xFileTypeInfo* inf = ft_tab; inf->id > 0; inf++)
		if (ft_fits(inf, name)) return true;
	return arc_type(name) != ARC_NONE;
}

int file_image_group(const QString& path) {
	for (int id : {FG_TAPE, FG_DISKS}) {
		const xFileGroupInfo* grp = file_find_group(id);
		for (int i = 0; grp->child[i] != 0; i++)
			if (ft_fits(file_find_type(grp->child[i]), path)) return id;
	}
	return 0;
}

xFileTypeInfo* file_find_hw_ext(int hw, QString path) {
	xFileTypeInfo* inf = NULL;
	xFileHWInfo* hwinf;
	xFileGroupInfo* fginf;
	xFileTypeInfo* ftinf;
	int ig;
	int iz;
	hw = detect_hw_id(hw);
	if (hw != 0) {
		hwinf = file_find_hw(hw);
		ig = 0;
		while ((hwinf->child[ig] != 0) && (inf == NULL)) {
			fginf = file_find_group(hwinf->child[ig]);
			iz = 0;
			while ((fginf->child[iz] != 0) && (inf == NULL)) {
				ftinf = file_find_type(fginf->child[iz]);
				if (ft_fits(ftinf, path)) inf = ftinf;
				iz++;
			}
			ig++;
		}
	}
	return inf;
}

// a Hobeta file of a screen (scr_hobeta_head)
static bool file_hobeta_screen(const QString& path) {
	QString err;
	QFile file(arc_local(path, &err));	// an archive's entry: its unpacked copy
	if (!file.open(QFile::ReadOnly)) return false;
	QByteArray head = file.read(HOB_HEAD_SIZE);
	return (head.size() == HOB_HEAD_SIZE) && scr_hobeta_head((const unsigned char*)head.constData(), file.size());
}

// one of the pictures of zxpic.h by its size: an .img of two screens too, as no disk is that small
static bool file_zxpic_size(const QString& path) {
	QString archive, entry, err;
	qint64 size = -1;
	if (arc_split(path, &archive, &entry)) {	// a large one is not unpacked for it
		if (const QVector<arcEntry>* in = arc_entries(archive, &err))
			for (const arcEntry& one : *in) if (one.name == entry) size = one.size;
	} else {
		size = QFileInfo(path).size();
	}
	return (size >= 0) && zxpic_may_be(path.toStdString(), size);
}

bool file_is_zxpic(const QString& path) {
	return zxpic_ext(path.toStdString()) || file_zxpic_size(path);
}

// what a file opened as id is: the group's own type when it has one (a raw
// file, a cartridge, a screen), otherwise whatever the extension says; a Hobeta
// screen is a screen but through the Disk group
static xFileTypeInfo* file_type_of(Computer* comp, int id, const QString& path) {
	xFileGroupInfo* grp = file_find_group(id);	// not a group: the empty one
	if (grp->fti) return grp->fti;
	xFileTypeInfo* inf = file_find_hw_ext(comp->hw->id, path);
	if (inf && (inf->id == FL_HOBETA) && (id == FG_ALL) && path.endsWith(".$c", Qt::CaseInsensitive)
			&& file_hobeta_screen(path))
		return &ft_scr;
	if (inf && (inf->id == FL_PCIMG) && (id == FG_ALL) && file_zxpic_size(path)) return &ft_scr;
	return inf;
}

static QString allfilt;

// a snapshot format we can write
static bool ft_snap(const xFileTypeInfo* inf) {
	return (inf->id == FL_SZX) || (inf->id == FL_SNA) || (inf->id == FL_Z80);
}

// whether this machine can be saved in that format
static bool snap_can_save(Computer* comp, const xFileTypeInfo* inf) {
	switch (inf->id) {
		case FL_SZX: return szxCanSave(comp);
		case FL_SNA: return snaCanSave(comp);
		case FL_Z80: return z80CanSave(comp);
	}
	return false;
}

// a format's own line in the Save dialog
static QString ft_line(const xFileTypeInfo* inf) {
	return QString(ft_export(inf) ? "%0, export (%1)" : "%0 (%1)").arg(inf->name, inf->filt);
}

QString file_get_type_filter(int id, int sv) {
	QString flt;
	xFileTypeInfo* inf = file_find_type(id);
	if (inf->filt && ((!sv && inf->load) || (sv && inf->save))) {
		flt = QString(inf->filt);
		if (!allfilt.contains(inf->filt) && inf->ext)
			allfilt.append(inf->filt).append(" ");
	}
	return flt;
}

QString file_get_group_filter(Computer* comp, int id, int sv) {
	QStringList flt;
	QStringList own;	// formats with a line each
	QString ftf;
	QString ofl;
	int i;
	xFileGroupInfo* inf = file_find_group(id);
	if (inf->id > 0) {
		if (!sv || (inf->drv < 0) || (sv && !(inf->drv & ~3) && comp->dif->flp[inf->drv & 3]->insert) || ((inf->drv == 4) && comp->tape->blkCount > 0)) {
			i = 0;
			while(inf->child[i] > 0) {
				xFileTypeInfo* tin = file_find_type(inf->child[i++]);
				if (sv && ft_snap(tin) && !snap_can_save(comp, tin)) continue;
				ofl = file_get_type_filter(tin->id, sv);
				if (ofl.isEmpty()) continue;
				if (sv && (ft_snap(tin) || ft_export(tin)))
					own.append(ft_line(tin));
				else
					ftf.append(ofl).append(" ");
			}
			ftf = ftf.trimmed();
			if (!sv && !ftf.isEmpty() && (inf->id != FG_RAW) && (inf->id != FG_POK))
				ftf.append(" " ARC_FILTER);
			if (!ftf.isEmpty())
				flt.append(QString("%0 (%1)").arg(inf->name, ftf));
			flt.append(own);
		}
	}
	return flt.join(";;");
}

QString file_get_hw_filter(Computer* comp, int id, int sv) {
	QStringList flt;
	QString gfl;
	allfilt.clear();
	int i;
	xFileHWInfo* inf = file_find_hw(id);
	if (inf->id > 0) {
		bool disks = false;		// Open has one Disk group, Save one per drive
		for (i = 0; inf->child[i] > 0; i++)
			disks |= (inf->child[i] == FG_DISKS);
		for (i = 0; inf->child[i] > 0; i++) {
			int g = inf->child[i];
			if (sv ? (g == FG_DISKS) : (disks && (g >= FG_DISK_A) && (g <= FG_DISK_D))) continue;
			gfl = file_get_group_filter(comp, g, sv);
			if (!gfl.isEmpty()) flt.append(gfl);
		}
	}
	if ((flt.size() > 1) && !sv)
		flt.prepend(QString("All files (%0)").arg(allfilt + ARC_FILTER));
	return flt.join(";;");
}

typedef struct {
	int err;
	const char* text;
} xFilerError;

static xFilerError err_tab[] = {
	{ERR_CANT_OPEN, "Can't open file"},
	{ERR_CANT_WRITE, "The file was not saved. The disk may be full or unavailable"},
	{ERR_NO_DRIVE, "The machine has no such drive"},
	{ERR_RZX_SIGN, "Wrong RZX signature"},
	{ERR_RZX_CRYPT, "Encrypted RZX is not supported"},
	{ERR_RZX_UNPACK, "RZX unpack error"},
	{ERR_RZX_REC, "This machine cannot be recorded"},
	{ERR_TZX_SIGN, "Wrong TZX signature"},
	{ERR_TZX_UNKNOWN, "Unknown TZX block"},
	{ERR_PZX_SIGN, "Wrong PZX signature"},
	{ERR_PZX_VERSION, "Unsupported PZX version"},
	{ERR_TRD_LEN, "Incorrect TRD size"},
	{ERR_TRD_SIGN, "Not a TR-DOS disk"},
	{ERR_UDI_SIGN, "Wrong UDI signature"},
	{ERR_FDI_SIGN, "Wrong FDI signature"},
	{ERR_FDI_HEAD, "Wrong FDI head count"},
	{ERR_HOB_CANT, "Can't add file to disk"},
	{ERR_SCL_SIGN, "Wrong SCL signature"},
	{ERR_SCL_MANY, "Too many files in SCL"},
	{ERR_SCL_CAT, "The disk's catalog is damaged. Save this disk as TRD"},
	{ERR_RAW_LONG, "File is too big"},
	{ERR_DSK_SIGN, "Wrong DSK signature"},
	{ERR_DSK_WIDE, "DSK holds 86 cylinders at most. Save this disk as TRD or UDI"},
	{ERR_HFE_SIGN, "Wrong HFE signature"},
	{ERR_TD0_SIGN, "Wrong TD0 signature"},
	{ERR_TD0_TYPE, "Unsupported TD0"},
	{ERR_TD0_VERSION, "Unsupported TD0 version"},
	{ERR_WAV_HEAD, "Wrong WAV header"},
	{ERR_WAV_FORMAT, "Unsupported WAV format"},
	{ERR_Z80_HW, "Z80 snapshot: unsupported hardware"},
	{ERR_TRD_SNF, "The disk layout does not fit TRD"},
	{ERR_SPG_SIGN, "Wrong SPG signature"},
	{ERR_SPG_VERSION, "Unsupported SPG version"},
	{ERR_SZX_SIGN, "Wrong SZX signature"},
	{ERR_SZX_HW, "SZX snapshot is for a machine not emulated here"},
	{ERR_SZX_DATA, "SZX snapshot has no CPU or memory"},
	{ERR_TAP_DATA, "This tape has blocks TAP cannot hold. Export it to WAV"},
	{ERR_TAP_EMPTY, "The tape is empty"},
	{ERR_NOTRD, "Not a TR-DOS disk"},
	{ERR_CANT_SAVE, "Can't save in this format"},
	{ERR_FILE_TYPE, "Unknown file type"},
	{ERR_SNAP_SHORT, "The snapshot is cut short"},
	{ERR_NEX_HW, "NEX and SNX files need the ZX Spectrum Next"},
	{ERR_NEX_SYSTEM, "NEX and SNX files start from NextZXOS, and no System/Next release was found"},
	{ERR_NEX_NAME, "The file name cannot be typed in NextZXOS"},
	{ERR_SNAP_NEXT, "The ZX Spectrum Next is saved only as .szx"},
	{ERR_SCR_SIZE, "A screen file is 6912, 6144 or 6976 bytes"},
	{ERR_SCR_MODE, "The machine is not showing the ZX screen"},
	{ERR_OK, ""}
};

static QString file_error_text(int err) {
	int i = 0;
	while ((err_tab[i].err != ERR_OK) && (err_tab[i].err != err))
		i++;
	return (err_tab[i].err != ERR_OK) ? QString(err_tab[i].text) : QString("Error #%0").arg(err);
}

// a cancel was the user's own answer, so it is not reported
void file_errors(int err) {
	if ((err == ERR_OK) || (err == ERR_CANCEL)) return;
	shitHappens(file_error_text(err).toLocal8Bit().constData());
}

static int disk_id[] = {FG_DISK_A, FG_DISK_B, FG_DISK_C, FG_DISK_D};

// what the last loaded file would need to start on its own, and the drive it
// went to. The caller decides whether to act on it
static int last_as_kind = AS_NONE;
static int last_as_drv = 0;
// and a snapshot loaded since the window last asked
static QString last_snapshot;
// the recording the RZX player shows
static QString rzx_path;

QString rzx_current() {
	return rzx_path;
}

int file_autostart_kind() {
	return last_as_kind;
}

QString file_take_snapshot() {
	QString res = last_snapshot;
	last_snapshot.clear();
	return res;
}

// the image named in the window title, which is what Favorites take. A
// screenshot breakpoint reads it from the emulation thread.
static QString media_now;
static QMutex media_mx;

QString media_current() {
	QMutexLocker lock(&media_mx);
	return media_now;
}

// what a video of the machine is named after: the image in use, else what is
// in the deck or drive A - a tape about to be started - else the machine
// the image in use, as the title has it, without its folder and extension;
// empty when nothing is: an image left mounted is not what the machine runs
QString media_image_name() {
	return QFileInfo(media_current()).completeBaseName();
}

void media_set_current(const QString& path) {
	QMutexLocker lock(&media_mx);
	media_now = path;
}

void media_autorun_forget() {
	last_as_kind = AS_NONE;
	last_as_drv = 0;
}

static char as_no_tape[] = "This machine cannot start a tape";
static char as_no_disk[] = "This machine cannot start that disk";
static char as_not_a[] = "Only drive A can be started";

void media_autorun_headless(int on) {
	as_headless = on;
}

// A disk cannot be started while a divMMC is on: its drives are out. Said in a
// window with the machine paused: the message line is gone before it can be read.
// The gui asks to switch the board off before it gets here (drivesBack); this is
// the command line's.
static void as_board_refused() {
	if (as_headless) return;		// the log has the refusal
	pause_add(PR_EXTRA);
	QMessageBox::information(nullptr, "Cannot start the disk",
		"The floppy drives are unavailable while divMMC is enabled. The disk is in its drive but "
		"cannot be started.\n\n"
		"Switch the divMMC off with Media > divMMC, or start a disk image from the card in the "
		"esxDOS browser (Machine > NMI).");
	pause_del(PR_EXTRA);
}

// Media just opened from the gui: mounting is not enough when the user wants it
// started, so do what the command line does - reset and press the keys. A
// machine that cannot take this kind of media keeps running, the image just
// sits in its drive.
// booting is drive A business
static bool as_from_drive(int kind, int drv) {
	return (kind == AS_TAPE) || (drv <= 0);
}

// a tape, or a disk going into drive A
static bool as_runnable(int kind, int drv) {
	return (kind != AS_NONE) && as_from_drive(kind, drv);
}

void media_autorun(Computer* comp, int run) {
	int kind = file_autostart_kind();
	if (!comp || !run || (kind == AS_NONE)) return;
	if (!as_from_drive(kind, last_as_drv)) {
		comp->msg = as_not_a;
		xlog(XLG_FILE, XLL_INFO, "autostart: only drive A can be started");
		return;
	}
	emu_lock();		// arming resets the machine
	int ok = autostart_arm(comp, kind);
	emu_unlock();
	xlog(XLG_FILE, XLL_INFO, "autostart %s: %s", ok ? "armed" : "refused",
		comp->hw->name);
	if (ok) return;
	if (autostart_board_blocks(comp, kind) || ((kind != AS_TAPE) && comp->dif->out))
		as_board_refused();
	else
		comp->msg = (kind == AS_TAPE) ? as_no_tape : as_no_disk;
}

int as_kind_of(int ftype) {
	switch (ftype) {
		case FL_TAP:
		case FL_TZX:
		case FL_PZX:
		case FL_WAV:
			return AS_TAPE;
		case FL_SCL:
		case FL_TRD:
		case FL_TD0:
		case FL_FDI:
		case FL_UDI:
		case FL_HFE:		// or a +3 one: media_kind() asks the machine it went into
			return AS_DISK;
		case FL_DSK:
			return AS_DISK3;
	}
	return AS_NONE;
}

// What a file loaded into that machine would need to start: an HFE holds either
// disk, and the machine it went into was picked by its track 0
static int media_kind(Computer* comp, int ftype) {
	if ((ftype == FL_HFE) && comp && comp->dif && (comp->dif->type == DIF_P3DOS))
		return AS_DISK3;
	return as_kind_of(ftype);
}

// ERR_OK once the disk or tape the file would replace is safe to lose
int replace_ok(Computer* comp, xFileTypeInfo* inf, int drv) {
	if (inf->ch) return saveChangedDisk(comp, drv);
	if (as_kind_of(inf->id) == AS_TAPE) return saveChangedTape(comp);
	return ERR_OK;
}

// Ask: the other machines that can take the file, the one it names first, and
// Keep for the running one. false is Cancel - the file is not opened at all
static bool media_ask_machine(const QString& path, const xFileMacPick& pick, std::string* mac) {
	const xMachine* cur = xm_find(conf.macId);
	QString curName = QString::fromLocal8Bit(cur ? cur->name.c_str() : conf.macId.c_str());
	QString name = arc_name(path).toHtmlEscaped();
	QDialog dlg;
	dlg.setWindowTitle("Choose a Machine");
	QVBoxLayout* lay = new QVBoxLayout(&dlg);
	QString text = pick.runs ? QString("Run <b>%1</b> on:").arg(name)
		: QString("<b>%1</b> does not run on %2.<br>Run it on:").arg(name, curName.toHtmlEscaped());
	if (pick.unsure)
		text = QString("The snapshot needs the ROM of the model it was taken on, and the file does not say which.<br>") + text;
	QLabel* lab = new QLabel(text);
	lab->setWordWrap(true);
	lay->addWidget(lab);
	QListWidget* list = new QListWidget;
	for (const std::string& id : pick.ask) {
		const xMachine* m = xm_find(id);
		QListWidgetItem* it = new QListWidgetItem(QString::fromLocal8Bit(m ? m->name.c_str() : id.c_str()));
		it->setData(Qt::UserRole, QString::fromLocal8Bit(id.c_str()));
		list->addItem(it);
	}
	list->setCurrentRow(0);
	// the whole list in view: it is never longer than the machines there are
	list->setMinimumHeight(list->sizeHintForRow(0) * list->count() + 2 * list->frameWidth());
	lay->addWidget(list);
	QHBoxLayout* btns = new QHBoxLayout;
	QPushButton* run = new QPushButton("Switch");
	QPushButton* keep = new QPushButton(QString("Keep %1").arg(curName));
	QPushButton* cancel = new QPushButton("Cancel");
	(pick.keep ? keep : run)->setDefault(true);
	btns->addStretch();
	btns->addWidget(run);
	btns->addWidget(keep);
	btns->addWidget(cancel);
	lay->addLayout(btns);
	enum {ASK_CANCEL = 0, ASK_SWITCH, ASK_KEEP};
	QObject::connect(run, &QPushButton::clicked, &dlg, [&dlg]() {dlg.done(ASK_SWITCH);});
	QObject::connect(list, &QListWidget::itemDoubleClicked, &dlg, [&dlg]() {dlg.done(ASK_SWITCH);});
	QObject::connect(keep, &QPushButton::clicked, &dlg, [&dlg]() {dlg.done(ASK_KEEP);});
	QObject::connect(cancel, &QPushButton::clicked, &dlg, [&dlg]() {dlg.done(ASK_CANCEL);});
	int res = dlg.exec();
	if ((res == ASK_SWITCH) && list->currentItem())
		*mac = list->currentItem()->data(Qt::UserRole).toString().toLocal8Bit().data();
	return res != ASK_CANCEL;
}

// The machine a file is to be opened on, asked before it is opened: *mac comes
// back empty to keep the running one. Only what is about to run gets a say - a
// snapshot always, a tape or a disk only when it is started, and a disk only
// from drive A, the one that boots. false: the user backed out of the question.
// a tape or a disk that is not started stays on the running machine: nothing to look at,
// and so does a screen, which goes into whatever machine runs
bool media_machine_known(Computer* comp, const QString& path, int id, int drv, int run) {
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	if (!inf || (inf->id == FL_SCR)) return true;
	int kind = as_kind_of(inf->id);		// AS_NONE: a snapshot, or nothing that runs
	return (kind != AS_NONE) && (!run || !as_runnable(kind, drv));
}

bool media_machine(Computer* comp, const QString& path, int id, int drv, int run, std::string* mac) {
	mac->clear();
	if (media_machine_known(comp, path, id, drv, run)) return true;
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	QString err;
	QString local = arc_local(path, &err);		// its bytes say which machine
	if (local.isEmpty()) return true;			// opening it says why not
	xFileMacPick pick = fm_pick(inf->id, local.toLocal8Bit().data());
	if (!pick.ask.empty() && as_headless) {		// no one to ask: the answer offered
		if (!pick.keep) *mac = pick.ask.front();
		return true;
	}
	if (!pick.ask.empty())
		return media_ask_machine(path, pick, mac);
	*mac = pick.target;
	return true;
}

// mac: the machine the file goes to, empty for the one here
static bool next_runs(Computer* comp, const std::string& mac) {
	const xMachine* to = mac.empty() ? NULL : xm_find(mac);
	const HardWare* hw = to ? findHardware(to->hw.c_str()) : comp->hw;
	return hw && (hw->id == HW_ZXNEXT);
}

// a System/Next for it: the release here, or the one it is in itself
static bool next_system_here(const QString& local, const std::string& mac, QString* err) {
	const QString sys = sn_system_dir(err, mac);
	return !sys.isEmpty() || !nex_system_above(QFileInfo(local).absolutePath(), sys).isEmpty();
}

bool media_next_unasked(Computer* comp, const QString& path, std::string* mac, QString* why) {
	mac->clear();
	QString err;
	QString image = path;
	if (arc_bare(path)) {
		const QString name = media_candidates(comp, path, FG_ALL, 0, &err).value(0);
		image = name.isEmpty() ? name : arc_join(path, name);
	}
	xFileTypeInfo* inf = image.isEmpty() ? NULL : file_type_of(comp, FG_ALL, image);
	if (!inf || ((inf->id != FL_NEX) && (inf->id != FL_SNX))) return true;
	const QString name = arc_name(image);
	const QString local = arc_local(image, &err);
	if (local.isEmpty() || !QFileInfo(local).isFile()) {
		*why = err.isEmpty() ? QString("%0: no such file").arg(path) : err;
		return false;
	}
	const xFileMacPick pick = fm_pick(inf->id, local.toLocal8Bit().constData());
	if ((!pick.ask.empty() && !pick.runs) || !next_runs(comp, pick.target)) {
		*why = QString("%0 does not run on this machine. Choose a machine for NEX and SNX files in Options > File types").arg(name);
		return false;
	}
	if (!next_system_here(local, pick.target, &err)) {
		*why = QString("%0 was not opened. %1").arg(name, err);
		return false;
	}
	emu_lock();
	const int res = load_next(comp, local.toLocal8Bit().constData(), inf->id == FL_SNX, &pick.target);
	emu_unlock();
	if (res != ERR_OK) {
		*why = QString("%0 was not opened. %1").arg(name, file_error_text(res));
		return false;
	}
	*mac = pick.target;
	return true;
}

static bool nextAsking = false;

bool media_next_asking() {
	return nextAsking;
}

bool media_next_ready(Computer* comp, const QString& path, int id, const std::string& mac) {
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	if (!inf || ((inf->id != FL_NEX) && (inf->id != FL_SNX) && (inf->id != FL_SNA) && (inf->id != FL_Z80))) return true;
	if (!next_runs(comp, mac) || as_headless) return true;	// load_file says what is wrong
	QString err;
	const QString local = arc_local(path, &err);
	if (local.isEmpty() || !QFileInfo(local).isFile()) return true;
	if (next_system_here(local, mac, &err)) return true;
	xlog(XLG_FILE, XLL_INFO, "next: %s", err.toUtf8().constData());
	const int held = pause_has(PR_FILE);
	pause_add(PR_FILE);
	nextAsking = true;
	const bool ok = next_system_download(QApplication::activeWindow(), arc_name(path), mac, err);
	nextAsking = false;
	if (!held) pause_del(PR_FILE);
	return ok;
}

bool media_runnable(Computer* comp, const QString& path, int id, int drv) {
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	return inf && as_runnable(as_kind_of(inf->id), drv);
}

// a file that goes into a floppy drive
bool media_to_drive(Computer* comp, const QString& path, int id) {
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	if (!inf) return false;
	switch (inf->id) {
		case FL_SCL: case FL_TRD: case FL_TD0: case FL_FDI: case FL_UDI: case FL_DSK: case FL_HFE:
		case FL_IMA: case FL_PCIMG: case FL_HOBETA: case FL_RAW:
			return true;
	}
	return false;
}

// The dialog is shared with the saves: the name a save left in it goes, and the
// mode is set before the filter, which in save mode puts its own suffix on that
// name - an RZX just recorded came back offered as an .szx.
static QFileDialog* file_dialog_open_mode(const QString& title, const QString& flt) {
	QFileDialog* filer = file_dialog();
	filer->setWindowTitle(title);
	filer->setAcceptMode(QFileDialog::AcceptOpen);
	filer->selectFile(QString());
	// Set only when changed: Qt 5 matches every file against every pattern on each set, and a set picks the first filter
	QStringList want;
	for (const QString& f : flt.split(flt.contains(";;") ? QString(";;") : QString("\n")))
		want << f.simplified();
	if ((filer->nameFilters() != want) || (filer->selectedNameFilter() != want.value(0))) {
		filer->setNameFilter(flt);
		file_dialog_filtered(filer);
	}
	filer->setDirectory(conf.lastDir.c_str());
	filer->setHistory(QStringList());
	return filer;
}

// The open dialog, for the kind of file id asks for. What was picked in it
// comes back through id and drv: the filter chosen is the group the file is
// opened as, and a drive of its own when drv did not name one.
QString file_ask_open(Computer* comp, int* id, int* drv) {
	int fid = *id;
	if (fid == FG_DISK)
		fid = disk_id[*drv & 3];
	if (fid == FG_ALL)
		fid = detect_hw_id(comp->hw->id);
	QString path;
	QString flt = file_get_hw_filter(comp, fid, 0);
	if (flt.isEmpty()) {
		flt = file_get_group_filter(comp, fid, 0);
		if (flt.isEmpty())
			flt = file_get_type_filter(fid, 0);
	}
	if (flt.isEmpty()) return path;
	QFileDialog* filer = file_dialog_open_mode("Open File", flt);
	if (filer->exec()) {
		path = filer->selectedFiles().first();
		xFileGroupInfo* grp = file_detect_grp(filer->selectedNameFilter());
		if (grp->id > 0) *id = (grp->id == FG_DISKS) ? FG_DISK_A : grp->id;
		if (*drv < 0) *drv = grp->drv;
		conf.lastDir = std::string(QFileInfo(path).dir().absolutePath().toLocal8Bit().data());
	}
	return path;
}

// What the snapshot was taken with and this machine does not have. Nothing of
// the machine is changed for it: the user is told, and decides.
static void szx_warn() {
	static const struct {
		int note;
		const char* text;
	} tab[] = {
		{SZN_RELATIVE, "a model not emulated here, loaded on the closest one"},
		{SZN_TIMINGS, "the other ULA timing (early/late)"},
		{SZN_ISSUE, "another board issue (2/3), so EAR reads differently"},
		{SZN_ULAPLUS, "ULA+ in use"},
		{SZN_AY, "an AY"},
		{SZN_FULLER, "a Fuller Box (Options > Machine, PSG)"},
		{SZN_BETA, "a Beta 128 disk interface"},
		{SZN_COVOX, "a Covox"},
		{SZN_DEVICE, "a device not emulated here (Interface 1, Multiface, SpecDrum...)"},
		{SZN_ZC, "a Z-Controller (Options > Machine, SD card)"},
		{0, NULL}
	};
	int notes = szx_notes();
	if (!notes || !conf.running) return;
	QString text = QObject::tr("The snapshot was taken with something this machine does not have:");
	text += "\n";
	for (int i = 0; tab[i].text; i++) {
		if (notes & tab[i].note)
			text += QString("\n- ") + tab[i].text;
	}
	text += "\n\n";
	text += QObject::tr("It may not run correctly. The machine's settings were kept.");
	// paused while up: a save loads under emu_lock with no pause, read as a slow host (Frame skip)
	int held = pause_has(PR_FILE);
	pause_add(PR_FILE);
	QMessageBox mbx(QMessageBox::Warning, "SZX snapshot", text, QMessageBox::Ok);
	mbx.exec();
	if (!held) pause_del(PR_FILE);
}

/* Images in archives
 *
 * The images of an archive a request can take are the entries whose extension a
 * loader of that request knows: Disk A's Open takes disks, the tape player's tapes.
 * Left out: folders, archives in it, cheats, files that are only raw bytes, and what
 * the World of Spectrum layout puts beside an image (SCRSHOT/, INFO/, POKES/). A
 * cartridge only when one is asked for: a release's .bin is rarely one.
 */

// the file types a request may be opened as
static void id_types(Computer* comp, int id, int drv, QSet<int>* types) {
	if (id == FG_DISK) id = disk_id[(drv < 0 ? 0 : drv) & 3];
	if (id == FG_ALL) id = detect_hw_id(comp->hw->id);
	QVector<int> groups;
	xFileHWInfo* hw = file_find_hw(id);
	if (hw->id > 0) {
		for (int i = 0; hw->child[i]; i++) groups.append(hw->child[i]);
	} else if (file_find_group(id)->id > 0) {
		groups.append(id);
	} else {
		types->insert(id);
	}
	for (int grp : groups) {
		xFileGroupInfo* inf = file_find_group(grp);
		for (int i = 0; inf->child[i]; i++) types->insert(inf->child[i]);
	}
	types->remove(FL_POK);
	types->remove(FL_RAW);
	bool cart = (id == FH_SLOTS) || (id == FG_IF2_ROM) || (id == FH_ALF);
	if (!cart) {
		types->remove(FL_SLT_BIN);
		types->remove(FL_SLT_ROM);
	}
}

static bool arc_beside_image(const QString& entry) {
	const QStringList parts = entry.split('/');
	for (int i = 0; i < parts.size() - 1; i++) {
		for (const char* dir : {"SCRSHOT", "INFO", "POKES"})
			if (!parts[i].compare(dir, Qt::CaseInsensitive)) return true;
	}
	return false;
}

// numbers as numbers, the rest as text whatever its case: Side 2 before Side 10
static bool natural_less(const QString& a, const QString& b) {
	int i = 0, j = 0;
	while ((i < a.size()) && (j < b.size())) {
		if (a[i].isDigit() && b[j].isDigit()) {
			int ei = i, ej = j;
			while ((ei < a.size()) && a[ei].isDigit()) ei++;
			while ((ej < b.size()) && b[ej].isDigit()) ej++;
			QString na = a.mid(i, ei - i), nb = b.mid(j, ej - j);
			while ((na.size() > 1) && (na[0] == '0')) na.remove(0, 1);
			while ((nb.size() > 1) && (nb[0] == '0')) nb.remove(0, 1);
			if (na.size() != nb.size()) return na.size() < nb.size();
			if (na != nb) return na < nb;
			i = ei;
			j = ej;
			continue;
		}
		const QChar ca = a[i].toCaseFolded(), cb = b[j].toCaseFolded();
		if (ca != cb) return ca < cb;
		i++;
		j++;
	}
	if ((a.size() - i) != (b.size() - j)) return (a.size() - i) < (b.size() - j);
	return a < b;
}

QStringList media_candidates(Computer* comp, const QString& archive, int id, int drv, QString* err) {
	QStringList res;
	const QVector<arcEntry>* list = arc_entries(archive, err);
	if (!list) {
		*err = QFileInfo(archive).fileName() + ": " + *err;
		return res;
	}
	QSet<int> types;
	id_types(comp, id, drv, &types);
	// a screen only when there is nothing else; picked as one, from SCRSHOT too
	const bool screen = (id == FG_SCREEN);
	QStringList screens;
	for (const arcEntry& entry : *list) {
		if (entry.folder || (arc_beside_image(entry.name) && !screen) || (arc_type(entry.name) != ARC_NONE)) continue;
		// a Hobeta screen as any file or a screen opens it, by its size; file_type_of reads the header
		const bool hob = ((id == FG_ALL) || screen) && entry.name.endsWith(".$c", Qt::CaseInsensitive)
			&& (entry.size == HOB_HEAD_SIZE + SCR_SIZE);
		const bool pic = zxpic_may_be(entry.name.toStdString(), entry.size);
		if (screen) {
			if (hob || pic || entry.name.endsWith(".scr", Qt::CaseInsensitive)) res.append(entry.name);
			continue;
		}
		xFileTypeInfo* inf = file_find_hw_ext(comp->hw->id, entry.name);
		if (!inf || !types.contains(inf->id)) continue;
		((inf->id == FL_SCR) || hob || (pic && (id == FG_ALL)) ? screens : res).append(entry.name);
	}
	if (res.isEmpty()) res = screens;
	std::stable_sort(res.begin(), res.end(), natural_less);
	if (res.isEmpty())
		*err = QString("%1 has no image this machine can open").arg(QFileInfo(archive).fileName());
	return res;
}

/* Sibling images
 *
 * The other sides, tapes or disks of a set, beside the image in use in its folder, by
 * their names (xcore/siblings.h). The folder is read when the list is asked for and
 * nothing is kept. An archive beside it counts when it holds one image the slot takes,
 * and that entry is what opens. One that is a link to a computer the user does not go to is
 * no side: nothing looks at it (PathWays).
 */

// The folder's files whose names start with prefix, any case. On Windows the file system
// is given the prefix: a TOSEC folder of 37 000 files takes 0.1 ms that way and 75 ms
// through every name. Its pattern also matches short 8.3 names, so the names are
// checked again. links: those of them that are one
static QStringList folder_names(const QString& dir, const QString& prefix, QSet<QString>* links) {
	QStringList res;
#ifdef _WIN32
	path_each(dir, prefix, [&](const QString& name, const WIN32_FIND_DATAW& fd) {
		if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !name.startsWith(prefix, Qt::CaseInsensitive)) return true;
		res.append(name);
		if (path_is_link(fd)) links->insert(name);
		return true;
	});
#else
	Q_UNUSED(links)
	QDirIterator it(dir, QDir::Files);
	while (it.hasNext()) {
		it.next();
		const QString name = it.fileName();
		if (name.startsWith(prefix, Qt::CaseInsensitive)) res.append(name);
	}
#endif
	return res;
}

static QString sib_value_of(const QString& name) {
	return QString::fromStdString(sib_value(name.toUtf8().constData()));
}

// A set in its order: by the place each name marks (Side A, B; the game, then its
// levels), the names in natural order within one
static void sib_sort(QList<xSibling>* set) {
	std::stable_sort(set->begin(), set->end(), [](const xSibling& a, const xSibling& b) {
		const QString va = sib_value_of(a.name), vb = sib_value_of(b.name);
		if (va != vb) return natural_less(va, vb);
		return natural_less(a.name, b.name);
	});
}

QList<xSibling> media_siblings(Computer* comp, const QString& path, int id, int drv, int* cur) {
	QList<xSibling> res;
	QString file = path;
	arc_split(path, &file);
	const QFileInfo inf(file);
	const QString me = inf.fileName();
	std::string prefix;
	if (!sib_prefix(me.toUtf8().constData(), &prefix)) return res;
	QSet<int> types;
	id_types(comp, id, drv, &types);
#ifdef _WIN32
	const Qt::CaseSensitivity cs = Qt::CaseInsensitive;	// a path from Recent may differ in case
#else
	const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
	// what the slot takes, an archive by the name under its own extension
	std::vector<std::string> names;
	QStringList found;
	QSet<QString> links;
	int at = -1;
	for (const QString& name : folder_names(inf.absolutePath(), QString::fromUtf8(prefix.c_str()), &links)) {
		QString inner = name;
		if (arc_type(name) != ARC_NONE) inner.truncate(name.lastIndexOf('.'));
		xFileTypeInfo* ft = file_find_hw_ext(comp->hw->id, inner);
		if (!ft || !types.contains(ft->id)) continue;
		if (!name.compare(me, cs)) at = int(found.size());
		found.append(name);
		names.push_back(name.toUtf8().constData());
	}
	if (at < 0) return res;
	PathWays ways(file);
	for (int i : sib_group(names, at)) {
		const QString name = found[i];
		const QString full = inf.dir().filePath(name);
		if (i == at) {
			res.append({name, path});
		} else if (links.contains(name) && ways.leftOut(full)) {
			continue;
		} else if (arc_type(name) == ARC_NONE) {
			res.append({name, full});
		} else {
			QString err;
			const QStringList entries = media_candidates(comp, full, id, drv, &err);
			if (entries.size() == 1) res.append({name, arc_join(full, entries.first())});
		}
	}
	if (res.size() < 2) return QList<xSibling>();
	sib_sort(&res);
	for (int i = 0; i < res.size(); i++)
		if (res[i].path == path) *cur = i;
	return res;
}

// An archive's images that are a set by name: the archive's own list is not one, it
// holds versions as often as sides (Gryzor - 48k / - 128k)
static QList<xSibling> arc_siblings(Computer* comp, const QString& archive, const QString& entry, int id, int drv, int* cur) {
	QList<xSibling> res;
	QString err;
	const QStringList names = media_candidates(comp, archive, id, drv, &err);
	const int at = int(names.indexOf(entry));
	if ((names.size() < 2) || (at < 0)) return res;
	std::vector<std::string> raw;
	for (const QString& name : names) raw.push_back(name.toUtf8().constData());
	for (int i : sib_group(raw, at)) res.append({names[i], arc_join(archive, names[i])});
	sib_sort(&res);
	for (int i = 0; i < res.size(); i++)
		if (res[i].name == entry) *cur = i;
	return res;
}

// the [flags] of a name, as they stand
static QString name_flags(const QString& name) {
	static const QRegularExpression rx("\\[[^\\]]*\\]");
	QString res;
	QRegularExpressionMatchIterator it = rx.globalMatch(name);
	while (it.hasNext()) res += it.next().captured(0);
	return res;
}

#ifdef _WIN32
static const Qt::CaseSensitivity path_case = Qt::CaseInsensitive;
#else
static const Qt::CaseSensitivity path_case = Qt::CaseSensitive;
#endif

// the set by name only: in an archive its members, else the folder
static QList<xSibling> side_set(Computer* comp, const QString& path, int id, int drv, int* cur) {
	QString archive, entry;
	QList<xSibling> set;
	*cur = -1;
	if (arc_split(path, &archive, &entry)) set = arc_siblings(comp, archive, entry, id, drv, cur);
	if (set.isEmpty()) set = media_siblings(comp, path, id, drv, cur);
	return set;
}

static bool same_file(const QString& a, const QString& b) {
	return !QDir::fromNativeSeparators(a).compare(QDir::fromNativeSeparators(b), path_case);
}

static bool path_in(const QStringList& list, const QString& path) {
	for (const QString& one : list)
		if (same_file(one, path)) return true;
	return false;
}

// a place as the OSD shows it: a side's letter in capitals, "side B", "tape 1 side A"
static QString place_text(const QString& place) {
	static const QRegularExpression rx("\\b[a-d]\\b");
	QString res = place;
	QRegularExpressionMatchIterator it = rx.globalMatch(place);
	while (it.hasNext()) {
		const int at = int(it.next().capturedStart());
		res[at] = res[at].toUpper();
	}
	return res;
}

// Of the files at place next in the set (cur the image's own), the one to put in; empty
// when every one is in skip
static QString side_pick(Computer* comp, const QList<xSibling>& set, int cur, const QString& next, int id, int drv,
		const QString& path, const QStringList& seen, const QStringList& skip) {
	// An image that was in and has this one in its set: the user's own side A[a], which
	// side B's set leaves out, its names matching with their [flags] first
	for (const QString& was : seen) {
		if (same_file(was, path) || path_in(skip, was)) continue;
		int at;
		const QList<xSibling> its = side_set(comp, was, id, drv, &at);
		if ((at < 0) || (sib_value_of(its[at].name) != next)) continue;
		for (const xSibling& sib : its)
			if (same_file(sib.path, path)) return was;
	}
	QList<xSibling> take;
	for (const xSibling& sib : set)
		if ((sib_value_of(sib.name) == next) && !path_in(skip, sib.path)) take.append(sib);
	if (take.isEmpty()) return QString();
	const QString flags = name_flags(set[cur].name);
	for (const xSibling& sib : take)
		if (name_flags(sib.name) == flags) return sib.path;
	for (const xSibling& sib : take)
		if (name_flags(sib.name).isEmpty()) return sib.path;
	return take.first().path;
}

// the place k steps on from me among n, round past either end
static int ring(int me, int k, int n) {
	return (((me + k) % n) + n) % n;
}

// An archive's images in its own order, an image a place, as the menus list them: the
// one step places on from the one at path, empty when the archive holds one
static QString arc_next(Computer* comp, const QString& path, int id, int drv, int step, const QStringList& skip,
		QString* place) {
	QString archive, entry, err;
	if (!arc_split(path, &archive, &entry)) return QString();
	const QStringList names = media_candidates(comp, archive, id, drv, &err);
	const int n = int(names.size());
	const int me = int(names.indexOf(entry));
	if ((n < 2) || (me < 0)) return QString();
	for (int k = 1; k < n; k++) {
		const int i = ring(me, k * step, n);
		const QString res = arc_join(archive, names[i]);
		if (path_in(skip, res)) continue;
		if (place) {
			// the OSD letters are ASCII, a name may not be: then its number
			const QString name = QFileInfo(names[i]).fileName();
			bool ascii = true;
			for (const QChar c : name) ascii = ascii && (c.unicode() >= 0x20) && (c.unicode() < 0x7f);
			*place = ascii ? name : QString("%1 of %2").arg(i + 1).arg(n);
		}
		return res;
	}
	return QString();
}

QString media_next_side(Computer* comp, const QString& path, int id, int drv, const QStringList& seen, int step,
		const QStringList& skip, QString* place, bool whole) {
	int cur;
	const QList<xSibling> set = side_set(comp, path, id, drv, &cur);
	// the places in the set, in its order
	QStringList values;
	if (cur >= 0) {
		for (const xSibling& sib : set) {
			const QString val = sib_value_of(sib.name);
			if (!values.contains(val)) values.append(val);
		}
	}
	const int n = int(values.size());
	if (n < 2) return whole ? arc_next(comp, path, id, drv, step, skip, place) : QString();
	const int me = int(values.indexOf(sib_value_of(set[cur].name)));
	// step places on, round past either end; a place with every file skipped is passed
	for (int k = 1; k < n; k++) {
		const QString next = values[ring(me, k * step, n)];
		const QString res = side_pick(comp, set, cur, next, id, drv, path, seen, skip);
		if (res.isEmpty()) continue;
		if (place) *place = place_text(next);
		return res;
	}
	return QString();
}

static QString arc_size_text(qint64 size) {
	if (size < 0) return QString();
	if (size < 1024) return QString("%1 bytes").arg(size);
	return QString("%1 KB").arg((size + 1023) / 1024);
}

// Several images: the user picks one, the first in natural order ready
static QString media_pick(Computer* comp, const QString& archive, const QStringList& names) {
	QMap<QString, qint64> sizes;
	QString err;
	if (const QVector<arcEntry>* list = arc_entries(archive, &err)) {
		for (const arcEntry& entry : *list) sizes.insert(entry.name, entry.size);
	}
	QDialog dlg;
	dlg.setWindowTitle("Open from Archive");
	QVBoxLayout* lay = new QVBoxLayout(&dlg);
	QLabel* lab = new QLabel(QString("<b>%1</b> holds %2 images. Open:")
		.arg(QFileInfo(archive).fileName().toHtmlEscaped()).arg(names.size()));
	lab->setWordWrap(true);
	lay->addWidget(lab);
	QTreeWidget* tree = new QTreeWidget;
	tree->setColumnCount(3);
	tree->setHeaderLabels({"Name", "Kind", "Size"});
	tree->setRootIsDecorated(false);
	tree->setUniformRowHeights(true);
	tree->setAllColumnsShowFocus(true);
	for (const QString& name : names) {
		xFileTypeInfo* inf = file_find_hw_ext(comp->hw->id, name);
		QTreeWidgetItem* it = new QTreeWidgetItem({name, inf ? QString(inf->name) : QString(),
			arc_size_text(sizes.value(name, -1))});
		it->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
		tree->addTopLevelItem(it);
	}
	tree->setCurrentItem(tree->topLevelItem(0));
	// as tall as its rows, up to 12 of them; more scroll
	QHeaderView* hdr = tree->header();
	hdr->setStretchLastSection(false);
	const int rows = qMin(int(names.size()), 12);
	const bool more = names.size() > rows;
	tree->setFixedHeight(hdr->sizeHint().height() + 2 * tree->frameWidth()
		+ tree->sizeHintForRow(0) * rows + 2);
	// Each column as wide as what it holds, every row of it, with the style's margins:
	// the delegate's measure, as the view itself only measures the rows in sight. Done
	// once the window is up - showing it puts every column back to the default width -
	// and the window then fits them; the name takes what is left over
	QTimer::singleShot(0, &dlg, [&dlg, tree, hdr, more]() {
		QStyleOptionViewItem opt;
		opt.initFrom(tree->viewport());
		opt.widget = tree;
		int width = 2 * tree->frameWidth() + (more ? tree->verticalScrollBar()->sizeHint().width() : 0);
		for (int i = 0; i < 3; i++) {
			int w = hdr->sectionSizeHint(i);
			for (int r = 0; r < tree->topLevelItemCount(); r++)
				w = qMax(w, tree->itemDelegate()->sizeHint(opt, tree->model()->index(r, i)).width());
			hdr->resizeSection(i, w);
			width += w;
		}
		hdr->setSectionResizeMode(0, QHeaderView::Stretch);
		tree->setMinimumWidth(qMin(width, 720));
		const QPoint mid = dlg.geometry().center();
		dlg.adjustSize();
		dlg.move(dlg.pos() + mid - dlg.geometry().center());
	});
	lay->addWidget(tree);
	QDialogButtonBox* btns = new QDialogButtonBox;
	QPushButton* open = btns->addButton("Open", QDialogButtonBox::AcceptRole);
	btns->addButton(QDialogButtonBox::Cancel);
	open->setDefault(true);
	lay->addWidget(btns);
	QObject::connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
	QObject::connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	QObject::connect(tree, &QTreeWidget::itemDoubleClicked, &dlg, &QDialog::accept);
	if ((dlg.exec() != QDialog::Accepted) || !tree->currentItem()) return QString();
	return tree->currentItem()->text(0);
}

QString media_from_archive(Computer* comp, const QString& archive, int id, int drv, bool ask) {
	QString err;
	const QStringList names = media_candidates(comp, archive, id, drv, &err);
	if (names.isEmpty()) {
		xlog(XLG_FILE, XLL_WARN, "%s: %s", archive.toLocal8Bit().constData(), err.toLocal8Bit().constData());
		shitHappens(err.toLocal8Bit().constData());
		return QString();
	}
	QString name = names.first();
	if (ask && (names.size() > 1)) {
		name = media_pick(comp, archive, names);
		if (name.isEmpty()) return QString();
	}
	return arc_join(archive, name);
}

// what the loader named after the copy it read is named after the archive path
void media_rename(Computer* comp, const QString& local, const QString& path) {
	QByteArray from = local.toLocal8Bit();
	QByteArray to = path.toLocal8Bit();
	if (comp->tape->path && (from == comp->tape->path)) {
		int changed = comp->tape->changed;
		tape_set_path(comp->tape, to.constData());
		comp->tape->changed = changed;
	}
	if (comp->slot->path && (from == comp->slot->path)) sltSetPath(comp->slot, to.constData());
	for (int i = 0; i < 4; i++) {
		Floppy* flp = comp->dif->flp[i];
		if (flp->path && (from == flp->path)) flp_set_path(flp, to.constData());
	}
}

// what the last load opened, an archive's entry named: the path the drive has
static QString last_loaded;

int load_file(Computer* comp, const char* name, int id, int drv) {
	last_as_kind = AS_NONE;
	xspeed_modes_off();
	QString path = arc_canonical(QString::fromLocal8Bit(name));
	if (path.isEmpty()) return ERR_CANT_OPEN;
	// an archive given as it is: its first image, nothing asked (the gui asked already)
	if (arc_bare(path) && (id != FG_RAW)) {
		path = media_from_archive(comp, path, id, drv, false);
		if (path.isEmpty()) return ERR_CANCEL;		// said why
	}
	QString why;
	QString local = arc_local(path, &why);	// the bytes, unpacked when in an archive
	if (local.isEmpty()) {
		xlog(XLG_FILE, XLL_WARN, "open %s: %s", path.toLocal8Bit().constData(), why.toLocal8Bit().constData());
		shitHappens(why.toLocal8Bit().constData());
		return ERR_CANCEL;
	}
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	if (inf && (inf->id == FL_POK)) inf = NULL;	// not a medium: see file_is_pok
	int err = inf ? ERR_OK : ERR_FILE_TYPE;
	if (drv < 0) drv = 0;
	if (inf && inf->ch && !comp->dif->flp[drv & 3]->fitted) {
		err = ERR_NO_DRIVE;
	} else if (inf && inf->load) {
		if (((inf->id == FL_RZX) && !rzx_net_ask(path)) || (replace_ok(comp, inf, drv) != ERR_OK)) {	// a failed save has been shown
			err = ERR_CANCEL;
		} else {
			if (inf->id == FL_RZX)
				rzxr_stop(comp);		// playing one ends the one being made
			else if (comp->rzx.play)
				rzxStop(comp);			// the recording would go on feeding what was opened
			err = inf->load(comp, local.toLocal8Bit().data(), drv);
			if (local != path) media_rename(comp, local, path);
			if ((err == ERR_OK) && (inf->id == FL_SZX)) {
				szx_mount(comp, path);
				szx_warn();
			}
			if (err == ERR_OK) {
				last_as_kind = media_kind(comp, inf->id);
				last_as_drv = drv;
				switch (inf->id) {
					case FL_SNA: case FL_Z80: case FL_SZX: case FL_SPG: case FL_NEX: case FL_SNX:
						press_drop(comp);
						rzx_rec_touch();
						last_snapshot = path;
						labels_rom_scan(comp);		// an SZX may hold a ROM of its own
						break;
					case FL_RZX:			// its snapshots load as it plays
						press_drop(comp);
						last_snapshot = path;
						break;
				}
				if (inf->id == FL_RZX)
					rzx_path = path;
			}
		}
	}
	if (err == ERR_OK) {
		last_loaded = path;
		// the drive only means anything for a disk (inf->ch marks one)
		if (inf && inf->ch) {
			xlog(XLG_FILE, XLL_INFO, "open %s into drive %c: %s", inf->name,
				'A' + (drv & 3), path.toLocal8Bit().constData());
		} else {
			xlog(XLG_FILE, XLL_INFO, "open %s: %s", inf ? inf->name : "?",
				path.toLocal8Bit().constData());
		}
	} else {
		xlog(XLG_FILE, XLL_WARN, "open %s failed, error %i",
			path.toLocal8Bit().constData(), err);
	}
	// whatever was loaded, the sound devices may stand elsewhere now
	if (err == ERR_OK) comp->sndSeed = 1;
	file_errors(err);
	return err;
}

bool file_is_pok(const QString& path) {
	return path.endsWith(".pok", Qt::CaseInsensitive);
}

// a tape or a disk, or a file into the disk in a drive: what it opens into leaves the
// machine's state as it is
bool file_is_medium(Computer* comp, const QString& path, int id) {
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	return inf && (inf->ch || (as_kind_of(inf->id) == AS_TAPE) || (inf->id == FL_HOBETA));
}

bool file_is_screen(Computer* comp, const QString& path, int id) {
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	return inf && (inf->id == FL_SCR);
}

// MOUNTING AWAY FROM THE EMULATION (xMount, filer.h)

typedef int (*xTapeReader)(Tape*, const char*);
typedef int (*xDiskReader)(Floppy*, const char*);

static xTapeReader mount_tape_reader(int ftype) {
	switch (ftype) {
		case FL_TAP: return tap_read;
		case FL_TZX: return tzx_read;
		case FL_PZX: return pzx_read;
		case FL_WAV: return wav_read;
	}
	return nullptr;
}

// hobeta is not here: it writes into the disk already in the drive
static xDiskReader mount_disk_reader(int ftype) {
	switch (ftype) {
		case FL_TRD: return trd_read;
		case FL_SCL: return scl_read;
		case FL_FDI: return fdi_read;
		case FL_UDI: return udi_read;
		case FL_TD0: return td0_read;
		case FL_DSK: return dsk_read;
		case FL_HFE: return hfe_read;
		case FL_IMA: case FL_PCIMG: return ima_read;
	}
	return nullptr;
}

static void mount_no_irq(int, void*) {}

// what the deck or the drive holds: another image put in meanwhile changes it
static QByteArray mount_stamp(Computer* comp, const xMount* m) {
	if (m->disk) {
		Floppy* flp = comp->dif->flp[m->drv];
		return QByteArray(flp->path ? flp->path : "") + '|' + QByteArray::number(flp->insert)
			+ '|' + QByteArray::number(flp->changed);
	}
	Tape* tap = comp->tape;
	return QByteArray(tap->path ? tap->path : "") + '|' + QByteArray::number(tap->blkCount)
		+ '|' + QByteArray::number(tap->changed);
}

// No RZX playing, which a load stops; an archive given whole is picked from first, and a
// disk goes only into a drive that is there for it - load_file says why not
bool media_mount_can(Computer* comp, const QString& path, int id, int drv) {
	if (comp->rzx.play || arc_bare(path)) return false;
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	if (!inf || !inf->load) return false;
	if (!inf->ch) return mount_tape_reader(inf->id) != nullptr;
	Floppy* flp = comp->dif->flp[((drv < 0) ? 0 : drv) & 3];
	return mount_disk_reader(inf->id) && flp->fitted && !comp->dif->out;
}

// a block still being recorded is not a block yet, but it is a change
static bool tape_recording_part(Tape* tape) {
	emu_lock();
	bool part = tape->rec && tape->on && (tape->tmpBlock.sigCount > 0);
	emu_unlock();
	return part;
}

static bool tape_changed(Tape* tape) {
	return (tape->changed && (tape->blkCount > 0)) || tape_recording_part(tape);
}

bool media_mount_asks(Computer* comp, const QString& path, int id, int drv) {
	xFileTypeInfo* inf = file_type_of(comp, id, path);
	if (inf && inf->ch) return comp->dif->flp[((drv < 0) ? 0 : drv) & 3]->changed;
	return tape_changed(comp->tape);
}

int media_mount_begin(Computer* comp, const QString& path, int id, int drv, xMount* m, bool ask) {
	m->comp = comp;
	m->path = arc_canonical(path);
	if (m->path.isEmpty()) return ERR_CANT_OPEN;
	xFileTypeInfo* inf = file_type_of(comp, id, m->path);
	m->ftype = inf->id;
	m->disk = inf->ch;
	m->drv = (drv < 0) ? 0 : (drv & 3);
	if (!ask && media_mount_asks(comp, m->path, id, drv)) return ERR_CANCEL;
	if (replace_ok(comp, inf, m->drv) != ERR_OK) return ERR_CANCEL;	// a failed save has been shown
	if (m->disk) {
		Floppy* flp = comp->dif->flp[m->drv];
		m->flp = flpCreate(flp->id, mount_no_irq, nullptr);
		// what the drive is, and the protect tab a disk keeps unless its file says
		flp_set_kind(m->flp, flp_own_kind(flp));
		m->flp->trklen = flp->trklen;
	} else {
		m->tape = tape_create(nullptr, nullptr);
	}
	m->stamp = mount_stamp(comp, m);
	return ERR_OK;
}

void media_mount_read(xMount* m) {
	QString local = arc_local(m->path, &m->why);	// the bytes, unpacked when in an archive
	if (local.isEmpty()) {
		m->err = ERR_CANCEL;
		return;
	}
	QByteArray loc = local.toLocal8Bit();
	QByteArray name = m->path.toLocal8Bit();
	if (m->disk) {
		m->err = mount_disk_reader(m->ftype)(m->flp, loc.constData());
		if (local != m->path)
			flp_set_path(m->flp, name.constData());
	} else {
		m->err = mount_tape_reader(m->ftype)(m->tape, loc.constData());
		if (local != m->path)
			tape_set_path(m->tape, name.constData());
	}
	if ((m->err == ERR_OK) && m->game)
		game_hash_ahead(m->path);
}

bool media_mount_fits(xMount* m) {
	Computer* comp = m->comp;
	return (m->err == ERR_OK) && (comp == conf.zx) && (mount_stamp(comp, m) == m->stamp)
		&& (!m->disk || (comp->dif->flp[m->drv]->fitted && !comp->dif->out));
}

bool media_mount_put(xMount* m) {
	if (!media_mount_fits(m)) return false;
	Computer* comp = m->comp;
	xspeed_modes_off();		// as load_file
	if (m->disk)
		flp_take_disk(comp->dif->flp[m->drv], m->flp);
	else
		tap_take_image(comp->tape, m->tape);
	return true;
}

QString media_place(const QString& path, int id, int drv) {
	xFileTypeInfo* inf = file_type_of(conf.zx, id, path);
	if (!inf) return "file";
	if (media_to_drive(conf.zx, path, id)) return QString("disk %0").arg(QChar('A' + (qMax(drv, 0) & 3)));
	if (as_kind_of(inf->id) == AS_TAPE) return "tape";
	switch (inf->id) {
		case FL_NEX: case FL_SPG: return "program";
		case FL_SLT_ROM: case FL_SLT_BIN: return "cartridge";
		case FL_RZX: return "RZX";
		case FL_SCR: return "screen";
	}
	return "snapshot";
}

int media_mount_end(xMount* m) {
	emu_lock();
	np_settle_host();
	bool put = media_mount_put(m);
	if (put) x_media_replaced();
	emu_unlock();
	if (!put) {
		xlog(XLG_FILE, XLL_INFO, "open %s: something else went in meanwhile", m->path.toLocal8Bit().constData());
		return ERR_CANCEL;
	}
	media_mount_note(m);
	return ERR_OK;
}

void media_mount_note(xMount* m) {
	QByteArray name = m->path.toLocal8Bit();
	last_as_kind = media_kind(m->comp, m->ftype);
	last_as_drv = m->drv;
	last_loaded = m->path;
	xFileTypeInfo* inf = file_find_type(m->ftype);
	if (m->disk) {
		xlog(XLG_FILE, XLL_INFO, "open %s into drive %c: %s", inf->name, 'A' + m->drv, name.constData());
	} else {
		xlog(XLG_FILE, XLL_INFO, "open %s: %s", inf->name, name.constData());
	}
}

void media_mount_fail(xMount* m) {
	last_as_kind = AS_NONE;
	QByteArray name = m->path.toLocal8Bit();
	if (!m->why.isEmpty()) {
		xlog(XLG_FILE, XLL_WARN, "open %s: %s", name.constData(), m->why.toLocal8Bit().constData());
		shitHappens(m->why.toLocal8Bit().constData());
		return;
	}
	xlog(XLG_FILE, XLL_WARN, "open %s failed, error %i", name.constData(), m->err);
	file_errors(m->err);
}

// after end the Tape or the Floppy holds what went out
void media_mount_free(xMount* m) {
	if (m->tape) tape_destroy(m->tape);
	if (m->flp) flpDestroy(m->flp);
	m->tape = nullptr;
	m->flp = nullptr;
}

static xMediaOpen media_last = {QString(), FG_ALL, 0, 0, false};

void media_opened(const QString& path, int id, int drv, int run, bool pinned, bool newGame) {
	media_last = {path, id, drv, run, pinned};
	if (drv < 1) {				// a disk in drive B is not the program
		labels_image(path);
		if (newGame) game_set(last_loaded.isEmpty() ? path : last_loaded);
	}
}

xMediaOpen media_last_open() {
	return media_last;
}

// Reload after a save is put back: the game the title names, on the save's machine; a
// machine's save names none, and Reload keeps to the file it had, as with a name from elsewhere
static void media_follow_game() {
	const QString img = game_image();
	if (img.isEmpty() || media_elsewhere(img) || szx_net_strange(img, QString()) || arc_not_file(img)) return;
	if (!media_last.path.isEmpty() && same_image(img, media_last.path)) {
		media_last.pinned = true;	// opened before: into the same drive, run or not
		return;
	}
	media_last = {img, FG_ALL, 0, conf.autorun, true};
}

// Run the machine on to the end of the next INT acknowledge, where loading puts
// a .sna with interrupts off back, a frame and a bit at most. Returns 0 if it
// never got there: interrupts kept off, or a breakpoint.
static int snap_align(Computer* comp) {
	CPU* cpu = comp->cpu;
	int flen = comp_frame_ticks(comp);
	int t0 = comp->tickCount;
	int done = 0;
	emu_lock();
	while ((comp->tickCount - t0 < flen + flen / 4) && !done && !comp->flgBRK) {
		int iff = cpu->flgIFF1;
		int pc = cpu->regPC;
		int sp = cpu->regSP;
		snd_scope_step(comp, compExec(comp));
		// taken: interrupts went off and the pc was pushed - past a HALT if the
		// cpu sat in one - where a DI pushes nothing
		if (iff && !cpu->flgIFF1 && (cpu->regSP == ((sp - 2) & 0xffff))) {
			int ret = memRd(comp->mem, cpu->regSP) | (memRd(comp->mem, (cpu->regSP + 1) & 0xffff) << 8);
			done = (ret == pc) || (ret == ((pc + 1) & 0xffff));
		}
	}
	emu_unlock();
	return done;
}

// Whether a snapshot saved by hand carries its media: 1 yes, 0 no, -1 cancelled.
// The Save dialog's line picked says it and is remembered; on the first save the
// line left as it was is asked about, once. No dialog (the command line): the
// setting, embedded until answered.
static int snap_carry(const QString& words, const QString& picked, const QString& carryLine, const QString& preLine) {
	int& mode = conf.saves.snapMedia;
	if (carryLine.isEmpty()) return mode != SNAP_MEDIA_LINKS;
	// .szx typed over another format's line says nothing of the media
	const bool said = (picked == carryLine) || (picked == ft_line(file_find_type(FL_SZX)));
	if ((mode == SNAP_MEDIA_ASK) && (!said || (picked == preLine))) {
		QMessageBox box(QMessageBox::Question, "Save Snapshot", QString("<b>Put the %0 into the snapshot?</b>").arg(words),
			QMessageBox::NoButton, fileDlgParent);
		box.setInformativeText("Embedded, it loads even if the files are moved or changed. Linked, it is smaller but "
			"needs the files where they are.\n\n"
			"You are asked only once. To change it later, pick the other SZX type in the Save dialog.");
		QPushButton* embed = box.addButton("Embed", QMessageBox::YesRole);
		QPushButton* link = box.addButton("Link Only", QMessageBox::NoRole);
		box.addButton(QMessageBox::Cancel);
		box.setDefaultButton(embed);
		box.exec();
		if (box.clickedButton() == embed) mode = SNAP_MEDIA_CARRY;
		else if (box.clickedButton() == link) mode = SNAP_MEDIA_LINKS;
		else return -1;
	} else if (said) {
		mode = (picked == carryLine) ? SNAP_MEDIA_CARRY : SNAP_MEDIA_LINKS;
	}
	return mode == SNAP_MEDIA_CARRY;
}

std::function<void(const QString& what, const QString& path)> file_saved;

// The dialog for a save: its types, the one it opens on (none: the first) and the name it offers.
// The mode is set before the filter, so that Qt gives the name left in it that type's extension:
// else a game.szx just opened stays one with SNA picked
static QFileDialog* file_dialog_save_mode(const QString& title, const QString& flt, const QString& pick, const QString& suggest, bool own = false) {
	QFileDialog* filer = file_dialog();
	QLineEdit* le = filer->findChild<QLineEdit*>("fileNameEdit");
	const QString before = le ? le->text() : QString();
	filer->setWindowTitle(title);
	filer->setAcceptMode(QFileDialog::AcceptSave);
	filer->setNameFilter(flt);
	if (!pick.isEmpty()) filer->selectNameFilter(pick);
	file_dialog_filtered(filer);
	file_dialog_keep_name(filer, before);
	file_dialog_offer(filer, suggest, own);
	filer->setHistory(QStringList());
	return filer;
}

// Whether path may be written; typed is the name before its extension was added. Qt has asked
// about typed, unless own is given: the file that is written over without asking
static bool file_replace_ok(QFileDialog* filer, const QString& typed, const QString& path, const QString& own) {
	QString q;
	if ((path != typed) && path_left_out(typed, path))	// before anything looks at it
		q = "%1 is a link that may lead to another computer.\nDo you want to save there?";
	else if (own.isEmpty() ? (path == typed) : (QFileInfo(path) == QFileInfo(own)))
		return true;
	else if (QFileInfo::exists(path))
		q = "%1 already exists.\nDo you want to replace it?";
	else
		return true;
	q = q.arg(QFileInfo(path).fileName());
	return plainBox(QMessageBox::Warning, filer->parentWidget(), filer->windowTitle(), q,
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

// The file to save to, empty if cancelled. full: the typed name with its extension. A No to
// replacing a file goes back to the dialog
static QString file_dialog_save(QFileDialog* filer, const std::function<QString(const QString&)>& full, const QString& own = QString()) {
	while (filer->exec()) {
		const QString typed = filer->selectedFiles().first();
		const QString path = full(typed);
		if (!file_replace_ok(filer, typed, path, own)) continue;
		conf.lastDir = std::string(QFileInfo(path).dir().absolutePath().toLocal8Bit().data());
		return path;
	}
	return QString();
}

// The format to save in: that of the extension typed, if the picked line's group has it, else the
// line's own. A name with no such extension gets the line's. NULL for a Tape or Disk line then:
// the caller finds the format by the completed name
static xFileTypeInfo* save_type(const QString& flt, QString* path, xFileGroupInfo** group) {
	xFileTypeInfo* line = file_detect_type(flt);	// a snapshot's or an export's line names its format
	xFileGroupInfo* grp = ft_snap(line) ? file_find_group(FG_SNAPSHOT) : file_detect_grp(flt);
	*group = grp;
	for (int i = 0; grp->child[i] != FL_NONE; i++) {
		xFileTypeInfo* inf = file_find_type(grp->child[i]);
		if (path->endsWith(inf->ext, Qt::CaseInsensitive)) return inf;
	}
	const char* ext = (line->id != FL_NONE) ? line->ext : grp->defext;
	if (ext && !path->endsWith(ext, Qt::CaseInsensitive)) path->append(ext);
	return (line->id != FL_NONE) ? line : NULL;
}

// the format of the last snapshot saved by the dialog, until exit: .szx at each start,
// as the others leave out much of the machine
static int snapFormat = FL_SZX;

int save_file(Computer* comp, const char* name, int id, int drv, int live, const QString& suggest) {
	QString path = QString::fromLocal8Bit(name);
	QString flt;
	QString ext;
	QString words;		// what an .szx can carry; the dialog's lines for it
	QString carryLine;
	QString preLine;
	xFileTypeInfo* inf = NULL;
	bool asked = false;	// by the dialog
	if (id == FG_DISK)
		id = disk_id[drv & 3];
	if (id == FG_ALL)
		id = detect_hw_id(comp->hw->id);
	int err = ERR_OK;
	if (path.isEmpty()) {
		flt = file_get_hw_filter(comp, id, 1);
		if (flt.isEmpty()) {
			flt = file_get_group_filter(comp, id, 1);
			if (flt.isEmpty())
				flt = file_get_type_filter(id, 1);
		}
		if (!flt.isEmpty()) {
			// the .szx line twice when there is media to carry: with it, or linked
			QStringList lines = flt.split(";;");
			const xFileTypeInfo* szx = file_find_type(FL_SZX);
			const int snap = lines.indexOf(ft_line(szx));
			if (snap >= 0) {
				preLine = lines[snap];
				words = carry_words(comp);
			}
			if (!words.isEmpty()) {
				carryLine = QString("%0 with %1 (%2)").arg(szx->name, words, szx->filt);
				lines.insert(snap, carryLine);
				flt = lines.join(";;");
				if (conf.saves.snapMedia != SNAP_MEDIA_LINKS) preLine = carryLine;
			}
			const QString last = ft_line(file_find_type(snapFormat));
			if ((snapFormat != FL_SZX) && lines.contains(last)) preLine = last;
			QFileDialog* filer = file_dialog_save_mode("Save File", flt, preLine, suggest);
			xFileGroupInfo* grp = NULL;
			path = file_dialog_save(filer, [&](QString name) {
				inf = save_type(filer->selectedNameFilter(), &name, &grp);
				return name;
			});
			asked = !path.isEmpty();
			if (asked) {
				flt = filer->selectedNameFilter();
				if (grp->id != FL_NONE) drv = grp->drv;
			}
		}
	}
	if (path.isEmpty()) {
		// no dialog: nothing of this kind can be written
		err = flt.isEmpty() ? ERR_CANT_SAVE : ERR_CANCEL;
		file_errors(err);
		return err;
	}
	if (drv < 0)
		drv = 0;
	if (!inf)
		// inf = file_ext_type(path);
		inf = file_find_hw_ext(comp->hw->id, path);
	if (inf) {
		xlog(XLG_FILE, XLL_INFO, "filetype: %s", inf->name);
		if (inf->save) {
			// a .sna has no frame position: a running machine is saved where
			// loading puts it back, a held one stays put and is told so
			if (inf->id == FL_SNA) {
				int aligned = live && !comp->rzx.play && snap_align(comp);
				if (!aligned)
					comp->msg = (char*)" SNA has no frame position. Use SZX ";
			}
			int carry = (inf->id == FL_SZX) ? snap_carry(words, flt, carryLine, preLine) : 0;
			if (carry < 0) return ERR_CANCEL;	// nothing to tell
			saveCarry = (carry > 0);
			mediasave_wait(comp);
			err = inf->save(comp, path.toLocal8Bit().data(), drv);
			saveCarry = false;
			if ((err == ERR_OK) && asked && ft_snap(inf))
				snapFormat = inf->id;
		} else {
			err = ERR_CANT_SAVE;
		}
	} else {
		err = ERR_FILE_TYPE;
	}
	if (err != ERR_OK)
		xlog(XLG_FILE, XLL_WARN, "save %s failed, error %i", path.toLocal8Bit().constData(), err);
	else if (file_saved)
		file_saved(media_place(path, FG_ALL, drv), path);
	file_errors(err);
	return err;
}

// never into an archive: an image from one is saved as a file of its own
static bool file_can_save(Computer* comp, const char* path) {
	if (!path || !*path || arc_split(QString::fromLocal8Bit(path))) return false;
	xFileTypeInfo* inf = file_find_hw_ext(comp->hw->id, QString::fromLocal8Bit(path));
	return inf && inf->save && !ft_export(inf);
}

// an image from an archive is offered beside the archive, under the entry's name;
// one whose file is gone (moved since a snapshot brought it back) or that a snapshot from
// elsewhere named (media_foreign) under its name
int save_back(Computer* comp, const char* path, int id, int drv) {
	const int slot = (id == FG_TAPE) ? 4 : (drv & 3);
	// another machine's name: where it goes is the user's to say
	if (media_not_ours(comp, slot))
		return save_file(comp, "", id, drv, 0, QFileInfo(QString::fromLocal8Bit(path)).fileName());
	if (file_can_save(comp, path)) {
		QString file = QString::fromLocal8Bit(path);
		if (QFileInfo(file).isFile() && !media_foreign(comp, slot)) return save_file(comp, path, id, drv);
		return save_file(comp, "", id, drv, 0, file);
	}
	QString img = path ? QString::fromLocal8Bit(path) : QString();
	return save_file(comp, "", id, drv, 0, arc_split(img) ? library_keep(arc_beside(img, QString())) : QString());
}


// Quick saves. A save is an .szx in the game's folder (xcore/saves.h); a
// machine that cannot be one is held in memory instead, until exit.
static xState* quickState = NULL;
static std::string quickMac;		// the machine the one in memory is of

// The file is only built while the machine is held, and packed after: packing
// several megabytes of an Evo's memory would hold it for frames.
int quick_save(Computer* comp, const QString& path) {
	szxBuf b;
	int res = 0;
	emu_lock();
	int can = szxCanSave(comp);
	if (!can) {
		if (!quickState) quickState = xstate_create();
		res = (quickState && xstate_save(quickState, comp)) ? 1 : 0;
		quickMac = res ? conf.macId : std::string();
	}
	int built = can && !path.isEmpty() && (build_szx(comp, &b, conf.saves.carry) == ERR_OK);
	emu_unlock();
	if (built && (szx_write(&b, path.toLocal8Bit().data()) == ERR_OK))
		res = 2;
	return res;
}

// what a quick load replaced, to take it back with: an .szx in memory carrying
// its media, or the machine's state when it cannot be one
typedef struct {
	QByteArray szx;
	xState* st;
	std::string mac;
	xGame game;
	QString watched;	// the game the watches were for: not the one that runs after a reset or a session
} quickKept;

static quickKept undoKept = {QByteArray(), NULL, std::string(), xGame(), QString()};

// A quick save may be from before what a recording has logged since, so the
// recording joins there instead of going back with the machine. A breakpoint
// hit it holds is from then, not for now.
int quick_xstate_load(xState* st, Computer* comp) {
	rzxRecPos rec = comp->rzx.rec;
	int res = xstate_go_back(st, comp);
	if (res) comp_brk_clear(comp);
	if (res) press_drop(comp);
	if (res) ds_retake();		// the drives as they stand now, no seek heard to them
	if (res && rec.on) {
		comp->rzx.rec = rec;
		rzx_rec_touch();
	}
	return res;
}

// the machine as it is now, into k (held)
static bool quick_keep(Computer* comp, quickKept* k) {
	k->szx.clear();
	k->mac.clear();
	k->game = game_now();
	k->watched = watches_game(nullptr);
	if (szxCanSave(comp)) {
		szxBuf b;
		if (build_szx(comp, &b, true) != ERR_OK) return false;
		k->szx = QByteArray((const char*)b.data, (int)b.len);
		sb_free(&b);
	} else {
		if (!k->st) k->st = xstate_create();
		if (!k->st || !xstate_save(k->st, comp)) return false;
	}
	k->mac = conf.macId;
	return true;
}

// ...and back (held)
static int quick_put(Computer* comp, quickKept* k) {
	int res = 0;
	if (!k->szx.isEmpty()) {
		if (comp->rzx.play) rzxStop(comp);
		res = (loadSZX_buf(comp, (const unsigned char*)k->szx.constData(), k->szx.size()) == ERR_OK);
		if (res) {
			szx_set_exact(true);
			szx_mount(comp, QString());
			szx_set_exact(false);
			press_drop(comp);
			rzx_rec_touch();
		}
	} else if (k->st) {
		res = quick_xstate_load(k->st, comp);
	}
	if (res) {
		game_put(k->game);
		last_snapshot = k->game.image;
		media_follow_game();
		labels_rom_scan(comp);		// an SZX may hold a ROM of its own
	}
	return res;
}

bool np_szx_take(Computer* comp, std::vector<unsigned char>* out) {
	szxBuf b;
	szx_set_all_ram(1);
	int res = build_szx(comp, &b, true, true);
	szx_set_all_ram(0);
	if (res != ERR_OK) return false;
	out->assign(b.data, b.data + b.len);
	sb_free(&b);
	return true;
}

// the machine as it is, for quick_undo: taken before a quick load switches
// the machine, which resets it
static quickKept redoKept = {QByteArray(), NULL, std::string(), xGame(), QString()};

void quick_keep_undo(Computer* comp) {
	emu_lock();
	if (!quick_keep(comp, &undoKept)) undoKept.mac.clear();
	emu_unlock();
}

static bool quickLoading = false;

bool quick_loading() {
	return quickLoading;
}

int quick_load(Computer* comp, const QString& path) {
	emu_lock();
	quickLoading = true;
	const xGame was = game_now();
	game_set_save(path);
	const xGame game = game_now();
	szx_set_exact(true);
	int res = (load_file(comp, path.toLocal8Bit().data(), FG_ALL, 0) == ERR_OK);
	szx_set_exact(false);
	if (res) {
		cheats_forget();
		game_put(game);			// a question of the load may have been up: game_check had no image yet
		game_save_side(path, comp);
		media_follow_game();		// the user's own copy, before the game takes the drive's name
		game_save_media(path, comp);
		if (szx_net_strange(game_image(), QString())) game_forget();	// not in, and the title would look it up
		last_snapshot = game_image();	// the title names the game, not the save
	} else {
		game_put_back(was);
	}
	quickLoading = false;
	emu_unlock();
	if (res && game_image().isEmpty() && !game.hash.isEmpty()) watches_back(game.hash);	// a machine's save names none: the list stays
	return res;
}

int quick_load_held(Computer* comp) {
	if (!quickState || (quickMac != conf.macId)) return 0;
	emu_lock();
	int res = quick_xstate_load(quickState, comp);
	if (res) cheats_forget();
	emu_unlock();
	return res;
}

std::string quick_undo_machine() {
	return undoKept.mac;
}

void quick_undo_prepare(Computer* comp) {
	emu_lock();
	if (!quick_keep(comp, &redoKept)) redoKept.mac.clear();
	emu_unlock();
}

// back to before the last quick load; again, and that load is back
int quick_undo(Computer* comp) {
	if (undoKept.mac.empty() || (undoKept.mac != conf.macId)) return 0;
	emu_lock();
	const QString watched = undoKept.watched;
	int res = quick_put(comp, &undoKept);
	if (res && !redoKept.mac.empty())
		std::swap(undoKept, redoKept);
	redoKept.mac.clear();
	redoKept.szx.clear();
	if (res) cheats_forget();
	emu_unlock();
	if (res) watches_back(watched);
	return res;
}

// The save dialog on its own, for an export that is not one of the file types
// the tables above know. Same dialog as every other open and save in the app.
// own: a file that is written over without asking - the one a recording goes on in
QString file_ask_save(const char* title, const char* filter, const char* ext, const QString& suggest, const QString& own) {
	QFileDialog* filer = file_dialog_save_mode(title, filter, QString(), suggest, suggest == own);
	filer->setOption(QFileDialog::DontConfirmOverwrite, !own.isEmpty());
	const QString path = file_dialog_save(filer, [ext](const QString& name) {
		return name.endsWith(ext, Qt::CaseInsensitive) ? name : name + ext;
	}, own);
	filer->setOption(QFileDialog::DontConfirmOverwrite, false);
	return path;
}

// one file of one kind, to open
QString file_ask_load(const char* title, const char* filter) {
	QFileDialog* filer = file_dialog_open_mode(title, filter);
	if (!filer->exec()) return QString();
	QString path = filer->selectedFiles().first();
	conf.lastDir = std::string(QFileInfo(path).dir().absolutePath().toLocal8Bit().data());
	return path;
}

// old

void initFileDialog(QWidget* par) {
	fileDlgParent = par;
}

// Every Qt file dialog restores the column widths any Qt program last left in
// the shared QtProject settings, and a long image name gets cut in them. Give
// the name all the room the other columns do not need, whatever was stored.
// The size and the places list's width are ours (conf.fdlg), the same for all.
// Called on Show, after that restore; a native dialog has no tree and is skipped.
// Also tunes the QFileDialog::get*() dialogs, which may open in a big folder.
void fitFileDialog(QWidget* w) {
	QFileDialog* dlg = qobject_cast<QFileDialog*>(w);
	QTreeView* tree = dlg ? dlg->findChild<QTreeView*>("treeView") : nullptr;
	if (!tree) return;
	file_dialog_tune(dlg);
	file_dialog_recall(dlg);
	file_dialog_filtered(dlg);	// whatever patterns Qt put on the model since
	if (dlg != fileDlg) dialog_filter_shortcuts();		// file_dialog() has done it for ours
#ifdef _WIN32
	file_dialog_drives();
#endif
	QHeaderView* hdr = tree->header();
	hdr->setSectionResizeMode(QHeaderView::ResizeToContents);
	hdr->setSectionResizeMode(0, QHeaderView::Stretch);
	hdr->setStretchLastSection(false);
	// The size last left in any file dialog, inside the screen. Show comes before
	// QDialog's own showEvent, which centers the dialog at this size.
	bool whole = dlg->windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen);
	if ((conf.fdlg.w > 0) && (conf.fdlg.h > 0) && !whole) {
		QWidget* par = dlg->parentWidget();
		QScreen* scr = par ? par->window()->screen() : dlg->screen();
		QSize sz(conf.fdlg.w, conf.fdlg.h);
		if (scr) {
			// the frame is known after the first show; before it, a guess, so the title bar stays on the screen
			QSize frame = dlg->frameGeometry().size() - dlg->size();
			if (frame.height() <= 0) {
				int edge = dlg->style()->pixelMetric(QStyle::PM_DefaultFrameWidth);
				frame = QSize(2 * edge, dlg->style()->pixelMetric(QStyle::PM_TitleBarHeight) + 2 * edge);
			}
			sz = sz.boundedTo(scr->availableGeometry().size() - frame.expandedTo(QSize(0, 0)));
		}
		sz = sz.expandedTo(dlg->minimumSizeHint());
		if (sz != dlg->size()) dlg->resize(sz);
	}
	// The places list on the left: the width the user dragged, else its widest
	// name but at most a third, a longer name cut. Qt's shared settings give
	// whatever width any Qt program left there.
	QSplitter* split = dlg->findChild<QSplitter*>("splitter");
	QListView* side = dlg->findChild<QListView*>("sidebar");
	if (!split || !side || (split->indexOf(side) != 0) || (split->count() != 2)) return;
	if (dlg->layout()) dlg->layout()->activate();
	QList<int> sz = split->sizes();
	int total = sz[0] + sz[1];
	int want;
	if (conf.fdlg.side >= 0) {
		want = qMin(conf.fdlg.side, qMax(total - 200, 0));	// the files keep some room
	} else {
		xSideRows* rows = dynamic_cast<xSideRows*>(side->itemDelegate());
		if (rows) rows->full = true;
		int need = side->sizeHintForColumn(0) + 2 * side->frameWidth() + side->verticalScrollBar()->sizeHint().width();
		if (rows) rows->full = false;
		want = qMin(need, total / 3);
	}
	if (want != sz[0]) split->setSizes({want, total - want});
}

// ERR_OK once the changed medium is safe to lose: saved, or the user said No
static int ask_save_changed(Computer* comp, QString what, const char* at, int id, int drv) {
	// the question's loop runs on: a session's STATE may put other media in meanwhile
	const QByteArray was(at ? at : "");
	const int slot = (id == FG_TAPE) ? 4 : (drv & 3);
	const unsigned gen = media_gen(comp, slot);
	if (!was.isEmpty())
		what += ": " + arc_name(QString::fromLocal8Bit(was));
	QMessageBox mbox;
	mbox.setText(QString("<b>%0 has been changed</b>").arg(what.toHtmlEscaped()));
	mbox.setInformativeText("Do you want to save it?");
	mbox.setStandardButtons(QMessageBox::Yes|QMessageBox::No|QMessageBox::Cancel);
	mbox.setIcon(QMessageBox::Warning);
	const int ans = mbox.exec();
	if ((ans != QMessageBox::Cancel) && (media_gen(comp, slot) != gen)) return ERR_CANCEL;
	const char* path = was.isEmpty() ? NULL : was.constData();
	switch (ans) {
		case QMessageBox::Yes: {
			// what is recorded so far goes into the save as a block, and back to the
			// recording if there is no save: the tape stays and the block is not cut
			Tape* tape = comp->tape;
			bool part = (id == FG_TAPE) && tape_recording_part(tape);
			int changed = tape->changed;
			if (part) {
				emu_lock();
				tapStoreBlock(tape);
				emu_unlock();
			}
			int res = save_back(comp, path, id, drv);
			if (part && (res != ERR_OK)) {
				emu_lock();
				tapUnstoreBlock(tape);
				tape->changed = changed;
				emu_unlock();
			}
			return res;
		}
		case QMessageBox::No: return ERR_OK;
	}
	return ERR_CANCEL;
}

int saveChangedDisk(Computer* comp,int id) {
	id &= 3;
	Floppy* flp = comp->dif->flp[id];
	if (mediasave_now(comp, id) || !flp->changed) return ERR_OK;
	return ask_save_changed(comp, QString("Disk %0").arg(QChar('A' + id)), flp->path, FG_DISK, id);
}

int saveChangedTape(Computer* comp) {
	Tape* tape = comp->tape;
	if (!tape_changed(tape)) return ERR_OK;
	if (mediasave_now(comp, 4) && !tape_changed(tape)) return ERR_OK;	// a block being recorded is asked about
	return ask_save_changed(comp, "Tape", tape->path, FG_TAPE, -1);
}

bool saveChangedMedia(Computer* comp, bool tape, bool own) {
	for (int i = 0; i < 4; i++)
		if (!(own && media_session(comp, i)) && (saveChangedDisk(comp, i) != ERR_OK)) return false;
	return !tape || (own && media_session(comp, 4)) || (saveChangedTape(comp) == ERR_OK);
}

int testSlotOn(Computer* comp) {
	int res = 0;
	for (int i = 0; i < 256; i++) {
		if (comp->mem->map[i].type == MEM_SLOT) {
			res = 1;
			i = 256;
		}
	}
	return res;
}
