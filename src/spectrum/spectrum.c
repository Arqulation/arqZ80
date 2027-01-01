/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "spectrum.h"

#include <math.h>
#include <string.h>

struct Spec spec;
#define M spec.m

// --- The models ---

// The ULA's times, in T-states from the interrupt: the first of a frame's delayed accesses, one before the
// first byte of the picture is wanted; and how long the interrupt line is held.
struct Timing {
	uint32_t hz, line, lines, delays, interrupt;
};
// The +2A and +3's gate array delays the CPU to a pattern of its own, 4 T-states on from the 128's (delays is where
// its picture is counted from), and only when it uses memory.

static const struct Timing timings[SPEC_MODELS] = {
	[SPEC_16K] = { 3500000, 224, 312, 14335, 32 },
	[SPEC_48K] = { 3500000, 224, 312, 14335, 32 },
	[SPEC_128K] = { 3546900, 228, 311, 14361, 36 },
	[SPEC_PLUS2] = { 3546900, 228, 311, 14361, 36 },
	[SPEC_PLUS2A] = { 3546900, 228, 311, 14361, 32 },
	[SPEC_PLUS3] = { 3546900, 228, 311, 14361, 32 },
	[SPEC_TC2048] = { 3500000, 224, 312, 14335, 32 },
	[SPEC_TC2068] = { 3500000, 224, 312, 14335, 32 },
	[SPEC_TS2068] = { 3528000, 224, 262, 9168, 32 },
	// (Its first dot is 80 lines and 68 T-states after its interrupt starts)
	[SPEC_PENTAGON] = { 3500000, 224, 320, 17987, 36 },
};

static struct Timing t;
static uint32_t frameClocks;
static bool has128, plus3, hasAy, hasScld, hasDock, hasBeta;

unsigned specRoms(unsigned model, uint32_t crcs[4]) {
	static const uint32_t roms[SPEC_MODELS][4] = {
		[SPEC_16K] = { 0xDDEE531F }, [SPEC_48K] = { 0xDDEE531F }, [SPEC_128K] = { 0xE76799D2, 0xB96A36BE },
		[SPEC_PLUS2] = { 0x5D2E8C66, 0x98B1320B },
		[SPEC_PLUS2A] = { 0x17373DA2, 0xF1D1D99E, 0x3DBF351D, 0x04448EAA },
		[SPEC_PLUS3] = { 0x17373DA2, 0xF1D1D99E, 0x3DBF351D, 0x04448EAA },
		[SPEC_TC2048] = { 0xF1B5FA67 }, [SPEC_TC2068] = { 0xBF44EC3F, 0xAE16233A }, [SPEC_TS2068] = { 0xBF44EC3F, 0xAE16233A },
		[SPEC_PENTAGON] = { 0x124AD9E0, 0xB96A36BE, 0x10751ABA },
	};
	memcpy(crcs, roms[model], sizeof(roms[model]));
	return specHasPlus3(model) ? 4 : specHasBeta(model) ? 3 : specHas128(model) || specHasDock(model) ? 2 : 1;
}

uint32_t specHz(unsigned model) {
	return timings[model].hz;
}

uint32_t specFrameClocks(unsigned model) {
	return timings[model].line * timings[model].lines;
}

bool specHas128(unsigned model) {
	return (model >= SPEC_128K && model <= SPEC_PLUS3) || model == SPEC_PENTAGON;
}

bool specHasBeta(unsigned model) {
	return model == SPEC_PENTAGON;
}

bool specHasPlus3(unsigned model) {
	return model == SPEC_PLUS2A || model == SPEC_PLUS3;
}

bool specHasDock(unsigned model) {
	return model == SPEC_TC2068 || model == SPEC_TS2068;
}

bool specHasAy(unsigned model) {
	return specHas128(model) || specHasDock(model);
}

// --- Memory ---

// The longest instruction runs well under this many T-states past a frame's end, its delays included
enum { OVERRUN = 512, FRAME_MOST = 224 * 320 };

static uint8_t delays[FRAME_MOST + OVERRUN];  // how long the ULA holds an access that starts at each T-state
static uint8_t* readable[8];     // by 8K, as the Timex 2068s page it
static uint8_t* writable[8];
static bool delayed[8];
static const uint8_t* screen;     // the bank on show
static bool screenAt[8];          // where that bank is written
static unsigned bitmapAt;          // a Timex's screen: where its cells' bits are from the bank's start (0 or 2000),
static bool colourByLine;          // and whether each line of a cell has its own colours
static uint8_t nowhere[0x2000];   // takes what is written to ROM
static uint8_t nothing[0x2000];   // what's read where there's no memory

// A 16K has nothing above 7FFF: its bus reads FF there
static bool absent(uint16_t address) {
	return M.model == SPEC_16K && address >= 0x8000;
}

static void map(void) {
	bitmapAt = (M.scld & 7) == 1 ? 0x2000 : 0;
	colourByLine = M.scld & 2;
	unsigned const top = has128 ? M.paging & 7 : 0;
	uint8_t* banks[4] = { spec.rom[has128 ? (M.paging >> 4 & 1) | (plus3 ? M.paging3 >> 1 & 2 : 0) : 0], M.ram[5], M.ram[2], M.ram[top] };
	banks[0] = M.trdos ? spec.rom[2] : banks[0];
	bool const allRam = plus3 && (M.paging3 & 1);
	if (allRam) {
		// Memory everywhere, for CP/M
		static const uint8_t sets[4][4] = { { 0, 1, 2, 3 }, { 4, 5, 6, 7 }, { 4, 5, 6, 3 }, { 4, 7, 6, 3 } };
		for (unsigned i = 0; i < 4; i++) {
			banks[i] = M.ram[sets[M.paging3 >> 1 & 3][i]];
		}
	}
	for (unsigned i = 0; i < 4; i++) {
		bool const isRam = i || allRam;
		readable[i * 2] = banks[i], readable[i * 2 + 1] = banks[i] + 0x2000;
		writable[i * 2] = isRam ? banks[i] : nowhere, writable[i * 2 + 1] = isRam ? banks[i] + 0x2000 : nowhere;
		// The ULA shares the 48K's lower 16K and the 128K's odd banks with the CPU, the +3's gate array its upper four
		delayed[i * 2] = delayed[i * 2 + 1] = plus3 ? banks[i] >= M.ram[4] && banks[i] <= M.ram[7] : !hasBeta && (i == 1 || (i == 3 && has128 && (top & 1)));
	}
	screen = M.ram[has128 && (M.paging & 8) ? 7 : 5];
	for (unsigned i = 0; i < 4; i++) {
		screenAt[i * 2] = i && banks[i] == screen;
		screenAt[i * 2 + 1] = screenAt[i * 2] && hasScld;
	}
	for (unsigned i = 0; i < 8 && hasDock; i++) {
		if (M.chunks >> i & 1) {
			// The ROM that loads tapes, in every chunk, or the cartridge
			readable[i] = M.scld & 0x80 ? spec.rom[1] : spec.dockHas >> i & 1 ? spec.dock[i] : nothing;
			writable[i] = nowhere;
			delayed[i] = screenAt[i] = false;
		}
	}
}

