#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cmos.h"
#include "defines.h"

/*
00	secunds
01	alarm sec
02	minutes
03	alarm min
04	hours
05	alarm hour
06	weekday (1-7, 1=sunday)
07	day of month (1-31)
08	month (1-12)
09	year (0-99)
0A	status reg A
	bit 0-3: timer rate. frq = 0x8000>>(rate-1) (2-15), in Hz (0110)
	base:30517ns 2:61035ns, 15:457763ns = base*rate
	bit 4-6: 010
	bit 7: update in progress
0B	status reg B
	bit 0: summer time on
	bit 1: 24h format (0:12h, hour.bit7 = pm)
	bit 2: binary mode (0:bcd)
	bit 3: square wave on
	bit 4: enable 1sec interrupt
	bit 5: enable timer interrupt
	bit 6: enable period interrupt
	bit 7: update in progress
0C	occured interrupts
0D	bit 7 = 1 (power on)
0E..7F	memory
*/

int toBCD(int val) {
	int rrt = val % 10;
	rrt |= ((val/10) << 4);
	return rrt;
}

int rtc_read(CMOS* cms) {
	int res = -1;
	struct tm tmv;
	struct tm* ctime = xhost_tm(&tmv);
	if (!ctime) {
		memset(&tmv, 0, sizeof(tmv));		// a host that cannot say: midnight, 1900-01-01
		tmv.tm_mday = 1;
		ctime = &tmv;
	}
	// register C b4 (UF) rises once a second and falls when C is read: a clock
	// on screen is redrawn when it sees it
	if (ctime->tm_sec != cms->sec) {
		cms->sec = ctime->tm_sec;
		cms->data[0x0c] |= 0x10;
	}
	switch (cms->adr) {
		// TODO: non-bcd mode
		case 0x01: case 0x03: case 0x05: res = cms->data[cms->adr]; break;	// alarms, as written
		case 0x00: res = (cms->data[0x0b] & 4) ? ctime->tm_sec : toBCD(ctime->tm_sec); break;
		case 0x02: res = (cms->data[0x0b] & 4) ? ctime->tm_min : toBCD(ctime->tm_min); break;
		case 0x04: res = (cms->data[0x0b] & 4) ? ctime->tm_hour : toBCD(ctime->tm_hour); break;
		case 0x06: res = ctime->tm_wday + 1; break;	// 1..7, Sunday 1: the same in bcd
		case 0x07: res = (cms->data[0x0b] & 4) ? ctime->tm_mday : toBCD(ctime->tm_mday); break;
		case 0x08: res = (cms->data[0x0b] & 4) ? ctime->tm_mon + 1 : toBCD(ctime->tm_mon + 1); break;	// tm_mon = 0..11, cmos = 1..12
		case 0x09: res = (cms->data[0x0b] & 4) ? ctime->tm_year % 100 : toBCD(ctime->tm_year % 100); break;
		case 0x0a: res = cms->data[0x0a] & 0x7f; break;
		case 0x0b: res = cms->data[0x0b]; break;	// TODO: bin/12h bits
		case 0x0c:
			res = cms->data[0x0c];
			cms->data[0x0c] &= ~0x10;
			break;
		case 0x0d: res = 0x80; break;
	}
	return res;
}

// the cells as a machine with no file of its own finds them; the address and
// the Evo's mode are the reset's
void cmos_clear(CMOS* cms) {
	memset(cms->data, 0x00, sizeof(cms->data));
	cms->data[17] = 0xaa;
}

unsigned char cmos_rd(CMOS* cms, int port) {
	int res = -1;
	if (port == CMOS_DATA) {
		if (cms->adr < 0x0e) {
			res = rtc_read(cms);
		} else {
			res = cms->data[cms->adr];
		}
	}
	return res & 0xff;
}

void cmos_wr(CMOS* cms, int port, int val) {
	switch(port) {
		case CMOS_ADR:
			cms->adr = val & 0x7f;
			break;
		case CMOS_DATA:
			if ((cms->adr == 0x0c) || (cms->adr == 0x0d)) break;	// read-only
			cms->data[cms->adr] = val & 0xff;
			break;
	}
}
