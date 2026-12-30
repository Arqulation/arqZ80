/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#define MC6845_INTERLACE 2
#include "cpc.h"

#include <string.h>

#define P cpc.m.plus

// Places in the page of registers, from 4000
enum { SPRITES = 0x2000, COLOURS = 0x2400, RASTER = 0x2800, ANALOGUE = 0x2808, DMA = 0x2C00 };
enum { PEN_BORDER = 16, PEN_SPRITE = 16 };   // a sprite's pens are 1 to 15

static uint16_t onLine;      // the sprites on the line being drawn
static uint32_t onLineFor = UINT32_MAX;

// --- The lock ---

void plusSequence(uint8_t value) {
	static const uint8_t wanted[15] = { 0xFF, 0x77, 0xB3, 0x51, 0xA8, 0xD4, 0x62, 0x39, 0x9C, 0x46, 0x2B, 0x15, 0x8A, 0xCD, 0xEE };
	// It starts with a 0 after anything else. All but the last byte locks, and the last, whatever it is, unlocks
	enum { IDLE = 255, LAST = 14 };
	if (!value && P.before) {
		P.sequence = 0;
	} else if (P.sequence == LAST) {
		P.locked = 0;
		P.sequence = IDLE;
	} else if (P.sequence < LAST && value == wanted[P.sequence]) {
		// A wrong byte is let by: one cartridge sends a second 0
		if (++P.sequence == LAST) {
			P.locked = 1;
		}
	}
	P.before = value;
}

// --- Colours ---

static void showColour(unsigned pen) {
	unsigned const v = P.page[COLOURS + pen * 2], green = P.page[COLOURS + pen * 2 + 1] & 15u, red = v >> 4, blue = v & 15;
	cpc.shown[pen] = (uint16_t) ((red << 1 | red >> 3) << 11 | (green << 2 | green >> 2) << 5 | (blue << 1 | blue >> 3));
}

void plusInk(unsigned pen, unsigned colour) {
	static const uint8_t level[3] = { 0, 6, 15 };
	uint8_t c[3];
	cpcColour(colour, c);
	P.page[COLOURS + pen * 2] = (uint8_t) (level[c[0]] << 4 | level[c[2]]);
	P.page[COLOURS + pen * 2 + 1] = level[c[1]];
	showColour(pen);
}

// --- Registers ---

static uint8_t status(void) {
	return (uint8_t) ((P.acknowledged ? 0x80 : 0) | (cpc.m.interrupt & IRQ_DMA) | P.running);
}

uint8_t plusRead(uint16_t address) {
	unsigned const at = address & 0x3FFF;
	if (at >= DMA && at < DMA + 16) {
		return status();
	}
	if (at >= ANALOGUE && at < ANALOGUE + 8) {
		// Six bits each; the last four have nothing behind them
		return at < ANALOGUE + 4 ? cpc.analogue[at - ANALOGUE] & 0x3F : at & 1 ? 0 : 0x3F;
	}
	return P.page[at];
}

static bool onRasterLine(void) {
	const struct Mc6845* const c = &cpc.m.crtc;
	return P.raster && c->row == P.raster >> 3 && c->line == (P.raster & 7);
}

static void spriteWrite(unsigned at, uint8_t value) {
	unsigned const n = at >> 3 & 15, what = at & 7;
	if (what >= 4) {
		P.zoom[n] = value & 15;
	} else {
		// Ten bits across and nine down, which read with their sign. They read again four bytes on
		uint8_t const v = what == 1 ? ((value & 3) == 3 ? 0xFF : value & 3) : what == 3 ? (value & 1 ? 0xFF : 0) : value;
		P.page[SPRITES + n * 8 + what] = P.page[SPRITES + n * 8 + what + 4] = v;
	}
	onLineFor = UINT32_MAX;
}