uint8_t* specRamAt(int bank, uint16_t address) {
	if (bank >= 0 && has128 && address >= 0xC000) {
		return &M.ram[bank & 7][address & 0x3FFF];
	}
	uint8_t* const page = writable[address >> 13];
	return page == nowhere || absent(address) ? NULL : &page[address & 0x1FFF];
}

bool specInsertDock(const uint8_t* data, size_t size) {
	spec.dockHas = 0;
	if (!data) {
		return true;
	}
	// A .dck: which bank it is (0 the dock), what each chunk has (bit 1: bytes in the file), and those bytes
	size_t bytes = 0;
	for (unsigned i = 1; i < 9 && size > 9; i++) {
		bytes += data[i] & 2 ? 0x2000 : 0;
	}
	if (size % 0x2000 == 9 && !data[0] && bytes == size - 9) {
		const uint8_t* from = data + 9;
		for (unsigned i = 0; i < 8; i++) {
			if (data[i + 1] & 2) {
				memcpy(spec.dock[i], from, 0x2000);
				spec.dockHas |= (uint8_t) (1u << i);
				from += 0x2000;
			}
		}
		return true;
	}
	if (!size || size % 0x2000 || size > sizeof(spec.dock)) {
		return false;
	}
	// The bytes alone: one for BASIC says so in its second byte, and goes in the upper half
	unsigned const first = data[1] == 2 && size <= 0x8000 ? 4 : 0, count = (unsigned) (size / 0x2000);
	memcpy(spec.dock[first], data, size);
	spec.dockHas = (uint8_t) (((1u << count) - 1) << first);
	return true;
}

// --- The picture ---

static uint8_t flashing;
static uint64_t spread[256][2];   // a byte's 8 pixels as masks of 16 bits each

// The ULA fetches in groups of 8 T-states: a byte, its attribute, the next byte and its attribute, then
// nothing for 4. The first group's first byte comes 3 T-states after the first delay (the documented
// floating bus shows them there). Two steps to a byte, 64 a line.
enum { STEPS = 64, FIRST_FETCH = 3 };

static void drawCell(unsigned line, unsigned column, uint8_t bits, uint8_t attribute) {
	unsigned const bright = attribute >> 3 & 8;
	uint16_t const ink = spec.palette[bright | (attribute & 7)], paper = spec.palette[bright | (attribute >> 3 & 7)];
	bits ^= attribute & flashing ? 0xFF : 0;
	uint64_t const inks = ink * 0x0001000100010001ull, papers = paper * 0x0001000100010001ull;
	uint64_t const pixels[2] = { papers ^ ((inks ^ papers) & spread[bits][0]), papers ^ ((inks ^ papers) & spread[bits][1]) };
	memcpy(&spec.picture[(SPEC_BORDER + line) * SPEC_WIDTH + SPEC_BORDER + column * 8], pixels, sizeof(pixels));
}

// Where a cell's two bytes are, from the screen's start. A Timex has a second screen 8K on (mode 1), colours for each
// line of a cell there (2), or both as 512 dots a line (6): its second byte is then the next 8 dots.
static inline unsigned bitmapAddress(unsigned line, unsigned column) {
	return bitmapAt | (line & 0xC0) << 5 | (line & 7) << 8 | (line & 0x38) << 2 | column;
}

static inline unsigned colourAddress(unsigned line, unsigned column) {
	return colourByLine ? 0x2000 | bitmapAddress(line, column) : bitmapAt + 0x1800 + (line >> 3) * 32 + column;
}

static uint8_t wideCells[SPEC_SCREEN_HEIGHT][SPEC_SCREEN_WIDTH / 8];  // the cells of 512 dots this frame, 1 each

// The one ink of a screen of 512 dots; its paper, and the border, are the other colour
static unsigned wideInk(void) {
	return 8 | (M.scld >> 3 & 7);
}

static void drawWide(unsigned line, unsigned column, unsigned bits) {
	uint16_t const ink = spec.palette[wideInk()], paper = spec.palette[wideInk() ^ 7];
	uint16_t* const to = &spec.wide[((SPEC_BORDER + line) * SPEC_WIDTH + SPEC_BORDER + column * 8) * 2];
	for (unsigned i = 0; i < 16; i++) {
		to[i] = bits << i & 0x8000 ? ink : paper;
	}
	wideCells[line][column] = 1;
	spec.isWide = true;
}

// The rest of a picture with cells of 512 dots: the ones of 256, each dot twice
static void widen(void) {
	for (unsigned y = 0; y < SPEC_HEIGHT; y++) {
		for (unsigned x = 0; x < SPEC_WIDTH / 8; x++) {
			unsigned const line = y - SPEC_BORDER, column = x - SPEC_BORDER / 8;
			if (line < SPEC_SCREEN_HEIGHT && column < SPEC_SCREEN_WIDTH / 8 && wideCells[line][column]) {
				continue;
			}
			for (unsigned i = x * 8; i < x * 8 + 8; i++) {
				spec.wide[(y * SPEC_WIDTH + i) * 2] = spec.wide[(y * SPEC_WIDTH + i) * 2 + 1] = spec.picture[y * SPEC_WIDTH + i];
			}
		}
	}
	memset(wideCells, 0, sizeof(wideCells));
}

static void drawBytes(unsigned line, unsigned column, uint8_t bits, uint8_t second) {
	if (M.scld & 4) {
		drawWide(line, column, (unsigned) bits << 8 | second);
	} else {
		drawCell(line, column, bits, second);
	}
}

// Everything fetched before a clock, drawn
static void videoTo(uint32_t clock) {
	uint32_t const first = t.delays + FIRST_FETCH;
	uint32_t target = 0;
	if (clock > first) {
		uint32_t const since = clock - first, line = since / t.line, in = since % t.line;
		target = line >= SPEC_SCREEN_HEIGHT ? SPEC_SCREEN_HEIGHT * STEPS
			: line * STEPS + (in >= 128 ? STEPS : (in >> 3) * 4 + ((in & 7) < 4 ? in & 7 : 4));
	}
	uint32_t step = M.videoStep;
	if (step >= target) {
		return;
	}
	M.videoStep = target;
	if (spec.skipVideo) {
		// Only the byte a half-drawn cell needs
		if (target & 1) {
			M.bitmap = screen[bitmapAddress(target / STEPS, target % STEPS / 2)];
		}
		return;
	}
	if (step & 1) {
		unsigned const line = step / STEPS, column = step % STEPS / 2;
		drawBytes(line, column, M.bitmap, screen[colourAddress(line, column)]);
		step++;
	}
	for (; step + 2 <= target; step += 2) {
		unsigned const line = step / STEPS, column = step % STEPS / 2;
		drawBytes(line, column, screen[bitmapAddress(line, column)], screen[colourAddress(line, column)]);
	}
	if (step < target) {
		M.bitmap = screen[bitmapAddress(step / STEPS, step % STEPS / 2)];
	}
}

