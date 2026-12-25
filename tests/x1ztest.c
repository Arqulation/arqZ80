/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The Sharp X1 turbo Z's colours, palette and bank memory: programs of port writes and reads run on the machine, and the dots they make
// are looked at.
#include "x1/x1.h"

#include <stdio.h>
#include <string.h>

static unsigned at, failures;

static void byte(unsigned v) {
	x1.m.ram[at++] = (uint8_t) v;
}

static void out(unsigned port, unsigned value) {
	byte(0x01), byte(port), byte(port >> 8);   // LD BC,port
	byte(0x3E), byte(value);                   // LD A,value
	byte(0xED), byte(0x79);                    // OUT (C),A
}

static void in(unsigned port, unsigned to) {
	byte(0x01), byte(port), byte(port >> 8);
	byte(0xED), byte(0x78);                    // IN A,(C)
	byte(0x32), byte(to), byte(to >> 8);       // LD (to),A
}

static void begin(bool wide) {
	x1Power(X1_TURBO_Z);
	x1.m.ramOnly = 1;
	at = 0x8000;
	byte(0xF3);   // DI
	static const uint8_t narrow[] = { 111, 80, 89, 56, 31, 2, 25, 28, 0, 7 }, broad[] = { 55, 40, 45, 52, 31, 2, 25, 28, 0, 7 };
	for (unsigned i = 0; i < sizeof(narrow); i++) {
		out(0x1800, i), out(0x1801, wide ? broad[i] : narrow[i]);
	}
	out(0x1800, 12), out(0x1801, 0), out(0x1800, 13), out(0x1801, 0);
	out(0x1A03, 0x82), out(0x1A02, wide ? 0x40 : 0);
}

static void end(void) {
	byte(0x18), byte(0xFE);   // JR to itself
	x1.m.cpu.pc = 0x8000;
	for (unsigned i = 0; i < 4; i++) {
		x1RunFrame();
	}
}

static void is(const char* what, unsigned got, unsigned wanted) {
	if (got != wanted) {
		printf("%s: %X, not %X\n", what, got, wanted);
		failures++;
	}
}

// A colour of four bits each of green, red and blue, from the first line's dot
static unsigned dot(unsigned x) {
	unsigned const v = x1.picture[x];
	return (v >> 7 & 15) << 8 | v >> 12 << 4 | (v >> 1 & 15);
}

// A byte of the graphics: 0 blue, 1 red, 2 green
static void graphics(unsigned bank, unsigned colour, unsigned offset, unsigned value) {
	out(0x1FD0, bank << 4), out(0x4000 * (colour + 1) + offset, value), out(0x1FD0, 0);
}

static void palette(unsigned number, unsigned colour) {
	out(0x1FC5, 0x80);
	for (unsigned i = 0; i < 3; i++) {
		out(0x1000 + i * 0x100 + (number >> 4), (number & 15) << 4 | (colour >> i * 4 & 15));
	}
}

