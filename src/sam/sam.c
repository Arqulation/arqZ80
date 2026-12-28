/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "sam.h"

#include <string.h>

struct Sam sam;
#define M sam.m

enum { FRAME = SAM_LINE * SAM_LINES, OVERRUN = 1024 };
// The lines from the frame's interrupt to the screen's first, and the T-states of a line before its first dot
enum { SCREEN_TOP = 68, SCREEN_LINES = 192, SCREEN_LEFT = 64, SCREEN_CLOCKS = 256 };
enum { INTERRUPT = 128 };  // how long the ASIC asks for one

// --- Memory ---

// The ASIC reads the memory for the picture and to keep it alive, and the CPU waits for a turn: one every 4 T-states, or
// every 8 where the picture is drawn, and in mode 1 in every other 64 T-states of the borders too. In this, 0 or 4 for each
// 8 T-states of a frame: with the picture off, for modes 2 to 4, and for mode 1. (After Simon Owen's measurements of a real
// one: simonowen.com/sam/timings and /articles/mode1)
static uint8_t turns[3][(FRAME + OVERRUN) / 8];
static const uint8_t* turn;

static uint8_t* readable[4];
static uint8_t* writable[4];
static bool shared[4];                 // memory the ASIC has a part in: not the ROM
static uint8_t nowhere[SAM_PAGE], nothing[SAM_PAGE];

static inline bool pictureOff(void) {
	return (M.border & 0x80) && (M.video & 0x40);
}

static void waits(void) {
	turn = turns[pictureOff() ? 0 : M.video & 0x60 ? 1 : 2];
}

static inline unsigned ownPages(void) {
	return M.pages == 16 ? 16 : SAM_PAGES;
}

static void map(void) {
	unsigned const low = M.low & 31, high = M.high & 31, pages[4] = { low, (low + 1) & 31, high, (high + 1) & 31 };
	for (unsigned i = 0; i < 4; i++) {
		// The pack is board 1 of the four that there can be, where a game that uses one looks for it
		bool const outer = i >= 2 && (M.high & 0x80), there = outer ? M.pages > SAM_PAGES && M.outside[i - 2] < SAM_PACK : pages[i] < M.pages;
		readable[i] = there ? &M.ram[(outer ? (unsigned) SAM_PAGES + M.outside[i - 2] : pages[i]) * SAM_PAGE] : nothing;
		writable[i] = there ? readable[i] : nowhere;
		shared[i] = !outer;
	}
	if (!(M.low & 0x20)) {
		readable[0] = sam.rom, writable[0] = nowhere, shared[0] = false;
	} else if (M.low & 0x80) {
		writable[0] = nowhere;
	}
	if (M.low & 0x40) {
		readable[3] = &sam.rom[SAM_PAGE], writable[3] = nowhere, shared[3] = false;
	}
}

uint8_t* samRamAt(int page, uint16_t address) {
	uint8_t* const at = page < 0 ? readable[address >> 14] : page < (int) M.pages ? &M.ram[page * SAM_PAGE] : NULL;
	return at >= M.ram && at < M.ram + sizeof(M.ram) ? &at[address & (SAM_PAGE - 1)] : NULL;
}

// --- The picture ---

// The picture's corner: 32 T-states into a line, 24 lines above the screen
enum { PICTURE_LEFT = SCREEN_LEFT - 32, PICTURE_TOP = SCREEN_TOP - (SAM_HEIGHT - SCREEN_LINES) / 2 };

static inline uint16_t colour(unsigned i) {
	return sam.palette[M.colours[i & 15]];
}