// The border, counted in T-states (2 dots each), 176 a line. Sinclair's and Amstrad's video chips show a new colour from
// the start of the four it comes in; the Pentagon's at once.
enum { DOTS = 2, CELLS = SPEC_WIDTH / DOTS };

static void borderTo(uint32_t clock) {
	// (Before the interrupt, for a 60 Hz picture)
	int32_t const first = (int32_t) (t.delays + (plus3 ? 4 : 1)) - SPEC_BORDER * (int32_t) t.line - SPEC_BORDER / DOTS;
	uint32_t target = 0;
	if ((int32_t) clock > first) {
		uint32_t const since = (uint32_t) ((int32_t) clock - first), line = since / t.line, in = since % t.line;
		uint32_t const cell = M.model == SPEC_PENTAGON ? in : in & ~3u;
		target = line >= SPEC_HEIGHT ? SPEC_HEIGHT * CELLS : line * CELLS + (cell < CELLS ? cell : CELLS);
	}
	uint32_t cell = M.borderCell;
	if (cell >= target) {
		return;
	}
	M.borderCell = target;
	if (spec.skipVideo) {
		return;
	}
	enum { LEFT = SPEC_BORDER / DOTS, RIGHT = LEFT + SPEC_SCREEN_WIDTH / DOTS };
	uint16_t const colour = spec.palette[M.scld & 4 ? wideInk() ^ 7 : M.border];
	while (cell < target) {
		// A run of it: to the line's end, or to the screen
		unsigned const line = cell / CELLS, x = cell % CELLS;
		bool const beside = line >= SPEC_BORDER && line < SPEC_BORDER + SPEC_SCREEN_HEIGHT;
		if (beside && x >= LEFT && x < RIGHT) {
			cell += RIGHT - x;
			continue;
		}
		uint32_t end = cell - x + (beside && x < LEFT ? LEFT : CELLS);
		end = end < target ? end : target;
		uint16_t* const to = &spec.picture[line * SPEC_WIDTH];
		for (unsigned i = x * DOTS; i < (x + end - cell) * DOTS; i++) {
			to[i] = colour;
		}
		cell = end;
	}
}

// What the ULA is fetching at a clock, which an unused port reads
static uint8_t floatingBus(uint32_t clock) {
	uint32_t const first = t.delays + FIRST_FETCH;
	if (clock < first) {
		return 0xFF;
	}
	uint32_t const line = (clock - first) / t.line, in = (clock - first) % t.line;
	if (line >= SPEC_SCREEN_HEIGHT || in >= 128 || (in & 4)) {
		return 0xFF;
	}
	unsigned const column = (in >> 3) * 2 + (in >> 1 & 1);
	return screen[in & 1 ? colourAddress(line, column) : bitmapAddress(line, column)];
}

// --- The sound ---

// The AY steps once every 16 T-states, so the sound is made in slots that long: the beeper's level averaged
// over each, and the AY's at its end. A windowed sinc then takes them down to 48,000 samples a second.
enum { SLOT = 16, PHASES = 64 };

#define AY8910_NAME(x) specAy##x
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "ay8910.inc"
#pragma GCC diagnostic pop

static int16_t fir[PHASES][SPEC_FIR_TAPS];

// GI's data sheet: each step 3 dB
static int16_t const ayLevels[16] = {
	0, 51, 73, 103, 145, 205, 290, 410, 580, 820, 1159, 1639, 2318, 3278, 4636, 6556,
};
// The voltages measured on port FE's output, by its bits 4 (the speaker) and 3 (the tape output), over the lowest
static int16_t const beeperLevels[4] = { 0, 760, 7400, 7680 };
enum { TAPE_LEVEL = 760 };

static void makeFilter(void) {
	// Cut off at 20 kHz, as part of the slots' rate, under a Blackman window
	double const cutoff = 20000.0 / (t.hz / (double) SLOT);
	for (int p = 0; p < PHASES; p++) {
		double taps[SPEC_FIR_TAPS], sum = 0;
		for (int i = 0; i < SPEC_FIR_TAPS; i++) {
			double const x = i - (SPEC_FIR_TAPS / 2 - 1) - p / (double) PHASES, w = (x + SPEC_FIR_TAPS / 2) / SPEC_FIR_TAPS;
			double const sinc = fabs(x) < 1e-9 ? 2 * cutoff : sin(2 * M_PI * cutoff * x) / (M_PI * x);
			taps[i] = sinc * (0.42 - 0.5 * cos(2 * M_PI * w) + 0.08 * cos(4 * M_PI * w));
			sum += taps[i];
		}
		for (int i = 0; i < SPEC_FIR_TAPS; i++) {
			fir[p][i] = (int16_t) lrint(taps[i] / sum * 32768);
		}
	}
}

static void slotDone(int beeper) {
	int left = spec.muted & 8 ? 0 : beeper, right = left;
	if (hasAy) {
		uint8_t level[3];
		specAyStep(&M.ay, level);
		int const a = spec.muted & 1 ? 0 : ayLevels[level[0]], b = spec.muted & 2 ? 0 : ayLevels[level[1]],
			c = spec.muted & 4 ? 0 : ayLevels[level[2]];
		// Stereo as fitted to the 128's AY: one channel each side, one in the middle
		int const middle = spec.stereo == 2 ? c : b, side = spec.stereo == 2 ? b : c;
		left += spec.stereo ? a + (middle >> 1) + (side >> 2) : (a + b + c) >> 1;
		right += spec.stereo ? side + (middle >> 1) + (a >> 2) : (a + b + c) >> 1;
	}
	// Each slot is kept twice, so that the filter always reads a straight run
	uint32_t const at = M.slotAt;
	M.slots[0][at] = M.slots[0][at + SPEC_FIR_TAPS] = (int16_t) left;
	M.slots[1][at] = M.slots[1][at + SPEC_FIR_TAPS] = (int16_t) right;
	M.slotAt = at + 1 == SPEC_FIR_TAPS ? 0 : at + 1;
	// The samples due: phase counts slots in 1/hz of a sample's length
	M.phase += SPEC_RATE * SLOT;
	if (M.phase < t.hz) {
		return;
	}
	M.phase -= t.hz;
	const int16_t* const taps = fir[(uint32_t) ((uint64_t) M.phase * PHASES / (SPEC_RATE * SLOT)) % PHASES];
	for (int side = 0; side < 2; side++) {
		const int16_t* const in = &M.slots[side][M.slotAt];
		int32_t sum = 0;
		for (int i = 0; i < SPEC_FIR_TAPS; i++) {
			sum += taps[SPEC_FIR_TAPS - 1 - i] * in[i];
		}
		// A DC blocker, as the output's capacitor: about 8 Hz
		int32_t const sample = sum >> 15;
		int32_t out = (sample - M.dcIn[side]) * 256 + M.dcOut[side];
		out -= out >> 10;
		M.dcIn[side] = sample;
		M.dcOut[side] = out;
		out >>= 8;
		if (spec.soundFrames < SPEC_SOUND_MOST) {
			spec.sound[spec.soundFrames * 2 + side] = (int16_t) (out < -32768 ? -32768 : out > 32767 ? 32767 : out);
		}
	}
	spec.soundFrames += spec.soundFrames < SPEC_SOUND_MOST;
}