void plusWrite(uint16_t address, uint8_t value) {
	unsigned const at = address & 0x3FFF;
	if (at < 0x1000) {
		P.page[at] = value & 15;
	} else if (at >= SPRITES && at < SPRITES + 0x80) {
		spriteWrite(at - SPRITES, value);
	} else if (at >= COLOURS && at < COLOURS + 0x40) {
		P.page[at] = at & 1 ? value & 15 : value;
		showColour((at - COLOURS) >> 1);
	} else if (at >= DMA && at < DMA + 12) {
		struct PlusDma* const d = &P.dma[(at - DMA) >> 2];
		switch (at & 3) {
		case 0:
			d->at = (uint16_t) ((d->at & 0xFF00) | (value & 0xFE));
			break;
		case 1:
			d->at = (uint16_t) ((d->at & 0xFF) | value << 8);
			break;
		case 2:
			d->prescaler = value;
			break;
		default:
			break;
		}
	} else if (at == DMA + 15) {
		P.running = value & 7;
		cpc.m.interrupt &= (uint8_t) ~(value & IRQ_DMA);
	} else {
		switch (at - RASTER) {
		case 0:
			if (value != P.raster) {
				P.raster = value;
				// A new line takes back an interrupt that's still waiting, and may be this one
				if (value) {
					cpc.m.interrupt &= (uint8_t) ~IRQ_RASTER;
					cpc.m.interrupt |= cpc.m.crtc.hsync && onRasterLine() ? IRQ_RASTER : 0;
				}
			}
			break;
		case 1:
			P.split = value;
			break;
		case 2:
			P.splitTo = (uint16_t) ((P.splitTo & 0xFF) | (value & 0x3F) << 8);
			break;
		case 3:
			P.splitTo = (uint16_t) ((P.splitTo & 0xFF00) | value);
			break;
		case 4:
			P.scroll = value;
			break;
		case 5:
			P.vector = value;
			break;
		default:
			break;
		}
	}
}

// --- Interrupts: the raster's first, then the last DMA channel's to the first's ---

static uint8_t foremost(uint8_t* low) {
	uint8_t const asked = cpc.m.interrupt;
	*low = asked & IRQ_RASTER ? 6 : asked & 0x10 ? 0 : asked & 0x20 ? 2 : 4;
	return asked & IRQ_RASTER ? IRQ_RASTER : asked & 0x10 ? 0x10 : asked & 0x20 ? 0x20 : IRQ_DMA0;
}

uint8_t plusVector(void) {
	uint8_t low;
	foremost(&low);
	return P.locked ? 0xFF : (uint8_t) ((P.vector & 0xF8) | low);
}

void plusTaken(void) {
	uint8_t low, which = foremost(&low);
	P.acknowledged = which == IRQ_RASTER;
	if (which == IRQ_RASTER || !(P.vector & 1)) {
		cpc.m.interrupt &= (uint8_t) ~which;
	}
}

// --- The DMA: a command a line for each channel, from the RAM the CPU sees ---

// They come after each line's sync: a microsecond of nothing, one for each command fetched, then one for each
// carried out, but LOAD_TIME for a write to the sound chip. The picture needs no RAM then, so the CPU keeps its own
// time, except at the 8255: that's busy while a write goes on.
enum { LOAD_TIME = 8 };

unsigned plusWait(void) {
	return P.before8255 ? 0 : P.loads % LOAD_TIME;
}

void plusWaited(bool sound) {
	// The CPU goes before the next write
	if (P.loads && !(P.loads % LOAD_TIME)) {
		P.before8255 = (uint8_t) (P.before8255 > (sound ? 2 : 1) ? P.before8255 : sound ? 2 : 1);
	}
}

// Whether it fetched a command
static bool dmaRun(unsigned n) {
	struct PlusDma* const d = &P.dma[n];
	if (d->pause) {
		if (d->ticks) {
			d->ticks--;
			return false;
		}
		d->ticks = d->prescaler;
		if (--d->pause) {
			return false;
		}
	}
	unsigned const command = cpcRam(d->at) | (unsigned) cpcRam(d->at | 1) << 8, much = command & 0xFFF;
	d->at += 2;
	switch (command >> 12) {
	case 0:
		cpcDmaSound(command >> 8 & 15, (uint8_t) command);
		P.loads += LOAD_TIME;
		break;
	case 1:
		d->pause = (uint16_t) much;
		d->ticks = d->prescaler;
		break;
	case 2:
		d->loops = (uint16_t) much;
		d->loopAt = d->at;
		break;
	case 4:
		if (command & 1 && d->loops) {
			d->loops--;
			d->at = d->loopAt;
		}
		if (command & 0x10) {
			cpc.m.interrupt |= (uint8_t) (IRQ_DMA0 >> n);
		}
		if (command & 0x20) {
			P.running &= (uint8_t) ~(1u << n);
		}
		break;
	default:
		break;
	}
	return true;
}

// --- The picture ---

