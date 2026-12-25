/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The X1 turbo's serial chip and the mouse on it
#include "x1/serial.h"

#include <stdio.h>
#include <string.h>

enum { DATA = 2, CONTROL = 3 };
static int failed;

static void is(const char* what, long got, long wanted) {
	if (got != wanted) {
		printf("%s: %ld, not %ld\n", what, got, wanted);
		failed = 1;
	}
}

static void set(struct X1Serial* s, unsigned r, uint8_t value, int64_t now) {
	x1SerialWrite(s, CONTROL, (uint8_t) r, now);
	x1SerialWrite(s, CONTROL, value, now);
}

int main(void) {
	static struct X1Serial s;
	x1SerialReset(&s);
	set(&s, 2, 0x70, 0);
	set(&s, 3, 0xC1, 0);
	set(&s, 5, 0x00, 0);

	// Polled, and more than a byte holds is left for the next time
	s.x = 200, s.y = -5, s.buttons = 2;
	set(&s, 5, 2, 100);
	int64_t const due = s.due;
	is("too early", (x1SerialTo(&s, due - 1), x1SerialRead(&s, CONTROL) & 1), 0);
	x1SerialTo(&s, 100 + 3 * (due - 100));
	is("ready", x1SerialRead(&s, CONTROL) & 1, 1);
	is("buttons", x1SerialRead(&s, DATA), 2);
	is("right", x1SerialRead(&s, DATA), 127);
	is("down", (int8_t) x1SerialRead(&s, DATA), -5);
	is("empty", x1SerialRead(&s, CONTROL) & 1, 0);
	is("left over", s.x, 73);
	is("asks for nothing", x1SerialAsks(&s), -1);

	// By interrupts, a byte each, with what happened in the vector
	set(&s, 1, 0x1C, 0);
	set(&s, 5, 0, 0);
	set(&s, 5, 2, 0);
	static const int bytes[] = { 2, 73, 0 };
	for (int i = 0; i < 3; i++) {
		x1SerialTo(&s, s.due);
		is("vector", x1SerialAsks(&s), 0x74);
		x1SerialTaken(&s);
		is("served", x1SerialServed(&s), 1);
		is("byte", x1SerialRead(&s, DATA), bytes[i]);
		x1SerialReturned(&s);
		is("done", x1SerialServed(&s) || x1SerialAsks(&s) >= 0, 0);
	}

	// Any state is safe to load
	unsigned seed = 1;
	for (int n = 0; n < 200000; n++) {
		uint8_t raw[sizeof(s)];
		for (size_t i = 0; i < sizeof(raw); i++) {
			seed = seed * 1103515245 + 12345;
			raw[i] = (uint8_t) (seed >> 16);
		}
		memcpy(&s, raw, sizeof(s));
		x1SerialLoaded(&s);
		for (int i = 0; i < 12; i++) {
			seed = seed * 1103515245 + 12345;
			x1SerialWrite(&s, seed >> 16 & 3, (uint8_t) (seed >> 20), i * 5000);
			x1SerialTo(&s, i * 5000);
			if (x1SerialAsks(&s) >= 0) {
				x1SerialTaken(&s);
			}
			x1SerialRead(&s, seed >> 18 & 3);
			x1SerialReturned(&s);
		}
	}
	puts(failed ? "FAILED" : "OK");
	return failed;
}
