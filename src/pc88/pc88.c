/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

#include "pc88.h"

#include "disksector.h"

#include <string.h>

#define M pc88.m

struct Pc88 pc88;

enum { DAY = 86400 };
enum { LEVEL_SERIAL, LEVEL_BLANK, LEVEL_CLOCK, LEVEL_SOUND = 4 };
enum { CONTROL_RAM = 2, CONTROL_N = 4, CONTROL_N80 = 1 };
enum { MISC_MAIN = 0x10, MISC_ANALOGUE = 0x20, MISC_ALU = 0x40, MISC_SILENT = 0x80 };
enum { STROBE_CLOCK_LATCH = 2, STROBE_CLOCK = 4, STROBE_QUICK = 0x10, STROBE_SOCKET = 0x40 };
enum { DOTS_15 = 14318181, DOTS_24 = 21052600 };
enum { FRAME_MOST = PC88_HZ / 25 };

static const uint8_t* reads[64];   // by the KB; NULL for what takes more than looking
static uint8_t* writes[64];
static uint8_t waits[64];           // and the T-states that each access takes longer there
static uint8_t codeWaits;           // and an instruction's first bytes, wherever they are
static bool frameOver;

static uint32_t dotRate(void) {
	return M.line24 ? DOTS_24 : DOTS_15;
}

bool pc88Is24(unsigned mode, bool line24) {
	return line24 && mode < PC88_N80;
}

double pc88FramesPerSecond(bool line24) {
	return line24 ? (double) DOTS_24 / (106 * 8 * 448) : (double) DOTS_15 / (112 * 8 * 256);
}

// --- Memory ---

static uint8_t* ramAt(uint16_t address) {
	return address >= 0xF000 && pc88FastText() && !(M.misc & MISC_MAIN) ? &M.fast[address & 0xFFF] : &M.ram[address];
}

// How long the CPU waits for its memory: a T-state for each instruction's first bytes in V1S and N, as in the first PC-8801, and
// none in the others. (With one for every access, some loaders of 1984 give the disk unit a command's bytes too late.) The
// graphics are shared with the picture, and in V1S wait for it to end unless the program asks for quick access. At 8 MHz they're
// T-states of that, and there's always one at least
static void setWaits(void) {
	bool const slow = M.mode >= PC88_V1S && M.mode < PC88_N80SR, quick = M.strobe & STROBE_QUICK;
	static const uint8_t shared[2][3][2] = { { { 2, 1 }, { 42, 1 }, { 4, 3 } }, { { 5, 3 }, { 72, 7 }, { 8, 4 } } };
	uint8_t const graphics = shared[M.eight][slow ? 1 + quick : 0][M.blank];
	codeWaits = slow && !M.eight;
	memset(waits, M.eight, sizeof(waits));
	for (unsigned i = M.mode >= PC88_N80 ? 32 : 48; i < 64; i++) {
		waits[i] = reads[i] ? waits[i] : graphics;
	}
	if ((M.eight || !slow) && !M.blank && !(M.misc & MISC_MAIN) && pc88TextShared()) {
		for (unsigned i = 60; i < 64; i++) {
			waits[i] = reads[i] ? 1 + M.eight : waits[i];
		}
	}
}

enum { CARD_READ = 1, CARD_WRITE = 0x10 };

static void mapCard(void) {
	if (M.cardBank < pc88.cardBanks) {   // (another bank isn't the card's, and leaves the computer's memory there)
		uint8_t* const card = &pc88.card[M.cardBank * PC88_CARD_BANK];
		for (unsigned i = 0; i < 32; i++) {
			reads[i] = M.cardMode & CARD_READ ? &card[i << 10] : reads[i];
			writes[i] = M.cardMode & CARD_WRITE ? &card[i << 10] : writes[i];
		}
	}
}

// The graphics go by the ALU
static bool byAlu(void) {
	return M.mode == PC88_N80SR ? M.sr & PC88_SR_ALU : M.mode < PC88_N80 && (M.misc & MISC_ALU);
}

