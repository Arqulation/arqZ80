/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the ASIC of the CPC Plus and the GX4000 adds to a CPC: 4096 colours, 16 sprites, a soft scroll, a split screen,
// an interrupt on any line and three lists of sound-chip writes that run by themselves (its DMA). All of it is
// hidden until the unlocking sequence is written to the 6845's address port; then its registers can be put over
// the memory at 4000-7FFF.

// The interrupts asked for, in cpc.m.interrupt: the places the DMA status register has them. The raster's is
// every CPC's own.
enum { IRQ_RASTER = 0x80, IRQ_DMA0 = 0x40, IRQ_DMA = 0x70 };

struct PlusDma {
	uint16_t at, loopAt, loops, pause;
	uint8_t prescaler, ticks;
};

struct PlusState {
	uint8_t locked, sequence, before;   // how much of the sequence has come, and the byte before
	uint8_t rom;             // the second ROM register: the lower ROM's page, and where it goes
	uint8_t raster, split;   // the lines of the interrupt and the split; 0 for none
	uint16_t splitTo;
	uint8_t scroll, vector;
	uint8_t acknowledged;    // the last interrupt taken was the raster's
	uint8_t running;         // the DMA channels, a bit each
	uint8_t sinceSync;       // microseconds since the horizontal sync began, 0 for none
	uint8_t before8255, loads;   // microseconds until the lists' writes to the sound chip go on, and of those writes left
	uint8_t zoom[16];
	struct PlusDma dma[3];
	uint8_t last[16];        // the character before's pens, for the soft scroll
	uint8_t page[0x4000];    // the registers as they read
};

void plusReset(void);
// After the state is put back
void plusLoaded(void);
// A byte for the 6845's address port
void plusSequence(uint8_t value);
// The gate array's own colour (0 to 31) in one of its 17 inks
void plusInk(unsigned pen, unsigned colour);
uint8_t plusRead(uint16_t address);
void plusWrite(uint16_t address, uint8_t value);
// What the ASIC gives the CPU as it takes an interrupt; plusTaken once it has
uint8_t plusVector(void);
void plusTaken(void);
// The CPU works the 8255, writing to the sound chip or not: the microseconds it waits first
unsigned plusWait(void);
void plusWaited(bool sound);
// Each microsecond, after the 6845's step; next is the 6845's own from before it
void plusStep(uint16_t next);
// The displayed part's 16 pixels of this microsecond
void plusDraw(uint16_t* to);
