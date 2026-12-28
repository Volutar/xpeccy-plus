#pragma once

#include <QAbstractTableModel>
#include <QHeaderView>
#include <QIcon>
#include <QProgressBar>
#include <QStringList>
#include <QTableView>

#include "libxpeccy/spectrum.h"
#include "libxpeccy/tape.h"
#include "../classes.h"

// columns of the tape player's catalog
enum {
	TCC_BRK = 0,		// stop the tape here
	TCC_START,		// where it starts, from the tape's beginning
	TCC_DUR,		// how long the block plays
	TCC_SIZE,		// bytes in it
	TCC_NAME,		// the header's name, or what kind of block it is
	TCC_INFO,		// what the header says about the file
	TCC_COUNT
};

// the header icon does not go through Qt::DecorationRole: an item view draws
// that one at the left edge of the section, and the stop column is only wide
// enough for its content

#define	TCC_IconRole	(Qt::UserRole + 1)

#define	TCC_MIN_WIDTH	8	// let a column be as narrow as its content
#define	TCC_NAME_WIDTH	110

class xTapeCatModel : public xTableModel {
	Q_OBJECT
	public:
		xTapeCatModel(QObject* p = NULL);
		void fill(Tape*);
		long long startOf(int) const;	// in tape ticks; past the last block, the tape's length
	private:
		TapeBlockInfo* inf;
		QList<long long> from;
		QStringList start;
		QStringList dur;		// what the columns say, built once per fill: the
		QStringList name;		// view asks for these again on every repaint, and
		QStringList info;		// for every row it measures a column against
		QList<bool> named;		// ...and whether that name is the header's own
		QIcon icoBrk;
		int isNamed(int) const;
		QString headName(int) const;
		QString blockKind(int) const;
		QString blockInfo(int) const;
		QVariant data(const QModelIndex&, int) const;
		QVariant headerData(int, Qt::Orientation, int) const;
};

class xTapeCatHeader : public QHeaderView {
	Q_OBJECT
	public:
		xTapeCatHeader(QWidget* = NULL);
	protected:
		void paintSection(QPainter*, const QRect&, int) const;
		QSize sectionSizeFromContents(int) const;
};

class xTapeCatTable : public QTableView {
	Q_OBJECT
	public:
		xTapeCatTable(QWidget* = NULL);
		void fill(Tape*);
		void setCurrent(int);
		int current();			// the row the buttons work on, -1 for none
		void blkMove(Tape*, int dir);
		void blkDel(Tape*);
		long long startOf(int row) const {return model->startOf(row);}
	private:
		xTapeCatModel* model;
};

// Where the tape stands, of the whole of it, said on the bar: beside the fill while there
// is room, then on it. The bar draws itself in the style's colors, so that it knows what
// is under the text, and no style's own animation or shape is in the way
class xTapeBar : public QProgressBar {
	Q_OBJECT
	public:
		xTapeBar(QWidget* = NULL);
		void setPlace(long long at, long long len);	// tape ticks; no text with len 0
		QSize sizeHint() const;
		QSize minimumSizeHint() const {return sizeHint();}
	private:
		QString words;
		QColor back, edge, fill;
		bool known = false;		// the three are this style's
		void askStyle();
		void paintEvent(QPaintEvent*);
		void changeEvent(QEvent*);
};

// A tape block as a TR-DOS file, for the tape player.
enum {TDSK_NO = 0, TDSK_READY, TDSK_NEW, TDSK_FORMAT};
int tape_disk_ask(Computer*, int drive);
void tape_disk_make(Floppy*, int what);
int tape_blk_to_disk(Tape*, int blk, Floppy*, QString* msg);
