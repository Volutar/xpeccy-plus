#pragma once

#include <QAbstractTableModel>
#include <QDockWidget>
#include <QModelIndex>
#include <QMouseEvent>
#include <QTableView>
#include <QKeyEvent>
#include <QVariant>
#include <QDialog>

#include "xgui/xgui.h"
#include "ui_brkmanager.h"
#include "xcore/xcore.h"

class xBreakListModel : public xTableModel {
	Q_OBJECT
	public:
		xBreakListModel(QObject* = NULL);
		void update();
	private:
		int lastRows;		// to reset the model only when the list size changes
		int rowCount(const QModelIndex& = QModelIndex()) const;
		int columnCount(const QModelIndex& = QModelIndex()) const;
		QVariant data(const QModelIndex&, int) const;
		QVariant headerData(int, Qt::Orientation, int = Qt::DisplayRole) const;
		void sort(int, Qt::SortOrder);
};

#define	BRK_CHK_WIDTH	30	// the On/F/R/W columns
#define	BRK_ADR_WIDTH	150	// Addr where the panel is too narrow to share
#define	BRK_COND_WIDTH	60	// what Cond keeps whatever the addresses need

class xBreakTable : public QTableView {
	Q_OBJECT
	public:
		xBreakTable(QWidget* = NULL);
	public slots:
		void update();
	signals:
		void rqDisasm(int);
		void rqDasmDump();
	private:
		xBreakListModel* model;
		int addrWidth;		// width of the Addr column, kept over model resets. 0: none set yet
		unsigned setcol:1;	// we are setting the widths ourselves
		int defaultAddrWidth();
	private slots:
		void applyColumns();
		void colResized(int, int, int);
		void onCellClick(QModelIndex);
		void onDoubleClick(QModelIndex);
	protected:
		void keyPressEvent(QKeyEvent*);
		void changeEvent(QEvent*);
		void resizeEvent(QResizeEvent*);
};

QString brk_span_text(const xBrkPoint*);
QString brk_tip(const xBrkPoint&);		// all of a point in words, for a tip

class xBrkManager : public QDialog {
	Q_OBJECT
	public:
		xBrkManager(QWidget* = NULL);
		void edit(xBrkPoint*);
	private:
		Ui::BrkManager ui;
		xBrkPoint obrk;
		QDialog* helpWin;
		void setElements(int);
		void setLimits(int);
		int curType();
		bool readAdr(QString, int*, int*);
		bool readRange(xBrkPoint*, QString*, QLineEdit**);
		void adrError(QLineEdit*, QString);
	private slots:
		void confirm();
		void chaType(int);
		void chaCond(QString);
		void chaStart(QString);
		void chaAdr();
		void condHelp();
	signals:
		void completed(xBrkPoint, xBrkPoint);
};

#include "ui_form_brkpoints.h"

class xBreakWidget : public xDockWidget {
	Q_OBJECT
	public:
		xBreakWidget(QString, QString, QWidget* = nullptr);
	signals:
		void updated();
		void rqDisasm(int);
	public slots:
		void draw();
	private:
		Ui::BrkWidget ui;
		xBrkManager* brkManager;
		QAction* actLog;
		QAction* actDel;
	private slots:
		void addBrk();
		void editBrk();
		void confirmBrk(xBrkPoint, xBrkPoint);
		void delBrk();
		void openBrk();
		void saveBrk();
		void resetBrk();
		void openLog();
};