// The PC-8001mkII's: its ROM's last 8 KB are there or a cartridge's are, and the graphics are at 8000. The mkIISR has another ROM
// too, with two banks for the last 8 KB, and gets its RAM by port E2 as well when no card is there
static void mapN80(void) {
	static const uint8_t none[0x400] = { [0 ... 0x3FF] = 0xFF };
	bool const sr = M.mode == PC88_N80SR && (M.sr & PC88_SR_ON);
	bool const ram = (M.control & CONTROL_RAM) || (M.mode == PC88_N80SR && !pc88.cardBanks && (M.cardMode & CARD_READ));
	M.plane = byAlu() ? 3 : M.plane;
	bool const planes = byAlu() ? M.alu[1] & 0x80 : M.plane < 3;
	for (unsigned i = 0; i < 64; i++) {
		uint8_t* const at = &M.ram[i << 10];
		bool const graphics = i >= 32 && i < 48 && planes;
		const uint8_t* const rom = sr ? &pc88.srRom[(i << 10) + (i >= 24 && !(M.extension & 1) ? 0x2000 : 0)] :
			i < 24 || (M.control & CONTROL_N80) ? &pc88.n80Rom[i << 10] : none;
		reads[i] = graphics ? NULL : i >= 32 || ram ? at : rom;
		writes[i] = graphics ? NULL : at;
	}
	mapCard();
	setWaits();
}

static void mapMemory(void) {
	if (M.mode >= PC88_N80) {
		mapN80();
		return;
	}
	bool const ram = M.control & CONTROL_RAM, n = M.control & CONTROL_N;
	for (unsigned i = 0; i < 32; i++) {
		unsigned const at = i << 10;
		reads[i] = ram ? &M.ram[at] : n ? &pc88.nRom[at] : i >= 24 && !(M.extension & 1) ? &pc88.extensions[M.misc & 3][at & 0x1FFF] : &pc88.rom[at];
		writes[i] = &M.ram[at];
	}
	if (pc88.cd.fitted && pc88.cd.s.rom && !ram) {
		for (unsigned i = 0; i < 32; i++) {
			reads[i] = &pc88.cd.bios[(n ? 0x8000 : 0) + (i << 10)];
		}
	}
	mapCard();
	if (M.misc & MISC_ALU) {
		M.plane = 3;   // (a plane chosen before is let go for good)
	}
	bool const graphics = M.misc & MISC_ALU ? M.alu[1] & 0x80 : M.plane < 3;
	for (unsigned i = 32; i < 64; i++) {
		uint8_t* const at = i >= 48 && graphics ? NULL : ramAt((uint16_t) (i << 10));
		reads[i] = writes[i] = at;
	}
	if (M.dictionary & 0x80) {   // (over the graphics too, as M88 has it: only what's written still goes there. MAME has it under them)
		for (unsigned i = 48; i < 64; i++) {
			reads[i] = &pc88.dictionary[((M.dictionary & 0x1Fu) << 14) + ((i - 48) << 10)];
		}
	}
	if (!ram && !n) {
		reads[32] = writes[32] = NULL;   // the window
	}
	if (pc88.cd.fitted && pc88.cd.s.switchesShown) {
		reads[56] = writes[56] = NULL;   // the memory switches
	}
	setWaits();
}

static uint8_t* switchAt(uint16_t address) {
	return pc88.cd.fitted && pc88.cd.s.switchesShown && address >= 0xE000 && address < 0xE000 + PC88_SWITCHES ? &pc88.cd.s.switches[address & 0x7F] : NULL;
}

// The RAM is there, in the KB that the memory switches are in the way of
static bool plainRam(void) {
	return M.misc & MISC_ALU ? !(M.alu[1] & 0x80) : M.plane == 3;
}

static uint8_t specialRead(uint16_t address) {
	if (M.mode < PC88_N80) {
		if (switchAt(address)) {
			return *switchAt(address);
		}
		if (address >= 0xC000 && (M.dictionary & 0x80)) {
			return pc88.dictionary[((M.dictionary & 0x1Fu) << 14) + (address & 0x3FFF)];
		}
		if (address >= 0xC000 && plainRam()) {
			return *ramAt(address);
		}
		if (address < 0xC000) {
			return M.ram[(uint16_t) ((address & 0x3FF) + (M.window << 8))];  // (never the text's own memory)
		}
	}
	address &= 0x3FFF;
	if (!byAlu()) {
		return M.graphics[M.plane][address];
	}
	uint8_t same = 0xFF;
	for (unsigned i = 0; i < 3; i++) {
		M.latch[i] = M.graphics[i][address];
		same &= (uint8_t) (M.alu[1] >> i & 1 ? M.latch[i] : ~M.latch[i]);
	}
	return same;
}