static void cellOf(unsigned line, unsigned column, uint16_t* to) {
	unsigned const mode = M.video >> 5 & 3;
	const uint8_t* const from = &M.ram[((mode >= 2 ? M.video & 0x1E : M.video & 0x1F) & (ownPages() - 1)) * SAM_PAGE];
	if (mode < 2) {
		uint8_t const dots = from[mode ? line * 32 + column : ((line & 0xC0) << 5 | (line & 7) << 8 | (line & 0x38) << 2) + column];
		M.attribute = from[mode ? 0x2000 + line * 32 + column : 0x1800 + (line >> 3) * 32 + column];
		if (!to) {
			return;
		}
		uint16_t const ink = colour((M.attribute >> 3 & 8) | (M.attribute & 7)), paper = colour(M.attribute >> 3 & 15);
		bool const flash = (M.attribute & 0x80) && (M.frames & 16);
		for (unsigned i = 0; i < 8; i++) {
			to[i * 2] = to[i * 2 + 1] = (dots >> (7 - i) & 1) != flash ? ink : paper;
		}
		return;
	}
	const uint8_t* const p = &from[line * 128 + column * 4];
	M.attribute = p[2];
	for (unsigned i = 0; to && i < 4; i++) {
		if (mode == 3) {
			to[i * 4] = to[i * 4 + 1] = colour(p[i] >> 4);
			to[i * 4 + 2] = to[i * 4 + 3] = colour(p[i]);
			continue;
		}
		// Mode 3's four colours are of the four sets that the video register's bits 0 and 1 of the high one choose
		unsigned const set = M.high >> 3 & 0xC;
		for (unsigned k = 0; k < 4; k++) {
			to[i * 4 + k] = colour(set | (p[i] >> (6 - k * 2) & 3));
		}
	}
}

static void pictureTo(int32_t clock) {
	for (; M.drawn < clock && M.drawn < FRAME; M.drawn += 8) {
		unsigned const line = (unsigned) M.drawn / SAM_LINE, x = (unsigned) M.drawn % SAM_LINE;
		bool const inside = line - SCREEN_TOP < SCREEN_LINES && x - SCREEN_LEFT < SCREEN_CLOCKS;
		bool const seen = !sam.skipVideo && line - PICTURE_TOP < SAM_HEIGHT && x - PICTURE_LEFT < SAM_WIDTH / 2;
		uint16_t* const to = seen ? &sam.picture[(line - PICTURE_TOP) * SAM_WIDTH + (x - PICTURE_LEFT) * 2] : NULL;
		bool const off = pictureOff();
		if (inside && !off) {
			cellOf(line - SCREEN_TOP, (x - SCREEN_LEFT) / 8, to);
			continue;
		}
		uint16_t const c = off ? sam.palette[0] : colour((M.border >> 2 & 8) | (M.border & 7));
		for (unsigned i = 0; to && i < 16; i++) {
			to[i] = c;
		}
	}
}

// --- Sound ---

enum { SLOT = 24, SAA_SLOTS = SAA1099_SAMPLE * 6 / 8 / SLOT };  // (the SAA's clock is 8 MHz)
static struct ResampleFilter filter;

static void soundTo(int32_t clock) {
	while (M.soundClock <= clock) {
		if (!M.sounds--) {
			M.saa.muted = sam.muted & 63;
			saa1099Step(&M.saa, &M.heard[0], &M.heard[1]);
			M.sounds = SAA_SLOTS - 1;
		}
		int const beeper = (M.border & 0x10) && !(sam.muted & 64) ? 5000 : 0;
		int16_t sample[2];
		if (resampleSlot(&M.sound, &filter, (M.heard[0] >> 3) + beeper, (M.heard[1] >> 3) + beeper, sample) && sam.soundFrames < SAM_SOUND_MOST) {
			memcpy(&sam.samples[sam.soundFrames++ * 2], sample, sizeof(sample));
		}
		M.soundClock += SLOT;
	}
}

// --- Disks ---

static void diskTo(int32_t clock) {
	if (clock > M.diskClock) {
		uint32_t const time = (uint32_t) (((int64_t) (clock - M.diskClock) * 500 + 1) / 3);
		M.diskClock = clock;
		wd179xRun(&M.disk[0], &sam.drives[0], time);
		wd179xRun(&M.disk[1], &sam.drives[1], time);
	}
}

void samInsertDisk(unsigned drive, struct ArqDisk* disk) {
	sam.drives[drive].disk[0] = disk;
	wd179xChanged(&M.disk[drive]);
}

static struct Wd179x* driveOf(uint16_t port) {
	unsigned const n = port >> 4 & 1;
	diskTo(M.clock);
	wd179xSelect(&M.disk[n], 0, port >> 2 & 1);
	return &M.disk[n];
}

// --- The tape ---

// A loader's loop reads the port every 50 T-states or so, over a thousand times in a frame, with any row chosen: the ROM's
// changes it at each edge
enum { LISTENING = 250, LISTEN_SOON = 128 };

bool samTapeRuns(void) {
	return sam.tapeFile && M.tapeRuns && !M.tapeEnded;
}

