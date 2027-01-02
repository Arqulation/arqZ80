/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The PC-8801's picture: three planes of 640 by 200 (or two that make one of 640 by 400), and over them the text of a
// uPD3301, whose rows an 8257 brings from RAM as they're needed.

#include "pc88.h"

#include <string.h>

#define M pc88.m
#define T pc88.m.text
#define D pc88.m.dma

enum { TEXT_ON = 0x10, TEXT_READY = 0x80, TEXT_ENDED = 0x04, TEXT_UNDERRUN = 0x01 };  // the uPD3301's status
enum { COMMAND_NONE, COMMAND_RESET, COMMAND_CURSOR };
enum { KIND_NONE = 1, KIND_COLOUR = 2 };
enum { DMA_TEXT = 2, DMA_TEXT_ON = 1 << DMA_TEXT, DMA_STOPS = 0x40, DMA_AGAIN = 0x80 };
// A character's style: the first byte its colour (bits 5 to 7) and whether it's of blocks, the second how it's shown
enum { STYLE_BLOCKS = 0x10, STYLE_COLOUR = 0x08 };
enum { N80_ONE = 4, N80_GRAPHICS = 8, N80_FOUR = 0x10 };   // the PC-8001mkII's port 31: with N80_FOUR, N80_ONE is for its other colours
enum { SR_320 = 4, SR_COLOURS = 0x10 };   // and the PC-8001mkIISR's
enum { STYLE_SECRET = 1, STYLE_BLINKS = 2, STYLE_REVERSE = 4, STYLE_OVER = 0x10, STYLE_UNDER = 0x20, STYLE_MONO_BLOCKS = 0x80 };
enum { FIXED = 8, BACKGROUND = 16 };   // in a line's dots: the palette's colours, the eight fixed ones, and the one behind

bool pc88TextShared(void) {
	return (pc88FastText() || pc88.m.eight) && T.fetching;
}

bool pc88FastText(void) {
	return M.mode == PC88_V2 || M.mode == PC88_V1H;
}

// --- The 8257 ---

void pc88DmaWrite(unsigned port, uint8_t value) {
	if (port & 8) {
		D.mode = value;
		D.high = 0;
		return;
	}
	unsigned const channel = port >> 1 & 3;
	uint16_t* const which = port & 1 ? &D.count[channel] : &D.address[channel];
	*which = (uint16_t) (D.high ? (*which & 0xFF) | value << 8 : (*which & 0xFF00) | value);
	D.high ^= 1;
	if (channel == DMA_TEXT && (D.mode & DMA_AGAIN)) {
		(port & 1 ? D.count : D.address)[3] = *which;
	}
}

uint8_t pc88DmaRead(unsigned port) {
	if (port & 8) {
		uint8_t const status = D.status;
		D.status = 0;
		return status;
	}
	unsigned const channel = port >> 1 & 3;
	uint16_t const which = port & 1 ? D.count[channel] : D.address[channel];
	D.high ^= 1;
	return (uint8_t) (D.high ? which : which >> 8);
}

static uint8_t textByte(void) {
	uint16_t const at = D.address[DMA_TEXT]++;
	uint8_t const byte = at >= 0xF000 && pc88FastText() ? M.fast[at & 0xFFF] : M.ram[at];
	uint16_t const count = D.count[DMA_TEXT];
	if (count & 0x3FFF) {
		D.count[DMA_TEXT] = (uint16_t) (count - 1);
		return byte;
	}
	D.status |= DMA_TEXT_ON;
	if (D.mode & DMA_AGAIN) {
		D.address[DMA_TEXT] = D.address[3];
		D.count[DMA_TEXT] = D.count[3];
	} else {
		D.count[DMA_TEXT] = (uint16_t) ((count & 0xC000) | 0x3FFF);
		D.mode &= (uint8_t) (D.mode & DMA_STOPS ? ~DMA_TEXT_ON : 0xFF);
	}
	return byte;
}