int main(void) {
	for (unsigned i = 0; i < 8; i++) {
		x1.palette[i] = (uint16_t) ((i & 2 ? 0xF800 : 0) | (i & 4 ? 0x07E0 : 0) | (i & 1 ? 0x001F : 0));
	}
	// 4,096 colours of 320 by 200: the bits from the highest are bank 0's halves and then bank 1's
	begin(true);
	out(0x1FB0, 0x80);
	graphics(0, 0, 0, 0xF0), graphics(0, 1, 0x400, 0xF0), graphics(1, 2, 0, 0xF0), graphics(1, 0, 0x400, 0x0F);
	palette(0x001, 0x5A3);
	end();
	is("4096: a number's bits", dot(0), 0x248);
	is("4096: a colour of the palette", dot(8), 0x5A3);
	is("4096: the ninth dot", dot(16), 0);

	// Two screens of 64
	for (unsigned order = 0; order < 32; order++) {
		if (order & 4) {
			continue;
		}
		begin(true);
		out(0x1FB0, 0x90), out(0x1FC0, order);
		graphics(0, 0, 0, 0xCC), graphics(1, 1, 0x400, 0xF0);
		out(0x3000, 'A'), out(0x2000, 0x27);
		out(0x1FBF, 0x3F);
		end();
		// (the first character is of a pattern of the program's, dots in every second column)
		memset(x1.m.patterns, 0xAA, sizeof(x1.m.patterns));
		x1RunFrame();
		bool const two = order & 0x10, swapped = two && order & 8;
		for (unsigned x = 0; x < 8; x++) {
			unsigned const first = 0xCC >> (7 - x) & 1 ? 0x008 : 0, second = 0xF0 >> (7 - x) & 1 ? 0x040 : 0, text = 0xAA >> (7 - x) & 1 ? 0xFFF : 0;
			unsigned const front = swapped ? second : first, back = two ? swapped ? first : second : 0;
			unsigned wanted;
			switch (two ? order & 3 : order & 1) {
			case 0:
				wanted = text ? text : front ? front : back;
				break;
			case 1:
				wanted = front ? front : back ? back : text;
				break;
			case 2:
				wanted = front ? front : text ? text : back;
				break;
			default:
				continue;   // (not said what it does)
			}
			char what[64];
			snprintf(what, sizeof(what), "two screens: order %02X, dot %u", order, x);
			is(what, dot(x * 2), wanted);
		}
	}

	// 64 colours of 640 by 200, and with the palette off the eight of any X1
	begin(false);
	out(0x1FB0, 0x80);
	graphics(0, 2, 0, 0xF0), graphics(1, 2, 0, 0x3C);
	end();
	is("64: bank 0's bit", dot(0), 0x800);
	is("64: both", dot(3), 0xC00);
	is("64: bank 1's", dot(5), 0x400);
	begin(false);
	graphics(0, 2, 0, 0xF0), out(0x1000, 0xAA), out(0x1100, 0xCC), out(0x1200, 0xF0);
	end();
	is("8: green", dot(0), 0xF00);

	// The palette's ports only take what 1FC5 lets them; 64 colours' numbers have their low bits 0; and it's read
	begin(true);
	out(0x1FB0, 0x80), palette(0x123, 0x789), out(0x1FC5, 0), out(0x1012, 0x3F);
	in(0x1012, 0x9000);
	out(0x1FC5, 0x88), out(0x1012, 0x30);
	in(0x1012, 0x9001), in(0x1112, 0x9002), in(0x1212, 0x9003);
	in(0x1FB0, 0x9004), in(0x1FC5, 0x9005);
	out(0x1FB0, 0x90), palette(0xFFF, 0x111);
	end();
	is("a palette that isn't reached", x1.m.ram[0x9000], 0xFF);
	is("its blue", x1.m.ram[0x9001] & 15, 9);
	is("its red", x1.m.ram[0x9002] & 15, 8);
	is("its green", x1.m.ram[0x9003] & 15, 7);
	is("port 1FB0", x1.m.ram[0x9004], 0x80);
	is("port 1FC5", x1.m.ram[0x9005], 0x88);
	is("64 colours' numbers", x1.m.z.colours[0xCCC], 0x111);
	is("and not the whole one", x1.m.z.colours[0xFFF], 0xFFF);

	// Bank memory in place of the lower half
	begin(true);
	static const uint8_t banks[] = { 0x10, 0x00, 0x01, 0x02 };
	for (unsigned i = 0; i < 4; i++) {
		out(0x0B00, banks[i]);
		byte(0x3E), byte(0x50 + i), byte(0x32), byte(0x34), byte(0x12);   // LD A,n; LD (1234),A
	}
	for (unsigned i = 0; i < 4; i++) {
		out(0x0B00, banks[i] | 0x20);
		byte(0x3A), byte(0x34), byte(0x12), byte(0x32), byte(i), byte(0x90);
	}
	in(0x0B00, 0x9004);
	end();
	is("the computer's own memory", x1.m.ram[0x9000], 0x50);
	is("bank 0", x1.m.ram[0x9001], 0x51);
	is("bank 1", x1.m.ram[0x9002], 0x52);
	is("a bank there isn't", x1.m.ram[0x9003], 0xFF);
	is("port 0B00", x1.m.ram[0x9004], 0x22);

	puts(failures ? "FAILED" : "OK");
	return failures != 0;
}
