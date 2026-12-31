#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFileSystemModel>
#include <QItemDelegate>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QGroupBox>
#include <QGridLayout>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QTreeView>
#include <QWheelEvent>
#include <QUrl>

#include <functional>

#include "classes.h"

#if QT_VERSION < QT_VERSION_CHECK(6,0,0)
	#include <QRegExpValidator>
#else
	#include <QRegularExpressionValidator>
	typedef QRegularExpressionValidator QRegExpValidator;
#endif

// common

// a page of the manual and a part of it: a release's own copy if it has one, else the web's
QUrl manual_url(const QString& page = QString(), const QString& part = QString());

// Boxes of plain text: a name in it is shown as it is, whatever is in it
void shitHappens(const char*);
bool areSure(const char*, bool rich = false);	// rich: HTML, its names escaped by the caller
QMessageBox::StandardButton plainBox(QMessageBox::Icon icon, QWidget* parent, const QString& title, const QString& text,
	QMessageBox::StandardButtons btns = QMessageBox::Ok, QMessageBox::StandardButton def = QMessageBox::NoButton);
// a tip with a name in it: shown as it is too (Qt takes one with a tag in it for HTML)
QString plainTip(const QString& text);
void boxFitButtons(QMessageBox& box);	// as wide as their text under a style sheet
bool fdaTurnOff(QWidget* parent);
void showInfo(const char*);

int getRFIData(QComboBox*);
QString getRFSData(QComboBox*);
void setRFIndex(QComboBox*, QVariant, int = 0);
int comboFitWidth(QComboBox*);
QColor bg_tint(const QColor&);

// subclasses

#define	XHS_BGR	1		// change background if value changed
#define	XHS_DEC	(1<<1)		// hex/dec switch enabled
#define XHS_FILL (1<<2)		// as wide as the biggest value: leading zeros in hex, spaces in decimal
#define XHS_UPD (1<<3)		// force update text, reset after using
#define XHS_AUTOW (1<<4)	// keep width as narrow as the value needs
#define XHS_SPLIT (1<<5)	// light the bytes that changed, not the whole value
#define XHS_LIT (1<<6)		// keep the field lit whatever the value does
#define XHS_BLANK (1<<7)	// may hold nothing at all, shown as dashes
#define XHS_ADDR (1<<8)		// an address: base and sign as the debugger writes numbers
#define XHS_NUMS (1<<9)		// the base the debugger writes numbers in, no sign (a register)

class xHexSpin : public QLineEdit {
	Q_OBJECT
	public:
		xHexSpin(QWidget* = NULL);
		void setValue(int);
		int getValue();
		void setXFlag(int);
		void setBase(int);
		void updatePal();
		void refitWidth();
		void setSplit(bool);
		void setBlank();	// show no value at all, until one is set or typed
		bool isBlank() const;	// holding nothing, the way setBlank() left it
		void setLit(bool);
		int getMax();
		void numFmt();		// XHS_ADDR: the debugger's numbers moved
	signals:
		void valueChanged(int);
	public slots:
		void setMin(int);
		void setMax(int);
	private slots:
		void onChange(int);
		void onTextChange(QString);
	private:
		int chgMask;		// bytes changed by the last setValue, bit 0 = the lowest
		bool isblank;		// holding nothing, with XHS_BLANK
		bool fixing = false;	// putting back a text that was refused: not a new one
		int fmtSeen = -1;	// the debugger's numbers numFmt() last set
		int hsflag;
		int base;
		int value;
		int min;
		int max;
		int len;		// digits of the biggest value, in the base shown
		int hexLen;		// the same in hex: two a byte
		int dlen;		// characters the text takes
		QString vtxt;
		QString sgnPre;		// XHS_ADDR in hex: the sign drawn beside the digits
		QString sgnPost;
		QRegExpValidator vldtr;
		void updateSign();
		bool updateMask();
		bool decPairs();
		int regChars();		// XHS_NUMS: characters the field is as wide as
		QString numText(int);
		void decTextChange(const QString&);
		void redraw();
		void unblank();
		void startEdit();
		int splitBytes();
		bool wholeFieldLit();
	protected:
		void changeEvent(QEvent*);
		void keyPressEvent(QKeyEvent*);
		void focusInEvent(QFocusEvent*);
		void wheelEvent(QWheelEvent*);
		void paintEvent(QPaintEvent*);
		void showEvent(QShowEvent*);
};