// --- The uPD3301 ---

void pc88TextWrite(unsigned port, uint8_t value) {
	if (port & 1) {
		T.command = COMMAND_NONE;
		T.given = 0;
		switch (value >> 5) {
		case 0:
			T.command = COMMAND_RESET;
			T.status = (uint8_t) (T.status & ~TEXT_ON);
			break;
		case 1:
			T.reverse = value & 1;
			T.status = (uint8_t) ((T.status | TEXT_ON | TEXT_READY) & ~TEXT_UNDERRUN);
			break;
		case 2:
			if (!(value & 1)) {
				T.status = TEXT_READY;
			}
			break;
		case 4:
			T.command = COMMAND_CURSOR;
			T.cursor = value & 1;
			break;
		}
		return;
	}
	unsigned const n = T.given++;
	if (T.command == COMMAND_CURSOR) {
		*(n ? &T.y : &T.x) = value & (n ? 0x3F : 0x7F);
		T.command = n ? COMMAND_NONE : COMMAND_CURSOR;
	} else if (T.command == COMMAND_RESET) {
		switch (n) {
		case 0: T.columns = (uint8_t) ((value & 0x7F) + 2); break;
		case 1:
			T.blink = (uint8_t) (((value >> 6) + 1) * 16);
			T.rows = (uint8_t) ((value & 0x3F) + 1);
			break;
		case 2:
			T.skip = value >> 7;
			T.cursorMode = value >> 5 & 3;
			T.height = (uint8_t) ((value & 0x1F) + 1);
			break;
		case 3:
			T.blanks = (uint8_t) ((value >> 5) + 1);
			T.gap = (uint8_t) ((value & 0x1F) + 2);
			break;
		case 4:
			T.kind = value >> 5;
			T.attributes = (uint8_t) (T.kind == KIND_NONE ? 0 : (value & 0x1F) < 20 ? (value & 0x1F) + 1 : 20);
			T.command = COMMAND_NONE;
			break;
		}
	}
}

uint8_t pc88TextRead(unsigned port) {
	uint8_t const status = T.status;
	if (port & 1) {
		T.status &= (uint8_t) (TEXT_ON | TEXT_READY);
		return status;
	}
	return 0;
}

uint32_t pc88VideoDots(void) {
	return (uint32_t) (T.columns + T.gap) * 8;
}

unsigned pc88VideoLines(void) {
	return (unsigned) T.rows * T.height;
}

// A row's characters, and what each looks like from its pairs: the column that a style goes up to, then the style.
static void bringRow(void) {
	uint8_t pairs[42] = { 0 };
	for (unsigned i = 0; i < T.columns; i++) {
		T.characters[i] = textByte();
	}
	for (unsigned i = 0; i < T.attributes * 2u; i++) {
		pairs[i] = textByte();
	}
	uint8_t styles[80] = { 0 };
	if (T.attributes) {
		pairs[T.attributes * 2] = 80;   // the last goes on to the end
		// When the first isn't from column 0, the next one's style fills what's before it.
		unsigned const first = pairs[0] ? 2 : 0;
		for (unsigned i = 0; first && i < 80 && i < pairs[0]; i++) {
			styles[i] = pairs[1];
		}
		for (unsigned p = 0; p + first < T.attributes * 2u; p += 2) {
			unsigned const from = pairs[p];
			unsigned to = pairs[p + 2];
			to = !to || to > 80 ? 80 : to;
			for (unsigned i = from; i < to; i++) {
				styles[i] = pairs[p + 1 + first];
			}
			if (to == 80) {
				break;
			}
		}
	}
	// The whole screen reversed: that's for what's given a decoration, not for what has a colour alone
	uint8_t const reverse = T.reverse && T.attributes ? STYLE_REVERSE : 0;
	for (unsigned i = 0; i < 80; i++) {
		if (T.kind == KIND_COLOUR) {
			*(styles[i] & STYLE_COLOUR ? &T.colour : &T.decoration) = styles[i] & STYLE_COLOUR ? styles[i] : styles[i] ^ reverse;
			T.styles[0][i] = T.colour;
			T.styles[1][i] = T.decoration;
		} else {
			T.styles[0][i] = (uint8_t) (0xE0 | (styles[i] & STYLE_MONO_BLOCKS ? STYLE_BLOCKS : 0));
			T.styles[1][i] = styles[i] ^ reverse;
		}
	}
}

