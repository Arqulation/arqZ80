/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "z80.h"
#include "ay8910.h"
#include "resample.h"

#include <stddef.h>

// Sinclair's ZX80 and ZX81.
//
// The CPU draws the picture. It runs through the screen's text above 8000, where the logic hands it NOPs and
// turns each character it fetched into 8 pixels, from the pattern the refresh address then finds. The refresh address's bit
// 6 is the interrupt line, which ends a row's line. The ZX81 also has a counter of 207 T-states for the lines, which
// an interrupt's acknowledge starts again, and can ask for an NMI at each, so that programs run in the borders.

enum { ZX81_WIDTH = 320, ZX81_HEIGHT = 240 };
enum { ZX81_HZ = 3250000, ZX81_LINE = 207, ZX81_LINES = 310, ZX81_SOUND_MOST = 1600 };

enum Zx81Model { ZX_80, ZX_81, ZX_MODELS };

// A key: its half-row (by the address line that reads it, A8 to A15) times 8, and its bit there
enum Zx81Key {
	ZX81_SHIFT = 0, ZX81_Z, ZX81_X, ZX81_C, ZX81_V,
	ZX81_A = 8, ZX81_S, ZX81_D, ZX81_F, ZX81_G,
	ZX81_Q = 16, ZX81_W, ZX81_E, ZX81_R, ZX81_T,
	ZX81_1 = 24, ZX81_2, ZX81_3, ZX81_4, ZX81_5,
	ZX81_0 = 32, ZX81_9, ZX81_8, ZX81_7, ZX81_6,
	ZX81_P = 40, ZX81_O, ZX81_I, ZX81_U, ZX81_Y,
	ZX81_NEWLINE = 48, ZX81_L, ZX81_K, ZX81_J, ZX81_H,
	ZX81_SPACE = 56, ZX81_DOT, ZX81_M, ZX81_N, ZX81_B,
};

// Everything a save state holds, saved as it stands: nothing in it points outside. Clocks are T-states from the frame's start
struct Zx81State {
	struct Z80 cpu;
	uint32_t model;
	int32_t clock;
	uint32_t frames;
	int32_t lineAt;          // when the line counter was last 0
	int32_t event;           // when it next does something
	int32_t syncAt;          // where the beam's line began
	int32_t blankAt;         // when the vertical sync began
	uint8_t synced;          // this line's horizontal sync has begun
	uint8_t row;             // the line of a character, 0 to 7
	uint8_t blank;           // the vertical sync is on
	uint8_t nmiOn, nmi;      // the ZX81 asks for NMIs; and one is waiting
	uint8_t free;            // the last frame had no vertical sync
	uint8_t refresh;         // the last refresh address's low byte
	uint16_t beamY;
	uint32_t ramSize;
	struct Ay8910 ay;        // the ZON X-81's, or Quicksilva's
	int32_t soundClock;
	struct Resample sound;
	// The tape: which of its programs, and how much of it has been read
	uint32_t program, at;
	uint8_t typing;
	uint16_t typingFrames, runWait;
	// Quicksilva's boards: patterns for 128 characters at 8400, and a sound chip at 7FFE. The first is in use from the
	// first write to it, as nothing else is there; the second once a program selects one of its registers, see soundBoard
	uint8_t patterned;
	uint8_t selected;
	uint8_t patterns[0x400];
	// 8K of RAM between the ROM and the usual RAM, on many boards, for a program's own characters: there from when
	// one is first shown from it, with what was written before. A game for the bare machine writes there and reads the ROM
	uint8_t between;
	uint8_t low[0x2000];
	uint8_t ram[0x4000];
};

struct Zx81Program {
	uint32_t at;             // in the tape's bytes. A ZX81's starts with its name, whose last character has bit 7
	uint32_t size;
};

struct Zx81 {
	struct Zx81State m;
	// What isn't the machine's own state
	uint8_t rom[0x2000];
	uint8_t* tape;           // the programs' bytes, one after another
	size_t tapeSize;
	struct Zx81Program programs[64];
	uint32_t programCount;
	uint8_t keys[8];         // the keys held, a byte a half-row, 1 held
	uint8_t muted;           // bits 0 to 2, the AY's channels
	bool skipVideo;
	uint16_t paper, ink;
	uint16_t picture[ZX81_WIDTH * ZX81_HEIGHT];
	int16_t samples[ZX81_SOUND_MOST * 2];
	int soundFrames;
};

extern struct Zx81 zx81;

// The ROM a model needs, in zx81.rom: its size and CRC-32
uint32_t zx81Rom(unsigned model, size_t* size);

void zx81Power(unsigned model, uint32_t ramSize);
void zx81Reset(void);
void zx81RunFrame(void);
// A byte of RAM, for cheats: in a bank, or what's at the address now (-1). NULL for ROM or nothing.
uint8_t* zx81RamAt(int bank, uint16_t address);
void zx81Key(unsigned key);
// A tape: a .tzx or .p81, or a program's memory alone (.p for the ZX81, .o for the ZX80). It's copied. Returns the
// model it's for, or -1. NULL takes it out.
int zx81InsertTape(const uint8_t* data, size_t size, const char* name);
// Another tape, to play after what's in. False when there's no program on it.
bool zx81AddTape(const uint8_t* data, size_t size, const char* name);
// Types LOAD and, for the ZX80, RUN, once BASIC is up
void zx81StartTape(void);
// Whether that LOAD is still being typed
bool zx81Starts(void);
void zx81RewindTape(void);
// After zx81.m is put back from a save state. False when it's another machine's.
bool zx81Loaded(unsigned model);