// A style sheet takes the whole slider over, tick marks included: Qt draws none
// once QSlider::groove or ::handle is styled, so every theme but the system one
// loses them. Draw them here in that case.
class xSlider : public QSlider {
	public:
		xSlider(QWidget* p = NULL);
	protected:
		void paintEvent(QPaintEvent*);
};

// A volume in percent: green-yellow-red zones, ticks, a detent at 100, a double click to def; label() after it
class xMixSlider : public QSlider {
	public:
		xMixSlider(int max, int def, QWidget* p = NULL);
		QLabel* label() const {return lab;}
		void mark(bool on);
	protected:
		void paintEvent(QPaintEvent*);
		void mouseMoveEvent(QMouseEvent*);
		void mouseDoubleClickEvent(QMouseEvent*);
		bool eventFilter(QObject*, QEvent*);
		void changeEvent(QEvent*);
	private:
		int def;
		QLabel* lab;
		void toDefault();
		int travel(int val);
		void showValue();
};

// A row of a sheet of settings: a name and a ticked slider. id: the slider's object name
// (may be null); step and tick: a key's step, and a page's and the ticks' distance
struct xSliderRow {const char* id; const char* name; const char* tip; int min; int max; int step; int tick; int def;};
// ...made at that row of a two-column grid: the name clicks to the slider
xSlider* slider_row(QGridLayout* lay, int row, const xSliderRow& r);
// ...and the button under such rows that puts each slider back to its row's def
QPushButton* slider_defaults(QGridLayout* lay, int row, const char* id, const xSliderRow* rows, xSlider* const* sld, int count);

// a color button's icon: a square of it
QIcon color_icon(const QColor& col);

// a closed list the wheel does not change: what is under it scrolls instead
class xWheelGuard : public QObject {
	public:
		xWheelGuard(QObject* par);
	protected:
		bool eventFilter(QObject*, QEvent*);
};

// The image in a drive or the deck as a drop-down: the box shows its path, and its
// list is a menu that fill makes as it opens - the other images of its set, as the
// drive and tape menus have them. With nothing in it, the menu says empty.
class QMenu;
class xPathBox : public QComboBox {
	public:
		xPathBox(QWidget* p = NULL);
		void setPath(const QString&);
		std::function<void(QMenu*)> fill;
		QString empty = "Nothing else in its set";
	protected:
		void showPopup();
};

// A menu's list where one is picked: its exclusive group, found by name, made
// the first time. It is the menu's, so it outlives clear() and takes the items
// of the next fill; a menu may hold several, by different names.
class QActionGroup;
class QMenu;
QActionGroup* xMenuGroup(QMenu*, const char* name);

// The mark of an item that opens a web page: a box with an arrow out of its
// corner, WEBMARK px square, drawn in the given colour
#define WEBMARK	10
void xWebMark(QPainter*, const QPoint& topLeft, const QColor&);

// A push button with its icon at the right edge and its text from the left,
// cut short to fit; Qt only centers the two together. The web mark can stand in
// for the icon.
class xSideButton : public QPushButton {
	public:
		xSideButton(QWidget* p = NULL);
		QSize sizeHint() const;
		void setWebMark(bool on) {web = on; updateGeometry(); update();}
	protected:
		void paintEvent(QPaintEvent*);
	private:
		bool web = false;
};

// A group box with an icon in front of its title. The title is padded with
// spaces to make room, since no style draws an icon there.
class xIconGroup : public QGroupBox {
	public:
		xIconGroup(const QString&, const QString&, QWidget* p = NULL);
		xIconGroup(QWidget* p = NULL);
		void setIcon(const QString&);
		void setText(const QString&);	// the title, the icon kept
	protected:
		void paintEvent(QPaintEvent*);
		void changeEvent(QEvent*);
	private:
		QIcon icon;
		QString text;
		void padTitle();
};

// A pop-up laid out like Advanced settings: fields with a name first, then a
// line, then check boxes with a name and, in italics, what they do.
class xSheetColumns;

