#pragma once

#include <QElapsedTimer>
#include <QImage>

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
		// each paint: begin(), show() for what is on now, paint()
		void begin(int top, double scale, qreal dpr);	// logical pixels; scale 1: 36 px a sign
		void show(int sign, int pic, int num = 0);	// num: a disk's cylinder, the keys' half-rows
		void paint(QPainter&, bool fade);		// all but the snowflake
		void paintSnow(QPainter&);
		bool on(int sign) const {return signs[sign].place >= 0;}
	private:
		struct Sign {
			int place = -1;		// in the column, -1: not on
			int pic = 0;
			int num = 0;
			qint64 seen = 0;	// ms by the clock, last shown
			QImage fitted;		// the picture at the screen's size
			int key = -1;		// and which it is
			double alpha = 1;	// as the last paint() had it
		};
		QImage picture(const Sign&);
		void put(QPainter&, Sign&, double dim = 1);
		Sign signs[COUNT];
		QImage pics[sign_count];	// as drawn, 4 pixels a logical one
		QImage keysLit;
		QImage digits;
		QElapsedTimer clock;
		int top = 0;			// device pixels from here on
		int side = 0;
		int pitch = 0;
		int left = 0;
		qreal ratio = 1;
		qint64 now = 0;
};