// --- The picture ---

static uint64_t spread[256];   // a byte's dots, a byte each
static uint64_t doubled[16][1];

static void tables(void) {
	for (unsigned i = 0; i < 256; i++) {
		uint8_t dots[8];
		for (unsigned x = 0; x < 8; x++) {
			dots[x] = i >> (7 - x) & 1;
		}
		memcpy(&spread[i], dots, 8);
	}
	for (unsigned i = 0; i < 16; i++) {
		uint8_t dots[8];
		for (unsigned x = 0; x < 8; x++) {
			dots[x] = i >> (3 - x / 2) & 1;
		}
		memcpy(doubled[i], dots, 8);
	}
}

static inline void put(uint8_t* to, uint64_t dots, uint8_t colour) {  // where the dots are 1
	uint64_t was;
	memcpy(&was, to, 8);
	was = (was & ~(dots * 0xFF)) | dots * colour;
	memcpy(to, &was, 8);
}

static uint8_t textAt(unsigned i) {
	uint16_t const at = (uint16_t) (D.address[3] + i);
	return at >= 0xF000 && pc88FastText() ? M.fast[at & 0xFFF] : M.ram[at];
}

// Whether a word is in a row, in capitals or not. 40 columns have every other character
static unsigned rowSays(unsigned row, const char* word, unsigned from, unsigned step) {
	for (unsigned at = from; at < T.columns; at++) {
		unsigned i = 0;
		while (word[i] && at + i * step < T.columns && (textAt(row + at + i * step) | 0x20) == (word[i] | 0x20)) {
			i++;
		}
		if (!word[i]) {
			return at + i * step;
		}
	}
	return 0;
}

// BASIC's names of the function keys, on the last row
static bool keysRow(unsigned row) {
	return rowSays(row, "load", 0, 1) && rowSays(row, "auto", 0, 1) && rowSays(row, "list", 0, 1);
}

bool pc88VideoAsksV1(void) {
	unsigned const row = T.columns + T.attributes * 2u;
	bool asks = false;
	for (unsigned y = 0; (T.status & TEXT_ON) && T.fetching && y < T.rows; y++) {
		for (unsigned step = 1; step <= 2; step++) {
			if (rowSays(y * row, "V2", 0, step)) {
				return false;
			}
			unsigned const after = rowSays(y * row, "V1", 0, step), mode = after ? rowSays(y * row, "mode", after, step) : 0;
			asks = asks || (mode && mode <= after + 5 * step);
		}
	}
	return asks;
}

