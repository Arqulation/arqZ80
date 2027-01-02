/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
// Interlace as each make does it
#define MC6845_INTERLACE 2
#include "cpc.h"

#include <stdio.h>
#include <string.h>

struct Cpc cpc;
#define M cpc.m

unsigned cpcRoms(unsigned model, uint32_t crcs[3]) {
	static const uint32_t roms[CPC_MODELS][3] = {
		[CPC_464] = { 0x815752DF, 0x7D9A3BAC }, [CPC_664] = { 0x3F5A6DC4, 0x32FEE492, 0x1FE22ECD },
		[CPC_6128] = { 0x0219BB74, 0xCA6AF63D, 0x1FE22ECD }, [CPC_464DRIVE] = { 0x815752DF, 0x7D9A3BAC, 0x1FE22ECD },
	};
	memcpy(crcs, roms[model], sizeof(roms[model]));
	return cpcIsPlus(model) ? 0 : cpcHasDisk(model) ? 3 : 2;
}

bool cpcHasDisk(unsigned model) {
	return model != CPC_464 && model != CPC_464PLUS && model != CPC_GX4000;
}

bool cpcIsPlus(unsigned model) {
	return model >= CPC_464PLUS && model <= CPC_GX4000;
}

bool cpcInsertCartridge(const uint8_t* data, size_t size) {
	enum { PAGE = sizeof(cpc.cartridge[0]), PAGES = 32 };
	unsigned pages = 0;
	if (size > 12 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "AMS!", 4)) {
		// Chunks named cb00 to cb31, each a page or less
		memset(cpc.cartridge, 0, sizeof(cpc.cartridge));
		for (size_t at = 12; at + 8 <= size;) {
			const uint8_t* const c = data + at;
			size_t const said = c[4] | (size_t) c[5] << 8 | (size_t) c[6] << 16 | (size_t) c[7] << 24, left = size - at - 8;
			size_t const length = said < left ? said : left;
			unsigned const page = (c[2] - '0') * 10u + (c[3] - '0');
			if (c[0] == 'c' && c[1] == 'b' && page < PAGES) {
				memcpy(cpc.cartridge[page], c + 8, length < PAGE ? length : PAGE);
				pages = page >= pages ? page + 1 : pages;
			}
			at += 8 + length + (length & 1);
		}
	} else if (size && size <= sizeof(cpc.cartridge) && !(size % PAGE)) {
		memcpy(cpc.cartridge, data, size);
		pages = (unsigned) (size / PAGE);
	}
	if (!pages) {
		return false;
	}
	// A smaller one is seen again in the pages past it
	unsigned whole = 1;
	while (whole < pages) {
		whole *= 2;
	}
	for (unsigned i = whole; i < PAGES; i++) {
		memcpy(cpc.cartridge[i], cpc.cartridge[i % whole], PAGE);
	}
	return true;
}

// --- Memory ---

static const uint8_t* readable[4];
static uint8_t* writable[4];
static const uint8_t* ramAt[4];   // under the ROMs and registers

static void map(void) {
	static const uint8_t sets[8][4] = {
		{ 0, 1, 2, 3 }, { 0, 1, 2, 7 }, { 4, 5, 6, 7 }, { 0, 3, 2, 7 }, { 0, 4, 2, 3 }, { 0, 5, 2, 3 }, { 0, 6, 2, 3 }, { 0, 7, 2, 3 },
	};
	const uint8_t* const set = sets[M.model == CPC_6128 || M.model == CPC_6128PLUS ? M.banks & 7 : 0];
	for (unsigned i = 0; i < 4; i++) {
		readable[i] = writable[i] = M.ram[set[i]];
		ramAt[i] = readable[i];
	}
	if (cpcIsPlus(M.model)) {
		unsigned const place = M.plus.rom >> 3 & 3;
		if (!(M.control & 4)) {
			readable[place == 3 ? 0 : place] = cpc.cartridge[M.plus.rom & 7];
		}
		if (!(M.control & 8)) {
			readable[3] = cpc.cartridge[M.upper & 0x80 ? M.upper & 31 : M.upper == 7 ? 3 : 1];
		}
		if (place == 3) {
			readable[1] = writable[1] = M.plus.page;
		}
		return;
	}
	// A ROM is only over what is read
	if (!(M.control & 4)) {
		readable[0] = cpc.rom[0];
	}
	if (!(M.control & 8)) {
		readable[3] = cpc.rom[M.upper == 7 && cpcHasDisk(M.model) ? 2 : 1];
	}
}

