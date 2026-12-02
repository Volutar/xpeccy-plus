#pragma once

#include <QTableView>
#include <QAbstractTableModel>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QHeaderView>
#include <QDockWidget>
#include <QMenu>
#include <QComboBox>
#include <QTimer>
#include <QItemDelegate>

#include "../../xcore/xcore.h"
#include "../../xgui/xgui.h"

// Dump layout, shared with the disk dump so both read the same way: cells of a
// fixed width, lined up from the left, with a gap every DUMP_GROUP bytes.
#define DUMP_GROUP	4
#define DUMP_GAP	10
#define DUMP_MAXBYTES	16
#define DUMP_TEXTCOL	(DUMP_MAXBYTES + 1)	// column 0 is the address
#define DUMP_COLS	(DUMP_MAXBYTES + 2)

// One byte cell, the same in every dump so they read alike. Cells are aligned
// right: a wider cell then puts its extra space on the left, which is what
// makes the gap between groups land exactly on the boundary.
int dump_cell_width(const QFontMetrics&);

enum {
	XCP_437 = 0,	// the IBM PC's own: the Latin one of the 80s and 90s
	XCP_1251,
	XCP_866,
	XCP_KOI8R
};

// a dump row's bytes as text in a code page (XCP_*), a dot for a control code
QString getDumpString(QByteArray bts, int cp);
// the code pages, as a dump's list offers them
void dump_codepage_items(QComboBox* box);
// a page as a file name says it: RAM5, ROM2, DIV3, DIVROM
QString dump_page_token(int area, int page);

enum {
	XVIEW_NONE = 0,
	XVIEW_CPU,
	XVIEW_RAM,
	XVIEW_ROM,
	XVIEW_DIV,	// divMMC's RAM, by 8K bank (the dump only)
};

// the text column's selected characters, a bit each from the row's first byte
#define DUMP_SEL_ROLE	(Qt::UserRole + 1)

class xDumpModel : public xTableModel {
	Q_OBJECT
	public:
		xDumpModel(QObject* = NULL);
		int codePage;
		unsigned int dmpadr;
		unsigned int maxadr;
		int dmpsize;
		// a page view's own selection (the CPU view's: blockStart/blockEnd)
		int selMode;
		int selPage;
		int selStart;			// -1: none
		int selEnd;
		bool selRange(int* start, int* end) const;	// the selection of the view on show
		QByteArray bytes(int start, int end) const;
		int shownAdr(int adr) const;	// as the address column writes it
		void setMode(int, int, int, int);
		int rowCount(const QModelIndex& = QModelIndex()) const;
		int columnCount(const QModelIndex& = QModelIndex()) const;
		Qt::ItemFlags flags(const QModelIndex&) const;
		QVariant data(const QModelIndex&, int) const;
		bool setData(const QModelIndex&, const QVariant&, int);
	signals:
		void s_adrch(int);
		void s_datach();
	private:
		int mode;
		int page;
		int pgbase;
		int pgsize;
		int mrd(int) const;
		void mwr(int, unsigned char);
		QString cellTip(int adr, const QString& note) const;
		bool isSel(int adr) const;
};

// the text column, a character a cell: the selection and a click find their byte. It
// keeps the caret too: the current byte, filled in the column clicked last, outlined in the other
class xDumpText : public QItemDelegate {
	public:
		xDumpText(QAbstractItemView* view);
		int charAt(const QRect& cell, int x, int count) const;
		bool active = false;	// the text column has the filled caret
		void clicked(QMouseEvent*);	// a click on a cell sets the active column
		// a byte cell's option: the caret's cell unselected, but for the filled caret; true: outline it
		bool byteCell(QPainter*, QStyleOptionViewItem*, const QModelIndex&) const;
		void outline(QPainter*, const QStyleOptionViewItem&, const QModelIndex&) const;
		QWidget* createEditor(QWidget*, const QStyleOptionViewItem&, const QModelIndex&) const override {return nullptr;}
	protected:
		void paint(QPainter*, const QStyleOptionViewItem&, const QModelIndex&) const override;
	private:
		QAbstractItemView* view;
		mutable int cw = 0;		// as last painted
		mutable int margin = 3;
};

// the byte a character is in a code page (XCP_*), -1: none
int dump_char_byte(QChar, int cp);
// a cell the caret can be on: a byte shown
bool dump_byte_cell(const QAbstractItemView*, const QModelIndex&);