bool pc88VideoIsBlank(void) {
	// (Text that's all black says nothing: BASIC's, on a computer that isn't the one its program set the colours for)
	unsigned const row = T.columns + T.attributes * 2u;
	bool text = false, black = false, seen = T.kind != KIND_COLOUR;
	for (unsigned i = 0; (T.status & TEXT_ON) && T.fetching && i < row * T.rows; i++) {
		uint8_t const byte = textAt(i);
		unsigned const column = i % row;
		if (!column && i == row * (T.rows - 1u) && !text && keysRow(i)) {
			break;
		}
		if (column < T.columns) {
			text = text || (byte && byte != ' ');
		} else if ((column - T.columns) % 2 && (byte & 8)) {
			black = black || !(byte >> 5);
			seen = seen || byte >> 5;
		}
	}
	if (text && (seen || !black)) {
		return false;
	}
	// (What's drawn may be in a colour that's the same as the one behind it: in black that's a picture which isn't to be seen yet, and
	// in another a program that's lost)
	uint8_t shown[8] = { 0 };
	bool even = true;
	for (unsigned i = 0; i < 80 * 200; i++) {
		uint8_t const b = M.graphics[0][i], r = M.graphics[1][i], g = M.graphics[2][i];
		for (unsigned c = 0; c < 8; c++) {
			shown[c] |= (uint8_t) ((c & 1 ? b : ~b) & (c & 2 ? r : ~r) & (c & 4 ? g : ~g));
		}
		even = even && b == M.graphics[0][0] && r == M.graphics[1][0] && g == M.graphics[2][0];
	}
	if (even || !(M.control & 0x10)) {
		return even;
	}
	unsigned first = 0;
	while (!shown[first]) {
		first++;
	}
	for (unsigned c = first + 1; c < 8; c++) {
		if (shown[c] && memcmp(M.palette[c], M.palette[first], sizeof(*M.palette))) {
			return false;
		}
	}
	if (!(M.palette[first][0] | M.palette[first][1] | M.palette[first][2])) {
		return false;
	}
	return true;
}

static uint8_t colourAt(unsigned column) {
	return (T.status & TEXT_ON) && T.fetching && T.kind == KIND_COLOUR ? T.styles[0][column] >> 5 : 7;
}

static void drawGraphics(uint8_t* dots, unsigned y) {
	bool const colours = M.control & 0x10, whole = !(M.control & 0x11);
	unsigned const row = whole ? y % 200 : M.line24 ? y / 2 : y;
	const uint8_t* const b = &M.graphics[0][row * 80], * const r = &M.graphics[1][row * 80], * const g = &M.graphics[2][row * 80];
	if (colours) {
		for (unsigned i = 0; i < 80; i++) {
			uint64_t const all = spread[b[i]] | spread[r[i]] << 1 | spread[g[i]] << 2;
			memcpy(&dots[i * 8], &all, 8);
		}
		return;
	}
	for (unsigned i = 0; i < 80; i++) {
		unsigned const byte = whole ? (y < 200 ? b : r)[i] : (M.layers & 2 ? 0u : b[i]) | (M.layers & 4 ? 0u : r[i]) | (M.layers & 8 ? 0u : g[i]);
		if (byte) {
			put(&dots[i * 8], spread[byte], (uint8_t) (colourAt(i) + (whole ? FIXED : 0)));
		}
	}
}

// The PC-8001mkII's one plane: 640 dots, in the text's colours or all in one, or 320 of four colours
static void drawN80(uint8_t* dots, unsigned y) {
	const uint8_t* const from = &M.graphics[0][(M.line24 ? y / 2 : y) * 80];
	for (unsigned i = 0; i < 80; i++) {
		if (M.control & N80_FOUR) {
			for (unsigned x = 0; x < 8; x++) {
				dots[i * 8 + x] = from[i] >> (6 - (x & 6)) & 3;
			}
		} else if (from[i] && !(M.layers & 2)) {
			put(&dots[i * 8], spread[from[i]], M.control & N80_ONE ? 1 : (uint8_t) (colourAt(i) + FIXED));
		}
	}
}

