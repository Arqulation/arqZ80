/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "zx81.h"

#include <string.h>

struct Zx81 zx81;
#define M zx81.m

uint32_t zx81Rom(unsigned model, size_t* size) {
	*size = model == ZX_80 ? 0x1000 : 0x2000;
	return model == ZX_80 ? 0x4C7FC597 : 0x4B1DD6EB;
}

// --- Memory: A15 only tells the display's fetches apart ---

static uint32_t romMask, ramMask;

static inline uint8_t peek(uint32_t address) {
	return address & 0x4000 ? M.ram[address & ramMask] : M.between && address >> 13 == 1 ? M.low[address & 0x1FFF] : zx81.rom[address & romMask];
}

static inline bool inPatterns(uint16_t address) {
	return (address & 0xFC00) == 0x8400 && M.model == ZX_81;
}

// --- The lines and the beam ---

// The counter's horizontal sync, from its start; the beam's place at the picture's top left corner
enum { SYNC_AT = 16, SYNC_END = 32 };
enum { LEFT = 40, TOP = 32 };
// The monitor takes no notice of a sync too soon after the last, and comes back by itself when one is late
// (a few games' own displays have some 350 lines). With no syncs at all, in FAST, it runs free
enum { LINE_LEAST = 150, FRAME_LEAST = 200, FRAME_MOST = 380, BLANK_LEAST = 2 * ZX81_LINE };

static bool frameOver;

static void lineClear(void) {
	uint32_t const y = (uint32_t) M.beamY - TOP;
	if (y < ZX81_HEIGHT && !zx81.skipVideo) {
		uint16_t* const line = &zx81.picture[y * ZX81_WIDTH];
		for (unsigned x = 0; x < ZX81_WIDTH; x++) {
			line[x] = zx81.paper;
		}
	}
}

static void frameStart(void) {
	frameOver = true;
	M.beamY = 0;
}

static void linesTo(int32_t clock) {
	while (M.event <= clock) {
		if (M.synced) {
			M.lineAt += ZX81_LINE;
			M.synced = 0;
			M.event = M.lineAt + SYNC_AT;
			continue;
		}
		M.synced = 1;
		if (!M.blank) {
			M.row = (M.row + 1) & 7;
		}
		if (M.event - M.syncAt >= LINE_LEAST) {
			M.syncAt = M.event;
			if (++M.beamY >= (M.free ? ZX81_LINES : FRAME_MOST)) {
				frameStart();
				M.free = 1;
			}
			lineClear();
		}
		M.nmi |= M.nmiOn;
		M.event = M.lineAt + ZX81_LINE;
	}
}

// The NMI also holds a CPU that isn't halted, until the sync ends. T-states of an access, already counted; it's looked at in
// the second
static inline void hold(int32_t clocks) {
	int32_t const at = M.clock - clocks + 2;
	linesTo(at);
	if (M.nmiOn && at >= M.lineAt + SYNC_AT && at < M.lineAt + SYNC_END) {
		M.clock = M.lineAt + SYNC_END + clocks - 2;
	}
}

static void showCharacter(uint8_t code, uint8_t refresh) {
	unsigned const i = M.cpu.ir.byte.hi;
	// (Before the frames that aren't drawn turn back, as this is the machine's)
	M.between |= i >> 5 == 1 && M.model == ZX_81;
	uint32_t const y = (uint32_t) M.beamY - TOP;
	int32_t const x = (M.clock - M.syncAt - LEFT) * 2;
	if (y >= ZX81_HEIGHT || x <= -8 || x >= ZX81_WIDTH || zx81.skipVideo || M.blank) {
		return;
	}
	// The ROM's patterns are found by the character. In the RAM the refresh address is left as the CPU gives it
	uint8_t bits = i & 0x40 ? peek((unsigned) i << 8 | refresh) : peek((i & 0xFEu) << 8 | (code & 63u) << 3 | M.row);
	if (M.patterned && (i & 0xFE) == 0x1E) {
		// The board takes the place of the ROM's own patterns, and of nothing else in it: high resolution uses the rest.
		// (The inverse characters have patterns of their own, and are still inverted)
		bits = M.patterns[((code & 63u) | (code & 0x80u) >> 1) << 3 | M.row];
	}
	bits ^= code & 0x80 ? 0xFF : 0;
	uint16_t* const line = &zx81.picture[y * ZX81_WIDTH];
	for (int n = 0; n < 8; n++) {
		if ((uint32_t) (x + n) < ZX81_WIDTH) {
			line[x + n] = bits & 0x80 >> n ? zx81.ink : zx81.paper;
		}
	}
}

// --- The sound: a ZON X-81, the one most programs know ---