// --- The picture ---

void cpcColour(unsigned colour, uint8_t levels[3]) {
	// Red, green and blue as digits
	static const uint8_t colours[32][3] = {
		{ 1, 1, 1 }, { 1, 1, 1 }, { 0, 2, 1 }, { 2, 2, 1 }, { 0, 0, 1 }, { 2, 0, 1 }, { 0, 1, 1 }, { 2, 1, 1 },
		{ 2, 0, 1 }, { 2, 2, 1 }, { 2, 2, 0 }, { 2, 2, 2 }, { 2, 0, 0 }, { 2, 0, 2 }, { 2, 1, 0 }, { 2, 1, 2 },
		{ 0, 0, 1 }, { 0, 2, 1 }, { 0, 2, 0 }, { 0, 2, 2 }, { 0, 0, 0 }, { 0, 0, 2 }, { 0, 1, 0 }, { 0, 1, 2 },
		{ 1, 0, 1 }, { 1, 2, 1 }, { 1, 2, 0 }, { 1, 2, 2 }, { 1, 0, 0 }, { 1, 0, 2 }, { 1, 1, 0 }, { 1, 1, 2 },
	};
	memcpy(levels, colours[colour & 31], 3);
}

static uint8_t pens[4][256][8];   // a byte's 8 pixels in each mode, as pens

static void makePens(void) {
	for (unsigned b = 0; b < 256; b++) {
		for (unsigned x = 0; x < 8; x++) {
			unsigned const two = x >> 2, four = x >> 1;
			unsigned const low = (b >> (7 - two) & 1) | (b >> (3 - two) & 1) << 1;
			pens[0][b][x] = (uint8_t) (low | (b >> (5 - two) & 1) << 2 | (b >> (1 - two) & 1) << 3);
			pens[1][b][x] = (uint8_t) ((b >> (7 - four) & 1) | (b >> (3 - four) & 1) << 1);
			pens[2][b][x] = b >> (7 - x) & 1;
			pens[3][b][x] = (uint8_t) low;
		}
	}
}

// The beam's place: characters from the horizontal sync's start to the picture's left edge, and lines from the
// vertical's to its top. With the firmware's settings the text is then in the middle.
enum { LEFT = 14, TOP = 36, COLUMNS = CPC_WIDTH / 16 };
// The monitor comes back by itself when a sync is late, and takes no notice of one that's early
enum { LINE_LEAST = 50, LINE_MOST = 72, FRAME_LEAST = 260, FRAME_MOST = 352 };

static bool frameOver;

void cpcPens(unsigned address, unsigned line, uint8_t to[16]) {
	const uint8_t* const bytes = &M.ram[address >> 12 & 3][(address & 0x3FF) << 1 | line << 11];
	memcpy(to, pens[M.mode][bytes[0]], 8);
	memcpy(to + 8, pens[M.mode][bytes[1]], 8);
}

static void showInks(void) {
	for (unsigned i = 0; i < 17; i++) {
		cpc.shown[i] = cpc.palette[M.inks[i]];
	}
}

static void draw(const struct Mc6845* c) {
	// Amstrad's own chips hold the horizontal sync back to where the pixels are. A monitor shows the picture further left
	// until it's set up for them; here it stays in the middle.
	uint32_t const x = M.beamX - LEFT + (c->type >= MC6845_AMS40489), y = M.beamY - TOP;
	bool const plus = cpcIsPlus(M.model) && c->de;
	if (x >= COLUMNS || y >= CPC_HEIGHT || cpc.skipVideo) {
		if (plus) {
			plusDraw(NULL);
		}
		return;
	}
	uint16_t* const to = &cpc.picture[y * CPC_WIDTH + x * 16];
	if (!c->de) {
		uint16_t const colour = mc6845InSync(c) || c->vsync ? cpc.palette[20] : cpc.shown[16];
		for (unsigned i = 0; i < 16; i++) {
			to[i] = colour;
		}
		return;
	}
	if (plus) {
		plusDraw(to);
		return;
	}
	unsigned const at = (c->ma & 0x3FF) << 1 | (mc6845Raster(c) & 7u) << 11;
	const uint8_t* const bytes = &M.ram[c->ma >> 12 & 3][at];
	for (unsigned n = 0; n < 2; n++) {
		const uint8_t* const p = pens[M.mode][bytes[n]];
		for (unsigned i = 0; i < 8; i++) {
			to[n * 8 + i] = cpc.shown[p[i]];
		}
	}
}