static void tapeTo(int32_t clock) {
	while (samTapeRuns() && M.tapeEdge <= clock) {
		uint32_t length;
		uint8_t level;
		enum ArqTapeEvent const event = arqTapeNext(sam.tapeFile, &M.tape, false, &length, &level);
		M.tapeLevel = level;
		if (event == ARQ_TAPE_PULSE) {
			// The file counts 3.5 MHz clocks
			uint64_t const sevenths = (uint64_t) length * 12 + M.tapeRest;
			M.tapeEdge += (int32_t) (sevenths / 7);
			M.tapeRest = (uint32_t) (sevenths % 7);
		} else if (event == ARQ_TAPE_END) {
			M.tapeEnded = 1;
		}
		// (A stop in the file comes by itself, once nothing listens)
	}
}

static void tapeFrame(void) {
	tapeTo(M.clock);
	M.tapeEdge -= samTapeRuns() ? FRAME : 0;
	M.tapeRuns = M.listens >= LISTENING;
	M.listens = 0;
}

void samRewindTape(void) {
	arqTapeSeek(&M.tape, 0);
	M.tapeEdge = SAM_HZ;
	M.tapeRest = M.tapeLevel = M.tapeEnded = 0;
}

void samInsertTape(struct ArqTape* tape) {
	sam.tapeFile = tape;
	samRewindTape();
}

bool samTapeIs(const struct ArqTape* tape) {
	// Its header is 80 bytes between a 1 and the sum, and a recording can have one more; a Spectrum's is 17 after a 0
	for (uint32_t i = 0; tape && i < tape->count; i++) {
		const struct ArqTapeBlock* const b = &tape->blocks[i];
		if (b->kind == ARQ_TAPE_DATA && b->size) {
			return (b->size == 82 || b->size == 83) && tape->file[b->at] == 1;
		}
	}
	return false;
}

// --- The mouse ---

// Each read of the keys with no row chosen has 5 bits of it: two empty ones, the buttons, and then how far it went up and
// to the right, 12 bits each, the highest first. It begins again when it isn't read for 50 microseconds.
static uint8_t mouseRead(void) {
	if (M.clock - M.mouseClock > SAM_HZ / 20000) {
		M.mouseAt = 0;
	}
	M.mouseClock = M.clock;
	if (M.mouseAt == 2) {
		unsigned const up = (unsigned) -M.mouseY, right = (unsigned) M.mouseX;
		M.mouseSays[2] = (uint8_t) (0x1F ^ ((sam.mouseButtons & 1) | (sam.mouseButtons & 2) << 1));
		for (unsigned i = 0; i < 3; i++) {
			M.mouseSays[3 + i] = up >> (8 - 4 * i) & 15;
			M.mouseSays[6 + i] = right >> (8 - 4 * i) & 15;
		}
		M.mouseX = M.mouseY = 0;
	}
	uint8_t const says = M.mouseAt < 2 ? 0x1F : M.mouseSays[M.mouseAt];
	if (++M.mouseAt == sizeof(M.mouseSays)) {
		M.mouseAt = 1;
		// (The ROM's own look at it each frame doesn't count)
		bool const rom = M.cpu.pc >= 0xC000 && readable[3] == &sam.rom[SAM_PAGE];
		M.mouseSeen = rom ? M.mouseSeen : 250;
	}
	return says;
}

bool samMouseUsed(void) {
	return M.mouseSeen;
}

static void mouseFrame(void) {
	enum { FAR = 2047 };
	M.mouseX += sam.mouseX, M.mouseY += sam.mouseY;
	M.mouseX = M.mouseX > FAR ? FAR : M.mouseX < -FAR ? -FAR : M.mouseX;
	M.mouseY = M.mouseY > FAR ? FAR : M.mouseY < -FAR ? -FAR : M.mouseY;
	M.mouseSeen -= M.mouseSeen > 0;
}

// --- MIDI ---

enum { MIDI_BYTE = SAM_HZ / 3125, LONG_AGO = -1000000 };  // ten bits at 31,250 a second

static inline bool midiAsks(int32_t clock) {
	return (uint32_t) (clock - M.midiCameAt) < INTERRUPT || (uint32_t) (clock - M.midiGoneAt) < INTERRUPT;
}