static void soundTo(uint32_t clock) {
	int const level = beeperLevels[M.ear] + (M.tapePlaying && spec.tapeSound && M.tapeLevel ? TAPE_LEVEL : 0);
	while (M.soundClock < clock) {
		uint32_t const end = clock < M.slotEnd ? clock : M.slotEnd;
		M.slotSum += level * (int32_t) (end - M.soundClock);
		M.soundClock = end;
		if (end == M.slotEnd) {
			slotDone(M.slotSum / SLOT);
			M.slotSum = 0;
			M.slotEnd += SLOT;
		}
	}
}

void specAyWrite(unsigned reg, uint8_t value) {
	specAyStore(&M.ay, (int) reg, value);
}

// --- The tape ---

void specPlayTape(bool play) {
	if (play && !M.tapePlaying && spec.tapeFile && M.tape.block < spec.tapeFile->count) {
		M.tapePlaying = 1;
		M.tapeStarted = M.tape.block;
		M.tapeEdge = M.clock;
		M.tapeIdle = 0;
		M.tapeUnread = 0;
	} else if (!play) {
		M.tapePlaying = 0;
		M.tapeByHand = 0;
	}
}

void specRewindTape(void) {
	specPlayTape(false);
	arqTapeSeek(&M.tape, 0);
}

static void tapeTo(uint32_t clock) {
	while (M.tapePlaying && M.tapeEdge <= clock) {
		uint32_t length;
		uint8_t level;
		if (spec.tapeSound) {
			soundTo(M.tapeEdge < M.soundClock ? M.soundClock : M.tapeEdge);
		}
		enum ArqTapeEvent const event = arqTapeNext(spec.tapeFile, &M.tape, !has128, &length, &level);
		M.tapeLevel = level;
		if (event == ARQ_TAPE_PULSE) {
			M.tapeEdge += length;
		} else {
			specPlayTape(false);
		}
	}
}

// A loader waits for the tape's edges in a loop that reads port FE every few dozen T-states and counts in a
// register, with interrupts off, since one would spoil its timing. A loop that waits for a key reads as often, but
// counts nothing, leaves them on, or goes from one row of keys to the next. So: this many reads that close, a register pair changed at each, start the tape. The ROM's loop gives up after 100 without an edge and starts again
// some 400 T-states later, so a gap that short keeps the count. Speedlock's gives up after 256 and waits longer.
enum { LISTEN_ROW = 0x7F, POLL_GAP = 160, ROUND_GAP = 1000, POLLS = 200, IDLE_FRAMES = 100 };

static void tapePolled(uint32_t clock, uint8_t row) {
	uint32_t const hash = (uint32_t) M.cpu.bc.word << 16 ^ (uint32_t) M.cpu.de.word << 8 ^ M.cpu.hl.word;
	uint32_t const gap = clock - M.pollClock;
	uint8_t const was = (uint8_t) ~M.pollRow, now = (uint8_t) ~row;
	bool const scanning = was != now && was && now && !(was & (was - 1)) && !(now & (now - 1));  // one row, then another
	bool const changed = hash != M.polledHash && !scanning, counting = changed && !M.cpu.iff1;
	M.pollRow = row;
	M.pollClock = clock;
	M.polledHash = hash;
	M.polls = !counting || gap >= ROUND_GAP ? 0 : M.polls + (gap < POLL_GAP);
	if (M.polls >= POLLS) {
		M.tapeIdle = 0;
		M.tapeUnread = 0;
		M.polls = POLLS;
		specPlayTape(true);
	}
	// Speedlock's decrypting listens for a tone on the tape now and then, with interrupts on, and resets the machine if
	// there's none. A game may well wait for a key that way, so it doesn't start the tape, only keeps it playing.
	M.listens = !changed || row != LISTEN_ROW || gap >= POLL_GAP ? 0 : M.listens + 1;
	if (M.listens >= POLLS && M.tapePlaying) {
		M.tapeIdle = 0;
		M.tapeUnread = 0;
	}
}

// Once a frame: a tape no loader has read for two seconds stops (the ROM's leaves it for one after the first edge). If it hadn't come to a block's bytes, it goes
// back to the block's start, so that a tape started by mistake loses nothing.
static void tapeWatch(void) {
	if (!M.tapePlaying || M.tapeByHand || M.tapeIdle++ < IDLE_FRAMES) {
		return;
	}
	bool const before = !M.tape.byte && M.tape.block < spec.tapeFile->count;
	specPlayTape(false);
	arqTapeSeek(&M.tape, M.tapeUnread ? M.tapeStarted : before ? M.tape.block : M.tape.block + 1);
}

// The tone Speedlock's decrypting listens for comes straight after what the ROM loads, which leaves a real tape
// playing: a loop round a pure tone.
static bool toneFollows(uint32_t block) {
	const struct ArqTape* const file = spec.tapeFile;
	uint32_t const next = arqTapePlays(file, block);
	bool loop = false;
	for (uint32_t i = block; i < next; i++) {
		loop |= file->blocks[i].kind == ARQ_TAPE_LOOP;
	}
	return loop && next < file->count && file->blocks[next].kind == ARQ_TAPE_DATA && !file->blocks[next].size;
}

// --- The disk ---

static void diskTo(uint32_t clock) {
	if (clock <= M.diskClock) {
		return;
	}
	uint64_t const time = (uint64_t) (clock - M.diskClock) * 1000000000 + M.diskRest;
	M.diskClock = clock;
	M.diskRest = (uint32_t) (time % t.hz);
	if (hasBeta) {
		wd179xRun(&M.beta, &spec.betaDrives, (uint32_t) (time / t.hz));
		wd179xMotor(&M.beta, M.beta.head);
		return;
	}
	upd765Run(&M.disk, &spec.drives, (uint32_t) (time / t.hz));
}

void specInsertDisk(unsigned drive, struct ArqDisk* disk, unsigned side) {
	drive &= 1;
	spec.drives.disk[drive] = disk;
	spec.drives.side[drive] = side & 1;
	spec.betaDrives.disk[drive] = disk;
	upd765Changed(&M.disk, &spec.drives);
	wd179xChanged(&M.beta);
}