// A line or a frame over before the picture's edge: the beam doesn't get to the rest, which is black
static void cutShort(bool frame) {
	int const x = (int) M.beamX - LEFT + (M.crtc.type >= MC6845_AMS40489), y = (int) M.beamY - TOP;
	if (y < 0 || y >= CPC_HEIGHT || cpc.skipVideo) {
		return;
	}
	int const from = y * CPC_WIDTH + (x < 0 ? 0 : x > COLUMNS ? COLUMNS : x) * 16, to = frame ? CPC_WIDTH * CPC_HEIGHT : (y + 1) * CPC_WIDTH;
	memset(&cpc.picture[from], 0, (size_t) (to - from) * sizeof(*cpc.picture));
}

// A horizontal sync's end, which the gate array counts
static void lineCounted(void) {
	M.lines++;
	if (M.afterSync && !--M.afterSync) {
		// Two lines into the vertical sync the count starts again, with an interrupt if one was far enough off
		if (M.lines >= 32 && !M.plus.raster) {
			M.interrupt |= IRQ_RASTER;
		}
		M.lines = 0;
	}
	if (M.lines == 52) {
		M.lines = 0;
		// The Plus's own line takes this one's place
		M.interrupt |= M.plus.raster ? 0 : IRQ_RASTER;
	}
}

static void videoTo(uint32_t clock) {
	uint32_t const target = clock >> 2;
	bool const plus = cpcIsPlus(M.model);
	struct Mc6845* const c = &M.crtc;
	while (M.videoClock < target) {
		M.videoClock++;
		// The character from the last step: the gate array shows each a microsecond after the 6845 asks for it
		draw(c);
		uint8_t const hsync = c->hsync, vsync = c->vsync;
		uint16_t const next = c->next;
		mc6845Step(c);
		if (plus) {
			plusStep(next);
		}
		M.beamX++;
		if (c->vsync && !vsync) {
			M.afterSync = 2;
			if (M.beamY >= FRAME_LEAST) {
				cutShort(true);
				frameOver = true;
				M.beamY = 0;
			}
		}
		// (UMC's 6845 may end one and begin again too quickly to be seen: the gate array counts it, and gives the monitor another)
		bool const again = c->hsync == 2, began = c->hsync && (!hsync || again);
		if (began) {
			M.mode = M.control & 3;
		}
		if ((began && M.beamX >= LINE_LEAST) || M.beamX >= LINE_MOST) {
			cutShort(false);
			M.beamX = 0;
			M.beamY++;
			if (M.beamY >= FRAME_MOST) {
				frameOver = true;
				M.beamY = 0;
			}
		}
		if (hsync && (!c->hsync || again)) {
			lineCounted();
		}
	}
}

// --- The sound ---

#define AY8910_NAME(x) cpcAy##x
#define AY8910_PORT_IN(s, n) cpcKeyboard(n)
static uint8_t cpcKeyboard(unsigned port) {
	unsigned const line = M.portC & 15;
	return port || line > 9 ? 0xFF : (uint8_t) ~cpc.keys[line];
}
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "ay8910.inc"
#pragma GCC diagnostic pop

// The AY has 1 MHz, and steps every 8 of its clocks
enum { SLOT = 32 };
static struct ResampleFilter filter;

// GI's data sheet: each step 3 dB
static int16_t const levels[16] = { 0, 78, 110, 156, 220, 311, 439, 620, 877, 1240, 1754, 2480, 3507, 4960, 7014, 9920 };

static void soundTo(uint32_t clock) {
	while (M.soundClock <= clock) {
		uint8_t level[3];
		cpcAyStep(&M.ay, level);
		int const a = cpc.muted & 1 ? 0 : levels[level[0]], b = cpc.muted & 2 ? 0 : levels[level[1]], c = cpc.muted & 4 ? 0 : levels[level[2]];
		int16_t sample[2];
		if (resampleSlot(&M.sound, &filter, cpc.stereo ? a + (b >> 1) : (a + b + c) >> 1, cpc.stereo ? c + (b >> 1) : (a + b + c) >> 1, sample) &&
			cpc.soundFrames < CPC_SOUND_MOST) {
			memcpy(&cpc.samples[cpc.soundFrames++ * 2], sample, sizeof(sample));
		}
		M.soundClock += SLOT;
	}
}

