#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTimer>
#include <QTreeView>
#include <QTreeWidget>
#include <functional>

#include "../xcore/download.h"
#include "../xcore/zxdb.h"

class xLibModel;

// File > Online Library: a program found in ZXDB's list (xcore/zxdb.h), one of its files
// downloaded into the cache folder and opened. The search is local; the network sees the
// requests for a file opened and, if they are shown, for the picked program's screen. Once a
// week, as the window opens, it asks our GitHub if there is a newer list.
class xLibWin : public QDialog {
	public:
		xLibWin(QWidget* = NULL);
		void showWindow();
		void sync();			// the settings may have changed
		std::function<void(const QString& path)> open;	// the file is on the disk
	protected:
		bool eventFilter(QObject*, QEvent*);
		void hideEvent(QHideEvent*);
		void moveEvent(QMoveEvent*);
		void resizeEvent(QResizeEvent*);
	private:
		zxdbList list;
		QList<zxdbFile> files;		// of the entry picked, a row of the tree each
		QString scrFirst;		// the entry's own screen: a .scr, or a picture with no row
		xDownload dl;
		bool loading;			// a download is on
		xDownload dlScr;		// the screen's, one at a time
		QString scrAsked;		// the one on its way, empty for none
		QElapsedTimer scrSince;		// ...and since when
		QString scrOpen;		// a screen to open once it is had: Open came before it
		QString scrPath;		// the screen to show, as the list has it; empty for none
		QSet<QString> scrBad;		// not had since the window came: not asked for again
		QTimer scrWait;			// the pick has to stand a moment
		xDownload dlNews;		// a newer list: its date first, then the list
		bool asking;			// that is on
		bool asked;			// by a click on Update: what comes of it is said
		QString late;			// what came of it while the line was a download's
		bool fresh;			// a newer one is on the disk, not read yet
		QLineEdit* find;
		QComboBox* boxGroup;
		QComboBox* boxMachine;
		QTreeView* view;
		xLibModel* model;
		QLabel* labEntry;
		QTreeWidget* tree;
		QLabel* labLine;
		QProgressBar* bar;
		QLabel* labScr;
		QLabel* labFrom;
		QCheckBox* chkScr;
		QPushButton* btnPage;
		QPushButton* btnMap;
		QPushButton* btnOpen;
		void read();
		void columns();
		void showDate();
		void askNews(bool click);
		void gotNews(const dlStatus& st);
		void gotList(const dlStatus& st, const std::string& date, const std::string& sha);
		void endNews(const QString& text, bool bad);
		void search();
		void entryPicked();
		void pickScreen();
		void showScreen();
		void fetchScreen();
		void say(const QString& text);
		void sayFound();
		void busy(bool on);
		bool idle() const {return !loading && scrOpen.isEmpty();}	// nothing on its way to be opened
		void openPicked();
		void downloaded(const dlStatus& st, const QString& path);
};
