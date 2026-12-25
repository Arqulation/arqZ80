/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The Sharp X1 turbo's serial chip, a Z80 SIO, with nothing in its first channel's socket (RS-232C) and Sharp's mouse in the
// second's: each time the program raises that one's RTS the mouse sends its buttons and how far it moved, three bytes at 4,800 baud.
#ifndef X1_SERIAL_H
#define X1_SERIAL_H

#include <stdbool.h>
#include <stdint.h>

struct X1Serial {               // part of the machine's state; times are in its clocks, from the frame's start
	struct X1SerialChannel {
		uint8_t at;             // the register the next byte is for
		uint8_t regs[8];
		uint8_t have, bytes[3]; // received, the oldest first
		uint8_t lost;           // one came with no room for it
		uint8_t first;          // the next byte is one that asks for an interrupt, where only the first does
		uint8_t asks, served;   // for an interrupt
	} channels[2];
	uint8_t sending, packet[3]; // how many of the mouse's bytes are still to come
	uint8_t used;               // a program has asked the mouse
	uint8_t buttons;            // 1 the left one, 2 the right
	uint8_t spare[2];
	int32_t x, y;               // how far it moved and hasn't said yet
	int64_t due;                // when its next byte is here, or INT64_MAX
};

void x1SerialReset(struct X1Serial* s);
uint8_t x1SerialRead(struct X1Serial* s, unsigned port);
void x1SerialWrite(struct X1Serial* s, unsigned port, uint8_t value, int64_t now);
void x1SerialTo(struct X1Serial* s, int64_t now);   // what has come by now
int x1SerialAsks(const struct X1Serial* s);         // the vector while it asks for an interrupt, or -1
void x1SerialTaken(struct X1Serial* s);
bool x1SerialServed(const struct X1Serial* s);
void x1SerialReturned(struct X1Serial* s);          // RETI
void x1SerialFrame(struct X1Serial* s, int64_t clocks);
void x1SerialLoaded(struct X1Serial* s);            // after a save state: anything it couldn't hold is made safe

#endif