void cpcDmaSound(unsigned number, uint8_t value) {
	soundTo(M.videoClock << 2);
	cpcAyStore(&M.ay, (uint8_t) number, value);
}

// --- The tape ---

static bool motor(void) {
	return M.portC & 0x10;
}

bool cpcTapeRuns(void) {
	return cpc.tapeFile && motor() && !M.tapeEnded;
}

static void tapeTo(uint32_t clock) {
	while (cpcTapeRuns() && M.tapeEdge <= clock) {
		uint32_t length;
		uint8_t level;
		enum ArqTapeEvent const event = arqTapeNext(cpc.tapeFile, &M.tape, false, &length, &level);
		M.tapeLevel = level;
		if (event == ARQ_TAPE_PULSE) {
			// The file counts 3.5 MHz clocks
			uint64_t const sevenths = (uint64_t) length * 8 + M.tapeRest;
			M.tapeEdge += (uint32_t) (sevenths / 7);
			M.tapeRest = (uint32_t) (sevenths % 7);
		} else if (event == ARQ_TAPE_END) {
			M.tapeEnded = 1;
		}
		// A stop in the file is for a machine that can't stop the tape itself
	}
}

// The 8255 gives the motor's relay a new level
static void motorTurned(bool before, uint32_t clock) {
	if (motor() && !before) {
		M.tapeEdge += clock;
	} else if (!motor() && before) {
		M.tapeEdge = M.tapeEdge > clock ? M.tapeEdge - clock : 0;
	}
}

void cpcRewindTape(void) {
	// The firmware lets the motor run two seconds before it listens. A cassette's blank leader lasts longer; a file
	// may start with its first tone
	arqTapeSeek(&M.tape, 0);
	M.tapeEdge = (motor() ? M.clock : 0) + 3 * CPC_HZ;
	M.tapeRest = M.tapeLevel = M.tapeEnded = 0;
}

void cpcInsertTape(struct ArqTape* tape) {
	cpc.tapeFile = tape;
	cpcRewindTape();
}

// --- The 8255 ---

// Its port C's top bits work the AY: 1 reads a register, 2 writes it, 3 chooses it
static void ayWorked(uint32_t clock) {
	unsigned const what = M.portC >> 6;
	if (what == 3) {
		// A number past the last chooses none
		M.ay.address = M.portA & 15;
	} else if (what == 2) {
		soundTo(clock);
		cpcAyStore(&M.ay, M.ay.address, M.portA);
	}
}

static uint8_t ppiRead(unsigned port, uint32_t clock) {
	switch (port) {
	case 0:
		if (!(M.ports & 0x10)) {
			return M.portA;
		}
		return M.portC >> 6 == 1 ? cpcAyLoad(&M.ay, M.ay.address) : 0xFF;
	case 1:
		// Made by Amstrad, for 50 Hz, with no printer and nothing on the expansion port's line; and the tape
		tapeTo(clock);
		return (uint8_t) (0x5E | M.crtc.vsync | M.tapeLevel << 7);
	case 2:
		return M.portC;
	default:
		// The ASIC's own 8255 isn't whole
		return cpcIsPlus(M.model) && !(M.ports & 0x10) ? 0 : 0xFF;
	}
}

static void ppiWrite(unsigned port, uint8_t value, uint32_t clock) {
	bool const before = motor();
	tapeTo(clock);
	if (port == 0) {
		M.portA = value;
	} else if (port == 2) {
		M.portC = value;
	} else if (port == 3) {
		if (value & 0x80) {
			// A new control byte clears the outputs
			M.ports = value;
			if (!cpcIsPlus(M.model)) {
				M.portA = M.portC = 0;
			}
		} else {
			unsigned const bit = value >> 1 & 7;
			M.portC = (uint8_t) ((M.portC & ~(1u << bit)) | (value & 1u) << bit);
		}
	}
	if (port != 1) {
		ayWorked(clock);
	}
	motorTurned(before, clock);
}

// --- The disk ---

static void diskTo(uint32_t clock) {
	if (clock > M.diskClock) {
		upd765Run(&M.disk, &cpc.drives, (clock - M.diskClock) * 250);
		M.diskClock = clock;
	}
}