// The Beta Disk's ports, there only while its ROM is: the controller's four, and one of its own. The chip's head-load
// pin turns the motor, and says the drive is ready.
static uint8_t betaRead(uint16_t port, uint32_t clock) {
	diskTo(clock);
	if (port & 0x80) {
		return (uint8_t) (0x3F | (wd179xDrq(&M.beta) ? 0x40 : 0) | (wd179xIntrq(&M.beta) ? 0x80 : 0));
	}
	return wd179xRead(&M.beta, &spec.betaDrives, port >> 5 & 3);
}

static void betaWrite(uint16_t port, uint8_t value, uint32_t clock) {
	diskTo(clock);
	if (port & 0x80) {
		wd179xSelect(&M.beta, value & 3, value & 0x10 ? 0 : 1);
		if (!(value & 4)) {
			wd179xReset(&M.beta, &spec.betaDrives);
		}
	} else {
		wd179xWrite(&M.beta, &spec.betaDrives, port >> 5 & 3, value);
	}
	wd179xMotor(&M.beta, M.beta.head);
}

// TR-DOS's ROM comes in when the 48 BASIC's would run at 3Dxx, and goes when anything runs outside the ROM
static inline void betaPage(void) {
	bool const in = M.trdos ? M.cpu.pc < 0x4000 : M.cpu.pc >> 8 == 0x3D && (M.paging & 0x10);
	if (in != M.trdos) {
		M.trdos = in;
		map();
	}
}

void specPageTrdos(bool in) {
	M.trdos = in && hasBeta;
	map();
}

// --- Ports ---

static uint8_t keyboard(uint8_t high) {
	uint8_t held = 0;
	for (unsigned row = 0; row < 8; row++) {
		held |= high >> row & 1 ? 0 : spec.keys[row];
	}
	return (uint8_t) ~held & 0x1F;
}

void specPage(uint8_t value) {
	if (has128) {
		M.paging = value;
	}
	map();
}

static void pagingWrite(uint8_t value, uint32_t clock) {
	if (M.paging & 0x20) {
		return;
	}
	if ((M.paging ^ value) & 8) {
		videoTo(clock);
	}
	specPage(value);
}

// A 2068's own ports, which it knows by the whole low byte
static bool dockRead(uint8_t port, uint8_t high, uint8_t* value) {
	if (port == 0xF4) {
		*value = M.chunks;
		return true;
	}
	if (port != 0xF5 && port != 0xF6) {
		return false;
	}
	*value = specAyLoad(&M.ay, M.ay.address);
	if (M.ay.address == 14 && !(specAyLoad(&M.ay, 7) & 0x40)) {
		// The joysticks are on the AY's port, each asked for by a bit of the address: up, down, left, right and fire, low
		*value = 0xFF;
		for (unsigned i = 0; i < 2; i++) {
			uint8_t const k = high >> i & 1 ? spec.sticks[i] : 0;
			*value &= (uint8_t) ~((k & SPEC_KEMPSTON_UP ? 1 : 0) | (k & SPEC_KEMPSTON_DOWN ? 2 : 0) | (k & SPEC_KEMPSTON_LEFT ? 4 : 0) |
				(k & SPEC_KEMPSTON_RIGHT ? 8 : 0) | (k & SPEC_KEMPSTON_FIRE ? 0x80 : 0));
		}
	}
	return true;
}

static uint8_t portRead(uint16_t port, uint32_t clock) {
	uint8_t own;
	if (hasDock && dockRead((uint8_t) port, (uint8_t) (port >> 8), &own)) {
		return own;
	}
	if (hasScld && (port & 0xFF) == 0xFF) {
		return M.scld;
	}
	if (!(port & 1)) {
		uint8_t ear;
		if (spec.tapeFile) {
			tapePolled(clock, (uint8_t) (port >> 8));
		}
		if (M.tapePlaying) {
			tapeTo(clock);
			ear = M.tapeLevel;
		} else {
			// With no signal in, the output leaks back: the speaker's bit, and the tape's too on an issue 2
			ear = !plus3 && (M.ear & 2 || (spec.issue2 && !has128 && (M.ear & 1)));
		}
		return (uint8_t) (0xA0 | keyboard(port >> 8) | ear << 6);
	}
	if (M.trdos && ((port & 0x83) == 3 || (port & 0x83) == 0x83)) {
		return betaRead(port, clock);
	}
	if (spec.hasKempston && !(port & 0xE0)) {
		return spec.kempston;
	}
	if (has128 && (port & 0xC002) == 0xC000) {
		return specAyLoad(&M.ay, M.ay.address);
	}
	if (plus3) {
		if ((port & 0xC002) == 0x8000) {
			return specAyLoad(&M.ay, M.ay.address); // the gate array answers here too
		}
		if (M.model == SPEC_PLUS3 && (port & 0xE002) == 0x2000) {
			diskTo(clock);
			return port & 0x1000 ? upd765Read(&M.disk) : upd765Status(&M.disk);
		}
		return 0xFF;
	}
	if (hasScld || hasBeta) {
		return 0xFF;
	}
	uint8_t const value = floatingBus(clock);
	if (has128 && !(port & 0x8002)) {
		pagingWrite(value, clock); // the 128's paging latch doesn't look at which way the CPU is going
	}
	return value;
}

void specPage3(uint8_t value) {
	if (plus3) {
		M.paging3 = value;
		upd765Motor(&M.disk, value & 8);
	}
	map();
}

static void portWrite(uint16_t port, uint8_t value, uint32_t clock) {
	if (hasScld && (port & 0xFF) == 0xFF) {
		videoTo(clock);
		borderTo(clock);
		M.scld = value;
		map();
		return;
	}
	if (hasDock && (port & 0xFF) >= 0xF4 && (port & 0xFF) <= 0xF6) {
		if ((port & 0xFF) == 0xF4) {
			M.chunks = value;
			map();
		} else if ((port & 0xFF) == 0xF5) {
			M.ay.address = value & 15;
		} else {
			soundTo(clock);
			specAyStore(&M.ay, M.ay.address, value);
		}
		return;
	}
	if (!(port & 1)) {
		if (M.border != (value & 7)) {
			borderTo(clock);
			M.border = value & 7;
		}
		uint8_t const ear = value >> 3 & 3;
		if (M.ear != ear) {
			soundTo(clock);
			M.ear = ear;
		}
	}
	if (!has128) {
		return;
	}
	if (M.trdos && (port & 3) == 3) {
		betaWrite(port, value, clock);
		return;
	}
	if (plus3 && (port & 0xF002) == 0x1000) {
		// Bit 3, the motor, isn't locked with the rest
		diskTo(clock);
		specPage3(M.paging & 0x20 ? (uint8_t) ((M.paging3 & ~8) | (value & 8)) : value);
	} else if (plus3 && (port & 0xF002) == 0x3000 && M.model == SPEC_PLUS3) {
		diskTo(clock);
		upd765Write(&M.disk, &spec.drives, value);
	}
	if (plus3 ? (port & 0xC002) == 0x4000 : !(port & 0x8002)) {
		pagingWrite(value, clock);
	}
	if ((port & 0xC002) == 0xC000) {
		M.ay.address = value & 15;
	} else if ((port & 0xC002) == 0x8000) {
		soundTo(clock);
		specAyStore(&M.ay, M.ay.address, value);
	}
}