#define AY8910_NAME(x) zx81Ay##x
#define AY8910_PORT_IN(s, n) 0xFF
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "ay8910.inc"
#pragma GCC diagnostic pop

// Its clock is half the CPU's, and it steps every 8 of its own
enum { SLOT = 16 };
static struct ResampleFilter filter;

// GI's data sheet: each step 3 dB
static int16_t const levels[16] = { 0, 78, 110, 156, 220, 311, 439, 620, 877, 1240, 1754, 2480, 3507, 4960, 7014, 9920 };

static void soundTo(int32_t clock) {
	while (M.soundClock <= clock) {
		uint8_t level[3];
		zx81AyStep(&M.ay, level);
		int sum = 0;
		for (unsigned i = 0; i < 3; i++) {
			sum += zx81.muted >> i & 1 ? 0 : levels[level[i]];
		}
		int16_t sample[2];
		if (resampleSlot(&M.sound, &filter, sum >> 1, sum >> 1, sample) && zx81.soundFrames < ZX81_SOUND_MOST) {
			memcpy(&zx81.samples[zx81.soundFrames++ * 2], sample, sizeof(sample));
		}
		M.soundClock += SLOT;
	}
}

// --- Ports ---

static uint8_t portIn(uint16_t port) {
	hold(4);
	if (port & 1) {
		return 0xFF;
	}
	uint8_t held = 0;
	for (unsigned i = 0; i < 8; i++) {
		held |= port >> (8 + i) & 1 ? 0 : zx81.keys[i];
	}
	// Reading the keyboard starts the vertical sync, unless the NMIs are on
	if (!M.nmiOn && !M.blank) {
		M.blank = 1;
		M.blankAt = M.clock;
		M.row = 0;
	}
	// Bit 6 says 50 Hz; bit 7 is the tape, silent
	return (uint8_t) (0x7F & ~(held & 31));
}

static void portOut(uint16_t port, uint8_t value) {
	hold(4);
	// Any write ends the vertical sync
	if (M.blank) {
		M.blank = 0;
		if (M.clock - M.blankAt >= BLANK_LEAST && (M.beamY >= FRAME_LEAST || M.free)) {
			frameStart();
			M.free = 0;
		}
	}
	if (M.model == ZX_81) {
		if (!(port & 2)) {
			M.nmiOn = 0;
		} else if (!(port & 1)) {
			M.nmiOn = 1;
		}
	}
	// It looks at A0-A3, all high, and at A7: high for a register's number (CF or DF in programs), low for its value (0F or 1F)
	if ((port & 0x8F) == 0x8F) {
		M.ay.address = value & 15;
	} else if ((port & 0x8F) == 0x0F) {
		soundTo(M.clock);
		zx81AyStore(&M.ay, M.ay.address, value);
	}
}

// --- The CPU ---

static inline uint8_t fetch(uint16_t address) {
	hold(4);
	uint8_t const r = M.cpu.ir.byte.lo;
	// The refresh has the count from before this fetch
	M.refresh = (uint8_t) ((r & 0x80) | ((r - 1) & 0x7F));
	uint8_t const code = peek(address);
	if (address & 0x8000 && !(code & 0x40)) {
		showCharacter(code, M.refresh);
		return 0;
	}
	return code;
}

static inline uint8_t memoryRead(uint16_t address) {
	hold(3);
	return M.patterned && inPatterns(address) ? M.patterns[address & 0x3FF] : peek(address);
}

uint8_t* zx81RamAt(int bank, uint16_t address) {
	(void) bank;
	return address & 0x4000 ? &M.ram[address & ramMask] : NULL;
}

// The board's two addresses are also the RAM's last, where BASIC has its stack's end: a push there, or the ROM's own write, isn't meant
// for it. A program's register number is, and what it writes after
static void soundBoard(uint16_t address, uint8_t value) {
	if (M.model != ZX_81 || M.cpu.pc < 0x4000 || address <= M.cpu.sp + 1) {
		return;
	}
	if (address & 1) {
		M.selected = value < 16;
		M.ay.address = M.selected ? value : M.ay.address;
	} else if (M.selected) {
		soundTo(M.clock);
		zx81AyStore(&M.ay, M.ay.address, value);
	}
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	hold(3);
	if (address & 0x4000) {
		M.ram[address & ramMask] = value;
	}
	if (inPatterns(address)) {
		M.patterns[address & 0x3FF] = value;
		M.patterned = 1;
	} else if (address >> 13 == 1 && M.model == ZX_81) {
		M.low[address & 0x1FFF] = value;
	} else if (address >= 0x7FFE && address < 0x8000) {
		soundBoard(address, value);
	}
}