static void specialWrite(uint16_t address, uint8_t value) {
	if (M.mode < PC88_N80) {
		if (switchAt(address) || (address >= 0xC000 && plainRam())) {
			*(switchAt(address) ? switchAt(address) : ramAt(address)) = value;
			return;
		}
		if (address < 0xC000) {
			M.ram[(uint16_t) ((address & 0x3FF) + (M.window << 8))] = value;
			return;
		}
	}
	address &= 0x3FFF;
	if (!byAlu()) {
		M.graphics[M.plane][address] = value;
		return;
	}
	switch (M.alu[1] >> 4 & 3) {
	case 0:
		for (unsigned i = 0; i < 3; i++) {
			uint8_t* const at = &M.graphics[i][address];
			switch (M.alu[0] >> i & 0x11) {
			case 0x00: *at &= (uint8_t) ~value; break;
			case 0x01: *at |= value; break;
			case 0x10: *at ^= value; break;
			}
		}
		break;
	case 1:
		for (unsigned i = 0; i < 3; i++) {
			M.graphics[i][address] = M.latch[i];
		}
		break;
	case 2: M.graphics[0][address] = M.latch[1]; break;
	case 3: M.graphics[1][address] = M.latch[0]; break;
	}
}

static inline void spend(unsigned states) {
	states += M.half;
	M.half = states & M.eight;
	M.clock += states >> M.eight;
}

static inline uint8_t memoryRead(uint16_t address) {
	const uint8_t* const page = reads[address >> 10];
	spend(waits[address >> 10]);
	return page ? page[address & 0x3FF] : specialRead(address);
}

static inline uint8_t codeRead(uint16_t address) {
	spend(codeWaits);
	return memoryRead(address);
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	uint8_t* const page = writes[address >> 10];
	spend(waits[address >> 10]);
	if (page) {
		page[address & 0x3FF] = value;
	} else {
		specialWrite(address, value);
	}
}

// --- The clock, a uPD1990A ---

enum { CLOCK_SHIFT = 1, CLOCK_SET, CLOCK_READ };

void pc88SetTime(uint32_t seconds) {
	M.time = seconds;
	M.timeRest = 0;
}

static uint8_t bcd(unsigned n) {
	return (uint8_t) (n / 10 << 4 | n % 10);
}

static unsigned fromBcd(uint8_t n, unsigned most) {
	unsigned const value = (n >> 4) * 10u + (n & 15);
	return value > most ? most : value;
}

