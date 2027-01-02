/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "z80.h"
#include "ay8910.h"
#include "tape.h"
#include "upd765.h"
#include "wd179x.h"

// The Sinclair ZX Spectrum. Written from its service manuals and the hardware measurements on
// worldofspectrum.org/faq/reference (48kreference.htm, 128kreference.htm).
//
// One clock counts the CPU's T-states from the last interrupt. The CPU's bus macros add the ULA's delays to
// it; the picture, the sound and the tape catch up with it when something they show or play changes, or is read.

enum { SPEC_WIDTH = 352, SPEC_HEIGHT = 288, SPEC_BORDER = 48, SPEC_SCREEN_WIDTH = 256, SPEC_SCREEN_HEIGHT = 192 };
enum { SPEC_RATE = 48000, SPEC_SOUND_MOST = 1100 };

// The Timex machines are Spectrums with a video chip (the SCLD) of more modes; the 2068s also have an AY, joystick
// ports and a dock for cartridges. The TS2068 is the American one, at 60 Hz. The Pentagon is a Russian 128K whose video
// chip never holds up the CPU, with a Beta Disk drive and its TR-DOS ROM built in.
enum SpecModel { SPEC_16K, SPEC_48K, SPEC_128K, SPEC_PLUS2, SPEC_PLUS2A, SPEC_PLUS3, SPEC_TC2048, SPEC_TC2068, SPEC_TS2068, SPEC_PENTAGON, SPEC_MODELS };

// A key: its half row (the address line that reads it, 0 for A8) times 5, and its bit there.
enum SpecKey {
	SPEC_CAPS, SPEC_Z, SPEC_X, SPEC_C, SPEC_V,
	SPEC_A, SPEC_S, SPEC_D, SPEC_F, SPEC_G,
	SPEC_Q, SPEC_W, SPEC_E, SPEC_R, SPEC_T,
	SPEC_1, SPEC_2, SPEC_3, SPEC_4, SPEC_5,
	SPEC_0, SPEC_9, SPEC_8, SPEC_7, SPEC_6,
	SPEC_P, SPEC_O, SPEC_I, SPEC_U, SPEC_Y,
	SPEC_ENTER, SPEC_L, SPEC_K, SPEC_J, SPEC_H,
	SPEC_SPACE, SPEC_SYMBOL, SPEC_M, SPEC_N, SPEC_B,
	SPEC_KEYS,
};
enum { SPEC_KEMPSTON_RIGHT = 1, SPEC_KEMPSTON_LEFT = 2, SPEC_KEMPSTON_DOWN = 4, SPEC_KEMPSTON_UP = 8, SPEC_KEMPSTON_FIRE = 16 };

// Slots of 16 T-states' sound the resampling filter spans, and the samples it keeps behind it
enum { SPEC_FIR_TAPS = 72 };

// Everything a save state holds, saved as it stands: nothing in it points outside.
struct SpecState {
	struct Z80 cpu;
	uint32_t model;
	uint32_t clock;          // T-states since the interrupt
	uint32_t frames;         // since power on (the flash)
	uint8_t border, ear;     // the last byte's written to port FE: its border colour, and its bits 3 and 4
	uint8_t paging, paging3; // ports 7FFD and 1FFD
	uint8_t scld, chunks;    // a Timex's ports FF (its video mode) and F4 (the 8K chunks that aren't its own memory)
	uint8_t typing;          // the keys specLoadTape types: how far it is (0 for none), and for how long
	uint8_t typingAtMenu;    // they are for the 128's menu, which is gone once a tape loads
	uint8_t keysOff;         // frames for which the player's keys do nothing: SPACE is BREAK, and stops a load
	uint16_t typingFrames;
	// The picture: how far the beam has been drawn, and the screen byte it has fetched
	uint32_t videoStep, borderCell;
	uint8_t bitmap;
	// The sound: how far it has been made, the slot being filled and its end, the samples' phase, the filter's
	// last slots and the DC blocker
	uint32_t soundClock, slotEnd;
	int32_t slotSum;
	uint32_t phase;
	int16_t slots[2][SPEC_FIR_TAPS * 2];
	uint32_t slotAt;
	int32_t dcIn[2], dcOut[2];
	struct Ay8910 ay;
	// The tape: where it is, when its level next changes, and what tells a loader is reading it
	struct ArqTapeAt tape;
	uint32_t tapeEdge;
	uint8_t tapeLevel, tapePlaying, tapeByHand, pollRow;
	uint8_t tapeUnread;      // started by itself, and no loader has read it yet
	uint8_t tapeIdle;        // frames since a loader last read it
	uint16_t tapeEnded;      // the frame (its low bits) a loader first wanted more than the tape has; 0 when it hasn't
	uint32_t tapeStarted;    // the block it started from
	uint32_t pollClock, polls, polledHash, listens;
	// The +3's disk controller, run up to diskClock and a part of a T-state
	struct Upd765 disk;
	uint32_t diskClock, diskRest;
	// The Pentagon's disk controller, run by the same clocks, and whether TR-DOS's ROM and its ports are paged in
	struct Wd179x beta;
	uint8_t trdos;
	uint8_t ram[8][0x4000];
};