// The acknowledge starts the line counter again
static void acknowledge(int32_t clocks) {
	linesTo(M.clock);
	M.lineAt = M.clock + 3;
	M.synced = 0;
	M.event = M.lineAt + SYNC_AT;
	M.clock += clocks;
}

#define z80 M.cpu
#define Z80_STEP(n) (M.clock += (int32_t) (n))
#define Z80_ACKNOWLEDGE(n) acknowledge((n))
#define Z80_READ(address) memoryRead((address))
#define Z80_FETCH(address) fetch((address))
#define Z80_WRITE(address, data) memoryWrite((address), (data))
#define Z80_IN(address) portIn((address))
#define Z80_OUT(address, data) portOut((address), (data))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "z80.inc"
#pragma GCC diagnostic pop
#undef z80

// --- The tape: the ROM's loader is given its bytes where it would hear them ---

static uint16_t popped(void) {
	uint16_t const at = M.cpu.sp;
	M.cpu.sp += 2;
	return (uint16_t) (peek(at) | peek((uint16_t) (at + 1)) << 8);
}

static bool nextByte(uint8_t* value) {
	const struct Zx81Program* const p = &zx81.programs[M.program];
	if (M.program >= zx81.programCount || M.at >= p->size) {
		return false;
	}
	*value = zx81.tape[p->at + M.at++];
	return true;
}

static void tapeHelp(void) {
	uint16_t const pc = M.cpu.pc;
	uint8_t value;
	// The wait for the silence before a program
	if (pc == (M.model == ZX_81 ? 0x0347 : 0x0207)) {
		if (M.at) {
			M.program++;
			M.at = 0;
		}
		if (M.program < zx81.programCount) {
			M.cpu.pc = M.model == ZX_81 ? 0x0364 : 0x021A;
		}
	} else if (M.model == ZX_81 && pc == 0x034C && nextByte(&value)) {
		M.cpu.bc.byte.lo = value;
		M.cpu.pc = popped();
	} else if (M.model == ZX_80 && pc == 0x0220 && nextByte(&value)) {
		uint16_t const to = M.cpu.hl.word;
		if (to & 0x4000) {
			M.ram[to & ramMask] = value;
		}
		M.cpu.pc = 0x0248;
	}
}

// --- The machine ---

void zx81Key(unsigned key) {
	zx81.keys[key / 8] |= (uint8_t) (1u << key % 8);
}

enum { KEY_FRAMES = 8, KEY_GAP = 24, START_FRAMES = 130, IDLE_FRAMES = 30 };

// The keys that load: on the ZX81 J is LOAD and SHIFT with P a quote; on the ZX80 W is LOAD, and R then is RUN
static const uint8_t typed81[] = { ZX81_J, ZX81_P | 0x80, ZX81_P | 0x80, ZX81_NEWLINE, 0xFF, ZX81_R, ZX81_NEWLINE };
static const uint8_t typed80[] = { 0xFF, 0xFF, ZX81_W, ZX81_NEWLINE, 0xFF, ZX81_R, ZX81_NEWLINE };
enum { RUN_WAIT = 250 };   // frames after the load in which it may be needed
enum { TYPED = 7, AFTER_LOAD = 5 };

// Whether what was loaded waits for RUN. A ZX80's always does; a ZX81's when it was saved by hand, and then BASIC says 0/0
static bool waits(void) {
	if (M.model == ZX_80) {
		return true;
	}
	uint32_t const screen = M.ram[0x0C] | (uint32_t) M.ram[0x0D] << 8;
	for (uint32_t i = 0; i < 33 * 24 + 1; i++) {
		static const uint8_t report[4] = { 0x76, 0x1C, 0x18, 0x1C };
		unsigned n = 0;
		while (n < 4 && M.ram[(screen + i + n) & ramMask] == report[n]) {
			n++;
		}
		if (n == 4) {
			return true;
		}
	}
	return false;
}

void zx81StartTape(void) {
	M.typing = zx81.programCount ? 1 : 0;
	M.typingFrames = START_FRAMES;
}

bool zx81Starts(void) {
	return M.typing && M.typing < AFTER_LOAD;
}

void zx81RewindTape(void) {
	M.program = M.at = 0;
}