// --- The CPU ---

// Z80_STEP has already counted an access's clocks when its macro runs, so a delay is looked up for the
// T-state it started at and added after.
static inline uint8_t memoryRead(uint16_t address, unsigned clocks) {
	unsigned const page = address >> 13;
	if (delayed[page]) {
		M.clock += delays[M.clock - clocks];
	}
	return absent(address) ? 0xFF : readable[page][address & 0x1FFF];
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	unsigned const page = address >> 13, in = address & 0x1FFF;
	if (delayed[page]) {
		M.clock += delays[M.clock - 3];
	}
	if (screenAt[page] && in < 0x1B00) {
		videoTo(M.clock);
	}
	if (!absent(address)) {
		writable[page][in] = value;
	}
}

static inline void internal(unsigned clocks, uint16_t address) {
	if (delayed[address >> 13] && !plus3) {
		while (clocks--) {
			M.clock += delays[M.clock] + 1u;
		}
	} else {
		M.clock += clocks;
	}
}

// A port's 4 T-states: the ULA delays them by the address's high byte, as memory's, and its own port's by
// the last three. The write is made after the first of them, the read before the last ends.
static inline uint32_t portStart(uint16_t port) {
	M.clock -= 4;
	if (delayed[port >> 13] && !plus3) {
		M.clock += delays[M.clock];
	}
	return ++M.clock;
}

static inline void portEnd(uint16_t port) {
	if (plus3) {
		M.clock += 3;
	} else if (hasDock ? (port & 0xFF) == 0xFE : !(port & 1)) {
		M.clock += delays[M.clock] + 3u;
	} else if (delayed[port >> 13]) {
		for (int i = 0; i < 3; i++) {
			M.clock += delays[M.clock] + 1u;
		}
	} else {
		M.clock += 3;
	}
}

static uint8_t portIn(uint16_t port) {
	portStart(port);
	portEnd(port);
	return portRead(port, M.clock - 1);
}

static void portOut(uint16_t port, uint8_t value) {
	uint32_t const clock = portStart(port);
	portEnd(port);
	portWrite(port, value, clock);
}

#define z80 M.cpu
#define Z80_STEP(n) (M.clock += (n))
#define Z80_INTERNAL(n, address) internal((n), (address))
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

// --- Loading at once ---

// The ROM's LD-BYTES has the byte that says header or data in A', whether to load or verify in F''s carry, the
// address in IX and the length in DE by the time it looks for the first edge, at 056C. From there on this does
// its work with the tape's next block, and returns as it would.
// The 2068s have the same code in their second ROM, at 0112.
enum { LD_START = 0x056C, LD_START_2068 = 0x0112 };
enum { LOADED_KEYS_OFF = 10, TYPED_KEYS_OFF = 50, CHANGE_FRAMES = 500 };  // frames

static uint16_t loaderAt;

static inline bool atLoader(void) {
	return M.cpu.pc == loaderAt && (!hasDock || readable[0] == spec.rom[1]);
}

static void poke(uint16_t address, uint8_t value) {
	unsigned const page = address >> 13;
	if (screenAt[page] && (address & 0x1FFF) < 0x1B00) {
		videoTo(M.clock);
	}
	if (!absent(address)) {
		writable[page][address & 0x1FFF] = value;
	}
}

static uint8_t peek(uint16_t address) {
	return absent(address) ? 0xFF : readable[address >> 13][address & 0x1FFF];
}

static bool loadBlock(void) {
	const struct ArqTape* const file = spec.tapeFile;
	if (M.tapePlaying || !file || M.trdos || (has128 && !(M.paging & 0x10)) || (plus3 && (M.paging3 & 5) != 4) || readable[0][M.cpu.pc] != 0xCD) {
		return false;
	}
	uint32_t const block = arqTapePlays(file, M.tape.block);
	if (block == file->count) {
		// At the tape's end it's wound back, for a game whose later parts want the first again. One of several is left for
		// a while first: the game may be asking for the next.
		if (M.tape.block && spec.otherTapes) {
			M.tapeEnded = M.tapeEnded ? M.tapeEnded : (uint16_t) (M.frames | 1);
			if ((uint16_t) (M.frames + 1 - M.tapeEnded) <= CHANGE_FRAMES) {
				return false;
			}
		}
		if (M.tape.block) {
			M.tapeEnded = 0;
			arqTapeSeek(&M.tape, 0);
			return loadBlock();
		}
		return false;
	}
	const struct ArqTapeBlock* const b = &file->blocks[block];
	if (!arqTapeStandard(b)) {
		return false;
	}
	arqTapeSeek(&M.tape, block + 1);
	M.tapeEnded = 0;
	M.keysOff = M.keysOff > LOADED_KEYS_OFF ? M.keysOff : LOADED_KEYS_OFF;
	const uint8_t* const bytes = file->file + b->at;
	uint8_t const flag = M.cpu.af_.byte.hi;
	bool const load = M.cpu.af_.byte.lo & 1;
	// (Z' is reset for the first byte, which is compared with the kind asked for. A loader of a program's own that comes in
	// after that, with Z' set, gets any block, and that byte with the rest.)
	bool const any = M.cpu.af_.byte.lo & 0x40;
	uint8_t parity = any ? 0 : bytes[0], last = bytes[0];
	uint16_t ix = M.cpu.ix.word, left = M.cpu.de.word;
	bool good = false;
	if (any || bytes[0] == flag) {
		uint32_t at = !any;
		bool same = true;
		while (left && at < b->size && same) {
			last = bytes[at++];
			parity ^= last;
			if (load) {
				poke(ix, last);
			} else {
				same = peek(ix) == last;
			}
			if (same) {
				ix++;
				left--;
			}
		}
		if (!left && at < b->size) {
			last = bytes[at];
			parity ^= last;
			good = !parity;
		}
	}
	if (any || bytes[0] == flag) {
		// The ROM leaves Z' set after the first byte, and such a loader counts on it
		M.cpu.af_.byte.lo = 0x44 | (load ? 1 : 0);
	}
	M.cpu.ix.word = ix;
	M.cpu.de.word = left;
	M.cpu.hl.byte.hi = parity;
	M.cpu.hl.byte.lo = last;
	M.cpu.bc.byte.hi = 0xB0;
	M.cpu.af.word = (uint16_t) (parity << 8 | (good ? 1 : 0));
	M.cpu.cf = good, M.cpu.zf = 0, M.cpu.nf = 1, M.cpu.pf = 0, M.cpu.sf = 0, M.cpu.hf = 0;
	M.cpu.pc = (uint16_t) (peek(M.cpu.sp) | peek((uint16_t) (M.cpu.sp + 1)) << 8);
	M.cpu.sp = (uint16_t) (M.cpu.sp + 2);
	if ((hasDock || has128) && M.clock < frameClocks) {
		// Going back to BASIC, a 2068's ROM has the empty dock at 0038 for a moment with interrupts on, and some 128K games
		// have such a moment of their own as they start. An interrupt there is a crash. A tape ends at any time, and rarely
		// meets one; this ends at the same time always, so it goes back at a frame's start, far from the next.
		M.clock = frameClocks;
	}
	if (toneFollows(block + 1)) {
		specPlayTape(true);
		M.tapeUnread = 1;
	}
	return true;
}