class xOptSheet {
	public:
		QWidget* body;
		QLabel* note;		// the description of the last field that has one
		xOptSheet();
		QGroupBox* group(const QString&, int side = -1, const QString& icon = QString());
		// the name's label; icon: a 16 px picture where a check box would stand
		QLabel* field(const QString&, QWidget*, const QString& = QString(), const QString& icon = QString());
		QLabel* row(const QString&, QWidget*);
		void wide(QWidget*);
		void line();
		void check(QCheckBox*, const QString&, const QString&, bool global = false);
	private:
		QVBoxLayout* box;
		QWidget* rows;
		QGridLayout* grid;
		QHBoxLayout* pair;	// the row of frames side by side, while one is being filled
		QVBoxLayout* half[2];
		int nameSet;		// the column the frame being filled is in: 1 lines its names up apart
		xSheetColumns* cols;
		QLabel* text(const QString&);
};

// a label clicks the check box or radio button it stands for (hovered with it), or focuses its control
void label_for(QLabel*, QWidget*);
// a window's untied labels to their buddy, else to their grid or box row's one control
void label_rows(QWidget*);

// a control and what goes after it, as one field of a sheet
QWidget* fieldPair(QWidget*, QWidget*, bool);
QFrame* hline();		// a sunken rule across, between rows

// the machines, parted by family (options/setupwin.cpp)
void fill_machine_list(QComboBox*);

// The Board filter's picks, as the Sound page and the sound menus list them
// (options/setupwin.cpp): By machine (BOARD_MACHINE), No filter (BEEP_LINE), the types.
// sep: a line before it
struct xBoardPick {
	int val;
	QString name;
	QString tip;
	bool sep;
};
QList<xBoardPick> board_picks();
// ...and the Low cut and High cut beside it, as the page and the menus name them
struct xCutPick {
	QString name;
	QString tip;
};
enum {CUT_LOW = 0, CUT_HIGH};
QList<xCutPick> cut_picks();
QString board_type_name(int type);	// a BEEP_* type's name in those lists
QString psg_lay_name(int lay);		// an AY_* layout's: Mono, ABC...
QString board_machine_note();		// "By machine (TV (RF))": the running machine's board
extern const QString detail_sep;	// " - ", between a two-part list item's name and its detail

// a window over the middle of another, and the first time a window is shown,
// over the one it belongs to (see center_over in classes.cpp); a window with
// the xCenterOnce property gets the second from xApp on its first show
void center_over(QWidget*, QWidget*);
void center_once(QWidget*);

// Kept where saved if its title bar can be grabbed on a screen, else wholly over the
// parent's window, on its screen (none: the window's own). True when kept.
// CLIENT: saved is geometry() - move() takes the frame's corner and would walk the window down.
// FIT: kept, but moved wholly onto the screen it is on
enum {PW_CLIENT = 1, PW_KEEPSIZE = 2, PW_NOPLACE = 4, PW_FIT = 8};
bool place_window(QWidget* w, const QRect& saved, int flags);
QPoint fit_frame(const QRect& frame, const QRect& avail);	// the corner that puts it wholly inside

void help_window(QWidget* parent, QDialog** win, const QString& res, const QString& title);
void label_complete(QLineEdit*, bool asm_line = false);	// asm_line: an instruction, labels in its operands only
bool lab_char(QChar);

// An address field of the debugger. In a hex form its number carries the sign,
// which stays put while the digits are typed over; property DBG_NUM_OFF set on
// the field leaves it a plain one (a port, say). See classes.cpp
#define DBG_NUM_OFF "xDbgNumOff"
#define DBG_NUM_PORT "xDbgNumPort"	// a port: a number by the rule, no label, no tip of one
void dbg_num_field(QLineEdit*);
// what a number is: hex, decimal and binary, a line each; for an address (or a
// word, which may be one) the label there above them. name: the label it was typed as
QString dbg_num_tip(int val, bool adr, const QString& name = QString(), bool label = true);
// a dump byte's tip: where it is (and its label), the byte with the word read
// from there (word < 0: none) in hex and decimal, the byte in binary; a note
// line over them
QString dbg_byte_tip(int val, int word, const QString& where, const QString& label = QString(), const QString& note = QString());
// ...for the byte at a CPU address, as the CPU reads it now
QString dbg_cpu_byte_tip(int adr, const QString& note = QString());
// ...for byte ofs of a buffer of len bytes, the word too while it fits
QString dbg_buf_tip(const unsigned char* buf, int ofs, int len, const QString& where);
// a number's tip at a rectangle of a widget, nothing: hidden. above: over a
// number pointed at, gone when the mouse leaves it; else under a field being
// typed into, there until hidden. The other side at a screen edge
void dbg_show_tip(QWidget* wid, const QRect& at, const QString& text, bool above);
// a table's cell tip (ToolTipRole) over the cell, for a viewport's tooltip
// event: true when it was the hover's. dbg_cell_tips() makes every cell of a table show its own;
// dbg_cell_tip_follow() after a table's refresh puts the new value into a tip
// still up over it
class QAbstractItemView;
bool dbg_cell_tip(QAbstractItemView* view, QEvent* ev);
void dbg_cell_tips(QAbstractItemView* view);
void dbg_cell_tip_follow(QAbstractItemView* view);
// a register's field (XHS_NUMS) for its size and flags (xRegister): its range,
// the debugger's base, Split pairs and the width those make
void reg_field_setup(xHexSpin* fld, int size, int flag);
// what a register that is no number is for (IM, IFF1, IFF2), empty for the rest
QString dbg_reg_tip(const QString& name);