void cpcInsertDisk(unsigned drive, struct ArqDisk* disk, unsigned side) {
	drive &= 1;
	cpc.drives.disk[drive] = disk;
	cpc.drives.side[drive] = side & 1;
	upd765Changed(&M.disk, &cpc.drives);
}

// --- Ports: each part has an address line of its own, low for it ---

static uint8_t portRead(uint16_t port, uint32_t clock) {
	uint8_t value = 0xFF;
	if (!(port & 0x4000)) {
		unsigned const which = port >> 8 & 3;
		value &= which == 2 ? mc6845Status(&M.crtc) : which == 3 ? mc6845Read(&M.crtc) : 0xFF;
	}
	if (!(port & 0x0800)) {
		value &= ppiRead(port >> 8 & 3, clock);
	}
	if (cpcHasDisk(M.model) && (port & 0x0580) == 0x0100) {
		diskTo(clock);
		value &= port & 1 ? upd765Read(&M.disk) : upd765Status(&M.disk);
	}
	return value;
}

static void gateArrayWrite(uint8_t value) {
	switch (value >> 6) {
	case 0:
		M.pen = value & 0x10 ? 16 : value & 15;
		break;
	case 1:
		M.inks[M.pen] = value & 31;
		if (cpcIsPlus(M.model)) {
			plusInk(M.pen, value & 31);
		} else {
			cpc.shown[M.pen] = cpc.palette[value & 31];
		}
		break;
	case 2:
		if (cpcIsPlus(M.model) && !M.plus.locked && value & 0x20) {
			M.plus.rom = value;
			M.control = M.control & 0x80 ? M.control : 0x80;
			map();
			break;
		}
		M.control = value;
		if (value & 0x10) {
			M.lines = 0;
			M.interrupt &= (uint8_t) ~IRQ_RASTER;
		}
		map();
	}
}

static void videoChipWrite(uint16_t port, uint8_t value) {
	if (port & 0x0100) {
		mc6845WriteFields(&M.crtc, value);
		return;
	}
	mc6845Address(&M.crtc, value);
	plusSequence(value);   // (another has nothing to unlock: cpcAskedForPlus)
}

bool cpcAskedForPlus(void) {
	bool const asked = !cpcIsPlus(M.model) && !M.plus.locked;
	M.plus.locked |= asked;
	return asked;
}

// The 6845s have a write as the CPU begins to ask for it, in its second T-state, and Amstrad's own video chips when it's over: OUT (C)
// waits between the two. The Plus's has it early too when the write is also to the upper ROM's select ("Amstrad CPC CRTC Compendium" by
// Longshot, 4.4.3 and 12.5)
static bool videoChipEarly(uint16_t port) {
	return M.crtc.type < MC6845_AMS40489 || (M.crtc.type == MC6845_AMS40489 && !(port & 0x2000));
}

static void portWrite(uint16_t port, uint8_t value, uint32_t clock) {
	if ((port & 0xC000) == 0x4000) {
		gateArrayWrite(value);
	}
	// The memory's own chip looks at A15 alone, not at A14 as the gate array does: a 128K game's loader goes
	// back to the first 64K with an OUT to port 00C0
	if (!(port & 0x8000) && value >= 0xC0) {
		M.banks = value;
		map();
	}
	if (!(port & 0x4200) && !videoChipEarly(port)) {
		videoChipWrite(port, value);
	}
	if (!(port & 0x2000)) {
		M.upper = value;
		map();
	}
	if (!(port & 0x0800)) {
		ppiWrite(port >> 8 & 3, value, clock);
	}
	if (cpcHasDisk(M.model) && !(port & 0x0480)) {
		diskTo(clock);
		if (!(port & 0x0100)) {
			upd765Motor(&M.disk, value & 1);
		} else if (port & 1) {
			upd765Write(&M.disk, &cpc.drives, value);
		}
	}
}

// --- The CPU ---

// The gate array holds WAIT down for three T-states of every four. The CPU looks at it in a memory access's
// second T-state and a port's third, so an access waits until that one falls on the fourth.
static inline void turn(unsigned clocks, unsigned phase) {
	M.clock += (phase - (M.clock - clocks)) & 3;
}

// An interrupt's acknowledge has two T-states of its own before the CPU looks at WAIT, so one that follows an
// instruction ending two into a microsecond starts there, and any other waits for that point.
static inline void acknowledge(unsigned clocks) {
	M.clock += ((2 - M.clock) & 3) + clocks;
}

