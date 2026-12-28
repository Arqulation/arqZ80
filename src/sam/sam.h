/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "resample.h"
#include "saa1099.h"
#include "tape.h"
#include "wd179x.h"
#include "z80.h"

// Miles Gordon Technology's SAM Coupé: a Z80B at 6 MHz, 256 or 512 KB in pages of 16, an ASIC with four screen modes and
// 16 colours of 128, a SAA1099, and a WD1772 for each of two drives.

enum {
	SAM_HZ = 6000000,
	SAM_LINE = 384, SAM_LINES = 312,           // in T-states
	SAM_WIDTH = 640, SAM_HEIGHT = 240,         // a dot is half a T-state
	SAM_ROM_SIZE = 0x8000, SAM_PAGE = 0x4000, SAM_PAGES = 32,
	SAM_PACK = 64,           // the pages of the 1 MB pack, which go after the computer's own
	SAM_CYLINDERS = 83,
	SAM_SOUND_MOST = 2048,
};

// A key: 1 + its half-row * 8 + its bit
#define SAM_AT(row, bit) (1 + (row) * 8 + (bit))
enum SamKey {
	SAM_SHIFT = SAM_AT(0, 0), SAM_Z, SAM_X, SAM_C, SAM_V, SAM_F1, SAM_F2, SAM_F3,
	SAM_A, SAM_S, SAM_D, SAM_F, SAM_G, SAM_F4, SAM_F5, SAM_F6,
	SAM_Q, SAM_W, SAM_E, SAM_R, SAM_T, SAM_F7, SAM_F8, SAM_F9,
	SAM_1, SAM_2, SAM_3, SAM_4, SAM_5, SAM_ESC, SAM_TAB, SAM_CAPS,
	SAM_0, SAM_9, SAM_8, SAM_7, SAM_6, SAM_MINUS, SAM_PLUS, SAM_DELETE,
	SAM_P, SAM_O, SAM_I, SAM_U, SAM_Y, SAM_EQUALS, SAM_QUOTES, SAM_F0,
	SAM_RETURN, SAM_L, SAM_K, SAM_J, SAM_H, SAM_SEMICOLON, SAM_COLON, SAM_EDIT,
	SAM_SPACE, SAM_SYMBOL, SAM_M, SAM_N, SAM_B, SAM_COMMA, SAM_DOT, SAM_INV,
	SAM_CONTROL, SAM_UP, SAM_DOWN, SAM_LEFT, SAM_RIGHT,
	SAM_KEYS
};

struct SamState {
	uint32_t pages;          // 16 or 32: its memory; or 32 and the pack's
	struct Z80 cpu;
	int32_t clock;           // since the frame's interrupt
	int32_t drawn;           // the picture is drawn to here
	int32_t soundClock, diskClock;
	uint32_t frames;
	uint8_t low, high, video;  // the page registers
	uint8_t outside[2];      // and the pack's, for 8000 and C000: the board in the top two bits
	uint8_t border, lineWanted;
	uint8_t colours[16];
	uint8_t attribute;       // what the ASIC read last for the picture
	uint8_t starting;        // frames until the start's key goes, for a disk or a tape
	uint8_t startKey;
	// The tape: when its level next changes, by the clock while it runs and from the next frame's start while it doesn't
	struct ArqTapeAt tape;
	int32_t tapeEdge;
	uint32_t tapeRest;       // of a T-state, in sevenths
	uint8_t tapeLevel, tapeEnded, tapeRuns;
	int32_t listenClock;     // when the keys' port was last read, and how often in this frame soon after another time:
	uint16_t listens;        // a loader's sign
	// The mouse: the nibble it gives next, when it gave the last, how far it has gone since it said, and what it says
	uint8_t mouseAt, mouseSeen;
	int32_t mouseClock;
	int32_t mouseX, mouseY;
	uint8_t mouseSays[9];
	// MIDI: the byte that came last and the one coming, when each came or comes, and when the last one sent has gone
	uint8_t midiCame, midiNext, midiWaits;
	int32_t midiCameAt, midiNextAt, midiGoneAt;
	uint8_t sounds;          // slots until the SAA's next sample
	int32_t heard[2];        // and the one it's on
	struct Saa1099 saa;
	struct Resample sound;
	struct Wd179x disk[2];
	uint8_t ram[(SAM_PAGES + SAM_PACK) * SAM_PAGE];  // the last: a saved state stops where the pages do (samStateSize)
};

struct Sam {
	struct SamState m;
	// What isn't the machine's own state
	uint8_t rom[SAM_ROM_SIZE];
	struct Wd179xDrives drives[2];
	struct ArqTape* tapeFile;
	// What's on the MIDI sockets, NULL for nothing: one takes a byte the computer sends and when, in
	// T-states since it was turned on, and the other gives the next one for it, false when there's none
	void (*midiSend)(uint8_t byte, uint64_t clock);
	bool (*midiTake)(uint8_t* byte);
	int mouseX, mouseY;      // how far it moves in the next frame, right and down
	uint8_t mouseButtons;    // 1 the left one, 2 the right
	uint8_t keys[9];         // the keys held, a byte a half-row, 1 held
	uint8_t muted;           // bits 0 to 5 the SAA's channels, 6 the beeper
	bool skipVideo;
	uint16_t palette[128];
	uint16_t picture[SAM_WIDTH * SAM_HEIGHT];
	int16_t samples[SAM_SOUND_MOST * 2];
	int soundFrames;
};

extern struct Sam sam;

void samPower(unsigned pages);
void samReset(void);
void samRunFrame(void);
void samKey(unsigned key);
void samInsertDisk(unsigned drive, struct ArqDisk* disk);
// Where a byte of its memory is: in a page, or in what's there now when that's -1. NULL for the ROM
uint8_t* samRamAt(int page, uint16_t address);
// Has the ROM start the disk in drive 1, with F9, once it's ready for a key; or load the tape, with F7
void samStartDisk(void);
void samStartTape(void);
// A tape in the recorder (NULL to take it out), the caller's still. The computer can't work its motor: it runs while a
// program listens to it.
void samInsertTape(struct ArqTape* tape);
void samRewindTape(void);
bool samTapeRuns(void);
// Whether a tape is a SAM Coupé's, by the first header on it
bool samTapeIs(const struct ArqTape* tape);
// A program has read the mouse in the last seconds
bool samMouseUsed(void);
// After sam.m is put back from a save state. False when it's another machine's.
bool samLoaded(unsigned pages);
size_t samStateSize(void);