static unsigned monthLength(unsigned year, unsigned month) {
	static const uint8_t lengths[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	return lengths[month] + (month == 1 && !(year & 3) ? 1u : 0);
}

// The day of the year from the day since 1980, whose year it finds
static unsigned dayOfYear(unsigned days, unsigned* year) {
	for (*year = 1980; days >= (*year & 3 ? 365u : 366u); ++*year) {
		days -= *year & 3 ? 365 : 366;
	}
	return days;
}

// Programs set it to 0 and time themselves by its next second. It has no year, which stays, and the weekday follows from the date
static void clockSet(void) {
	unsigned year, days = M.time / DAY;
	days -= dayOfYear(days, &year);
	unsigned const month = M.clockShift[4] >> 4, day = fromBcd(M.clockShift[3], 31);
	unsigned const months = month < 1 ? 0 : month > 12 ? 11 : month - 1;
	for (unsigned i = 0; i < months; i++) {
		days += monthLength(year, i);
	}
	days += day ? day - 1 : 0;
	M.time = days * DAY + fromBcd(M.clockShift[2], 23) * 3600 + fromBcd(M.clockShift[1], 59) * 60 + fromBcd(M.clockShift[0], 59);
}

static void clockLatch(void) {
	if (M.clockCommand == CLOCK_SET) {
		// It stood still until now. (M.clock is still to be added to the rest, at the frame's end)
		M.time--;
		M.timeRest = PC88_HZ - M.clock;
	}
	M.clockCommand = M.portData & 7;
	if (M.clockCommand == CLOCK_SET) {
		clockSet();
	}
	if (M.clockCommand != CLOCK_READ) {
		return;
	}
	uint32_t const time = M.time + (M.timeRest + M.clock) / PC88_HZ;
	unsigned year, month = 0, days = dayOfYear(time / DAY, &year);
	unsigned const second = time % DAY, weekday = (time / DAY + 2) % 7;   // (1980 began on a Tuesday)
	for (; days >= monthLength(year, month); month++) {
		days -= monthLength(year, month);
	}
	M.clockShift[0] = bcd(second % 60);
	M.clockShift[1] = bcd(second / 60 % 60);
	M.clockShift[2] = bcd(second / 3600);
	M.clockShift[3] = bcd(days + 1);
	M.clockShift[4] = (uint8_t) ((month + 1) << 4 | weekday);
}

static void clockShifts(void) {
	if (M.clockCommand == CLOCK_SHIFT) {
		for (unsigned i = 0; i < 5; i++) {
			M.clockShift[i] = (uint8_t) (M.clockShift[i] >> 1 | (i < 4 ? M.clockShift[i + 1] : M.portData >> 3) << 7);
		}
	}
}

// --- Ports ---

static uint8_t switches(unsigned n) {
	bool const n80 = M.mode >= PC88_N;
	if (M.mode >= PC88_N80 && !n) {
		return M.mode == PC88_N80 ? 0xFF : 0xFD;   // N80-BASIC, or the SR's
	}
	// 30: N88-BASIC, and the rest as they came, with DEL kept when it's heard (or a tape's FF is lost); 31: 8 bits, no parity, and the mode
	return n ? (uint8_t) (0x39 | (M.mode == PC88_V2 ? 0 : 0x80) | (M.mode == PC88_V1S || n80 ? 0 : 0x40)) : (uint8_t) (0xD2 | (n80 ? 0 : 1) | (n80 ? 0x04 : 0));
}

static uint8_t keyRow(unsigned row) {
	uint8_t held = 0;
	for (unsigned i = 0; row < 14 && i < 8 && !M.deck.typing; i++) {   // (a pad's keys would get into what's typed)
		held |= (uint8_t) ((pc88.keys[PC88_AT(row, i)] != 0) << i);
	}
	unsigned const at = M.deck.key ? M.deck.key - 1u : 0xFF;
	unsigned const with = M.deck.shift == PC88_WITH_CONTROL ? PC88_CONTROL - 1 : PC88_SHIFT - 1;
	held |= (uint8_t) (M.deck.shift && row == with / 8 ? 1u << (with & 7) : 0);
	return (uint8_t) ~(at / 8 == row ? held | 1u << (at & 7) : held);
}

static void soundTo(void) {
	pc88SoundTo(M.clock);
}

// The switch that starts from a disk is off when there's none in: BASIC would look for one for half a minute first
static bool startsFromDisk(void) {
	return pc88.drives.disk[0] || (pc88.cd.fitted && !pc88.cd.noDisc);
}

static uint8_t portIn(uint16_t port) {
	port &= 0xFF;
	switch (port) {
	case 0x20: case 0x21:
		pc88TapeTo(M.clock);
		return pc88SerialRead(port);
	case 0x30: return switches(0);
	case 0x31:
		M.mouse.modeRead |= M.cpu.pc >= 0x8000 || M.control & CONTROL_RAM;
		return switches(1);
	case 0x32: return M.misc;
	case 0x33: return M.mode == PC88_N80SR ? M.sr : 0xFF;
	case 0x40:
		pc88TapeTo(M.clock);
		return (uint8_t) (0xC0 | (pc88TapeCarrier() ? 4 : 0) | (M.blank ? 0x20 : 0) | (M.clockShift[0] & 1) << 4 | (startsFromDisk() ? 0 : 8) |
			(M.line24 ? 0 : 2));
	case 0x44: case 0x45: case 0x46: case 0x47: case 0xA8: case 0xA9: case 0xAC: case 0xAD:
		soundTo();
		return pc88SoundRead(port);
	case 0x50: case 0x51: return pc88TextRead(port);
	case 0x5C: return (uint8_t) (0xF8 | (M.plane < 3 ? 1u << M.plane : 0));
	case 0x6E: return M.eight ? 0x10 : 0xFF;   // (bit 7 is clear at 8 MHz. Only the models that have it answer)
	case 0x70: return M.window;
	case 0x71: return M.extension;
	case 0xE2: return pc88.cardBanks || M.mode == PC88_N80SR ? (uint8_t) (0xFF ^ M.cardMode) : 0xFF;
	case 0xE3: return pc88.cardBanks ? M.cardBank : 0xFF;
	case 0xE8: case 0xE9: return pc88.kanji[0][(M.kanji[0] * 2 + (~port & 1)) & (PC88_KANJI_SIZE - 1)];
	case 0xEC: case 0xED: return pc88.kanji[1][(M.kanji[1] * 2 + (~port & 1)) & (PC88_KANJI_SIZE - 1)];
	case 0xFC: case 0xFD: case 0xFE: case 0xFF:
		pc88SubTo(M.clock);
		return pc88PortRead(&M.port, &M.sub.port, port);
	}
	if (port >= 0x90 && port < 0xA0 && pc88.cd.fitted) {
		soundTo();
		return pc88CdRead(port, M.clock);
	}
	return port < 0x10 ? keyRow(port) : port >= 0x60 && port <= 0x68 ? pc88DmaRead(port) : 0xFF;
}

static void portOut(uint16_t port, uint8_t value) {
	port &= 0xFF;
	switch (port) {
	case 0x10: M.portData = value; break;
	case 0x00: pc88TapeAtOnce(); break;
	case 0x20: case 0x21:
		pc88TapeTo(M.clock);
		pc88SerialWrite(port, value);
		break;
	case 0x30:
		pc88TapeTo(M.clock);
		if ((M.width ^ value) & 8) {
			M.width = value;
			pc88TapeMotor(value & 8);
		}
		M.width = value;
		break;
	case 0x31:
		M.control = value;
		mapMemory();
		break;
	case 0x32:
		M.misc = value;
		mapMemory();
		break;
	case 0x33:
		M.sr = value;
		mapMemory();
		break;
	case 0x34: M.alu[0] = value; break;
	case 0x35:
		M.alu[1] = value;
		mapMemory();
		break;
	case 0x40: {
		uint8_t const rises = (uint8_t) (value & ~M.strobe);
		if ((value ^ M.strobe) & STROBE_SOCKET) {
			pc88MouseTurns();
		}
		soundTo();
		M.strobe = value;
		setWaits();
		if (rises & STROBE_CLOCK_LATCH) {
			clockLatch();
		}
		if (rises & STROBE_CLOCK) {
			clockShifts();
		}
		break;
	}
	case 0x44: case 0x45: case 0x46: case 0x47: case 0xA8: case 0xA9: case 0xAA: case 0xAC: case 0xAD:
		soundTo();
		pc88SoundWrite(port, value);
		break;
	case 0x50: case 0x51: pc88TextWrite(port, value); break;
	case 0x52: M.background = value & 0x77; break;
	case 0x53: M.layers = value; break;
	case 0x54: case 0x55: case 0x56: case 0x57: case 0x58: case 0x59: case 0x5A: case 0x5B: {
		uint8_t* const colour = M.palette[port - 0x54];
		if ((M.misc & MISC_ANALOGUE) && (M.cpu.pc >= 0x8000 || (M.control & CONTROL_RAM))) {
			M.digital |= (uint8_t) (value < 8 ? 1u << (port - 0x54) : 0);
			M.analogue |= value >= 8;
		}
		if (!(M.misc & MISC_ANALOGUE) || M.mode == PC88_N80SR) {
			colour[0] = value & 1 ? 7 : 0;
			colour[1] = value & 2 ? 7 : 0;
			colour[2] = value & 4 ? 7 : 0;
		} else if (value & 0x40) {
			colour[2] = value & 7;
		} else {
			colour[0] = value & 7;
			colour[1] = value >> 3 & 7;
		}
		break;
	}
	case 0x5C: case 0x5D: case 0x5E: case 0x5F:
		if (M.mode != PC88_N80 || port == 0x5C || port == 0x5F) {   // (it has the first plane alone)
			M.plane = port & 3;
			mapMemory();
		}
		break;
	case 0x70: M.window = value; break;
	case 0x71:
		M.extension = value;
		mapMemory();
		break;
	case 0x78: M.window++; break;
	case 0xE2:
		M.cardMode = value & (CARD_READ | CARD_WRITE);
		mapMemory();
		break;
	case 0xE3:
		M.cardBank = value;
		mapMemory();
		break;
	case 0xF0: case 0xF1:
		if (pc88.hasDictionary && M.mode < PC88_N80) {
			M.dictionary = port & 1 ? (uint8_t) ((M.dictionary & 0x1F) | (value & 1 ? 0 : 0x80)) : (uint8_t) ((M.dictionary & 0x80) | (value & 0x1F));
			mapMemory();
		}
		break;
	case 0xE4:
		M.threshold = value & 15;
		M.armed = 1;
		break;
	case 0xE6:
		M.mask = value & 7;
		M.pending &= (uint8_t) ((value & 1 ? 1 << LEVEL_CLOCK : 0) | (value & 2 ? 1 << LEVEL_BLANK : 0) | (value & 4 ? 1 << LEVEL_SERIAL : 0) | 1 << LEVEL_SOUND);
		break;
	case 0xE8: M.kanji[0] = (uint16_t) ((M.kanji[0] & 0xFF00) | value); break;
	case 0xE9: M.kanji[0] = (uint16_t) ((M.kanji[0] & 0xFF) | value << 8); break;
	case 0xEC: M.kanji[1] = (uint16_t) ((M.kanji[1] & 0xFF00) | value); break;
	case 0xED: M.kanji[1] = (uint16_t) ((M.kanji[1] & 0xFF) | value << 8); break;
	case 0xFC: case 0xFD: case 0xFE: case 0xFF:
		pc88SubTo(M.clock);
		pc88PortWrite(&M.port, port, value);
		break;
	default:
		if (port >= 0x60 && port <= 0x68) {
			pc88DmaWrite(port, value);
		} else if (port >= 0x90 && port < 0xA0 && pc88.cd.fitted) {
			soundTo();
			pc88CdWrite(port, value, M.clock);
			mapMemory();
		} else if (port == 0xF2 && pc88.cd.fitted) {
			pc88.cd.s.switchesShown = !(value & 1);
			mapMemory();
		}
	}
}

#define z80 M.cpu
#define Z80_STEP(n) spend((n))
#define Z80_READ(address) memoryRead((address))
#define Z80_FETCH(address) codeRead((address))
#define Z80_WRITE(address, data) memoryWrite((address), (data))
#define Z80_IN(address) portIn((address))
#define Z80_OUT(address, data) portOut((address), (data))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "z80.inc"
#pragma GCC diagnostic pop
#undef z80

// --- Time ---

static void videoTo(void) {
	while (M.clock >= M.videoClock && !frameOver) {
		// The line before is over
		unsigned const lines = pc88VideoLines();
		if (++M.line >= lines + (unsigned) M.text.blanks * M.text.height) {
			M.line = 0;
			M.blank = 0;
			frameOver = true;
		}
		if (M.line == lines) {
			M.blank = 1;
			M.pending |= M.mask & 2 ? 1 << LEVEL_BLANK : 0;
		}
		uint64_t const time = (uint64_t) pc88VideoDots() * PC88_HZ + M.videoRest;
		M.videoRest = (uint32_t) (time % dotRate());
		M.videoClock += (uint32_t) (time / dotRate());
		pc88VideoLine();
		setWaits();
	}
}

static void clockTo(uint32_t clocks) {
	M.ticks += clocks * 600;
	if (M.ticks >= PC88_HZ) {
		M.ticks -= PC88_HZ;
		M.pending |= M.mask & 1 ? 1 << LEVEL_CLOCK : 0;
	}
}

static void interrupts(void) {
	bool const line = pc88SoundInterrupt(M.mode == PC88_N80SR ? M.sr & PC88_SR_SILENT : M.misc & MISC_SILENT);
	M.pending |= line && !M.soundLine ? 1 << LEVEL_SOUND : 0;
	M.pending &= (uint8_t) (line ? 0xFF : ~(1 << LEVEL_SOUND));   // (it can take it back)
	M.soundLine = line;
	uint8_t const pending = M.pending;
	if (!M.armed || !pending || !M.cpu.iff1) {
		return;
	}
	unsigned const level = (unsigned) __builtin_ctz(pending);
	if ((M.threshold & 8 || level < (M.threshold & 7u)) && z80Irq((uint8_t) (level * 2))) {
		M.pending &= (uint8_t) ~(1u << level);
		M.armed = 0;
	}
}

void pc88SerialAsks(bool ready) {
	M.pending = (uint8_t) (ready && (M.mask & 4) ? M.pending | 1 << LEVEL_SERIAL : M.pending & ~(1 << LEVEL_SERIAL));
}

// A disk for N-BASIC mostly asks the ROM which BASIC it's in, and changes the mode itself. One for the PC-8001 alone may begin
// with what's only right there, or go on without a look. One for the PC-8001mkIISR looks, and goes no further anywhere else
int pc88DiskWants(struct ArqDisk* disk) {
	static const struct { uint8_t mode, length, code[15]; } starts[] = {
		{ PC88_N, 6, { 0x21, 0xFE, 0xFF, 0x22, 0x52, 0xEB } },   // that BASIC's variables set
		{ PC88_N, 6, { 0xAF, 0x32, 0x4D, 0xEB, 0x32, 0x98 } },
		{ PC88_N, 10, { 0xC3, 0xD4, 0xC0, 0, 0, 0x3E, 0x0F, 0xCD, 0x83, 0x01 } },   // a disk BASIC that many have. It sends to the disk unit by the ROM's 0183
		{ PC88_N, 15, { 0xF3, 0x21, 0x00, 0xC0, 0x11, 0x00, 0x81, 0x01, 0x00, 0x01, 0xED, 0xB0, 0xC3, 0x0F, 0x81 } },   // CP/M
		{ PC88_N80SR, 12, { 0x18, 0x04, 0x03, 0x10, 0x0D, 0x12, 0x3A, 0x02, 0x00, 0x3C, 0xC2, 0x4E } },   // the system disk's: LD A,(2) / INC A
		{ PC88_N80SR, 6, { 0x3A, 0x02, 0x00, 0xFE, 0xFE, 0x20 } },
	};
	static const uint8_t command[] = { 0xCD, 0x7C, 0x01 };   // LD A,n / CALL 017C: a command to the disk unit
	uint8_t s[DISK_SECTOR / 2];
	unsigned first;
	if (!disk || !diskSmallSector(disk, 0, 0, 0, s, &first)) {
		return -1;
	}
	for (unsigned i = 0; i < sizeof(starts) / sizeof(starts[0]); i++) {
		if (!memcmp(s, starts[i].code, starts[i].length)) {
			return starts[i].mode;
		}
	}
	return s[0] == 0x3E && !memcmp(s + 2, command, sizeof(command)) ? PC88_N : -1;
}

enum { CRASH_LEAST = 150 };   // in twos of frames: longer than the computer takes to start, and a disk to give up

bool pc88WantsV1(void) {
	return M.mode == PC88_V2 && M.digitalFor == 0xFF;
}

void pc88RunFrame(void) {
	pc88.soundFrames = 0;
	frameOver = false;
	bool restarted = false;
	pc88MouseMoves();
	pc88.height = M.line24 ? PC88_HEIGHT_MOST : PC88_HEIGHT;
	while (!frameOver && M.clock < FRAME_MOST) {
		uint32_t const from = M.clock;
		interrupts();
		z80Instruction();
		restarted |= !M.cpu.pc;
		if (pc88.cd.next <= (int32_t) M.clock && pc88.cd.fitted) {
			soundTo();
			pc88CdTo(M.clock);
		}
		clockTo(M.clock - from);
		if (M.clock >= M.sound.clock + 64) {
			soundTo();
			pc88TapeTo(M.clock);
		}
		videoTo();
	}
	uint32_t const over = M.clock;
	pc88SoundFrame(over);
	if (pc88.cd.fitted) {
		pc88CdFrame(over);
	}
	pc88SubFrame(over);
	pc88TapeFrame(over);
	pc88MouseFrame(over);
	pc88TapeTypes();
	if (M.clockCommand != CLOCK_SET) {
		M.timeRest += over;
		M.time += M.timeRest / PC88_HZ;
		M.timeRest %= PC88_HZ;
	}
	M.clock = 0;
	M.videoClock -= over < M.videoClock ? over : M.videoClock;
	M.frames++;
	// (Some set the old colours first, and their own soon after.) One that has set none, with nothing to see and nothing asked of the
	// disks all the while, is given twice as long. (A disk's motor may be left on by one that's lost in BASIC's ROM. One that has RAM in
	// its place may be taking its time)
	bool const reads = upd765Status(&M.sub.disk) != 0x80 || (M.sub.motor && (M.control & CONTROL_RAM));
	// One that has looked at which mode it is goes on in this one by choice
	bool const old = M.digital == 0xFF && !M.analogue && !M.mouse.modeRead, none = !M.digital && !M.analogue && !reads;
	unsigned const next = M.digitalFor + (old || (none && M.frames & 1));
	M.digitalFor = (uint8_t) (!old && (!none || (next % 16 == 15 && !pc88VideoIsBlank())) ? 0 : next < 0xFF ? next : 0xFF);
	// Some look at the mode, say that it should be V1 and stop
	if (M.mode == PC88_V2 && M.frames % 32 == 0 && pc88VideoAsksV1()) {
		M.digitalFor = 0xFF;
	}
	// One that ran for a while and began the computer's ROM again has crashed, too fast for its own timing. (A disk that starts nothing
	// may do so every second)
	M.sub.since += M.sub.since < 0xFF && M.frames & 1;
	if (restarted) {
		M.digitalFor = M.sub.since > CRASH_LEAST && !(M.control & CONTROL_RAM) && !M.analogue ? 0xFF : M.digitalFor;
		M.sub.since = 0;
	}
}

// A disk of 40 tracks that an 80-track drive made the image of: it has nothing on the first of every two cylinders between
static bool isApart(struct ArqDisk* disk) {
	uint8_t bytes[DISK_SECTOR / 2];
	unsigned first;
	return disk && arqDiskCylinders(disk) > PC88_CYLINDERS && !diskSmallSector(disk, 0, 1, 0, bytes, &first) && !diskSmallSector(disk, 0, 3, 0, bytes, &first) &&
		diskSmallSector(disk, 0, 2, 0, bytes, &first) && diskSmallSector(disk, 0, 4, 0, bytes, &first);
}

void pc88InsertDisk(unsigned drive, struct ArqDisk* disk) {
	pc88.drives.disk[drive & 1] = disk;
	pc88.apart[drive & 1] = isApart(disk);
	pc88SubDrives();
	upd765Changed(&M.sub.disk, &pc88.drives);
}

void pc88Reset(void) {
	z80Reset();
	M.control = M.mode == PC88_N ? CONTROL_N : 0;
	M.width = 1;
	M.misc = M.mode == PC88_N80SR ? 0x98 : MISC_SILENT;
	M.sr = M.mode == PC88_N80SR ? PC88_SR_ON | PC88_SR_SILENT : 0;
	M.dictionary = 0;
	M.window = 0x80;
	M.extension = 0xFF;
	M.plane = 3;
	M.alu[0] = M.alu[1] = 0;
	M.pending = M.threshold = M.armed = M.mask = M.soundLine = 0;
	M.strobe = M.layers = M.background = 0;
	memset(&M.port, 0, sizeof(M.port));
	M.port.control = 0x9B;
	M.line = 0;
	M.blank = 0;
	pc88VideoReset();
	pc88SoundReset();
	pc88SubReset();
	pc88SerialReset();
	pc88MousePower();
	pc88CdReset();
	mapMemory();
}

size_t pc88StateSize(enum Pc88Board board) {
	return board == PC88_BOARD_NONE ? offsetof(struct Pc88State, opna) : sizeof(struct Pc88State);
}

void pc88Power(unsigned mode, bool line24, bool eight, enum Pc88Board board) {
	memset(&M, 0, sizeof(M));
	memset(pc88.card, 0, pc88.cardBanks * PC88_CARD_BANK);
	M.board = board;
	M.mode = mode;
	M.line24 = pc88Is24(mode, line24);
	M.eight = eight;
	pc88.drives.unpolled = true;   // (the disk unit's ROM tests a drive with one seek, and a change told of then fails it)
	pc88.drives.wired = true;      // (BASIC counts the drives when it starts, and an empty one is there too: a drive's table moves its variables)
	pc88SetTime(2557u * DAY);   // 1 January 1987
	z80Power(MOSFET_NMOS);
	pc88CdPower();
	pc88SubPower();
	pc88SoundPower();
	pc88Reset();
}

bool pc88Loaded(unsigned mode, bool line24) {
	if (M.mode != mode || M.line24 != pc88Is24(mode, line24) || M.sub.later != pc88.later) {
		return false;
	}
	z80Loaded();
	M.clock = 0;
	M.plane &= 3;
	M.eight &= 1;
	M.half &= M.eight;
	M.blank &= 1;
	M.ticks %= PC88_HZ;
	M.timeRest %= PC88_HZ;
	M.videoRest %= dotRate();
	M.videoClock = M.videoClock > 2048 ? 0 : M.videoClock;
	M.line %= 2304;
	pc88VideoLoaded();
	pc88SoundLoaded();
	pc88SubLoaded();
	pc88TapeLoaded();
	pc88MouseLoaded();
	if (pc88.cd.fitted) {
		pc88CdLoaded();
	}
	mapMemory();
	return true;
}
