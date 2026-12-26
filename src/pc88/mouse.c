/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The PC-8801's front socket with the MSX's kind of mouse in it. Each turn of the socket's pin 8, bit 6 of port 40, has it
// give the next four bits of how far it moved: X high and low, then Y.
//
// And the serial mouse on the RS-232C port at the back: 1,200 baud and 7 bits, three bytes whenever it has moved or a button
// has changed. The first has bit 6 set, the left and right button, and the two top bits of Y and X; then the rest of X, and of Y.

#include "pc88.h"

#define W pc88.m.mouse

enum {
	FORGETS = PC88_HZ / 1000 * 3,   // pin 8 still for 3 ms, and it begins again with X
	NEVER = -(1 << 30),
	BYTE = 36,   // the tape's clocks in a serial byte of 9 bits
	READS = 2,   // so many whole readings, and it's a mouse that the program wants
};

void pc88MousePower(void) {
	W = (struct Pc88Mouse) { .changed = NEVER, .step = 3 };
}

void pc88MouseFrame(uint32_t clocks) {
	int32_t const frame = (int32_t) clocks;
	W.changed = W.changed < NEVER + frame ? NEVER : W.changed - frame;
}

void pc88MouseLoaded(void) {
	W.changed = W.changed < NEVER || W.changed > 0 ? NEVER : W.changed;
	W.step &= 3;
	W.left = (uint8_t) (W.left > 3 ? 0 : W.left);
}

static bool inSocket(void) {
	return pc88.socket == PC88_SOCKET_MOUSE || (pc88.socket == PC88_SOCKET_AUTO && W.reads >= READS);
}

bool pc88MouseUsed(void) {
	return inSocket() || W.listened;
}

static int16_t moved(int16_t so, int by) {
	enum { MOST = 1024 };
	int const to = so + by;
	return (int16_t) (to > MOST ? MOST : to < -MOST ? -MOST : to);
}

void pc88MouseMoves(void) {
	W.moveX = moved(W.moveX, pc88.mouseX);
	W.moveY = moved(W.moveY, pc88.mouseY);
}

// As much of a move as a byte holds, the rest being kept for the next time
static uint8_t taken(int16_t* move) {
	int const v = *move > 127 ? 127 : *move < -127 ? -127 : *move;
	*move = (int16_t) (*move - v);
	return (uint8_t) -v;   // (it counts the other way)
}

void pc88MouseTurns(void) {
	int32_t const clock = (int32_t) pc88.m.clock;
	W.step = clock - W.changed > FORGETS ? 0 : (W.step + 1) & 3;
	W.changed = clock;
	if (!W.step) {
		W.x = taken(&W.moveX);
		W.y = taken(&W.moveY);
		W.looked = 0;
	}
}

void pc88MouseListened(void) {
	if (!W.listened) {
		W.listened = 1;
		W.moveX = W.moveY = 0;
	}
}

void pc88MouseTick(void) {
	if (W.left) {
		if (!--W.wait) {
			W.wait = BYTE;
			pc88SerialHears(W.report[3 - W.left--]);
		}
		return;
	}
	uint8_t const buttons = pc88.mouseButtons & 3;
	if (!W.moveX && !W.moveY && buttons == W.told) {
		return;
	}
	uint8_t const x = (uint8_t) -taken(&W.moveX), y = (uint8_t) -taken(&W.moveY);
	W.told = buttons;
	W.report[0] = (uint8_t) (0x40 | (buttons & 1) << 5 | (buttons & 2) << 3 | (y & 0xC0) >> 4 | x >> 6);
	W.report[1] = x & 0x3F;
	W.report[2] = y & 0x3F;
	W.left = 3;
	W.wait = BYTE;
}

// The socket's lines as the sound chip's ports have them, low for a held one: n is 0 for the directions, 1 for the triggers
uint8_t pc88Socket(unsigned n) {
	uint8_t held = pc88.stick;
	if (!n) {
		// All four parts looked at, one after the other, is what a joystick is never asked for
		W.looked |= (uint8_t) (1u << W.step);
		if (W.looked == 15) {
			W.reads = (uint8_t) (W.reads + (W.reads < READS));
			W.looked = 0;
		}
	}
	if (!inSocket()) {
		return (uint8_t) ~(n ? held >> 4 : held & 15);
	}
	held |= (uint8_t) (pc88.mouseButtons << 4);
	uint8_t const byte = W.step & 2 ? W.y : W.x;
	return (uint8_t) (n ? ~(held >> 4) : 0xF0 | (W.step & 1 ? byte & 15 : byte >> 4));
}
