/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "z80.h"
#include "ay8910.h"
#include "mc6845.h"
#include "tape.h"
#include "upd765.h"
#include "resample.h"
#include "plus.h"

// The Amstrad CPC 464, 664 and 6128, and the Plus ones with the GX4000 console, whose extra parts are plus.h's.
//
// One clock counts the CPU's T-states, 4 to a microsecond, from the frame's start. The gate array lets the CPU at
// the memory once a microsecond, so each access waits for its turn. The 6845 steps once a microsecond, and the
// picture is drawn as it does. A frame runs from one of the monitor's vertical flybacks to the next.

// A pixel is one of mode 2's; lines aren't doubled.
enum { CPC_WIDTH = 768, CPC_HEIGHT = 272 };
enum { CPC_HZ = 4000000, CPC_SOUND_MOST = 1200 };

// (The last is a 464 with the disk drive that was sold for it. Save states have these numbers.)
enum CpcModel { CPC_464, CPC_664, CPC_6128, CPC_464PLUS, CPC_6128PLUS, CPC_GX4000, CPC_464DRIVE, CPC_MODELS };

// A key: its line of the keyboard times 8, and its bit there. Line 9 also has the first joystick. Its fire 1 here is the
// button of a joystick with one, which Amstrad's own manual calls fire 2.
enum CpcKey {
	CPC_UP, CPC_RIGHT, CPC_DOWN, CPC_F9, CPC_F6, CPC_F3, CPC_SMALL_ENTER, CPC_FDOT,
	CPC_LEFT, CPC_COPY, CPC_F7, CPC_F8, CPC_F5, CPC_F1, CPC_F2, CPC_F0,
	CPC_CLR, CPC_OPEN, CPC_RETURN, CPC_CLOSE, CPC_F4, CPC_SHIFT, CPC_BACKSLASH, CPC_CONTROL,
	CPC_CARET, CPC_MINUS, CPC_AT, CPC_P, CPC_SEMICOLON, CPC_COLON, CPC_SLASH, CPC_DOT,
	CPC_0, CPC_9, CPC_O, CPC_I, CPC_L, CPC_K, CPC_M, CPC_COMMA,
	CPC_8, CPC_7, CPC_U, CPC_Y, CPC_H, CPC_J, CPC_N, CPC_SPACE,
	CPC_6, CPC_5, CPC_R, CPC_T, CPC_G, CPC_F, CPC_B, CPC_V,
	CPC_4, CPC_3, CPC_E, CPC_W, CPC_S, CPC_D, CPC_C, CPC_X,
	CPC_1, CPC_2, CPC_ESC, CPC_Q, CPC_TAB, CPC_A, CPC_CAPS, CPC_Z,
	CPC_JOY_UP, CPC_JOY_DOWN, CPC_JOY_LEFT, CPC_JOY_RIGHT, CPC_JOY_FIRE1, CPC_JOY_FIRE2, CPC_JOY_FIRE3, CPC_DEL,
	CPC_KEYS,
};

// Everything a save state holds, saved as it stands: nothing in it points outside.
struct CpcState {
	struct Z80 cpu;
	uint32_t model;
	uint32_t clock;          // T-states since the frame began
	uint32_t frames;
	// The gate array
	uint8_t pen, inks[17];   // the last is the border's
	uint8_t control;         // its mode and ROM bits, as written
	uint8_t mode;            // the mode shown, taken from there at each horizontal sync
	uint8_t banks, upper;    // the 6128's memory, and the upper ROM's number
	uint8_t lines;           // horizontal syncs, to 52: the interrupts
	uint8_t afterSync;       // and those left since the vertical sync began
	uint8_t interrupt;       // the ones asked for: IRQ_RASTER, and the Plus's others
	// The 6845, and where the monitor's beam is
	struct Mc6845 crtc;
	uint32_t videoClock;     // microseconds of the frame it has run
	uint32_t beamX, beamY;   // characters since the horizontal sync began, lines since the vertical
	// The 8255: its ports' latches and its control byte
	uint8_t portA, portC, ports;
	struct Ay8910 ay;
	uint32_t soundClock;     // where the next slot of sound ends, in T-states
	struct Resample sound;
	struct Upd765 disk;
	uint32_t diskClock;
	// The tape: where it is, when its level next changes, by the clock with the motor on and from now with it off, and
	// the sevenths of a T-state left over from its own time
	struct ArqTapeAt tape;
	uint32_t tapeEdge, tapeRest;
	uint8_t tapeLevel, tapeEnded;
	uint8_t typing;          // the keys cpcStartMedia types: how far it is (0 for none), and for how long
	uint16_t typingFrames;
	struct PlusState plus;
	uint8_t ram[8][0x4000];
};

