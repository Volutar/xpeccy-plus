#pragma once

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTreeView>
#include <QTreeWidget>
#include <functional>

#include "../xcore/download.h"
#include "../xcore/zxdb.h"

class xLibModel;

// File > Online Library: a program found in ZXDB's list (xcore/zxdb.h), one of its files
// downloaded into the cache folder and opened. The search is local; the network sees one
// request, for the file.
class xLibWin : public QDialog {
	public:
		xLibWin(QWidget* = NULL);
		~xLibWin();
		void showWindow();
		std::function<void(const QString& path)> open;	// the file is on the disk
	protected:
		bool eventFilter(QObject*, QEvent*);
		void hideEvent(QHideEvent*);
		void moveEvent(QMoveEvent*);
		void resizeEvent(QResizeEvent*);
	private:
		zxdbList list;
		QList<zxdbFile> files;		// of the entry picked
		xDownload dl;
		bool loading;			// a download is on
		QLineEdit* find;
		QComboBox* boxGroup;
		QComboBox* boxMachine;
		QTreeView* view;
		xLibModel* model;
		QLabel* labEntry;
		QTreeWidget* tree;
		QLabel* labLine;
		QProgressBar* bar;
		QPushButton* btnPage;
		QPushButton* btnOpen;
		void read();
		void columns();
		void search();
		void entryPicked();
		void say(const QString& text);
		void sayFound();
		void busy(bool on);
		void openPicked();
		void downloaded(const dlStatus& st, const QString& path);
};