static void midiTo(int32_t clock) {
	while (M.midiWaits && M.midiNextAt <= clock) {
		M.midiCame = M.midiNext;
		M.midiCameAt = M.midiNextAt;
		M.midiWaits = sam.midiTake && sam.midiTake(&M.midiNext);
		M.midiNextAt += MIDI_BYTE;
	}
}

static void midiFrame(void) {
	if (!M.midiWaits && sam.midiTake && sam.midiTake(&M.midiNext)) {
		M.midiWaits = 1;
		M.midiNextAt = (M.midiCameAt > 0 ? M.midiCameAt : 0) + MIDI_BYTE;
	}
}

static void midiFrameEnds(void) {
	M.midiNextAt -= FRAME;
	M.midiCameAt = M.midiCameAt > LONG_AGO ? M.midiCameAt - FRAME : LONG_AGO;
	M.midiGoneAt = M.midiGoneAt > LONG_AGO ? M.midiGoneAt - FRAME : LONG_AGO;
}

// --- Ports ---

static inline bool lineAsks(int32_t clock) {
	return M.lineWanted < SCREEN_LINES && (uint32_t) (clock - ((SCREEN_TOP + M.lineWanted - 1) * SAM_LINE + SCREEN_LEFT + SCREEN_CLOCKS)) < INTERRUPT;
}

static inline bool frameAsks(int32_t clock) {
	return clock < INTERRUPT;
}

static uint8_t keyboard(uint8_t rows) {
	uint8_t held = 0;
	for (unsigned i = 0; i < 8; i++) {
		held |= rows >> i & 1 ? 0 : sam.keys[i];
	}
	return (uint8_t) ~(rows == 0xFF ? sam.keys[8] : held);
}

static uint8_t portRead(uint16_t port) {
	uint8_t const high = (uint8_t) (port >> 8);
	unsigned const line = (unsigned) M.clock / SAM_LINE - SCREEN_TOP;
	switch (port & 0xFF) {
	case 0xF8:  // where the picture is
		return high & 1 ? (uint8_t) (line < SCREEN_LINES ? line : SCREEN_LINES)
			: (uint8_t) ((line < SCREEN_LINES && (unsigned) M.clock % SAM_LINE - SCREEN_LEFT < SCREEN_CLOCKS ? ((unsigned) M.clock % SAM_LINE - SCREEN_LEFT) & 0xFC : 0) | (M.clock < M.midiGoneAt ? 2 : 0) | (M.border & 1));
	case 0xF9:
		return (uint8_t) ((keyboard(high) & 0xE0) | 0x16 | (frameAsks(M.clock) ? 0 : 8) | (lineAsks(M.clock) ? 0 : 1)) &
			((uint32_t) (M.clock - M.midiCameAt) < INTERRUPT ? 0xFB : 0xFF) & ((uint32_t) (M.clock - M.midiGoneAt) < INTERRUPT ? 0xEF : 0xFF);
	case 0xFA:
		return M.low;
	case 0xFB:
		return M.high;
	case 0xFC:
		return M.video;
	case 0xFD:
		return M.midiCame;
	case 0xFE:
		tapeTo(M.clock);
		M.listens += M.clock - M.listenClock <= LISTEN_SOON;
		M.listenClock = M.clock;
		// (Bit 7 is whether the screen was turned off: a program made for this and the Spectrum too knows it by the 0. Bit 5
		// is the light pen's)
		return (uint8_t) ((keyboard(high) & (high == 0xFF ? mouseRead() : 0x1F)) | 0x20 | M.tapeLevel << 6 | (M.border & 0x80));
	case 0xFF:
		pictureTo(M.clock);
		return M.attribute;
	default:
		if ((port & 0xE8) == 0xE0) {
			struct Wd179x* const d = driveOf(port);
			return wd179xRead(d, &sam.drives[port >> 4 & 1], port & 3);
		}
		return 0xFF;
	}
}

