/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "serial.h"
#include "z80.h"
#include "ay8910.h"
#include "opm.h"
#include "z80ctc.h"
#include "z80dma.h"
#include "mc6845.h"
#include "record.h"
#include "tape.h"
#include "wd179x.h"
#include "resample.h"

// Sharp's X1 (1982): its video memory, characters and every chip are at the Z80's ports, all 64K of them. A second processor (the
// "sub CPU") has the keyboard, the clock and the cassette deck, and talks to the Z80 a byte at a time.
//
// One clock counts the CPU's T-states, 4 to a microsecond, from the frame's start. The 6845 runs from the picture's own crystal
// (42.954545 MHz), and a frame from one of its vertical syncs to the next.
//
// The X1 turbo Z (1986) is a turbo with 4,096 colours.
//
// The X1 turbo (1984) is the same with a larger ROM, a second set of graphics, a third byte for each character (kanji and lines under
// them), characters of 16 lines, 400 lines on a monitor of 24 kHz, a DMA that feeds the disk, timers, and Yamaha's OPM on a board.

enum { X1_WIDTH = 640, X1_HEIGHT = 200, X1_HEIGHT_MOST = 400 };
enum { X1_HZ = 4000000, X1_SOUND_MOST = 1200 };
enum { X1_CYLINDERS = 42, X1_CYLINDERS_HIGH = 80 };   // how far the drives' heads go, the second with a high-density disk in

// A key: the byte the sub CPU sends for it alone, up to 7F, and the ones past them
enum X1Key {
	X1_BREAK = 0x03, X1_DEL = 0x08, X1_TAB = 0x09, X1_HOME = 0x0B, X1_RETURN = 0x0D, X1_ESC = 0x1B, X1_RIGHT, X1_LEFT, X1_UP, X1_DOWN,
	X1_SPACE = ' ',
	X1_PAD0 = 0x80,          // to X1_PAD0 + 9
	X1_PAD_MINUS = 0x8A, X1_PAD_PLUS, X1_PAD_TIMES, X1_PAD_DIVIDE, X1_PAD_EQUALS, X1_PAD_DOT, X1_PAD_COMMA, X1_PAD_RETURN,
	X1_F1 = 0x94, X1_F5 = 0x98,
	X1_KEYS = 0xA0,
};
// The keys that change the others, by their bits in what the sub CPU sends
enum X1Deck { X1_EJECT, X1_STOP, X1_PLAY, X1_WIND, X1_REWIND, X1_NEXT, X1_BEFORE, X1_RECORD = 10 };
enum { X1_RECORD_HZ = 48000 };   // a tape recorded here has this many samples a second. (Its short waves are up to 167 us, and 187 is read as a long one)
enum X1Model { X1_PLAIN, X1_TURBO, X1_TURBO_Z, X1_MODELS };
enum { X1_CONTROL = 1, X1_SHIFT = 2, X1_KANA = 4, X1_CAPS = 8, X1_GRAPH = 16 };
// A joystick's bits
// (X1_HOLDS and one of the modifiers, or X1_JOY and one of these, is a key for x1Key)
enum { X1_HOLDS = 0x100, X1_JOY = 0x200 };
enum { X1_UPWARD = 1, X1_DOWNWARD = 2, X1_LEFTWARD = 4, X1_RIGHTWARD = 8, X1_TRIGGER1 = 32, X1_TRIGGER2 = 64 };

