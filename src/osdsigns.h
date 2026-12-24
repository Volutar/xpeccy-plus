#pragma once

#include <QHash>
#include <QImage>

class QPainter;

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
		void paintSnow(QPainter&);			// blinks by the wall clock
	private:
		struct Sign {
			int place = -1;		// in the column, -1: not on
			int pic = 0;
			int num = 0;
			qint64 seen = 0;	// ms, last shown
			double alpha = 1;	// as the last paint() had it
		};
		QImage picture(const Sign&);
		void put(QPainter&, const Sign&, double dim = 1);
		Sign signs[COUNT];
		QImage pics[sign_count];	// as drawn, 4 pixels a logical one
		QImage keysLit;
		QImage digits;
		QHash<int, QImage> fitted;	// at the screen's size, by sign: the last picture of each
		int fittedKey[COUNT];
		int top = 0;			// device pixels from here on
		int side = 0;
		int pitch = 0;
		int left = 0;
		qreal ratio = 1;
		qint64 now = 0;
};