void plusStep(uint16_t next) {
	struct Mc6845* const c = &cpc.m.crtc;
	if (c->column == c->regs[1]) {
		// Where the next line starts: the soft scroll may bring the next row's first line up into this row
		c->next = ((c->line + (P.scroll >> 4 & 7)) & 31) == c->regs[9] ? (c->start + c->column) & 0x3FFF : next;
		if (P.split && P.split == ((c->row & 31) << 3 | (c->line & 7))) {
			c->next = P.splitTo;
		}
	}
	if (c->hsync && !c->hsyncCount && !P.sinceSync) {
		P.sinceSync = 1;
		return;
	}
	if (P.before8255) {
		P.before8255--;
	} else if (P.loads) {
		P.loads--;
	}
	if (P.sinceSync) {
		unsigned const width = c->regs[3] & 15, end = width && width < 6 ? width : 6;
		if (P.sinceSync == 3) {
			unsigned fetched = 0;
			P.loads = 0;
			for (unsigned n = 0; n < 3; n++) {
				fetched += P.running >> n & 1 && dmaRun(n);
			}
			// Two microseconds have gone; the commands that aren't writes take one each
			unsigned const until = 1 + fetched + (fetched - P.loads / LOAD_TIME);
			P.before8255 = (uint8_t) (until > 2 ? until - 2 : 0);
		}
		if (P.sinceSync == end && onRasterLine()) {
			cpc.m.interrupt |= IRQ_RASTER;
		}
		P.sinceSync = P.sinceSync < 6 ? P.sinceSync + 1 : 0;
	}
}

static int spriteX(unsigned n) {
	const uint8_t* const r = &P.page[SPRITES + n * 8];
	return (int16_t) (r[0] | r[1] << 8);
}

static int spriteRow(unsigned n, int line) {
	const uint8_t* const r = &P.page[SPRITES + n * 8];
	unsigned const zoom = P.zoom[n] & 3;
	int const y = line - (int16_t) (r[2] | r[3] << 8);
	return zoom && y >= 0 && y < 16 << (zoom - 1) ? y >> (zoom - 1) : -1;
}

void plusDraw(uint16_t* to) {
	const struct Mc6845* const c = &cpc.m.crtc;
	uint8_t pens[32];
	bool const hidden = P.scroll & 0x80 && !c->column;
	if (c->column) {
		memcpy(pens, P.last, 16);
	} else {
		memset(pens, PEN_BORDER, 16);
	}
	cpcPens(c->ma, (c->line + (P.scroll >> 4 & 7)) & 7, &pens[16]);
	memcpy(P.last, &pens[16], 16);
	if (!to) {
		return;
	}
	uint8_t* const out = &pens[16 - (P.scroll & 15)];
	if (hidden) {
		memset(out, PEN_BORDER, 16);
	} else {
		int const line = c->row * 8 + c->line;
		if (onLineFor != (uint32_t) line) {
			onLineFor = (uint32_t) line;
			onLine = 0;
			for (unsigned n = 0; n < 16; n++) {
				onLine |= (uint16_t) ((P.zoom[n] >> 2 && spriteRow(n, line) >= 0) << n);
			}
		}
		int const x = (c->column - (P.scroll >> 7)) * 16;
		// The first is in front
		for (unsigned left = onLine; left;) {
			unsigned const n = 31 - (unsigned) __builtin_clz(left);
			left ^= 1u << n;
			unsigned const zoom = (P.zoom[n] >> 2) - 1u;
			int const from = x - spriteX(n);
			if (from <= -16 || from >= 16 << zoom) {
				continue;
			}
			const uint8_t* const row = &P.page[n << 8 | (unsigned) spriteRow(n, line) << 4];
			for (int i = from < 0 ? -from : 0; i < 16 && from + i < 16 << zoom; i++) {
				uint8_t const pen = row[(from + i) >> zoom];
				out[i] = pen ? (uint8_t) (PEN_SPRITE + pen) : out[i];
			}
		}
	}
	for (unsigned i = 0; i < 16; i++) {
		to[i] = cpc.shown[out[i]];
	}
}

// --- The machine ---

void plusReset(void) {
	memset(&P, 0, sizeof(P));
	P.locked = 1;
	P.sequence = 255;
	P.vector = 1;
	// What can only be written reads so
	for (unsigned i = 0; i < 8; i++) {
		P.page[RASTER + i] = 0xB0 | (i & 1);
	}
	plusLoaded();
}

void plusLoaded(void) {
	onLineFor = UINT32_MAX;
	P.running &= 7;
	P.splitTo &= 0x3FFF;
	P.sinceSync = P.sinceSync > 6 ? 0 : P.sinceSync;
	for (unsigned i = 0; i < 0x1000; i++) {
		P.page[i] &= 15;
	}
	for (unsigned i = 0; i < 16; i++) {
		P.zoom[i] &= 15;
		P.last[i] &= 31;
	}
	for (unsigned i = 0; i < 32; i++) {
		showColour(i);
	}
}