// Everything a save state holds, saved as it stands: nothing in it points outside.
struct X1State {
	uint32_t model;
	struct Z80 cpu;
	uint32_t clock;          // T-states since the frame began
	uint32_t frames;
	uint8_t ramOnly;         // the ROM is out of what's read
	uint8_t several;         // a write to a port goes to more than one colour's memory
	// The 8255's port C: the tape's output, that mode's switch, and 40 columns
	uint8_t portC;
	uint8_t portA;           // the printer's byte, which can be read back
	uint8_t planes[3];       // for each colour a dot of the picture can be (a bit each): its blue, its red and its green
	uint8_t priority;        // and whether that colour is over the text
	struct Mc6845 crtc;
	uint32_t videoClock, videoRest;   // how far it has run, and the part of a character left over
	uint32_t line;           // of the picture, from its first one shown
	uint8_t shown;           // some of the frame has been
	uint8_t second;          // the character before is a wide one: this is its right half
	uint8_t tallRow;         // which half of tall characters this row has: 1 the upper, 2 the lower
	uint8_t tall[256];       // for each column, the same where it has a tall character, or 0
	struct Ay8910 ay;
	uint32_t soundClock;     // where the next slot of sound ends
	struct Resample sound;
	struct Wd179x disk;
	uint32_t diskClock;
	uint32_t motorLeft;      // T-states until the drive's motor stops, since the machine let it; 0 when it hasn't or it has
	// The sub CPU: the command that's waiting for its bytes, those it sends, and the keyboard
	uint8_t command, wants, given[8];
	uint8_t reply[8], replies, sent;
	uint8_t vector, keyInterrupt;
	uint8_t key, modifiers;  // the last one held, as X1Key (0 for none)
	uint16_t keyFrames;      // how long it has been
	uint8_t before[X1_KEYS / 8];  // those held in the last frame
	uint32_t time, timeRest;    // its clock, in seconds since 1980 began, and the T-states since the last
	uint8_t deck, television;   // the last commands for the cassette deck (enum X1Deck) and the television, which can be asked for
	uint8_t deckStopped;     // it has stopped, which a bit says until it's read
	uint32_t tapeAt, tapeRest;  // the sample it's at, and the part of one left over (in samples a second by T-states)
	uint32_t tapeTo;         // where winding ends
	uint32_t tapeClock;
	uint8_t basic, basicFrames;  // how far a BASIC program's tape is in being started (enum Basic), and for how long
	uint8_t text[0x800], attributes[0x800];
	uint8_t patterns[3][0x800];
	uint8_t graphics[3][0x4000];
	uint8_t ram[0x10000];
	// The turbo's alone, after all that a save state of a plain X1 has
	struct X1Turbo {
		uint8_t screen;          // its screen register: X1Screen's bits
		uint8_t black;           // which text and graphics are black over the rest
		uint8_t romRead;         // the kanji ROM's port: the last bit written that latches its address
		uint8_t spare;
		uint16_t kanjiNext, kanjiAt;
		struct X1Serial serial;
		uint32_t opmClock;       // how far the OPM has run
		int16_t heard[2];        // its last sample
		struct Z80Ctc ctc, boardCtc;   // the computer's timers, and the sound board's
		struct Z80Dma dma;
		struct Opm opm;
		uint8_t kanji[0x800];    // each character's third byte
		uint8_t graphics[3][0x4000];
	} turbo;
	// The turbo Z's alone, after a turbo's
	struct X1TurboZ {
		uint8_t mode, order, access;   // its ports 1FB0, 1FC0 and 1FC5
		uint8_t latch;                 // the blue of the colour that's to be read
		uint8_t text[8];               // the text's colours, two bits each of green, red and blue
		uint8_t bank;                  // port 0B00: which half of its bank memory is where the RAM's lower half was, if any
		uint8_t others[8];             // the rest of its ports, for the video it takes in, which read back
		uint16_t colours[0x1000];      // the graphics', four bits each of green, red and blue
		uint8_t banks[2][0x8000];
	} z;
};
size_t x1StateSize(unsigned model);

struct X1 {
	struct X1State m;
	// What isn't the machine's own state
	uint8_t rom[0x8000], font[0x800];
	uint8_t tallFont[0x1000], kanji[0x20000];   // the turbo's characters of 16 lines, and its kanji (0 where the user has none)
	struct Wd179xDrives drives;
	const struct ArqTape* tape;  // in the deck (of samples), or NULL
	struct ArqTapeRecord* record;   // or one that can be recorded on, and is played from there too
	uint8_t keys[X1_KEYS];   // 1 held
	uint8_t modifiers;       // X1_CONTROL and the others, held or locked
	uint8_t sticks[2];
	int mouseX, mouseY;      // how far the turbo's mouse moves in this frame, right and down
	uint8_t mouseButtons;    // 1 the left one, 2 the right
	uint8_t muted;           // bits 0 to 2, the AY's channels; bit 3 the OPM
	bool skipVideo;          // no picture wanted from this frame
	uint16_t palette[8];     // blue 1, red 2, green 4
	uint16_t picture[X1_WIDTH * X1_HEIGHT_MOST];
	int height;              // the lines of it there are: 200, or 400 for a 24 kHz monitor
	int16_t samples[X1_SOUND_MOST * 2];
	int soundFrames;
};

extern struct X1 x1;

// The ROMs a model needs, by their CRC-32: any of those for its own (0 for the end), and its characters'
enum { X1_ROM_SIZE = 0x1000, X1_FONT_SIZE = 0x800, X1_FONT = 0xE3995A57 };
extern const uint32_t x1Roms[];
void x1Power(unsigned model);
void x1Reset(void);
// The clock set, in seconds since 1980 began, after x1Power, which has it at the start of 1987. It goes by the machine's time then.
void x1SetTime(uint32_t seconds);
void x1RunFrame(void);
// A disk in a drive, or NULL. It stays the caller's: it must be taken out before it's closed.
void x1InsertDisk(unsigned drive, struct ArqDisk* disk);
// A tape in the deck, at its start, or NULL. It stays the caller's too.
void x1InsertTape(const struct ArqTape* tape);
// Instead, one of samples that can be recorded on
void x1InsertBlank(struct ArqTapeRecord* record);
// Whether it's being played, or is about to be
bool x1TapeRuns(void);
// Whether its program is in BASIC, which the machine's ROM can't start; and starts it from a disk of Sharp's in the first drive, by
// typing LOAD and RUN, after x1Power
enum { X1_BASIC_SIZE = 327680, X1_BASIC = 0x36719812, X1_DB_BASIC = 0x437E3774 };
enum X1Basic { X1_NO_BASIC, X1_HU_BASIC, X1_DB_BASIC_10, X1_DB_BASIC_12 };  // Sharp's, or one of the two on dB-BASIC's disk
enum X1Basic x1TapeBasic(const struct ArqTape* tape);
void x1StartBasic(enum X1Basic which);
// A key held in this frame: an enum X1Key, or X1_HOLDS or X1_JOY with a bit. The caller clears keys, modifiers and sticks first.
void x1Key(unsigned key);
// Whether the program uses the mouse
bool x1MouseUsed(void);
// For cheats
uint8_t* x1RamAt(int bank, uint16_t address);
// After x1.m is put back from a save state: false for another model's, or none
bool x1Loaded(unsigned model);