static inline uint8_t memoryRead(uint16_t address, unsigned clocks) {
	turn(clocks, 0);
	const uint8_t* const page = readable[address >> 14];
	if (__builtin_expect(page == M.plus.page, 0)) {
		return plusRead(address);
	}
	return page[address & 0x3FFF];
}

uint8_t* cpcRamAt(int bank, uint16_t address) {
	if (bank >= 0) {
		return &M.ram[bank & 7][address & 0x3FFF];
	}
	uint8_t* const page = writable[address >> 14];
	return page == M.plus.page ? NULL : &page[address & 0x3FFF];
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	turn(3, 0);
	if (writable[address >> 14] < M.ram[4]) {
		videoTo(M.clock);
		if (writable[address >> 14] == M.plus.page) {
			plusWrite(address, value);
			return;
		}
	}
	writable[address >> 14][address & 0x3FFF] = value;
}

// The Plus's 8255 may be busy with a DMA list's write to the sound chip
static void ppiTurn(uint16_t port, bool sound) {
	if (cpcIsPlus(M.model) && !(port & 0x0800)) {
		M.clock += plusWait() * 4;
		videoTo(M.clock);
		plusWaited(sound);
	}
}

static uint8_t portIn(uint16_t port) {
	turn(4, 3);
	videoTo(M.clock);
	ppiTurn(port, false);
	return portRead(port, M.clock);
}

static void portOut(uint16_t port, uint8_t value) {
	if (!(port & 0x4200) && videoChipEarly(port)) {
		videoTo(M.clock - 3);
		videoChipWrite(port, value);
	}
	turn(4, 3);
	videoTo(M.clock);
	ppiTurn(port, (port >> 8 & 3) == 2 && value >> 6 == 2);
	portWrite(port, value, M.clock);
}

#define z80 M.cpu
#define Z80_STEP(n) (M.clock += (n))
#define Z80_ACKNOWLEDGE(n) acknowledge((n))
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

uint8_t cpcRam(uint16_t address) {
	return ramAt[address >> 14][address & 0x3FFF];
}

void cpcKey(unsigned key) {
	cpc.keys[key / 8] |= (uint8_t) (1u << key % 8);
}

enum { KEY_FRAMES = 3, START_FRAMES = 150 };

void cpcStartMedia(void) {
	char command[24] = "";
	if (cpc.drives.disk[0]) {
		cpcDiskCommand(cpc.drives.disk[0], cpc.drives.side[0], command);
	} else if (cpc.tapeFile) {
		// The firmware then asks for PLAY and any key: the RETURN that ends every command
		strcpy(command, cpcHasDisk(M.model) ? "|TAPE\rRUN\"\r" : "RUN\"\r");
	}
	// The Plus's cartridge may have a menu first, with BASIC on F1; without one that's a 1 to rub out
	snprintf(cpc.command, sizeof(cpc.command), "%s%s", command[0] && cpcIsPlus(M.model) ? "\2\3" : "", command);
	M.typing = cpc.command[0] != 0;
	M.typingFrames = START_FRAMES;
}

static void typeKey(char c) {
	if (c == 2 || c == 3) {
		cpcKey(c == 2 ? CPC_F1 : CPC_DEL);
		return;
	}
	// A French machine's keys aren't where a British one's are, so the firmware's own tables say which to press: what
	// each of the 80 gives by itself, and then with SHIFT. The first are the arrows' and the keypad's.
	static const uint8_t begins[6] = { 0xF0, 0xF3, 0xF1, 0x89, 0x86, 0x83 };
	enum { KEYS = 80, SIZE = 0x4000 };
	const uint8_t* const rom = cpcIsPlus(M.model) ? cpc.cartridge[0] : cpc.rom[0];
	unsigned at = 0;
	while (at <= SIZE - 2 * KEYS && memcmp(rom + at, begins, sizeof(begins))) {
		at++;
	}
	if (at > SIZE - 2 * KEYS) {
		return;
	}
	// Small letters do, and need no SHIFT
	uint8_t const wanted = (uint8_t) (c >= 'A' && c <= 'Z' ? c + 32 : c);
	for (unsigned i = 0; i < 2 * KEYS; i++) {
		if (rom[at + i] == wanted) {
			if (i >= KEYS) {
				cpcKey(CPC_SHIFT);
			}
			cpcKey(i % KEYS);
			return;
		}
	}
}