struct Cpc {
	struct CpcState m;
	// What isn't the machine's own state
	uint8_t rom[3][0x4000];  // the firmware, BASIC, and AMSDOS where there's a disk drive
	uint8_t cartridge[32][0x4000];   // the Plus ones' ROMs are all on it
	struct Upd765Drives drives;
	struct ArqTape* tapeFile;
	char command[32];        // what cpcStartMedia types
	uint8_t keys[10];        // the keys held, a byte a line, 1 held
	uint8_t stereo;          // 0 mono, 1 the socket's: A left, B in the middle, C right
	uint8_t muted;           // bits 0 to 2, the AY's channels
	bool skipVideo;          // no picture wanted from this frame
	uint8_t analogue[4];     // the Plus's analogue joysticks, X and Y of each, 0 to 63: 32 in the middle, 63 with none there
	uint16_t palette[32];    // by the gate array's own colour numbers
	uint16_t shown[32];      // by pen: the 16 inks, the border, and the Plus's sprites' 15
	uint16_t picture[CPC_WIDTH * CPC_HEIGHT];
	int16_t samples[CPC_SOUND_MOST * 2];
	int soundFrames;
};

extern struct Cpc cpc;

// The ROMs a model needs, 2 or 3 (none for a Plus), in cpc.rom in this order; their CRC-32s
unsigned cpcRoms(unsigned model, uint32_t crcs[3]);
bool cpcHasDisk(unsigned model);
bool cpcIsPlus(unsigned model);
// A Plus one's cartridge, copied: a .cpr or its bare ROM. False when it's neither.
bool cpcInsertCartridge(const uint8_t* data, size_t size);
// A colour's red, green and blue, each 0 to 2
void cpcColour(unsigned colour, uint8_t levels[3]);

void cpcPower(unsigned model, unsigned crtcType);
void cpcReset(void);
void cpcRunFrame(void);
void cpcKey(unsigned key);
// A disk in a drive, or NULL. It stays the caller's: it must be taken out before it's closed.
void cpcInsertDisk(unsigned drive, struct ArqDisk* disk, unsigned side);
// What starts a disk, typed at BASIC: RUN and its program's name, or |CPM. Empty when there's nothing on it to start.
void cpcDiskCommand(struct ArqDisk* disk, unsigned side, char command[24]);
// Types what starts the disk in the first drive, or the tape without one, once BASIC is up
void cpcStartMedia(void);
// Whether a program has sent what unlocks a Plus's own parts to a machine without them, since this was last asked
bool cpcAskedForPlus(void);
// A tape in the recorder (NULL to take it out), the caller's still. The machine works its motor.
void cpcInsertTape(struct ArqTape* tape);
// A byte of RAM, for cheats: in a bank, or what's at the address now (-1). NULL for ROM or nothing.
uint8_t* cpcRamAt(int bank, uint16_t address);
void cpcRewindTape(void);
bool cpcTapeRuns(void);
// After cpc.m is put back from a save state. False when it's another machine's.
bool cpcLoaded(unsigned model);

// For plus.c: the RAM where the CPU has it, a DMA list's write to the sound chip, and a character's 16 pens
uint8_t cpcRam(uint16_t address);
void cpcDmaSound(unsigned number, uint8_t value);
void cpcPens(unsigned address, unsigned line, uint8_t pens[16]);