struct Spec {
	struct SpecState m;
	// What isn't the machine's own state
	uint8_t rom[4][0x4000];
	struct ArqTape* tapeFile;
	bool otherTapes;         // the game has more than this one
	struct Upd765Drives drives;
	struct Wd179xDrives betaDrives;
	char program[13];        // what specLoadTape loads from the disk by name; empty when the disk starts by itself
	uint8_t keys[8];         // the keys held, a byte a half row (bits 0 to 4), 1 held
	uint8_t kempston;        // the joystick's bits
	uint8_t sticks[2];       // a 2068's own two joysticks, by the same bits
	uint8_t dock[8][0x2000]; // the cartridge in its dock, and which 8K chunks it has (a bit each)
	uint8_t dockHas;
	bool hasKempston;
	bool issue2, instantLoad, tapeSound;
	uint8_t stereo;          // 0 mono, 1 ABC, 2 ACB
	uint8_t muted;           // bits 0 to 2 the AY's channels, 3 the beeper
	bool skipVideo;          // no picture wanted from this frame
	uint16_t palette[16];
	uint16_t picture[SPEC_WIDTH * SPEC_HEIGHT];
	// A Timex's screen of 512 dots: the last frame's picture is this one, twice as wide, when it had any
	bool isWide;
	uint16_t wide[SPEC_WIDTH * 2 * SPEC_HEIGHT];
	int16_t sound[SPEC_SOUND_MOST * 2];
	int soundFrames;
};

extern struct Spec spec;

// The ROMs a model needs, 1 to 4, in spec.rom in this order; their CRC-32s
unsigned specRoms(unsigned model, uint32_t crcs[4]);

// The CPU's clock in Hz, and the T-states in a frame
uint32_t specHz(unsigned model);
uint32_t specFrameClocks(unsigned model);
bool specHas128(unsigned model);
bool specHasBeta(unsigned model);    // the Pentagon's disk drive
bool specHasPlus3(unsigned model);   // the +2A's and +3's memory and ports
bool specHasAy(unsigned model);
bool specHasDock(unsigned model);
// A cartridge for a 2068's dock: a .dck, or its bytes alone. False if it isn't one; NULL takes it out.
bool specInsertDock(const uint8_t* data, size_t size);
// The machine at power on, as a model whose ROMs are in spec.rom (a 48K has one)
void specPower(unsigned model);
void specReset(void);
void specRunFrame(void);
void specKey(unsigned key);

// The tape in the recorder (NULL to take it out). It stays the caller's: it must be taken out before it's closed
void specInsertTape(struct ArqTape* tape);
// A byte of RAM, for cheats: in a bank, or what's at the address now (-1). NULL for ROM or nothing.
uint8_t* specRamAt(int bank, uint16_t address);
// A disk in the +3's or Pentagon's drive 0 or 1, with the side that's up, or NULL for none. It stays the caller's: it must be taken out before it's closed.
void specInsertDisk(unsigned drive, struct ArqDisk* disk, unsigned side);
// Types what loads a tape, once the machine has started: LOAD "", or the 128's Tape Loader
// (the +3's Loader, which tries its disk first). in48: a 128 starts in its
// 48 BASIC with its memory still there to page, as USR 0 leaves it. The 128's own BASIC keeps its workspace at
// 5B00, which a 48K's games write over. A disk that doesn't start by itself has its program's name typed in
// +3 BASIC.
void specLoadTape(bool in48);
// TR-DOS's ROM in or out, for a snapshot
void specPageTrdos(bool in);
// The key a character is typed with, and the shift held with it (FF for none). False for one that has none.
bool specCharKey(char c, uint8_t key[2]);
void specPlayTape(bool play);
void specRewindTape(void);

// A .z80, .sna or .szx snapshot. specSnapshotModel says which machine it needs (-1 if it isn't one); specSnapshot
// loads it into that machine, powered on.
int specSnapshotModel(const uint8_t* data, size_t size);
bool specSnapshot(const uint8_t* data, size_t size);

// The program to load by name from a +3 disk that doesn't start by itself; false for one that does, or has none
bool specDiskProgram(struct ArqDisk* disk, unsigned side, char name[13]);
// The same for a TR-DOS disk: the one called boot, else the first
bool specTrdosProgram(struct ArqDisk* disk, char name[13]);

// The Timex machine a game's path names, in its folders or the file's own: Timex, TC2048, TC2068 or TS2068. Else -1
int specTimexNamed(const char* path);
// The model a tape is best played on, by its name (NULL if it has none) and what is on it
unsigned specTapeModel(const struct ArqTape* tape, const char* name);
// Whether a tape should load from a 128's 48 BASIC (specLoadTape): a game for a 48K that plays its music on a 128.
bool specTapeIn48(const struct ArqTape* tape, const char* name);

// After spec.m is put back from a save state: checked, and what follows from it worked out again. False, with
// nothing usable in spec.m, when it's another machine's.
bool specLoaded(unsigned model);

// For specSnapshot: port 7FFD written, whether or not paging is locked
void specPage(uint8_t value);
void specPage3(uint8_t value);       // and port 1FFD
void specAyWrite(unsigned reg, uint8_t value);
