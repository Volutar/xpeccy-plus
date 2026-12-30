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
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <functional>
#include <map>

#include "../xcore/download.h"
#include "../xcore/library.h"
#include "../xcore/zxart.h"
#include "../xcore/zxdb.h"

class xLibModel;

// What the window asks for by itself for the program picked: once the pick has stood a moment,
// one at a time
struct xLibAsk {
	xDownload dl;
	QString path;		// the one on its way, empty for none
	QElapsedTimer since;
	QTimer wait;
	xLibAsk() {wait.setSingleShot(true); wait.setInterval(500);}
	bool take(const QString& next);	// next may go; false: one is on, and its end looks again
};

// File > Online Library: a program found in ZXDB's list (xcore/zxdb.h), one of its files
// downloaded into the cache folder and opened. The search is local; the network sees the
// requests for a file opened and, if they are shown, for the picked program's screens. Once a
// week, as the window opens, it asks our GitHub if there is a newer list.
// The other source is ZXArt (xcore/zxart.h): what was added to its list since is asked for once a
// day, all of it by a click, and a program's files and what is said of it as it is picked.
class xLibWin : public QDialog {
	public:
		xLibWin(QWidget* = NULL);
		void showWindow(bool back = false);	// back: from a screen it had opened, as it was left
		void sync();			// the settings may have changed
		std::function<void(const QString& path)> open;	// the file is on the disk
	protected:
		bool eventFilter(QObject*, QEvent*);
		void hideEvent(QHideEvent*);
		void moveEvent(QMoveEvent*);
		void resizeEvent(QResizeEvent*);
	private:
		struct xShot {
			QLabel* lab;
			QString path;		// the picture it shows, empty for none
		};
		int src;			// LIB_ZXDB..
		zxdbList lists[LIB_SOURCES];
		zxdbList& list() {return lists[src];}
		bool art() const {return src == LIB_ZXART;}
		QList<zxdbFile> files;		// of the entry picked, a row of the tree each
		QStringList shots;		// ...and its screens
		int shotAt = 0;			// the first of those on the window
		int shotFit = 1;		// how many the side has room for
		int wheel = 0;			// turned over them, less than a notch
		xDownload dl;
		bool loading;			// a download is on
		xLibAsk askScr;			// a screen
		QSet<QString> scrBad;		// not had since the window came: not asked for again
		xDownload dlNews;		// a newer list: its date first, then the list
		bool asking;			// that is on
		bool asked;			// by a click on Update: what comes of it is said
		QString late;			// what came of it while the line was a download's
		bool fresh;			// a newer one is on the disk, not read yet
		struct artProg {
			QByteArray json;	// the site's answer
			std::vector<zxdbFile> files;
		};
		std::map<int, artProg> artKnown;	// ZXArt's programs picked since the start
		xLibAsk askArt;			// the files of one
		std::map<int, std::string> artTold;	// what the site says of them
		xLibAsk askTold;		// ...of one
		int artOpen;			// one to open once its files are known
		int artShown;			// the one whose files the tree has as the site gave them
		zxartFeed feed;			// ZXArt's list
		QTimer feedTick;		// looks at it while it is on
		QElapsedTimer feedAt;		// started: the second click of two does not cancel it
		bool feedAsked;			// by a click: what comes of it is said
		QString artLate;		// the error it ended with
		bool sized = false;		// the columns have their widths
		int byWidth[LIB_SOURCES] = {};	// the publisher's as the user left it; 0: not yet
		bool held = false;		// back from a screen: the key that closed it may be held still
		QElapsedTimer backAt;		// ...and the click on Close Picture may be a double one
		bool why;			// the line says why a file cannot be downloaded
		QComboBox* boxSource;
		QLineEdit* find;
		QComboBox* boxGroup;
		QComboBox* boxMachine;
		QTreeView* view;
		QWidget* panGet;		// in place of the list while there is none
		QLabel* labGet;
		QPushButton* btnGet;
		xLibModel* model;
		QTreeWidget* tree;
		QWidget* side;			// the screens, and under them what is known of the program
		std::vector<xShot> labScr;	// one at least; those not needed now are hidden
		QWidget* panFlip;		// under them, if there are more
		QLabel* labFlip;
		QToolButton* btnPrev;
		QToolButton* btnNext;
		QLabel* labEntry;
		QString about;			// its text, all of it
		QLabel* labLine;
		QProgressBar* bar;
		QProgressBar* feedBar;		// ZXArt's list on its way
		QLabel* labFrom;
		QCheckBox* chkScr;
		QPushButton* btnNews;		// Update, or Continue for a part of ZXArt's list
		QPushButton* btnAgain;		// Download again, Cancel meanwhile
		QPushButton* btnPage;
		QPushButton* btnMap;
		QPushButton* btnOpen;
		void setSource(int num);
		void showSource();
		void enter();
		void read();
		void replace(zxdbList&& got);
		void columns();
		void columnBy();
		void showNews();
		void showDate();
		void askNews(bool click);
		void gotNews(const dlStatus& st);
		void gotList(const dlStatus& st, const std::string& date, const std::string& sha);
		void endNews(const QString& text, bool bad);
		void feedStart(int what, bool click);
		void feedLook();
		void feedStop();
		void showGet();
		void search();
		void usable(bool on);
		int pickedId();
		int pickedFile() const;		// a row of files, -1 for none
		bool artUnknown();		// ZXArt's files of the program picked are not known yet
		std::vector<zxdbFile> artList(int id);
		void artFetch();
		void artGot(int id, const dlStatus& st);
		void artLook();
		void toldFetch();
		void toldEnd(int id, bool canceled);
		void setAbout(const QString& text);
		void showAbout(const QString& text);
		void artKeep(int id);
		void showOpen();
		void entryPicked();
		void filePicked();
		void addShot();
		int shotsShown() const;
		void showScreens();
		void placeSide();
		void flip(int by);
		void fetchScreen();
		void say(const QString& text);
		void sayFound();
		void busy(bool on);
		bool idle() const {return !loading && !artOpen;}	// nothing on its way to be opened
		void openPicked();
		void give(const QString& path, int id);	// on the disk now
		void downloaded(const dlStatus& st, const QString& path, int id);
};