static void type(void) {
	if (!M.typing) {
		return;
	}
	bool typing = true;
	if (M.typing == AFTER_LOAD) {
		// A program that was saved as it ran starts by itself
		bool const loaded = M.program || M.at;
		bool const waiting = loaded && waits();
		typing = !loaded || waiting;
		M.typingFrames = waiting ? M.typingFrames : IDLE_FRAMES + 1;
		M.runWait = (uint16_t) (loaded ? M.runWait + 1 : 0);
		if (M.runWait > RUN_WAIT) {
			M.typing = 0;
			return;
		}
	}
	if (typing) {
		// The player's keys would end up in the command, and SPACE is BREAK
		memset(zx81.keys, 0, sizeof(zx81.keys));
	}
	// BASIC shows its prompt once it has checked the memory, and takes no keys for some 2 seconds more
	if (M.typing == 1 && (M.free || !M.frames)) {
		M.typingFrames = START_FRAMES;
	}
	if (--M.typingFrames) {
		uint8_t const key = (M.model == ZX_81 ? typed81 : typed80)[M.typing - 1];
		if (M.typingFrames <= KEY_FRAMES && key != 0xFF) {
			zx81Key(key & 0x7F);
			if (key & 0x80) {
				zx81Key(ZX81_SHIFT);
			}
		}
	} else {
		M.typingFrames = KEY_GAP;
		M.typing = M.typing == TYPED ? 0 : M.typing + 1;
	}
}

static void sizes(void) {
	romMask = M.model == ZX_80 ? 0xFFF : 0x1FFF;
	ramMask = M.ramSize - 1;
}

void zx81Reset(void) {
	z80Reset();
	M.nmiOn = M.nmi = M.blank = 0;
	M.typing = 0;
	M.program = M.at = 0;
	zx81AyPower(&M.ay);
}

void zx81Power(unsigned model, uint32_t ramSize) {
	memset(&M, 0, sizeof(M));
	M.model = model;
	M.ramSize = ramSize == 0x400 || ramSize == 0x800 ? ramSize : 0x4000;
	sizes();
	M.event = SYNC_AT;
	M.soundClock = SLOT;
	// (A real board has anything in it. The ROM's own leave the text readable for a program that only writes some)
	memcpy(M.patterns, &zx81.rom[0x1E00], 0x200);
	memcpy(&M.patterns[0x200], &zx81.rom[0x1E00], 0x200);
	memcpy(M.low, zx81.rom, sizeof(M.low));
	resampleFilter(&filter, ZX81_HZ / SLOT);
	z80Power(MOSFET_NMOS);
	zx81Reset();
}

void zx81RunFrame(void) {
	zx81.soundFrames = 0;
	frameOver = false;
	type();
	if (!zx81.skipVideo) {
		for (unsigned i = 0; i < ZX81_WIDTH * ZX81_HEIGHT; i++) {
			zx81.picture[i] = zx81.paper;
		}
	}
	while (!frameOver) {
		if (M.nmi) {
			M.nmi = 0;
			z80Nmi();
		} else if (!(M.refresh & 0x40)) {
			z80Irq(0xFF);
		}
		if (M.cpu.pc < 0x400 && zx81.programCount) {
			tapeHelp();
		}
		z80Instruction();
		if (M.cpu.halt) {
			uint8_t const r = M.cpu.ir.byte.lo;
			M.refresh = (uint8_t) ((r & 0x80) | ((r - 1) & 0x7F));
		}
		linesTo(M.clock);
	}
	soundTo(M.clock);
	int32_t const over = M.clock;
	M.clock = 0;
	M.lineAt -= over;
	M.event -= over;
	M.syncAt -= over;
	M.blankAt -= over;
	M.soundClock -= over;
	M.frames++;
}

bool zx81Loaded(unsigned model) {
	if (M.model != model || (M.ramSize != 0x400 && M.ramSize != 0x800 && M.ramSize != 0x4000)) {
		return false;
	}
	z80Loaded();
	zx81AyLoaded(&M.ay);
	resampleLoaded(&M.sound, &filter);
	sizes();
	M.ay.address &= 15;
	M.clock = 0;
	// The counter is somewhere in a line, and does its next thing within one
	if (M.lineAt < -2 * ZX81_LINE || M.lineAt > ZX81_LINE) {
		M.lineAt = 0;
	}
	M.synced &= 1;
	M.patterned &= 1;
	M.between &= 1;
	M.selected &= 1;
	M.event = M.lineAt + (M.synced ? ZX81_LINE : SYNC_AT);
	if (M.syncAt < -4 * ZX81_LINE || M.syncAt > M.event) {
		M.syncAt = M.lineAt;
	}
	M.blankAt = M.blankAt > 0 ? 0 : M.blankAt;
	M.soundClock = M.soundClock < 1 || M.soundClock > SLOT ? SLOT : M.soundClock;
	M.row &= 7;
	M.beamY %= FRAME_MOST;
	M.free &= 1;
	M.typing = M.typing > TYPED ? 0 : M.typing;
	M.typingFrames = M.typing && !M.typingFrames ? 1 : M.typingFrames;
	return true;
}