// The PC-8001mkIISR's three planes: in the palette's colours, one screen of 640 dots or two of 320, one over the other; or all three
// as one in the text's, also with six for 320
static void drawSr(uint8_t* dots, unsigned y) {
	bool const wide = M.control & SR_320;
	for (unsigned n = 0; n < (wide ? 2u : 1u); n++) {
		unsigned const screen = wide && !(M.sr & PC88_SR_SECOND) ? 1 - n : n;   // the one that's behind first
		unsigned const from = wide ? y * 40 + screen * 0x2000 : y * 80;
		unsigned const hidden = M.control & SR_COLOURS ? (M.layers >> (1 + screen) & 1) * 7u : M.layers >> (1 + screen * 3) & 7;
		for (unsigned i = 0; i < (wide ? 40u : 80u); i++) {
			unsigned byte[3];
			for (unsigned p = 0; p < 3; p++) {
				byte[p] = hidden >> p & 1 ? 0 : M.graphics[p][from + i];
			}
			unsigned const any = byte[0] | byte[1] | byte[2];
			for (unsigned x = 0; any && x < 8; x++) {
				if (!(any << x & 0x80)) {
					continue;
				}
				unsigned const at = wide ? i * 16 + x * 2 : i * 8 + x;
				uint8_t const dot = M.control & SR_COLOURS ? (uint8_t) ((byte[0] << x >> 7 & 1) | (byte[1] << x >> 6 & 2) | (byte[2] << x >> 5 & 4)) : (uint8_t) (FIXED + colourAt(at / 8));
				dots[at] = dot;
				dots[at + wide] = dot;
			}
		}
	}
}

static void drawText(uint8_t* dots, unsigned row, unsigned y) {
	const uint8_t* const font = M.mode == PC88_N80SR && (M.sr & PC88_SR_HIRAGANA) ? pc88.hiragana : &pc88.kanji[0][0x1000];
	bool const wide = !(M.width & 1);
	unsigned const fontRow = M.line24 ? y / 2 : y, blocks = M.line24 ? y / 4 : y / 2;
	for (unsigned i = 0; i < 80 && i < T.columns; i += wide ? 2 : 1) {
		uint8_t const code = T.characters[i], colour = T.styles[0][i], style = T.styles[1][i];
		uint8_t dot;
		if (colour & STYLE_BLOCKS) {
			unsigned const half = blocks & 3;
			dot = (uint8_t) ((code >> half & 1 ? 0xF0 : 0) | (code >> (half + 4) & 1 ? 0x0F : 0));
		} else {
			dot = fontRow < 8 ? font[code * 8 + fontRow] : 0;
		}
		dot = style & STYLE_SECRET ? 0 : dot;
		if (T.cursor && row == T.y && i == T.x) {
			dot ^= (T.cursorMode & 1) && T.cursorOff ? 0 : (T.cursorMode & 2) || y + 1u == T.height ? 0xFF : 0;
		} else if ((style & STYLE_BLINKS) && T.attributeOff) {
			dot = 0;
		}
		if ((!y && (style & STYLE_OVER)) || (y + 1u == T.height && (style & STYLE_UNDER))) {
			dot = 0xFF;
		}
		dot ^= style & STYLE_REVERSE ? 0xFF : 0;
		if (!dot) {
			continue;
		}
		uint8_t const of = (uint8_t) (FIXED + (colour >> 5));
		if (wide) {
			put(&dots[i * 8], doubled[dot >> 4][0], of);
			put(&dots[i * 8 + 8], doubled[dot & 15][0], of);
		} else {
			put(&dots[i * 8], spread[dot], of);
		}
	}
}

static uint16_t colourOf(unsigned r, unsigned g, unsigned b) {  // three bits each
	return (uint16_t) ((r << 2 | r >> 1) << 11 | (g << 3 | g) << 5 | (b << 2 | b >> 1));
}