void specInsertTape(struct ArqTape* tape) {
	specPlayTape(false);
	spec.tapeFile = tape;
	M.tapeEnded = 0;
	arqTapeSeek(&M.tape, 0);
}

// --- Typing ---

// What loads a tape, a key (and the one held with it) at a time; NO_KEY for none
enum { NO_KEY = 0xFF, KEY_FRAMES = 5 };
static const uint8_t typed48[][2] = {
	{ SPEC_J, NO_KEY }, { SPEC_P, SPEC_SYMBOL }, { SPEC_P, SPEC_SYMBOL }, { SPEC_ENTER, NO_KEY },
};
static const uint8_t typed128[][2] = { { SPEC_ENTER, NO_KEY } };

// Whether the 128's menu is what keys would be typed at now
static bool atMenu(void) {
	return has128 && !(M.paging & 0x10) && !M.trdos;
}

// How many keys are typed, and the nth of them from 1. A program's name goes in +3 BASIC, the menu's second line.
static const char loadWord[] = "LOAD \"";
// The Pentagon's TR-DOS is the menu's fifth line: four downs and ENTER. Its own prompt takes RUN and the program's name, and tells small letters
// from capitals.
enum { AT_TRDOS = 2, TRDOS_KEYS = 5 };

bool specCharKey(char c, uint8_t key[2]) {
	static const char plain[] = "\1zxcvasdfgqwert1234509876poiuy\1lkjh \1mnb";    // by SpecKey
	static const char symbols[] = "\1:\1?/\1\1\1\1\1\1\1\1<>!@#$%_)('&\";\1\1\1\1=+-^\1\1.,*";
	char const small = c >= 'A' && c <= 'Z' ? (char) (c + 32) : c;
	const char* const at = c > 1 ? strchr(plain, small) : NULL;
	const char* const symbol = c > 1 ? strchr(symbols, c) : NULL;
	key[0] = (uint8_t) (at ? at - plain : symbol ? symbol - symbols : SPEC_SPACE);
	key[1] = at ? (small != c ? SPEC_CAPS : NO_KEY) : symbol ? SPEC_SYMBOL : NO_KEY;
	return at || symbol;
}

// A tape without a program in BASIC, whose first file is bytes: LOAD "" passes over those for ever, and its instructions
// say LOAD "" CODE
static bool tapeIsCode(void) {
	const struct ArqTape* const file = spec.tapeFile;
	int first = -1;
	for (uint32_t i = 0; file && i < file->count; i++) {
		const struct ArqTapeBlock* const b = &file->blocks[i];
		if (b->kind == ARQ_TAPE_DATA && b->size == 19 && !file->file[b->at]) {
			int const kind = file->file[b->at + 1];
			if (!kind) {
				return false;  // whatever its speed
			}
			first = first < 0 && arqTapeStandard(b) ? kind : first;
		}
	}
	return first == 3;
}

static unsigned typedKeys(void) {
	if (M.typingAtMenu == AT_TRDOS) {
		return TRDOS_KEYS + (spec.program[0] ? 2 + (unsigned) strlen(spec.program) + 2 : 0);
	}
	return spec.program[0] ? 2 + (unsigned) (sizeof(loadWord) - 1 + strlen(spec.program)) + 2 : M.typingAtMenu ? 1 : tapeIsCode() ? 6 : 4;
}

static void typedKey(unsigned n, uint8_t key[2]) {
	key[1] = NO_KEY;
	if (M.typingAtMenu == AT_TRDOS) {
		unsigned const at = n - TRDOS_KEYS - 1, length = (unsigned) strlen(spec.program);  // from 0, its RUN
		if (n < TRDOS_KEYS) {
			key[0] = SPEC_6, key[1] = SPEC_CAPS;
		} else if (n == TRDOS_KEYS || at == length + 3) {
			key[0] = SPEC_ENTER;
		} else if (!at) {
			key[0] = SPEC_R;
		} else {
			specCharKey(at == 1 || at == length + 2 ? '"' : spec.program[at - 2], key);
		}
		return;
	}
	if (!spec.program[0]) {
		static const uint8_t code[3][2] = { { SPEC_CAPS, SPEC_SYMBOL }, { SPEC_I, NO_KEY }, { SPEC_ENTER, NO_KEY } };
		memcpy(key, M.typingAtMenu ? typed128[0] : n > 3 && tapeIsCode() ? code[(n - 4) % 3] : typed48[(n - 1) & 3], 2);
		return;
	}
	unsigned const word = sizeof(loadWord) - 1, name = (unsigned) strlen(spec.program);
	if (n == 1) {
		key[0] = SPEC_6, key[1] = SPEC_CAPS;
		return;
	}
	if (n == 2 || n >= 3 + word + name + 1) {
		key[0] = SPEC_ENTER;
		return;
	}
	n -= 3;
	char const c = n < word ? loadWord[n] : n < word + name ? spec.program[n - word] : '"';
	static const char keys[] = "\1ZXCVASDFGQWERT1234509876POIUY\1LKJH\1\1MNB";
	const char* const at = strchr(keys, c >= 'a' && c <= 'z' ? c - 32 : c);
	key[0] = c == ' ' ? SPEC_SPACE : c == '"' ? SPEC_P : c == '.' ? SPEC_M : c == '-' ? SPEC_J : at ? (uint8_t) (at - keys) : SPEC_SPACE;
	key[1] = c == '"' || c == '.' || c == '-' ? SPEC_SYMBOL : NO_KEY;
}

void specLoadTape(bool in48) {
	spec.program[0] = 0;
	in48 |= tapeIsCode() && !spec.drives.disk[0];
	if (plus3 && !in48 && spec.drives.disk[0]) {
		specDiskProgram(spec.drives.disk[0], spec.drives.side[0], spec.program);
	}
	if (has128 && in48) {
		M.paging = 0x10;
		M.paging3 = 4;
		map();
	}
	M.typing = 1;
	M.typingAtMenu = atMenu();
	// The RAM test and the start of BASIC take about a second and a half, and the +3 looks for its drives after that
	// (the 2068s look for a cartridge first, and the 60 Hz one has shorter frames)
	if (hasBeta && spec.betaDrives.disk[0]) {
		specTrdosProgram(spec.betaDrives.disk[0], spec.program);
		M.typingAtMenu = AT_TRDOS;
	}
	M.typingFrames = hasDock ? 160 : !atMenu() ? 100 : plus3 ? 300 : 130;
}

