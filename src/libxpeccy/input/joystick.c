#include <stdlib.h>
#include <string.h>

#include "input.h"

// joystick

Joystick* joyCreate() {
	Joystick* joy = (Joystick*)malloc(sizeof(Joystick));
	memset(joy, 0, sizeof(Joystick));
	joy->type = XJ_KEMPSTON;
	return joy;
}

void joyDestroy(Joystick* joy) {
	free(joy);
}

void joyPress(Joystick* joy, int mask) {
	if ((joy->state | mask) != joy->state) x_input_bump();
	joy->state |= mask;
}

void joyRelease(Joystick* joy, int mask) {
	if (joy->state & mask) x_input_bump();
	joy->state &= ~mask;
}

// the Fuller's F111RLDU, 0 for a contact made
static const struct {int xj; int bit;} fullerBit[5] = {
	{XJ_UP, 0x01}, {XJ_DOWN, 0x02}, {XJ_LEFT, 0x04}, {XJ_RIGHT, 0x08}, {XJ_FIRE, 0x80}
};

int joy_fuller(int val) {
	int res = 0;
	for (int i = 0; i < 5; i++)
		if (!(val & fullerBit[i].bit)) res |= fullerBit[i].xj;
	return res;
}

unsigned char joyInput(Joystick* joy) {
	unsigned char res = 0xff;
	joy->used = 1;
	switch (joy->type) {
		case XJ_KEMPSTON:
		case XJ_KEMPSTON2:
			// the interface pulls d5..d7 low: idle reads 0, as its manual says
			res = joy->state & joy_lines(joy);
			break;
		case XJ_FULLER:
			for (int i = 0; i < 5; i++)
				if (joy->state & fullerBit[i].xj) res &= ~fullerBit[i].bit;
			break;
	}
	return res;
}