void pc88VideoLine(void) {
	unsigned const step = (unsigned) T.height << T.skip, y = M.line, row = y / step, within = y % step;
	bool const shown = y < pc88VideoLines();
	if (!y) {
		T.fetching = (D.mode & DMA_TEXT_ON) && (T.status & TEXT_ON);
		T.colour = 0xE8;
		T.decoration = 0;
		if (++T.frame % T.blink == 0) {
			T.cursorOff ^= 1;
			T.attributeOff ^= T.cursorOff;
		}
	}
	T.fetching &= (D.mode & DMA_TEXT_ON) != 0;
	if (T.fetching && shown && !within) {
		bringRow();
		if (!pc88FastText() && !M.eight) {   // the CPU waits while it's brought from the RAM they share
			M.clock += (T.columns + T.attributes * 2u) * 4;
		}
	}
	unsigned const height = (unsigned) pc88.height;
	if (y >= height || pc88.skipVideo) {
		return;
	}
	uint8_t dots[PC88_WIDTH];
	bool const graphics = M.control & 8, sr = M.mode == PC88_N80SR && (M.sr & PC88_SR_ON), n80 = M.mode >= PC88_N80 && !sr;
	memset(dots, (n80 || graphics) && (M.control & (n80 ? N80_FOUR | N80_ONE : 0x10)) ? 0 : BACKGROUND, sizeof(dots));
	if (graphics) {
		(sr ? drawSr : n80 ? drawN80 : drawGraphics)(dots, y);
	}
	if (T.fetching && (T.status & TEXT_ON) && shown && within < T.height && !(M.layers & 1)) {
		uint8_t behind[PC88_WIDTH];
		bool const over = sr && graphics && (M.sr & PC88_SR_OVER);
		if (over) {
			memcpy(behind, dots, sizeof(behind));
		}
		drawText(dots, row, within);
		for (unsigned x = 0; over && x < PC88_WIDTH; x++) {
			dots[x] = behind[x] && behind[x] != BACKGROUND ? behind[x] : dots[x];
		}
	}
	uint16_t colours[BACKGROUND + 1];
	for (unsigned i = 0; i < 8; i++) {
		colours[i] = colourOf(M.palette[i][1], M.palette[i][2], M.palette[i][0]);
		colours[FIXED + i] = colourOf(i & 2 ? 7 : 0, i & 4 ? 7 : 0, i & 1 ? 7 : 0);
	}
	unsigned const back = n80 || sr ? M.control >> 5 : M.background >> 4;
	colours[BACKGROUND] = colourOf(back & 2 ? 7 : 0, back & 4 ? 7 : 0, back & 1 ? 7 : 0);
	if (n80) {   // no palette: black, red, green and the background's, or blue, magenta, cyan and that
		bool const four = M.control & N80_FOUR;
		uint16_t const blue = four && (M.control & N80_ONE) ? 0x1F : 0;
		colours[0] = blue;
		colours[1] = four ? 0xF800 | blue : colours[BACKGROUND];
		colours[2] = 0x07E0 | blue;
		colours[3] = colours[BACKGROUND];
	}
	uint16_t* const out = &pc88.picture[y * PC88_WIDTH];
	for (unsigned x = 0; x < PC88_WIDTH; x++) {
		out[x] = colours[dots[x]];
	}
}

void pc88VideoReset(void) {
	tables();
	memset(&T, 0, sizeof(T));
	memset(&D, 0, sizeof(D));
	T.columns = 80;
	T.rows = 25;
	T.height = M.line24 ? 16 : 8;
	T.blanks = M.line24 ? 3 : 7;
	T.gap = M.line24 ? 26 : 32;
	T.blink = 48;
	T.status = 0;
	for (unsigned i = 0; i < 8; i++) {
		M.palette[i][0] = i & 1 ? 7 : 0;
		M.palette[i][1] = i & 2 ? 7 : 0;
		M.palette[i][2] = i & 4 ? 7 : 0;
	}
}

void pc88VideoLoaded(void) {
	tables();
	T.columns = T.columns < 2 || T.columns > 129 ? 80 : T.columns;
	T.rows = !T.rows || T.rows > 64 ? 25 : T.rows;
	T.height = !T.height || T.height > 32 ? 8 : T.height;
	T.blanks = !T.blanks || T.blanks > 8 ? 3 : T.blanks;
	T.gap = T.gap < 2 || T.gap > 33 ? 26 : T.gap;
	T.blink = T.blink ? T.blink : 16;
	T.skip &= 1;
	T.attributes = T.attributes > 20 ? 20 : T.attributes;
	for (unsigned i = 0; i < 24; i++) {
		M.palette[i / 3][i % 3] &= 7;
	}
}