// the update check (updatewin.cpp): the settings as they apply to this build, the
// check a start makes when it is due, and Help > Check for Updates
int upd_period();		// UPC_*
int upd_channel();		// UP_RELEASES, UP_DEV
void upd_auto(QWidget* main);
void upd_check(QWidget* main);
// an update before the start (finished, or undone when cut short) and after the end (put in
// place, the new build started); true from upd_startup: it started another, this one ends
bool upd_startup();
void upd_report(QWidget* main);		// what the start found, once the window is up
bool upd_restarting();			// closing for Restart Now: no Quit? question
void upd_after_exit();
void upd_from_file(QWidget* main, const QString& zip);	// --update-from, for tests

// offers to get FFmpeg and does: true when there is one to use afterwards
bool ffmpeg_get(QWidget* parent);
// the Next's own SD card, made from a System/Next release or picked; own: made here
bool next_card_dialog(QWidget* parent, QString* path, bool* own, bool asked);
// System/Next for the program in file on the machine mac (empty: the running one): asked, downloaded
// and unpacked. why: sn_system_dir()'s reason there is none. false: the user said no, or was told why not
bool next_system_download(QWidget* parent, const QString& file, const std::string& mac, const QString& why);

// a download (xcore/download.h) followed on a bar and a line, "45 of 190 MB";
// done(status) once it has ended, whichever way. bar and line may be null; expect is
// the size known beforehand, for a server that does not say it
class xDownload;
struct dlStatus;
class QProgressBar;
void dl_follow(QObject* owner, xDownload* dl, QProgressBar* bar, QLabel* line, std::function<void(const dlStatus&)> done, qint64 expect = 0);

// a text that shortens in the middle to the width it gets, whole in its tooltip
class xElideLabel : public QLabel {
	public:
		xElideLabel(QWidget* p = NULL);
		void setFull(const QString&);
		QSize sizeHint() const;
		QSize minimumSizeHint() const;
	protected:
		void paintEvent(QPaintEvent*);
	private:
		QString full;
};

class xLabel : public QLabel {
	Q_OBJECT
	public:
		xLabel(QWidget* p = NULL);
		int id;
	signals:
		void clicked(QMouseEvent*);
	protected:
		void mousePressEvent(QMouseEvent*);
};

class xTreeBox : public QComboBox {
	Q_OBJECT
	public:
		xTreeBox(QWidget* p = NULL);
		void setDir(QString);
		void setCurrentFile(QString);
		QString currentFile();
	private:
		void showPopup();
		void hidePopup();
		QTreeView* tree;
		QFileSystemModel* mod;
};

enum {
	XTYPE_NONE = -1,
	XTYPE_ADR = 0,
	XTYPE_LABEL,
	XTYPE_DUMP,
	XTYPE_BYTE,
};

class xItemDelegate : public QItemDelegate {
	public:
		xItemDelegate(int);
		int type;
		QWidget* createEditor(QWidget*, const QStyleOptionViewItem&, const QModelIndex&) const override;
};

// a check column: an item view puts its check indicator at the left edge of the
// cell and draws it with the plain style, because the interface style sheets
// only ever name QCheckBox::indicator. Draw it centered under the header and
// through a real QCheckBox, so whatever the style says about checkboxes reaches
// these too.