void specKey(unsigned key) {
	spec.keys[key / 5] |= (uint8_t) (1u << key % 5);
}

static void type(void) {
	if (M.keysOff) {
		M.keysOff--;
		memset(spec.keys, 0, sizeof(spec.keys));
	}
	if (!M.typing) {
		return;
	}
	if (M.typingFrames > KEY_FRAMES) {
		M.typingFrames--;
		return;
	}
	// Held for some frames, then let go for as many
	if (M.typingFrames) {
		uint8_t keys[2];
		typedKey(M.typing, keys);
		specKey(keys[0]);
		if (keys[1] != NO_KEY) {
			specKey(keys[1]);
		}
		M.typingFrames--;
	} else if (M.typing++ >= typedKeys()) {
		M.typing = 0;
		M.keysOff = TYPED_KEYS_OFF;
	} else {
		// +3 BASIC takes a moment to come up
		// (and TR-DOS more, looking for its drives)
		M.typingFrames = M.typingAtMenu == AT_TRDOS ? (M.typing == TRDOS_KEYS + 1 ? 340 : 2 * KEY_FRAMES) : spec.program[0] && M.typing == 3 ? 60 : 2 * KEY_FRAMES;
	}
}

// --- The machine ---

static void setUp(unsigned model) {
	t = timings[model];
	frameClocks = t.line * t.lines;
	has128 = specHas128(model);
	plus3 = specHasPlus3(model);
	hasAy = specHasAy(model);
	hasScld = model >= SPEC_TC2048 && model <= SPEC_TS2068;
	hasBeta = specHasBeta(model);
	hasDock = specHasDock(model);
	loaderAt = hasDock ? LD_START_2068 : LD_START;
	memset(nothing, 0xFF, sizeof(nothing));
	static const uint8_t patterns[2][8] = { { 6, 5, 4, 3, 2, 1, 0, 0 }, { 1, 0, 7, 6, 5, 4, 3, 2 } };
	const uint8_t* const pattern = patterns[plus3];
	memset(delays, 0, sizeof(delays));
	for (unsigned line = 0; line < SPEC_SCREEN_HEIGHT && !hasBeta; line++) {
		for (unsigned i = 0; i < 128; i++) {
			delays[t.delays + (plus3 ? 4 : 0) + line * t.line + i] = pattern[i & 7];
		}
	}
	for (unsigned byte = 0; byte < 256; byte++) {
		uint16_t pixels[8];
		for (unsigned i = 0; i < 8; i++) {
			pixels[i] = byte << i & 0x80 ? 0xFFFF : 0;
		}
		memcpy(spread[byte], pixels, sizeof(pixels));
	}
	makeFilter();
	map();
}

static void startFrame(void) {
	M.videoStep = M.borderCell = 0;
	flashing = M.frames & 16 ? 0x80 : 0;
}

void specPower(unsigned model) {
	memset(&M, 0, sizeof(M));
	M.model = model;
	M.slotEnd = SLOT;
	M.border = 7;
	setUp(model);
	z80Power(MOSFET_NMOS);
	specAyPower(&M.ay);
	upd765Reset(&M.disk);
	// The disk is somewhere in its turn when the power comes on. Not at its start, in step with the picture: programs
	// that page memory or copy over the ROM's variables with interrupts on would then always have one at the same wrong moment.
	M.disk.angle = 110000000;
	M.beta.angle = M.disk.angle;
	wd179xReset(&M.beta, &spec.betaDrives);
	startFrame();
}

void specReset(void) {
	z80Reset();
	M.paging = 0;
	M.paging3 = 0;
	M.scld = M.chunks = 0;
	M.trdos = 0;
	wd179xReset(&M.beta, &spec.betaDrives);
	upd765Motor(&M.disk, false);
	upd765Reset(&M.disk);
	M.typing = 0;
	M.polls = M.listens = 0;
	specPlayTape(false);
	soundTo(M.clock);
	specAyPower(&M.ay);
	map();
}

void specRunFrame(void) {
	spec.isWide = false;
	spec.soundFrames = 0;
	type();
	while (M.clock < frameClocks) {
		if (M.clock < t.interrupt && !(M.scld & 0x40)) {
			z80Irq(0xFF);
		}
		if (atLoader() && spec.instantLoad && loadBlock()) {
			continue;
		}
		if (hasBeta) {
			betaPage();
		}
		z80Instruction();
	}
	videoTo(frameClocks);
	borderTo(frameClocks + SPEC_BORDER * t.line);  // (a 60 Hz picture has fewer lines of it)
	tapeTo(frameClocks);
	soundTo(frameClocks);
	tapeWatch();
	diskTo(M.clock);
	// The next frame's clock starts from its interrupt
	M.clock -= frameClocks;
	M.soundClock -= frameClocks;
	M.slotEnd -= frameClocks;
	M.pollClock -= frameClocks;
	M.diskClock -= frameClocks;
	M.tapeEdge = M.tapePlaying ? M.tapeEdge - frameClocks : 0;
	if (spec.isWide && !spec.skipVideo) {
		widen();
	}
	M.frames++;
	startFrame();
}

bool specLoaded(unsigned model) {
	if (M.model != model) {
		return false;
	}
	z80Loaded();
	specAyLoaded(&M.ay);
	M.ay.address &= 15;
	M.clock %= frameClocks;
	M.border &= 7;
	M.ear &= 3;
	M.typing = M.typing > typedKeys() + 1 ? 0 : M.typing;
	M.videoStep = M.videoStep > SPEC_SCREEN_HEIGHT * STEPS ? 0 : M.videoStep;
	M.borderCell = M.borderCell > SPEC_HEIGHT * CELLS ? 0 : M.borderCell;
	M.slotAt %= SPEC_FIR_TAPS;
	M.phase %= t.hz;
	if (M.soundClock > frameClocks || M.slotEnd <= M.soundClock || M.slotEnd - M.soundClock > SLOT) {
		M.soundClock = M.clock;
		M.slotEnd = M.clock + SLOT;
	}
	M.diskClock = M.diskClock > M.clock ? M.clock : M.diskClock;
	M.diskRest %= t.hz;
	upd765Loaded(&M.disk, &spec.drives);
	wd179xLoaded(&M.beta, &spec.betaDrives);
	M.trdos = M.trdos && specHasBeta(model);
	arqTapeLoaded(spec.tapeFile, &M.tape);
	M.tapeLevel &= 1;
	M.tapePlaying = M.tapePlaying && spec.tapeFile;
	setUp(model);
	flashing = M.frames & 16 ? 0x80 : 0;
	return true;
}
