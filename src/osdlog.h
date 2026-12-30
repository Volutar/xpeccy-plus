#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>
#include <QTime>
#include <deque>

class OsdFont;
class QPainter;

// what a line of the console is, by its color
enum {
	OSDL_MESSAGE = 0,
	OSDL_WARN,		// the event log's
	OSDL_ERROR,
	OSDL_ECHO,		// a line typed, with its time as a message
	OSDL_ANSWER,		// ...and what it said: no time
	OSDL_HINT,
	OSDL_LOG		// the event log's, of the start
};

// A message that steps: said again, it changes its line instead of adding one
enum {
	OSDT_NONE = 0,
	OSDT_VOLUME,
	OSDT_CLOCK,
	OSDT_NOFLICK,
	OSDT_SIZE,
	OSDT_DOT,		// the address under the pointer
	OSDT_ASK,		// netplay: how long till the host may be asked again
	OSDT_CARD,		// netplay: the host's SD card on its way
	OSDT_SLIDE,		// the slide show's: a picture's name
	OSDT_TUNE,		// ...a tune's
	OSDT_VIEW		// how a picture shown is closed
};

#define OSD_STAY	1e9	// s: shown till it is dropped by its tag

// The messages over the picture: the last few stacked at the bottom left, and the console
// with all of this run's. The GUI thread's.
class OsdLog {
	public:
		OsdLog();
		// a text that begins with WARNING: has that word in yellow
		void add(const QString& text, double secs, int tag = OSDT_NONE, const QString& full = QString());	// full: the console's
		void takeLog();			// what the event log said since the last call

		// win: the window; below: the stack's lower edge; right: kept free at the right
		// (all in logical pixels)
		void drawStack(QPainter& pnt, OsdFont& font, const QSize& win, int below, int right, bool fade, qreal dpr);
		void dropStack();		// all but those that stay
		void drop(int tag);		// a message no longer true, off the stack
		// the two halves of add(): the stack's, the console's
		void show(const QString& text, double secs, int tag);
		void note(const QString& text);

		void toggle();
		bool isDown() const {return down;}	// takes the keys
		bool visible() const;			// down, or still sliding away
		void drawConsole(QPainter& pnt, OsdFont& font, const QSize& win, qreal dpr);
		void scrollPage(int pages) {scroll(pages * qMax(1, pageRows - 1));}
		void scrollEnd(bool first);
		void wheel(int delta);			// as QWheelEvent gives it

		void say(const QString& text, int kind);	// a line of the console alone
		void begin(const QStringList& about);	// these above all that is there
		void restate(const QString& was, const QString& now);	// an answer that is no longer true
		void clear();

		// the line typed at the bottom
		const QString& input() const {return typed;}
		void setInput(const QString& text);
		void type(const QString& text);
		void erase(bool ahead);			// the letter before the cursor, or under it
		void moveCursor(int by);		// past the ends: at the end
		QString enter();			// it is taken: kept for Up, the line is empty again
		void recall(int by);			// up is negative

		QString report() const;			// for the control port
	private:
		Q_DISABLE_COPY(OsdLog)
		struct Line {
			QString text;
			QTime at;
			int kind = OSDL_MESSAGE;
			int tag = OSDT_NONE;
			int count = 1;
			bool own = false;	// what a command said: no time beside it
			int dimAt = 0;		// a path's folder, drawn gray: places in letters, not QChars
			int dimEnd = 0;
			Line(const QString& s, int k, bool o);	// s: arc_shown() marks the folder in it
		};
		struct Live {
			QString text;
			int tag = OSDT_NONE;
			int count = 1;
			qint64 ms = 0;		// how long it stays
			qint64 since = -1;	// its first paint: what nobody could see yet does not age
			QImage img;		// its letters, at cols and dpr
			int cols = 0;
			qreal dpr = 0;
			// its upper edge, in device pixels over the stack's lower edge
			int rest = 0;		// where it comes to stand; 0: not placed yet
			double at = 0;		// where it was painted last
			double from = 0;	// it moves from here to rest,
			qint64 began = 0;	// since then
			bool stays() const {return ms >= qint64(OSD_STAY * 1000);}
		};
		void place(qint64 now, int room, bool jump);
		void put(const QString& text, const QTime& at, int kind, int tag, int count);
		void push(const Line& l);
		void scroll(int rows);			// up is positive
		double slidePos() const;		// 0 away .. 1 down
		void renderInput(QPainter& p, OsdFont& font, int x, int y, int cols, const QString& ver, qreal dpr);
		void render(OsdFont& font, const QSize& px, qreal dpr);

		std::deque<Line> lines;
		QList<Live> live;
		qint64 painted = 0;		// the stack's last paint
		int wide = 0;			// the stack's width in letters: it only grows till a line is dropped or the stack is empty
		QElapsedTimer clock;

		bool down = false;
		qint64 slideAt = 0;		// when the slide began
		int back = 0;			// rows scrolled back
		int wheelLeft = 0;		// of the wheel's turn, less than a row
		int pageRows = 1;
		int fresh = 0;			// lines added since the last render
		bool dirty = true;
		QString typed;
		int cursor = 0;			// in typed
		QStringList history;
		int histAt = 0;			// the one shown, history.size(): the line being typed
		QString kept;			// that line, while an older one is shown
		unsigned letters = 0;		// OsdFont::changes() all this was drawn at
		void fontChanged();
		QImage sheet;			// the console as last rendered
		qreal sheetDpr = 0;
};

// the event log's hook (xlog_set_hook), called from any thread
void osdlog_line(int lev, const char* text);
