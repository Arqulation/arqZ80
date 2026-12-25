/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * After Zilog's Z80 SIO manual; the mouse's three bytes are as the X1 turbo's ROM reads them. */
#include "serial.h"

#include <string.h>

// A byte of the mouse's: 8 bits, a start and two stop bits
enum { BYTE_TIME = 4000000 / 4800 * 11, FIFO = 3, RTS = 2, PACKET = 3 };
enum { RECEIVES_FIRST = 1, RECEIVES_NEVER = 0 };   // bits 3 and 4 of register 1, when a byte asks for an interrupt: else each does

static unsigned receives(const struct X1SerialChannel* c) {
	return c->regs[1] >> 3 & 3;
}

static void channelReset(struct X1SerialChannel* c) {
	memset(c, 0, sizeof(*c));
	c->first = 1;
}

void x1SerialReset(struct X1Serial* s) {
	channelReset(&s->channels[0]);
	channelReset(&s->channels[1]);
	s->sending = s->used = 0;
	s->due = INT64_MAX;
}

uint8_t x1SerialRead(struct X1Serial* s, unsigned port) {
	struct X1SerialChannel* const c = &s->channels[port >> 1 & 1];
	if (!(port & 1)) {
		uint8_t const value = c->bytes[0];
		if (c->have) {
			c->have--;
			memmove(c->bytes, c->bytes + 1, FIFO - 1);
			c->asks = c->have && receives(c) > RECEIVES_FIRST;
		}
		return value;
	}
	unsigned const r = c->at;
	c->at = 0;
	switch (r) {
	case 0:   // a byte's here, an interrupt is asked for (the first channel says it for both), and all that was to be sent was
		return (uint8_t) ((c->have != 0) | (!(port & 2) && (c->asks || s->channels[1].asks) ? 2 : 0) | 4);
	case 1:
		return (uint8_t) (1 | (c->lost ? 0x20 : 0));
	case 2: {
		int const vector = x1SerialAsks(s);
		// (With nothing asked for it reads as the second channel's special condition)
		return !(port & 2) ? 0 : vector >= 0 ? (uint8_t) vector : c->regs[1] & 4 ? (uint8_t) ((c->regs[2] & 0xF1) | 3 << 1) : c->regs[2];
	}
	default:
		return 0;
	}
}

static void send(struct X1Serial* s, int64_t now) {
	s->used = 1;
	if (s->sending) {
		return;
	}
	int32_t const x = s->x < -127 ? -127 : s->x > 127 ? 127 : s->x, y = s->y < -127 ? -127 : s->y > 127 ? 127 : s->y;
	s->x -= x;
	s->y -= y;
	s->packet[0] = s->buttons & 3;
	s->packet[1] = (uint8_t) x;
	s->packet[2] = (uint8_t) y;
	s->sending = PACKET;
	s->due = now + BYTE_TIME;
}

void x1SerialWrite(struct X1Serial* s, unsigned port, uint8_t value, int64_t now) {
	struct X1SerialChannel* const c = &s->channels[port >> 1 & 1];
	if (!(port & 1)) {
		return;   // sent, to nobody
	}
	unsigned const r = c->at;
	c->at = 0;
	if (r) {
		uint8_t const was = c->regs[r];
		c->regs[r] = value;
		if (r == 5 && port & 2 && value & RTS && !(was & RTS)) {
			send(s, now);
		}
		c->asks &= r != 1 || receives(c) != RECEIVES_NEVER;
		return;
	}
	c->at = value & 7;
	switch (value >> 3 & 7) {
	case 3:
		channelReset(c);
		break;
	case 4:
		c->first = 1;
		break;
	case 6:
		c->lost = 0;
		break;
	case 7:
		if (!(port & 2)) {
			x1SerialReturned(s);
		}
		break;
	default:
		break;
	}
}

void x1SerialTo(struct X1Serial* s, int64_t now) {
	while (s->sending && s->due <= now) {
		struct X1SerialChannel* const c = &s->channels[1];
		uint8_t const byte = s->packet[PACKET - s->sending--];
		s->due = s->sending ? s->due + BYTE_TIME : INT64_MAX;
		if (!(c->regs[3] & 1)) {
			continue;   // it isn't receiving
		}
		c->lost |= c->have == FIFO;
		c->have -= c->have == FIFO;
		c->bytes[c->have++] = byte;
		c->asks |= receives(c) > RECEIVES_FIRST || (receives(c) == RECEIVES_FIRST && c->first);
		c->first = 0;
	}
}

int x1SerialAsks(const struct X1Serial* s) {
	for (unsigned i = 0; i < 2 && !s->channels[i].served; i++) {
		const struct X1SerialChannel* const c = &s->channels[i];
		if (c->asks) {
			// The vector and whether it says what happened are the second channel's
			const uint8_t* const regs = s->channels[1].regs;
			return regs[1] & 4 ? (regs[2] & 0xF1) | (!i << 3) | (c->lost ? 3 : 2) << 1 : regs[2];
		}
	}
	return -1;
}

void x1SerialTaken(struct X1Serial* s) {
	struct X1SerialChannel* const c = &s->channels[!s->channels[0].asks];
	c->asks = 0;
	c->served = 1;
}

bool x1SerialServed(const struct X1Serial* s) {
	return s->channels[0].served | s->channels[1].served;
}

void x1SerialReturned(struct X1Serial* s) {
	struct X1SerialChannel* const c = &s->channels[!s->channels[0].served];
	c->served = 0;
	c->asks |= c->have && receives(c) > RECEIVES_FIRST;
}

void x1SerialFrame(struct X1Serial* s, int64_t clocks) {
	s->due -= s->due == INT64_MAX ? 0 : clocks;
}

void x1SerialLoaded(struct X1Serial* s) {
	for (unsigned i = 0; i < 2; i++) {
		struct X1SerialChannel* const c = &s->channels[i];
		c->at &= 7;
		c->have = c->have > FIFO ? 0 : c->have;
		c->asks = c->asks != 0;
		c->served = c->served != 0;
		c->lost = c->lost != 0;
	}
	s->sending = s->sending > PACKET || s->due < 0 || s->due > 2 * BYTE_TIME + 90000 ? 0 : s->sending;
	s->due = s->sending ? s->due : INT64_MAX;
	s->x = s->x < -10000 || s->x > 10000 ? 0 : s->x;
	s->y = s->y < -10000 || s->y > 10000 ? 0 : s->y;
}