static void portWrite(uint16_t port, uint8_t value) {
	switch (port & 0xFF) {
	case 0xF8:
		pictureTo(M.clock);
		M.colours[port >> 8 & 15] = value & 0x7F;
		break;
	case 0xF9:
		M.lineWanted = value;
		break;
	case 0xFA:
		M.low = value;
		map();
		break;
	case 0x80:
	case 0x81:
		M.outside[port & 1] = value;
		map();
		break;
	case 0xFB:
		pictureTo(M.clock);
		M.high = value;
		map();
		break;
	case 0xFC:
		pictureTo(M.clock);
		M.video = value;
		waits();
		break;
	case 0xFD:
		M.midiGoneAt = M.clock + MIDI_BYTE;
		if (sam.midiSend) {
			sam.midiSend(value, (uint64_t) M.frames * FRAME + (uint32_t) M.clock);
		}
		break;
	case 0xFE:
		pictureTo(M.clock);
		soundTo(M.clock);
		M.border = value;
		waits();
		break;
	case 0xFF:
		soundTo(M.clock);
		saa1099Write(&M.saa, port >> 8 & 1, value);
		break;
	default:
		if ((port & 0xE8) == 0xE0) {
			struct Wd179x* const d = driveOf(port);
			wd179xWrite(d, &sam.drives[port >> 4 & 1], port & 3, value);
		}
	}
}

// --- The CPU's bus: Z80_STEP has counted an access's clocks when its macro runs ---

static inline void waitTurn(uint16_t address, int32_t clocks) {
	if (shared[address >> 14]) {
		// One access in 4 T-states, or in the second half of 8
		int32_t const from = M.clock - clocks, at = (from + 3) & ~3;
		M.clock = at + (~at & turn[at >> 3]) + clocks;
	}
}

static inline uint8_t memoryRead(uint16_t address, int32_t clocks) {
	waitTurn(address, clocks);
	return readable[address >> 14][address & (SAM_PAGE - 1)];
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	waitTurn(address, 3);
	unsigned const page = address >> 14;
	uint8_t* const to = &writable[page][address & (SAM_PAGE - 1)];
	// (the screen's pages are two at most)
	if (shared[page] && *to != value && ((unsigned) (to - M.ram) / SAM_PAGE ^ (M.video & (ownPages() - 1))) < 2) {
		pictureTo(M.clock);
	}
	*to = value;
}

// The ASIC's own ports wait for the end of its 8 T-states, which is where its memory's slower turns are too
static inline void portWait(uint16_t port) {
	if ((port & 0xF8) == 0xF8) {
		M.clock += ~M.clock & 7;
	}
}

static uint8_t portIn(uint16_t port) {
	portWait(port);
	return portRead(port);
}

static void portOut(uint16_t port, uint8_t value) {
	portWait(port);
	portWrite(port, value);
}

#define z80 M.cpu
#define Z80_STEP(n) (M.clock += (int32_t) (n))
#define Z80_READ(address) memoryRead((address), 3)
#define Z80_FETCH(address) memoryRead((address), 4)
#define Z80_WRITE(address, data) memoryWrite((address), (data))
#define Z80_IN(address) portIn((address))
#define Z80_OUT(address, data) portOut((address), (data))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "z80.inc"
#pragma GCC diagnostic pop
#undef z80

// --- The machine ---

void samKey(unsigned key) {
	if (key && key < SAM_KEYS) {
		sam.keys[(key - 1) / 8] |= (uint8_t) (1u << ((key - 1) & 7));
	}
}

static void tables(void) {
	for (unsigned i = 0; i < sizeof(turns[0]); i++) {
		unsigned const at = i * 8 % FRAME, line = at / SAM_LINE - SCREEN_TOP, x = at % SAM_LINE;
		// The ASIC fetches a cell while it shows the one before, and mode 1's slower turns are timed by the same
		bool const inside = line < SCREEN_LINES && x + 8 - SCREEN_LEFT < SCREEN_CLOCKS;
		turns[0][i] = 0;
		turns[1][i] = inside ? 4 : 0;
		turns[2][i] = inside || ((x + 8) & 64) ? 4 : 0;
	}
	memset(nothing, 0xFF, sizeof(nothing));
	resampleFilter(&filter, SAM_HZ / SLOT);
	for (unsigned i = 0; i < 2; i++) {
		sam.drives[i].heads[0] = 2, sam.drives[i].heads[1] = 0;
		sam.drives[i].cylinders = SAM_CYLINDERS;
		sam.drives[i].kind = WD179X_1772;
	}
}

void samReset(void) {
	M.low = M.high = M.video = M.border = 0;
	M.outside[0] = M.outside[1] = 0;
	M.lineWanted = 0xFF;
	M.starting = 0;
	for (unsigned i = 0; i < 2; i++) {
		wd179xReset(&M.disk[i], &sam.drives[i]);
	}
	saa1099Power(&M.saa);
	map();
	waits();
	z80Reset();
}

