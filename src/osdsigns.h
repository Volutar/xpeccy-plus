#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QPixmap>

class QPainter;

// the column's signs and the corner's alike
#define SIGN_FADE_MS	500	// a sign whose state is over fades this long
#define SIGN_FADE_FROM	0.6	// and turns this pale at once
#define SIGN_BLINK_MS	500	// REC, RZX and the snowflake, by the wall clock

// at, img: device pixels
void osd_put(QPainter&, QPoint at, const QImage& img, qreal dpr);

// the pictures of the signs, images/osd-*.png
enum {
	sign_tape = 0,
	sign_tape_hi,		// the other half of a blink
	sign_tape_rec,
	sign_tape_rec_hi,
	sign_disk,		// read, written, the motor or the head alone
	sign_disk_wr,
	sign_disk_run,
	sign_card,
	sign_card_wr,
	sign_joy,
	sign_mouse,
	sign_keys,
	sign_wav,
	sign_snow,
	sign_count
};

// The column of signs on the left of the picture. A sign takes the first free place and
// keeps it till it is gone, so none jumps when another comes or goes; it stays a moment
// after its state is over, so one going on and off by the frame does not flicker.
class OsdSigns {
	public:
		enum {SNOW = 0, TAPE, DISK, CARD, JOY, MOUSE, KEYS, WAV, COUNT};
		OsdSigns();
		static int past(bool small);	// logical pixels from the window's edge: clear of the column
		// each paint: begin(), show() for what is on now, paint()
		void begin(int top, bool small, qreal dpr);	// logical pixels; small: the status bar's size
		void clear();					// none on, at once
		// bar: the status bar's picture of the same, 16 px, for the small size
		// num: a disk's cylinder, the keys' half-rows
		void show(int sign, int pic, const QPixmap& bar = QPixmap(), int num = 0);
		void paint(QPainter&, bool fade);		// all but the snowflake
		void paintSnow(QPainter&);
		bool on(int sign) const {return signs[sign].place >= 0;}
	private:
		struct Sign {
			int place = -1;		// in the column, -1: not on
			int pic = 0;
			int num = 0;
			QPixmap bar;
			qint64 seen = 0;	// ms by the clock, last shown
			QImage fitted;		// the picture at the screen's size
			int key = -1;		// and which it is
			double alpha = 1;	// as the last paint() had it
		};
		QImage picture(const Sign&);
		QImage pictureSmall(const Sign&);
		void put(QPainter&, Sign&, double dim = 1);
		Sign signs[COUNT];
		QImage pics[sign_count];	// 144 px, scaled down
		QImage keysLit;			// every half-row lit
		QImage digits;			// 0..9, a row for each of the disk's pictures
		QImage snow16, wav16, keys16, keysLit16;	// what the status bar has no picture of
		QElapsedTimer clock;
		int top = 0;			// device pixels from here on
		int side = 0;
		int pitch = 0;
		int left = 0;
		qreal ratio = 1;
		qint64 now = 0;
};