class xCheckItem : public QStyledItemDelegate {
	public:
		xCheckItem(QObject* par = nullptr) : QStyledItemDelegate(par) {}
		void paint(QPainter*, const QStyleOptionViewItem&, const QModelIndex&) const;
		QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const;
	private:
		QSize boxSize(const QWidget*) const;
		QCheckBox tmpl;		// never shown, only asked how the style paints a checkbox
};

// tape player

#include "options/opt_tapecat.h"
#include "ui_tapewin.h"
#include "../libxpeccy/tape.h"

enum {
	TW_STATE = 0,
	TW_REWIND,
	TW_BREAK
};

// What the tape player window is being told to do. All of these are a person
// pressing a button: the emulation thread owns the tape and moves it there,
// and the window follows on its own refresh.
enum {
	TWS_PLAY = 1,
	TWS_REC,
	TWS_STOP,		// beats the automatics until the tape is started by hand
	TWS_OPEN,
	TWS_REWIND
};

class TapeWin : public QDialog {
	Q_OBJECT
	public:
		TapeWin(QWidget*);
	public slots:
		void updProgress(Tape*);
		void updList(Tape*);
		void upd(Tape*);
		void show();
	public:
		std::function<void(QMenu*)> others;	// the other sides of the tape, put in a menu
		std::function<void(int)> side;		// the previous (-1) or next (1) tape of its set in
		std::function<bool()> hasSides;		// ...and whether there is one
	signals:
		void wannaOpen();
		void wannaEject();
	private:
		Ui::TapeWin ui;
		int state;
		QByteArray tapeRaw;	// the path as the tape holds it, to notice a swap
		int tapeChanged = -1;	// tape->changed as the title shows it
		TapeCount played = {};	// how far the block has played, for the bar
	private slots:
		void doPlay();
		void doRec();
		void doStop();
		void doLoad();
		void doSave();
		void doExport();
		void doRewind();
		void doEject();
		void doDClick(QModelIndex);
		void doClick(QModelIndex);
		void setSpeed(int);
		void setOptions();
		void doBlkUp();
		void doBlkDn();
		void doBlkDel();
		void doToDisk(QAction*);
};

// rzx player

#include "ui_rzxplayer.h"
#include "../libxpeccy/spectrum.h"
#include "../libxpeccy/filetypes/filetypes.h"

enum {
	RWS_PLAY = 1,
	RWS_STOP,
	RWS_PAUSE,
	RWS_OPEN,
	RWS_REC,		// recording on or off
	RWS_MARK		// a bookmark in the recording
};

enum {
	RZC_START = 0,
	RZC_LEN,
	RZC_KIND,
	RZC_INFO,
	RZC_COUNT
};

// the blocks of a recording, one row each
typedef struct {
	QStringList cells;
	int frame;			// where a double click goes, -1 nowhere
	int frames;
	int blocks;			// input blocks in the row
	bool input;
} xRzxRow;

class xRzxModel : public xTableModel {
	public:
		xRzxModel(QObject* p = NULL);
		void fill(const rzxInfo*, double fps);
		int setCurrent(int frame);
		int frameAt(int row) const;
		// what fill() found, for the window's summary
		QString creator;
		QString machine;
		int snapStart;
		int snapInside;
		int snapEnd;
		int snapMarks;		// bookmarks, inside or at the end
	private:
		QList<xRzxRow> rows;
		QVariant data(const QModelIndex&, int) const;
		QVariant headerData(int, Qt::Orientation, int) const;
};

class RZXWin : public QDialog {
	Q_OBJECT
	public:
		RZXWin(QWidget*);
	public slots:
		void startPlay();
		void stop();
		void upd(Computer*);
		void recState(bool);
	signals:
		void stateChanged(int);
		void seekTo(int);
		void replay(QString);
	protected:
		bool eventFilter(QObject*, QEvent*);
	private:
		Ui::rzxPlayer ui;
		xRzxModel* model;
		int state;
		double fps;
		int recShown[3];	// what the recording's list was made from: snapshots, half seconds, rollbacks
		void fillInfo(const QString& path);
		void showInfo(const rzxInfo*);
		void fillRec(Computer*);
		void showPause();
		void setProgress(int,int);
	private slots:
		void playPause();
		void markPressed();
		void open();
		void doDClick(QModelIndex);
		void stopPressed();
		void recPressed();
};
