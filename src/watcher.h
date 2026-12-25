#pragma once

#include "libxpeccy/spectrum.h"
#include "xgui/xgui.h"
#include "xgui/labelist.h"

#include "ui_watcher.h"
#include "ui_wch_new.h"
#include "xcore/watches.h"

#include <QDialog>

#include <QCheckBox>

#define WCH_BYTES	16	// bytes a watch shows, a column each; its address spans the last three

enum {
	WUT_CPU = 0,
	WUT_RAM,
	WUT_ROM
};

class xWatchModel : public QAbstractItemModel {
	Q_OBJECT
	public:
		xWatchModel();
		void update();
		bool sync();		// the list is another now: true, all rows anew
	private:
		int rows = 0;		// of the list as last seen
		unsigned gen = 0;
		QModelIndex index(int, int, const QModelIndex& = QModelIndex()) const;
		QModelIndex parent(const QModelIndex&) const;
		int rowCount(const QModelIndex& = QModelIndex()) const;
		int columnCount(const QModelIndex& = QModelIndex()) const;
		QVariant data(const QModelIndex&, int = Qt::DisplayRole) const;
//		QVariant headerData(int, Qt::Orientation, int = Qt::DisplayRole) const;
};

class xWatcher : public QDialog {
	Q_OBJECT
	public:
		xWatcher(QWidget* = NULL);
	public slots:
		void fillFields(Computer*);
		void show();
		void updateStyle();
	private:
		int curwch = -1;		// the watch in the editor, -1: a new one
		unsigned loads = 0;		// watches_loads() it is a row of
		Ui::Watcher ui;
		xWatchModel* model;
		xLabeList* listwin;
		QList<QLabel*> regLabels;
		QList<xHexSpin*> regValues;
		QList<QCheckBox*> regBits;
		int getCurRow();
		void fitColumns();
		void syncList();
		void editorShow(const xWatch&);
		void setRegs(const xRegBunch&);
		void setupRegs(const xRegBunch&);
		int setupKey = -1;		// the numbers and Split pairs setupRegs() was done for
		const cpuCore* regCore = nullptr;	// the CPU layoutRegs() was done for
		void layoutRegs(CPU*);
		void placeRegs(const xRegBunch&);

		QDialog* newWch;
		xLabeList* labswin;
		Ui::WatcherAdd nui;
	private slots:
		void newWatcher();
		void delWatcher();
		void edtWatcher();
		void showWatcher(bool);
		void rowPicked();
		void confirmNew();
		void insertLabel(QString);
};