static void type(void) {
	if (!M.typing) {
		return;
	}
	unsigned const length = (unsigned) strlen(cpc.command);
	if (M.typingFrames > KEY_FRAMES) {
		M.typingFrames--;
	} else if (M.typingFrames) {
		// Held for some frames, then let go for as many
		typeKey(M.typing <= length ? cpc.command[M.typing - 1] : '\r');
		M.typingFrames--;
	} else if (M.typing++ > length) {
		M.typing = 0;
	} else {
		M.typingFrames = cpc.command[M.typing - 2] == 2 ? START_FRAMES : 2 * KEY_FRAMES;
	}
}

void cpcReset(void) {
	z80Reset();
	M.banks = M.upper = M.pen = 0;
	// The Plus starts with the RAM at the top, until either ROM register is first written: one cartridge calls before it
	// sets its stack, and another writes only the second register before it uses the ROM there. A written one has bit 7
	M.control = cpcIsPlus(M.model) ? 8 : 0;
	M.lines = M.afterSync = M.interrupt = 0;
	bool const before = motor();
	M.portA = M.portC = 0;
	motorTurned(before, M.clock);
	M.ports = 0x9B;
	plusReset();
	if (!cpcIsPlus(M.model)) {
		showInks();
	}
	M.typing = 0;
	cpcAyPower(&M.ay);
	upd765Motor(&M.disk, false);
	upd765Reset(&M.disk);
	map();
}

void cpcPower(unsigned model, unsigned crtcType) {
	memset(&M, 0, sizeof(M));
	M.model = model;
	M.soundClock = SLOT;
	makePens();
	resampleFilter(&filter, CPC_HZ / SLOT);
	z80Power(MOSFET_NMOS);
	mc6845Power(&M.crtc, cpcIsPlus(model) ? MC6845_AMS40489 : crtcType);
	cpcReset();
	// A disk stands wherever it last stopped. Not at its index hole, where the +3's isn't either: started there, one
	// disk's check always meets the firmware's two longest interrupts, which it only does at one place in ten.
	// Another's meets one at a place in twenty, 5 ms after this.
	M.disk.angle = 105000000;
	cpcRewindTape();
}

void cpcRunFrame(void) {
	cpc.soundFrames = 0;
	frameOver = false;
	type();
	while (!frameOver) {
		if (M.interrupt && z80Irq(cpcIsPlus(M.model) ? plusVector() : 0xFF)) {
			plusTaken();
			M.lines &= 31;
		}
		z80Instruction();
		videoTo(M.clock);
	}
	soundTo(M.clock);
	diskTo(M.clock);
	tapeTo(M.clock);
	// The next frame's clock starts from the microsecond this one ended in
	uint32_t const over = M.videoClock << 2;
	M.clock -= over;
	M.soundClock -= over;
	M.diskClock -= over;
	M.tapeEdge -= cpcTapeRuns() ? over : 0;
	M.videoClock = 0;
	M.frames++;
}

bool cpcLoaded(unsigned model) {
	if (M.model != model) {
		return false;
	}
	z80Loaded();
	mc6845Loaded(&M.crtc);
	cpcAyLoaded(&M.ay);
	resampleLoaded(&M.sound, &filter);
	M.ay.address &= 15;
	M.clock &= 0xFF;
	M.videoClock = 0;
	M.pen = M.pen > 16 ? 16 : M.pen;
	for (unsigned i = 0; i < 17; i++) {
		M.inks[i] &= 31;
	}
	M.mode &= 3;
	plusLoaded();
	if (!cpcIsPlus(model)) {
		showInks();
	}
	M.typing = M.typing > strlen(cpc.command) + 1 ? 0 : M.typing;
	M.lines %= 52;
	M.afterSync &= 3;
	M.beamX %= LINE_MOST;
	M.beamY %= FRAME_MOST;
	if (M.soundClock > M.clock + SLOT) {
		M.soundClock = M.clock + SLOT;
	}
	M.diskClock = M.diskClock > M.clock ? M.clock : M.diskClock;
	upd765Loaded(&M.disk, &cpc.drives);
	arqTapeLoaded(cpc.tapeFile, &M.tape);
	M.tapeLevel &= 1;
	M.tapeRest %= 7;
	map();
	return true;
}