static unsigned fitted(unsigned pages) {
	return pages == 16 || pages == SAM_PAGES + SAM_PACK ? pages : (unsigned) SAM_PAGES;
}

size_t samStateSize(void) {
	return offsetof(struct SamState, ram) + M.pages * SAM_PAGE;
}

void samPower(unsigned pages) {
	memset(&M, 0, sizeof(M));
	M.pages = fitted(pages);
	tables();
	M.soundClock = SLOT;
	M.midiCameAt = M.midiGoneAt = LONG_AGO;
	z80Power(MOSFET_NMOS);
	samRewindTape();
	samReset();
}

// The first press leaves the stripes that it starts with, and the second is BOOT
enum { START_WAIT = 250, START_HELD = 8, START_AGAIN = 60 };

void samStartDisk(void) {
	M.starting = START_WAIT;
	M.startKey = SAM_F9;
}

void samStartTape(void) {
	M.starting = START_WAIT;
	M.startKey = SAM_F7;
}

void samRunFrame(void) {
	sam.soundFrames = 0;
	if (M.starting && (--M.starting < START_HELD || (M.starting >= START_AGAIN && M.starting < START_AGAIN + START_HELD))) {
		samKey(M.startKey);
	}
	mouseFrame();
	midiFrame();
	while (M.clock < FRAME) {
		midiTo(M.clock);
		if (frameAsks(M.clock) || lineAsks(M.clock) || midiAsks(M.clock)) {
			z80Irq(0xFF);
		}
		z80Instruction();
	}
	pictureTo(FRAME);
	soundTo(M.clock);
	diskTo(M.clock);
	tapeFrame();
	midiFrameEnds();
	M.clock -= FRAME;
	M.listenClock -= M.listenClock > -FRAME ? FRAME : 0;
	M.mouseClock = M.mouseClock > -FRAME ? M.mouseClock - FRAME : M.mouseClock;
	M.drawn = 0;
	M.soundClock -= FRAME;
	M.diskClock -= FRAME;
	M.frames++;
}

bool samLoaded(unsigned pages) {
	if (M.pages != fitted(pages)) {
		return false;
	}
	z80Loaded();
	saa1099Loaded(&M.saa);
	resampleLoaded(&M.sound, &filter);
	for (unsigned i = 0; i < 2; i++) {
		wd179xLoaded(&M.disk[i], &sam.drives[i]);
	}
	M.clock = M.clock < 0 || M.clock >= OVERRUN / 2 ? 0 : M.clock;
	M.drawn = 0;
	M.soundClock = M.soundClock < M.clock || M.soundClock > M.clock + SLOT ? M.clock + SLOT : M.soundClock;
	M.diskClock = M.clock;
	M.sounds %= SAA_SLOTS;
	arqTapeLoaded(sam.tapeFile, &M.tape);
	M.tapeLevel &= 1;
	M.tapeRest %= 7;
	M.tapeEdge = M.tapeEdge < 0 ? 0 : M.tapeEdge;
	M.mouseAt %= sizeof(M.mouseSays);
	M.mouseClock = M.mouseClock > M.clock ? M.clock : M.mouseClock < -2 * FRAME ? -2 * FRAME : M.mouseClock;
	M.listenClock = M.listenClock > M.clock ? M.clock : M.listenClock < -2 * FRAME ? -2 * FRAME : M.listenClock;
	M.midiCameAt = M.midiCameAt < 2 * LONG_AGO || M.midiCameAt > M.clock ? LONG_AGO : M.midiCameAt;
	M.midiGoneAt = M.midiGoneAt < 2 * LONG_AGO || M.midiGoneAt > M.clock + MIDI_BYTE ? LONG_AGO : M.midiGoneAt;
	M.midiNextAt = M.midiNextAt < M.clock || M.midiNextAt > M.clock + 2 * MIDI_BYTE ? M.clock + MIDI_BYTE : M.midiNextAt;
	M.startKey = M.startKey == SAM_F7 ? SAM_F7 : SAM_F9;
	for (unsigned i = 0; i < 16; i++) {
		M.colours[i] &= 0x7F;
	}
	map();
	waits();
	return true;
}