// the byte cells of a dump, on its delegate B, with the caret
template <class B> class xDumpByte : public B {
	public:
		template <class... A> xDumpByte(const xDumpText* t, A... a) : B(a...), text(t) {}
	protected:
		void paint(QPainter* pnt, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
			QStyleOptionViewItem o(opt);
			bool box = text->byteCell(pnt, &o, idx);
			B::paint(pnt, o, idx);
			if (box) text->outline(pnt, o, idx);
		}
	private:
		const xDumpText* text;
};

class xDumpTable:public QTableView {
	Q_OBJECT
	public:
		xDumpTable(QWidget* = NULL);
		int rows();
		void setCodePage(int);
		void setMode(int, int, int, int);
		void update();
//		int getAdr();
		unsigned int limit();
		void setRowBytes(int);		// 0 = as many groups as fit, else a fixed count
		int mode;
		bool selection(int* start, int* end);
		QByteArray selBytes();
		QList<QByteArray> selRows();
		int shownAdr(int adr);
		void dropSelection();		// a page view's too, no signal
		const xDumpText* textDelegate() const {return text;}
		void stepCaret();		// a byte typed: on to the next, the end of memory stays
	public slots:
		void setAdr(int);
		int getCurrentAdr();
		void setLimit(unsigned int);
	private slots:
		void curAdrChanged();
		void dragStep();
	signals:
		void s_datach();
		void s_blockch();
		void s_adrch(int);
		void s_curadrch(int);
	private:
		int pagesize;
		int pagenum;
		int rowBytes;			// what setRowBytes was given
		void layoutColumns();
		void gotoReg(const char*);
		xDumpModel* model;
		xDumpText* text;
		int anchor;			// a page view's selection starts here (the CPU view's: blockAnchor), -1: the caret
		bool dragging;
		QPoint dragPos;
		int dragDir;			// past the top -1, the bottom 1
		QTimer* dragTimer;
		int& anchorRef();
		void dragStop();
		void hideEvent(QHideEvent*) override;
		int byteAt(const QPoint&);
		int selTo(int pos, int anc);
		void focusOutEvent(QFocusEvent*) override;
		void putCaret(int);
		bool typeChar(QKeyEvent*);
		void selSet(int, int);
		void selClear();
		void dragTo();
		int row_count;
		void keyPressEvent(QKeyEvent*);
		void mousePressEvent(QMouseEvent*);
		void mouseMoveEvent(QMouseEvent*);
		void mouseReleaseEvent(QMouseEvent*);
		void wheelEvent(QWheelEvent*);
		void resizeEvent(QResizeEvent*);
};

// the DUMP's byte cells: the second hex digit typed writes the byte and steps on
class xDumpHex : public xDumpByte<xItemDelegate> {
	public:
		xDumpHex(xDumpTable* t) : xDumpByte<xItemDelegate>(t->textDelegate(), XTYPE_BYTE), table(t) {}
		QWidget* createEditor(QWidget*, const QStyleOptionViewItem&, const QModelIndex&) const override;
	private:
		xDumpTable* table;
};

#include "ui_form_dump.h"

class xDumpWidget : public xDockWidget {
	Q_OBJECT
	public:
		xDumpWidget(QString, QString, QWidget* = nullptr);
		void setLimit(int);
		int viewArea(int* page);	// the area (CELL_*) and page on show, CELL_NONE: the CPU's
		bool selection(int* start, int* end);	// on the view on show, as the Save dump dialog counts
		void dropSelection();
	signals:
		void s_adrch(int);
		void s_curadrch(int);
		void s_datach();
		void s_blockch();
		void s_brkrq(int, int, int);
	public slots:
		void draw();
		void setAdr(int);
	private:
		Ui::MemDump ui;
		QMenu* cellMenu;
		QAction* actCopyHex;
		QAction* actCopyDB;
		QAction* actCopyText;
		QAction* actSaveBin;
		QString binName(int start, int end);
		int ramBase;
		int romBase;
		QItemDelegate* xid_addr;
		QItemDelegate* xid_byte;
	private slots:
		void adr_changed(int);
		void modeChanged();
		void cp_changed();
		void bytes_changed();
		void refill();
		void customMenu(const QPoint&);
		void brkAction();
		void copyHex();
		void copyDB();
		void copyText();
		void saveBin();
};
