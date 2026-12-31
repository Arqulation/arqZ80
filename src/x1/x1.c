/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "x1.h"

#include <string.h>

struct X1 x1;

// (Two dumps of the same one, which differ in a byte)
const uint32_t x1Roms[] = { 0x7B28D9DE, 0xE70011D3, 0 };
#define M x1.m

// --- The picture ---

// The 6845's character lasts 8 dots of 42.954545 MHz / 3, or twice that with 40 columns
enum { VIDEO_HZ = 42954545, WIDE = 0x40, SEVERAL = 0x20, TAPE_OUT = 1 };
#define CHARACTER (24ull * X1_HZ)
// The turbo's lines for a 24 kHz monitor have dots half as long again as fast
#define FAST_CHARACTER (16ull * X1_HZ)
// Its screen register: a 24 kHz monitor's lines; each line twice; characters of 16 lines; the graphics shown and those the ports
// reach; the patterns' ports by address; and graphics of 16 lines a character
enum X1Screen { SCREEN_FAST = 1, SCREEN_TWICE = 2, SCREEN_TALL = 4, SCREEN_SHOWN = 8, SCREEN_REACHED = 16, SCREEN_DIRECT = 32, SCREEN_LONG = 64 };
#define T x1.m.turbo
#define IS_TURBO (M.model >= X1_TURBO)
#define IS_Z (M.model == X1_TURBO_Z)
#define Z x1.m.z
// Monitors lock to frames about this long, in T-states
enum { FRAME_LEAST = 50000, FRAME_MOST = 90000 };

static bool frameOver;

static uint8_t mirrored(uint8_t bits, unsigned half) {
	// A nibble with each dot twice, for a wide character's halves
	unsigned const nibble = half ? bits & 15 : bits >> 4;
	unsigned wide = 0;
	for (unsigned i = 0; i < 4; i++) {
		wide |= (nibble >> i & 1) * 3u << i * 2;
	}
	return (uint8_t) wide;
}

// Where a kanji's half's 16 lines are in the ROMs: all the left halves of 2,048 of them, then the right ones
static const uint8_t* kanjiLines(unsigned code, bool right) {
	return &x1.kanji[(code >> 11 & 1) << 16 | (right ? 0x8000u : 0) | (code & 0x7FF) << 4];
}

// The line of a character's pattern that the 6845 is at
static inline unsigned patternLine(unsigned line) {
	return IS_TURBO && (T.screen & (SCREEN_FAST | SCREEN_TWICE)) == (SCREEN_FAST | SCREEN_TWICE) ? line >> 1 : line;
}

// The line of a kanji: it has 16, a row's lines each in rows of 16, also where other characters have each line twice. In rows of 8 it
// has every second one: so a tall one, whose two rows have each line twice, has all of its own there.
static inline unsigned kanjiLine(unsigned line) {
	return M.crtc.regs[9] < 8 ? line << 1 : line;
}

// The same for the turbo, whose characters may be of 16 lines
static uint8_t turboBits(unsigned at, unsigned c, unsigned code, uint8_t look, unsigned line) {
	uint8_t const kanji = T.kanji[at];
	if (kanji & 0x80) {
		// (Its line under it is a kanji's alone: plain X1s have the text here a second time, and games for them fill it with spaces)
		if (kanji & 0x20 && line == kanjiLine(M.crtc.regs[9])) {
			return 0xFF;
		}
		return line > 15 ? 0 : kanjiLines(code | (kanji & 15u) << 8, kanji & 0x40)[line];
	}
	if (look & 0x20) {
		return line > 7 ? 0 : M.patterns[c][code * 8 + line];
	}
	return T.screen & SCREEN_TALL ? (line > 15 ? 0 : x1.tallFont[code * 16 + line]) : line > 7 ? 0 : x1.font[code * 8 + line];
}

// The three colours' dots of a character on a line of its row
static void textDots(unsigned at, unsigned column, unsigned line, uint8_t dots[3]) {
	uint8_t const attribute = M.attributes[at];
	unsigned const code = M.text[M.second ? (at - 1) & 0x7FF : at];
	uint8_t const look = M.second ? M.attributes[(at - 1) & 0x7FF] : attribute;
	// Tall characters are in two rows, the upper half and then the lower. The line's first column says whether there are any.
	bool const isKanji = IS_TURBO && T.kanji[M.second ? (at - 1) & 0x7FF : at] & 0x80;
	line = isKanji ? kanjiLine(line) : patternLine(line);
	if (look & 0x40 && M.tall[0]) {
		line = (line >> 1) + (M.tall[column & 0xFF] & 2 ? (isKanji || (IS_TURBO && T.screen & SCREEN_TALL) ? 8 : 4) : 0);
	}
	for (unsigned c = 0; c < 3; c++) {
		uint8_t bits = IS_TURBO ? turboBits(M.second ? (at - 1) & 0x7FF : at, c, code, look, line) : line > 7 ? 0 : look & 0x20 ? M.patterns[c][code * 8 + line] : x1.font[code * 8 + line];
		if (look & 0x80) {
			bits = mirrored(bits, M.second);
		}
		bits = look >> c & 1 ? bits : 0;
		// Reversed, all the time or now and then
		dots[c] = (uint8_t) (bits ^ ((look >> 3 & 1) ^ (look >> 4 & 1 & (M.frames >> 4)) ? 0xFF : 0));
	}
}

// --- The turbo Z's colours (after the tables in x1center's notes on the X1) ---

// Port 1FB0: many colours, and two screens of 64 or 64 alone; port 1FC0: two screens, bank 1's in front, and what the text is behind;
// port 1FC5: the palette can be reached, and is read
enum { Z_MANY = 0x80, Z_64 = 0x10, Z_TWO = 0x10, Z_SWAPPED = 8, Z_ORDER = 3, Z_REACHED = 0x80, Z_READ = 8 };

static uint16_t shade(unsigned colour) {
	unsigned const g = colour >> 8 & 15, r = colour >> 4 & 15, b = colour & 15;
	return (uint16_t) ((r << 1 | r >> 3) << 11 | (g << 2 | g >> 2) << 5 | b << 1 | b >> 3);
}

// Eight dots. A colour's number has up to four bits each of green, red and blue, the highest first: from the two halves of a bank's memory
// with 40 columns, and from both banks where they aren't a line each or a screen each.
static void drawMany(uint16_t* to, unsigned from, unsigned line, bool second, const uint8_t text[3], unsigned across) {
	bool const narrow = across == 8, fine = (T.screen & (SCREEN_FAST | SCREEN_TWICE)) == SCREEN_FAST;
	bool const two = !narrow && !fine && Z.mode & Z_64;
	const uint8_t* planes[2][4];   // of each screen, the bits from the highest; the colours are 0x4000 bytes apart
	unsigned bits = 0;
	from |= (line & 7u) << 11;
	const uint8_t* const banks[2] = { M.graphics[0], T.graphics[0] };
	if (narrow) {
		planes[0][bits++] = &banks[fine && second][from];
		if (!fine) {
			planes[0][bits++] = &banks[1][from];
		}
	} else {
		unsigned const half = from & ~0x400u;
		unsigned const first = two ? (Z.order & (Z_TWO | Z_SWAPPED)) == (Z_TWO | Z_SWAPPED) : fine && second;
		for (unsigned bank = 0; bank < (two || fine ? 1u : 2u); bank++) {
			planes[0][bits++] = &banks[first ^ bank][half];
			planes[0][bits++] = &banks[first ^ bank][half | 0x400];
		}
		planes[1][0] = &banks[!first][half];
		planes[1][1] = &banks[!first][half | 0x400];
	}
	unsigned const screens = two && Z.order & Z_TWO ? 2 : 1, order = Z.order & Z_ORDER;
	// The text is in front, behind the first screen, or behind both
	unsigned const before = screens == 1 ? order & 1 : order == 1 ? 2 : order == 2;
	for (int i = 7; i >= 0; i--) {
		unsigned numbers[2] = { 0, 0 };
		for (unsigned s = 0; s < screens; s++) {
			for (unsigned colour = 0; colour < 3; colour++) {
				// (blue's memory is first and then red's and green's, as their bits are from the lowest)
				for (unsigned b = 0; b < bits; b++) {
					numbers[s] |= (planes[s][b][colour * 0x4000] >> i & 1u) << (colour * 4 + 3 - b);
				}
			}
		}
		unsigned const code = (text[0] >> i & 1u) | (text[1] >> i & 1u) << 1 | (text[2] >> i & 1u) << 2;
		bool const graphics = numbers[0] || !numbers[1];
		uint16_t dot;
		if (code && !(before && numbers[0]) && !(before == 2 && numbers[1])) {
			unsigned const c = Z.text[code];
			dot = shade((c >> 4 & 3) * 5 << 8 | (c >> 2 & 3) * 5 << 4 | (c & 3) * 5);
		} else {
			dot = shade(Z.colours[numbers[!graphics]]);
		}
		*to++ = dot;
		if (across == 16) {
			*to++ = dot;
		}
	}
}

// The palette's ports: the address has a colour's green and red, and the byte its blue and how bright it is to be. As three ports, for
// what they make of blue, red and green.
static unsigned manyAt(uint16_t port, uint8_t blue) {
	// (Of 64 colours' numbers the low bits are 0)
	return ((port & 0xFFu) << 4 | (blue & 15u)) & (Z.mode & Z_64 ? 0xCCC : 0xFFF);
}

static bool manyReached(void) {
	return IS_Z && Z.mode & Z_MANY;
}

static void manyWrite(uint16_t port, uint8_t value) {
	if (!(Z.access & Z_REACHED)) {
		return;
	}
	if (Z.access & Z_READ) {
		Z.latch = value >> 4;
		return;
	}
	unsigned const shift = (port >> 8 & 3) * 4;
	uint16_t* const c = &Z.colours[manyAt(port, value >> 4)];
	*c = (uint16_t) ((*c & ~(15u << shift)) | (value & 15u) << shift);
}

static uint8_t manyRead(uint16_t port) {
	return (Z.access & (Z_REACHED | Z_READ)) != (Z_REACHED | Z_READ) ? 0xFF : (uint8_t) (Z.latch << 4 | (Z.colours[manyAt(port, Z.latch)] >> (port >> 8 & 3) * 4 & 15));
}

// The turbo Z II's bank memory (a board with Sharp's BASIC for the first Z): port 0B00 has its half, and a bit for the computer's own
enum { BANK_OWN = 0x10, BANK_BITS = 0x3F };

// Its registers, 1FB0 to 1FC5; NULL for a port that isn't one
static uint8_t* manyRegister(uint16_t port) {
	return !IS_Z ? NULL : port == 0x1FB0 ? &Z.mode : port > 0x1FB8 && port < 0x1FC0 ? &Z.text[port & 7] : port == 0x1FC0 ? &Z.order : port == 0x1FC5 ? &Z.access :
		port > 0x1FC0 && port < 0x1FC5 ? &Z.others[port & 7] : NULL;
}

static void draw(const struct Mc6845* c) {
	unsigned const column = c->column, at = c->ma & 0x7FF;
	if (!column) {
		M.second = 0;
	}
	if (!c->line) {
		// Which half of tall characters this row has: the upper, unless the row before had that and nothing but tall ones. (A game with
		// all its rows tall has one character that isn't in the row above its text, which starts at an odd one.)
		if (!column) {
			bool lower = c->row && M.tall[0] == 1;
			for (unsigned i = 1; lower && i < c->regs[1]; i++) {
				lower = M.tall[i];
			}
			M.tallRow = lower ? 2 : 1;
		}
		M.tall[column] = M.attributes[at] & 0x40 ? M.tallRow : 0;
	}
	bool const wide = M.attributes[at] & 0x80 && !M.second;
	unsigned const across = M.portC & WIDE ? 16 : 8, columns = X1_WIDTH / across;
	unsigned const margin = c->regs[1] < columns ? (columns - c->regs[1]) / 2 : 0;
	unsigned const height = (unsigned) x1.height, rows = c->regs[6] * (c->regs[9] + 1u), y = M.line + (rows < height ? (height - rows) / 2 : 0);
	if (!x1.skipVideo && column + margin < columns && y < height) {
		uint8_t text[3];
		unsigned line = patternLine(c->line);
		textDots(at, column, c->line, text);
		uint8_t (*graphics)[0x4000] = M.graphics;
		unsigned from = at;
		bool second = false;
		if (IS_TURBO) {
			second = T.screen & SCREEN_SHOWN;
			if ((T.screen & (SCREEN_FAST | SCREEN_TWICE)) == SCREEN_FAST) {
				// 400 lines: both sets of graphics, a line from each by turns
				second = line & 1;
				line >>= 1;
			}
			graphics = second ? T.graphics : graphics;
			from |= T.screen & SCREEN_LONG ? (line & 8) << 7 : 0;
		}
		uint16_t* to = &x1.picture[y * X1_WIDTH + (column + margin) * across];
		if (IS_Z && Z.mode & Z_MANY) {
			drawMany(to, from, line, second, text, across);
			M.second = wide;
			return;
		}
		from |= (line & 7u) << 11;
		uint8_t const blue = graphics[0][from], red = graphics[1][from], green = graphics[2][from];
		uint8_t const black = IS_TURBO ? T.black : 0;
		uint8_t const look = M.attributes[M.second ? (at - 1) & 0x7FF : at];
		bool const blackText = black & 8 && !((look ^ black) & 7);
		for (int i = 7; i >= 0; i--) {
			unsigned const dot = (blue >> i & 1u) | (red >> i & 1u) << 1 | (green >> i & 1u) << 2;
			unsigned colour = (text[0] >> i & 1u) | (text[1] >> i & 1u) << 1 | (text[2] >> i & 1u) << 2;
			if (!colour || M.priority >> dot & 1) {
				colour = dot < 2 && black >> (4 + dot) & 1 ? 0 : (M.planes[0] >> dot & 1u) | (M.planes[1] >> dot & 1u) << 1 | (M.planes[2] >> dot & 1u) << 2;
			} else if (blackText) {
				colour = 0;
			}
			*to++ = x1.palette[colour];
			if (across == 16) {
				*to++ = x1.palette[colour];
			}
		}
	}
	M.second = wide;
}

static uint64_t characterTime(void) {
	uint64_t const one = IS_TURBO && T.screen & SCREEN_FAST ? FAST_CHARACTER : CHARACTER;
	return M.portC & WIDE ? 2 * one : one;
}

static void videoTo(uint32_t clock) {
	if (clock <= M.videoClock) {
		return;
	}
	struct Mc6845* const c = &M.crtc;
	uint64_t have = M.videoRest + (uint64_t) (clock - M.videoClock) * VIDEO_HZ;
	uint64_t const each = characterTime();
	while (have >= each) {
		have -= each;
		uint8_t const vsync = c->vsync;
		mc6845Step(c);
		if (c->de) {
			M.shown = 1;
			draw(c);
			if (c->column + 1 == c->regs[1]) {
				M.line++;
			}
		}
		if (c->vsync && !vsync && clock >= FRAME_LEAST) {
			frameOver = true;
		}
	}
	M.videoRest = (uint32_t) have;
	M.videoClock = clock;
	frameOver |= clock >= FRAME_MOST;
}

// --- The sound ---

#define AY8910_NAME(x) x1Ay##x
#define AY8910_PORT_IN(s, n) ((uint8_t) ~x1.sticks[n])
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "ay8910.inc"
#pragma GCC diagnostic pop

#define OPM_NAME(x) x1Opm##x
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "opm.inc"
#pragma GCC diagnostic pop

// The OPM has the CPU's clock
static void opmTo(uint32_t clock) {
	if (clock > T.opmClock) {
		int16_t made[2 * 64];
		while (T.opmClock < clock) {
			uint32_t const clocks = clock - T.opmClock < 64 * 60 ? clock - T.opmClock : 64 * 60;
			uint32_t const samples = x1OpmRun(&T.opm, clocks, made);
			if (samples) {
				memcpy(T.heard, &made[(samples - 1) * 2], sizeof(T.heard));
			}
			T.opmClock += clocks;
		}
	}
}

// The AY has 2 MHz, and steps every 8 of its clocks
enum { SLOT = 16 };
static struct ResampleFilter filter;

// GI's data sheet: each step 3 dB
static int16_t const levels[16] = { 0, 78, 110, 156, 220, 311, 439, 620, 877, 1240, 1754, 2480, 3507, 4960, 7014, 9920 };

static void soundTo(uint32_t clock) {
	while (M.soundClock <= clock) {
		uint8_t level[3];
		x1AyStep(&M.ay, level);
		int sum = 0;
		for (int i = 0; i < 3; i++) {
			sum += x1.muted >> i & 1 ? 0 : levels[level[i]];
		}
		int left = sum >> 1, right = left;
		if (IS_TURBO) {
			if (M.soundClock - T.opmClock >= 64) {
				opmTo(M.soundClock);   // (a sample of its own is 64 clocks)
			}
			if (!(x1.muted & 8)) {
				left += T.heard[0] >> 1, right += T.heard[1] >> 1;
			}
		}
		int16_t sample[2];
		if (resampleSlot(&M.sound, &filter, left, right, sample) && x1.soundFrames < X1_SOUND_MOST) {
			memcpy(&x1.samples[x1.soundFrames++ * 2], sample, sizeof(sample));
		}
		M.soundClock += SLOT;
	}
}

// --- The disks ---

// The motor runs on for a while after its bit goes: the ROM lets go of it each time it turns to a disk's first side, and reads
// all the sectors there before it takes it again. (How long isn't in anything found; MAME has 1.2 seconds.)
enum { MOTOR_ON = X1_HZ * 6 / 5 };

static void diskRun(uint32_t clocks) {
	wd179xRun(&M.disk, &x1.drives, clocks * (1000000000 / X1_HZ));
}

static void diskTo(uint32_t clock) {
	if (clock <= M.diskClock) {
		return;
	}
	uint32_t clocks = clock - M.diskClock;
	M.diskClock = clock;
	if (M.motorLeft && M.motorLeft <= clocks) {
		diskRun(M.motorLeft);
		clocks -= M.motorLeft;
		M.motorLeft = 0;
		wd179xMotor(&M.disk, false);
	}
	M.motorLeft -= M.motorLeft ? clocks : 0;
	diskRun(clocks);
}

void x1InsertDisk(unsigned drive, struct ArqDisk* disk) {
	struct ArqDisk* const* const disks = x1.drives.disk;
	x1.drives.disk[drive & 1] = disk;
	x1.drives.cylinders = (disks[0] && arqDiskHigh(disks[0])) || (disks[1] && arqDiskHigh(disks[1])) ? X1_CYLINDERS_HIGH : X1_CYLINDERS;
	wd179xChanged(&M.disk);
}

// --- The cassette deck ---

// Waiting for BASIC, typing LOAD, waiting for the tape and typing RUN. dB-BASIC's disk first asks which of its two to start
enum Basic { BASIC_NONE, BASIC_PROMPT, BASIC_LOAD, BASIC_TAPE, BASIC_RUN, BASIC_MENU_1, BASIC_MENU_2 };

// Winding is this many times as fast as playing (MAME's), and a search for the next program or the one before stops where nothing
// has been on the tape for 4 seconds
enum { WINDING = 16, GAP = 4 };

static bool tapeThere(void) {
	return x1.tape || x1.record;
}

static uint32_t tapeHz(void) {
	return x1.record ? arqRecordHz(x1.record) : x1.tape->hz;
}

static uint32_t tapeEnd(void) {
	return x1.record ? arqRecordMost(x1.record) : arqTapeSamples(x1.tape);
}

static bool tapeLevel(uint32_t at) {
	return x1.record ? arqRecordSample(x1.record, at) : arqTapeSample(x1.tape, at);
}

// From where it is, the end of the first gap after something on the tape, or the tape's end
static uint32_t gapFrom(uint32_t at, bool back) {
	uint32_t const most = tapeEnd(), gap = tapeHz() * GAP;
	uint32_t same = 0;
	bool some = false, last = false;
	for (; back ? at > 0 : at < most; at += back ? -1u : 1u) {
		bool const now = tapeLevel(back ? at - 1 : at);
		// (Something is a few edges close together: a click in a gap isn't)
		some |= now != last && same && same < tapeHz() / 500;
		same = now == last ? same + 1 : 1;
		last = now;
		if (some && same >= gap) {
			return at;
		}
	}
	return at;
}

static void deckStop(void) {
	M.deck = X1_STOP;
	M.deckStopped = 1;
}

static void tapeTo(uint32_t clock) {
	if (clock <= M.tapeClock) {
		return;
	}
	uint32_t const clocks = clock - M.tapeClock;
	M.tapeClock = clock;
	bool const recording = M.deck == X1_RECORD;
	if (!tapeThere() || (!recording && (M.deck < X1_PLAY || M.deck > X1_BEFORE))) {
		return;
	}
	bool const playing = recording || M.deck == X1_PLAY, back = M.deck == X1_REWIND || M.deck == X1_BEFORE;
	uint64_t const have = M.tapeRest + (uint64_t) clocks * tapeHz() * (playing ? 1 : WINDING);
	uint32_t const moved = (uint32_t) (have / X1_HZ), left = back ? M.tapeAt - M.tapeTo : M.tapeTo - M.tapeAt;
	M.tapeRest = (uint32_t) (have % X1_HZ);
	for (uint32_t i = 0; recording && i < moved && i < left; i++) {
		arqRecordLevel(x1.record, M.tapeAt + i, M.portC & TAPE_OUT);
	}
	if (moved >= left) {
		M.tapeAt = M.tapeTo;
		deckStop();
		return;
	}
	M.tapeAt += back ? 0 - moved : moved;
}

static void deckCommand(uint8_t command) {
	tapeTo(M.clock);
	if (M.deck == X1_RECORD && x1.record && M.tapeAt >= arqRecordSamples(x1.record)) {
		// (BASIC stops the deck at a file's last wave, and one that's loaded is read right up to that. A tape goes on)
		arqRecordLevel(x1.record, M.tapeAt + tapeHz(), false);
	}
	M.deck = command;
	M.tapeRest = 0;
	if (!tapeThere()) {
		return;
	}
	if (command <= X1_STOP || (command == X1_RECORD && !x1.record)) {
		// (A game's own tape is protected, and the player takes tapes out)
		deckStop();
		return;
	}
	bool const back = command == X1_REWIND || command == X1_BEFORE;
	M.tapeTo = command == X1_NEXT || command == X1_BEFORE ? gapFrom(M.tapeAt, back) : back ? 0 : tapeEnd();
}

static void tapeIn(void) {
	M.tapeAt = M.tapeRest = M.tapeTo = 0;
	M.deck = X1_STOP;
	M.deckStopped = 0;
}

void x1InsertTape(const struct ArqTape* tape) {
	x1.tape = tape && tape->samples ? tape : NULL;
	x1.record = NULL;
	tapeIn();
}

void x1InsertBlank(struct ArqTapeRecord* record) {
	x1.tape = NULL;
	x1.record = record && arqRecordHz(record) ? record : NULL;
	tapeIn();
}

bool x1TapeRuns(void) {
	return tapeThere() && (M.deck == X1_PLAY || M.deck == X1_RECORD || (M.basic && M.basic != BASIC_TAPE));
}

// Its first file's kind is the first byte on the tape. Before it are 1000 long waves, 40 short ones and 42 long, and it has a wave for
// each bit from the highest, long for a 1: about 2 samples of 8000 a second high, and 1 for a 0. It's below 80.
// After it are the file's name and size, with a long wave before each byte, and where in memory it was saved from: 0 in Sharp's BASIC,
// and in dB-BASIC where its programs start, which is 256 bytes further on in the second version.
enum X1Basic x1TapeBasic(const struct ArqTape* tape) {
	uint32_t const most = arqTapeSamples(tape);
	unsigned high = 0, longs = 0, shorts = 0, bits = 0, byte = 0;
	uint8_t head[22];
	for (uint32_t i = 0; i < most; i++) {
		if (arqTapeSample(tape, i)) {
			high++;
			continue;
		}
		if (!high) {
			continue;
		}
		bool const one = high * 16000ull > tape->hz * 3ull;
		high = 0;
		if (bits) {
			byte = byte << 1 | one;
			if (++bits % 9 == 8) {
				unsigned const at = bits / 9;
				head[at] = (uint8_t) byte;
				if (head[0] != 2) {
					return X1_NO_BASIC;
				}
				if (at == sizeof(head) - 1) {
					return !(head[20] | head[21]) ? X1_HU_BASIC : (head[20] | head[21] << 8) == 0x8000 ? X1_DB_BASIC_10 : X1_DB_BASIC_12;
				}
			}
		} else if (one) {
			longs++;
		} else if (longs) {
			// (The byte's highest bit, or the first of the short ones)
			bits = longs >= 40 && longs <= 44 && shorts >= 38 && shorts <= 42;
			longs = 0;
			shorts = 1;
		} else {
			shorts++;
		}
	}
	return X1_NO_BASIC;
}

void x1StartBasic(enum X1Basic which) {
	M.basic = which == X1_DB_BASIC_10 ? BASIC_MENU_1 : which == X1_DB_BASIC_12 ? BASIC_MENU_2 : BASIC_PROMPT;
	M.basicFrames = 0;
}

// How many lines on the screen BASIC has written Ok on
static unsigned prompts(void) {
	unsigned count = 0;
	for (unsigned at = 0; at < sizeof(M.text); at += 40) {
		count += M.text[at] == 'O' && M.text[at + 1] == 'k' && M.text[at + 2] <= ' ';
	}
	return count;
}

// The start menu that Sharp's disks can have is there
static bool asks(void) {
	static const char text[] = "SELECT KEY [";
	for (unsigned at = 0; at + sizeof(text) <= sizeof(M.text); at++) {
		if (!memcmp(&M.text[at], text, sizeof(text) - 1)) {
			return true;
		}
	}
	return false;
}

// Once a frame, before the keyboard is looked at
static void basicTypes(void) {
	if (M.basic == BASIC_NONE) {
		return;
	}
	const char* const text = M.basic == BASIC_LOAD ? "LOAD\r" : M.basic == BASIC_RUN ? "RUN\r" : "";
	bool const waits = !*text;
	if (M.basic >= BASIC_MENU_1) {
		memset(x1.keys, 0, sizeof(x1.keys));
		x1.modifiers = 0;
		bool const answered = M.basicFrames >= 90 && !asks();
		M.basicFrames = asks() ? M.basicFrames + 1 : 0;
		x1.keys[M.basic == BASIC_MENU_1 ? '1' : '2'] = M.basicFrames >= 30 && M.basicFrames < 36;
		x1.keys[X1_RETURN] = M.basicFrames >= 90;  // (it asks if that's sure)
		if (answered) {
			M.basic = BASIC_PROMPT;
			M.basicFrames = 0;
		}
		return;
	}
	if (M.basic != BASIC_TAPE) {
		memset(x1.keys, 0, sizeof(x1.keys));
		x1.modifiers = 0;
	}
	if (waits) {
		bool const ready = M.basic == BASIC_PROMPT ? prompts() > 0 : M.tapeAt && M.deck != X1_PLAY && prompts() > 1;
		M.basicFrames = ready ? M.basicFrames + 1 : 0;
		if (M.basicFrames < 30) {
			return;
		}
	} else if (M.basicFrames / 8u < strlen(text)) {
		x1.keys[(uint8_t) text[M.basicFrames / 8]] = M.basicFrames % 8 < 4;
		M.basicFrames++;
		return;
	}
	M.basic = M.basic == BASIC_RUN ? BASIC_NONE : M.basic + 1;
	M.basicFrames = 0;
}

// --- The sub CPU ---

// What a key gives, by the ones held with it
static uint8_t keyByte(uint8_t key, uint8_t with) {
	static const char pad[] = "0123456789-+*/=.,\r";
	if (key >= X1_F1) {
		return (uint8_t) (0x71 + key - X1_F1 + (with & X1_SHIFT ? 5 : 0));
	}
	if (key >= X1_PAD0) {
		return (uint8_t) pad[key - X1_PAD0];
	}
	if (key == X1_DEL && with & X1_SHIFT) {
		return 0x12;  // INS
	}
	if (key == X1_HOME && with & X1_SHIFT) {
		return 0x0C;  // CLR
	}
	bool const letter = key >= 'A' && key <= 'Z';
	if (with & X1_KANA && key > ' ') {
		// The Japanese letters, on the keys from , to _ as they're laid out, and the small ones with SHIFT
		static const uint8_t plain[0x34] = {
			0xC8, 0xCE, 0xD9, 0xD2, 0xDC, 0xC7, 0xCC, 0xB1, 0xB3, 0xB4, 0xB5, 0xD4, 0xD5, 0xD6, 0xB9, 0xDA, 0, 0, 0, 0,
			0xDE, 0xC1, 0xBA, 0xBF, 0xBC, 0xB2, 0xCA, 0xB7, 0xB8, 0xC6, 0xCF, 0xC9, 0xD8, 0xD3, 0xD0, 0xD7, 0xBE, 0xC0, 0xBD, 0xC4,
			0xB6, 0xC5, 0xCB, 0xC3, 0xBB, 0xDD, 0xC2, 0xDF, 0xB0, 0xD1, 0xCD, 0xDB,
		};
		static const uint8_t shifted[0x34] = {
			[0x00] = 0xA4, [0x02] = 0xA1, 0xA5, 0xA6, [0x07] = 0xA7, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, [0x19] = 0xA8, [0x2E] = 0xAF, 0xA2, [0x31] = 0xA3,
		};
		unsigned const n = key - 0x2Cu;
		uint8_t const kana = n >= 0x34 ? 0 : with & X1_SHIFT && shifted[n] ? shifted[n] : plain[n];
		return kana ? kana : key;
	}
	if (with & X1_CONTROL && key >= '@' && key <= '_') {
		return key & 0x1F;
	}
	uint8_t byte = key;
	if (letter) {
		byte = !(with & X1_SHIFT) != !(with & X1_CAPS) ? key : key + 0x20;
	} else if (with & X1_SHIFT) {
		byte = key == '@' || (key >= '[' && key < 0x5F) ? key + 0x20 : key >= ',' && key <= ';' ? key ^ 0x10 : key;
	}
	return with & X1_GRAPH && key > ' ' ? byte | 0x80 : byte;
}

// The two bytes about the keyboard: what's held with the key (low for held), and the key
static void keyReply(uint8_t to[2]) {
	uint8_t const special = M.key >= X1_PAD0;
	uint8_t const repeats = M.key && M.keyFrames >= 30;
	to[0] = (uint8_t) ~(M.modifiers | (M.key ? 0x40 : 0) | (special ? 0x80 : 0) | (repeats ? 0x20 : 0));
	to[1] = M.key ? keyByte(M.key, M.modifiers) : 0;
}

// The keys games ask for all at once
static void gameKeys(uint8_t to[3]) {
	static const uint8_t which[3][8] = {
		{ 'Q', 'W', 'E', 'A', 'D', 'Z', 'X', 'C' },
		{ X1_PAD0 + 7, X1_PAD0 + 4, X1_PAD0 + 1, X1_PAD0 + 8, X1_PAD0 + 2, X1_PAD0 + 9, X1_PAD0 + 6, X1_PAD0 + 3 },
		{ X1_ESC, '1', X1_PAD_MINUS, X1_PAD_PLUS, X1_PAD_TIMES, X1_TAB, X1_SPACE, X1_RETURN },
	};
	for (unsigned i = 0; i < 3; i++) {
		to[i] = 0;
		for (unsigned b = 0; b < 8; b++) {
			to[i] = (uint8_t) (to[i] << 1 | (x1.keys[which[i][b]] & 1));
		}
	}
}

// The clock, a battery's. A year has two digits: 80 to 99 are the last century's.
enum { DAY = 86400, YEAR_FIRST = 1980 };

static unsigned monthDays(unsigned year, unsigned month) {
	static const uint8_t days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	return days[month] + (month == 1 && !(year % 4));   // (2000 was a leap year, and it has none after 2079)
}

static uint8_t twoDigits(unsigned value) {
	return (uint8_t) (value / 10 % 10 << 4 | value % 10);
}

static unsigned fromDigits(uint8_t digits) {
	return (digits >> 4) * 10u + (digits & 15);
}

static void clockRead(bool date, uint8_t out[3]) {
	unsigned const second = M.time % DAY;
	unsigned day = M.time / DAY, year = YEAR_FIRST, month = 0;
	if (!date) {
		out[0] = twoDigits(second / 3600);
		out[1] = twoDigits(second / 60 % 60);
		out[2] = twoDigits(second % 60);
		return;
	}
	unsigned const weekday = (day + 2) % 7;   // 1 January 1980 was a Tuesday
	for (; day >= monthDays(year, month); month = (month + 1) % 12, year += !month) {
		day -= monthDays(year, month);
	}
	out[0] = twoDigits(day + 1);
	out[1] = (uint8_t) ((month + 1) << 4 | weekday);
	out[2] = twoDigits(year % 100);
}

static void clockWrite(bool date, const uint8_t in[3]) {
	if (!date) {
		M.time = M.time / DAY * DAY + (fromDigits(in[0]) * 3600 + fromDigits(in[1]) * 60 + fromDigits(in[2])) % DAY;
		M.timeRest = 0;
		return;
	}
	unsigned const digits = fromDigits(in[2]) % 100, last = digits + (digits < YEAR_FIRST % 100 ? 2000 : 1900), months = (in[1] >> 4) + 11u;
	unsigned day = fromDigits(in[0]);
	day -= day > 0;
	for (unsigned year = YEAR_FIRST; year <= last; year++) {
		for (unsigned month = 0; month < (year == last ? months % 12 : 12); month++) {
			day += monthDays(year, month);
		}
	}
	M.time = day * DAY + M.time % DAY;
}

void x1SetTime(uint32_t seconds) {
	M.time = seconds;
	M.timeRest = 0;
}

static void subReply(const uint8_t* bytes, unsigned count) {
	memcpy(M.reply, bytes, count);
	M.replies = (uint8_t) count;
	M.sent = 0;
}

static void subDone(void) {
	uint8_t const c = M.command;
	if (c == 0xE4) {
		M.vector = M.given[0];
		M.keyInterrupt = 0;
	} else if (c == 0xE9) {
		deckCommand(M.given[0]);
	} else if (c == 0xE7) {
		M.television = M.given[0];
	} else if (c == 0xEC || c == 0xEE) {
		clockWrite(c == 0xEC, M.given);
	}
}

static void subWrite(uint8_t value) {
	if (M.wants) {
		M.given[M.sent++ & 7] = value;
		if (!--M.wants) {
			subDone();
			M.sent = 0;
		}
		return;
	}
	M.command = value;
	M.replies = M.sent = 0;
	uint8_t out[8] = { 0 };
	if (value >= 0xD0 && value <= 0xD7) {
		M.wants = 6;             // one of the deck's and television's eight timers
	} else if (value >= 0xD8 && value <= 0xDF) {
		subReply(out, 6);
	} else {
		switch (value) {
		case 0xE3:
			gameKeys(out);
			subReply(out, 3);
			break;
		case 0xE4: case 0xE7: case 0xE9:   // the keyboard's vector, the television and the deck
			M.wants = 1;
			break;
		case 0xE6:
			keyReply(out);
			subReply(out, 2);
			break;
		case 0xE8:               // (the ROM sends the television a command and expects it back here)
			out[0] = M.television;
			subReply(out, 1);
			break;
		case 0xEA:
			tapeTo(M.clock);
			out[0] = M.deck;
			subReply(out, 1);
			break;
		case 0xEB:               // whether there's a tape in the deck, not at its end, and it can be recorded on
			tapeTo(M.clock);
			out[0] = !tapeThere() ? 0 : (uint8_t) ((M.tapeAt < tapeEnd() ? 3 : 2) | (x1.record ? 4 : 0));
			subReply(out, 1);
			break;
		case 0xEC: case 0xEE:    // the date and the time set
			M.wants = 3;
			break;
		case 0xED: case 0xEF:    // and read
			clockRead(value == 0xED, out);
			subReply(out, 3);
			break;
		default:
			break;
		}
	}
}

static uint8_t subRead(void) {
	if (M.sent < M.replies) {
		return M.reply[M.sent++];
	}
	// What it sent last is still there to read, the two bytes about a key by turns
	return M.replies ? M.reply[M.sent++ % M.replies] : 0xFF;
}

// Once a frame: a key pressed, let go or held long enough to repeat interrupts, when there's a vector for it
static void keyboard(void) {
	uint8_t key = M.key && x1.keys[M.key] ? M.key : 0;
	for (unsigned i = 1; i < X1_KEYS; i++) {
		if (x1.keys[i] && !(M.before[i / 8] >> i % 8 & 1)) {
			key = (uint8_t) i;   // pressed since the last frame
		}
	}
	for (unsigned i = 1; !key && i < X1_KEYS; i++) {
		key = x1.keys[i] ? (uint8_t) i : 0;
	}
	for (unsigned i = 0; i < X1_KEYS; i++) {
		M.before[i / 8] = (uint8_t) ((M.before[i / 8] & ~(1u << i % 8)) | (x1.keys[i] != 0) << i % 8);
	}
	bool const changed = key != M.key || M.modifiers != x1.modifiers;
	M.keyFrames = key && key == M.key ? M.keyFrames + 1 : 0;
	bool const repeats = M.keyFrames >= 30 && !((M.keyFrames - 30) % 4);
	M.keyFrames = M.keyFrames >= 34 ? 30 : M.keyFrames;
	M.key = key;
	M.modifiers = x1.modifiers;
	if ((changed || repeats) && M.vector) {
		uint8_t out[2];
		keyReply(out);
		subReply(out, 2);
		M.keyInterrupt = 1;
	}
}

// --- Ports ---

// The character the 6845 is at is the one whose patterns the ports reach, and on the line it's at
static inline unsigned patternAt(void) {
	return M.text[M.crtc.ma & 0x7FF] * 8 + (patternLine(M.crtc.line) & 7u);
}

// --- The turbo's ports ---

// The timers' next event, so that nothing asks them at each instruction
static int64_t timerNext;
static bool timersAsk;   // or one is served, or the DMA asks: worked out again after anything that may change it

static void timerOut(unsigned channel, bool high, int64_t now) {
	// The first one's output is wired to the last one's pulses
	if (!channel) {
		z80CtcLine(&T.ctc, 3, high, now, NULL);
	}
}

static void boardTimerOut(unsigned channel, bool high, int64_t now) {
	if (!channel) {
		z80CtcLine(&T.boardCtc, 3, high, now, NULL);
	}
}

static bool served(const struct Z80Ctc* c) {
	return c->channels[0].served | c->channels[1].served | c->channels[2].served | c->channels[3].served;
}

static void timersLook(void) {
	int64_t const a = z80CtcNext(&T.ctc), b = z80CtcNext(&T.boardCtc);
	timerNext = a < b ? a : b;
	timerNext = timerNext < T.serial.due ? timerNext : T.serial.due;
	timersAsk = x1SerialAsks(&T.serial) >= 0 || x1SerialServed(&T.serial) || z80CtcAsks(&T.ctc) >= 0 || z80CtcAsks(&T.boardCtc) >= 0 || served(&T.ctc) || served(&T.boardCtc) || z80DmaAsks(&T.dma) >= 0 || T.dma.served;
}

static void timersTo(int64_t now) {
	z80CtcTo(&T.ctc, now, timerOut);
	z80CtcTo(&T.boardCtc, now, boardTimerOut);
	x1SerialTo(&T.serial, now);
	timersLook();
}

// In the direct mode a pattern's port chooses its line itself, and its character is the one in the last place of the text whose
// attribute says it's a pattern (or isn't, for the ROM's); the ROM and games fill the lines between two pictures with it.
static unsigned directAt(bool pattern) {
	static const uint16_t places[4] = { 0x7FF, 0x3FF, 0x5FF, 0x1FF };
	for (unsigned i = 0; i < 4; i++) {
		if (!(M.attributes[places[i]] & 0x20) == !pattern) {
			return places[i];
		}
	}
	return 0x3FF;
}

// The kanji ROM's port has the characters as the board for plain X1s has them: JIS's rows one after another, 96 to a row, the
// first from 0x010 and the kanji's from 0x400. (Rows 21, 23 and 24's places are in MAME's list; the others follow from them, and games' own
// text agrees.) In the ROMs themselves they are in groups of 32, a row's three apart.
static unsigned kanjiPortAt(unsigned at) {
	unsigned const n = at >> 4;
	if (n < 0x10) {
		return 0;
	}
	if (n < 0x400) {
		static const uint16_t thirds[3] = { 0x000, 0x200, 0x100 };
		unsigned const row = 0x21 + (n - 0x10) / 96, place = (n - 0x10) % 96;
		return row > 0x27 ? 0 : thirds[place >> 5] | (row & 7) << 5 | (place & 31);
	}
	unsigned const row = (n - 0x400) / 96, place = (n - 0x400) % 96;
	return 0x400 + (row >> 4) * 0x600 + (place >> 5) * 0x200 + (row & 15) * 32 + (place & 31);
}

// The bytes the DMA moves
static uint8_t dmaRead(uint16_t address);
static void dmaWrite(uint16_t address, uint8_t value);
static uint8_t dmaIn(uint16_t port);
static void dmaOut(uint16_t port, uint8_t value);
static const struct Z80DmaWiring dmaWiring = { dmaRead, dmaWrite, dmaIn, dmaOut, .byByte = true };

// Whether a port is the turbo's alone; what it reads as goes to value
static bool turboRead(uint16_t port, uint32_t clock, uint8_t* value) {
	if (port >> 3 == 0x0700 >> 3) {
		if (port & 4) {
			timersTo(clock);
			*value = z80CtcRead(&T.boardCtc, port & 3, clock);
		} else {
			opmTo(clock);
			*value = x1OpmStatus(&T.opm, 0);
		}
		return true;
	}
	if ((port & 0xFFFC) == 0x0E80) {
		const uint8_t* const lines = kanjiLines(kanjiPortAt(T.kanjiAt & 0xFFF0), port & 1);
		*value = lines[T.kanjiAt & 15];
		T.kanjiNext = (uint16_t) (T.kanjiNext + (port & 1));
		return true;
	}
	if (port >> 8 == 0x14 && T.screen & SCREEN_DIRECT) {
		unsigned const at = directAt(false), code = M.text[at], line = port & 15;
		uint8_t const kanji = T.kanji[at];
		*value = kanji & 0x80 ? kanjiLines(code | (kanji & 15u) << 8, kanji & 0x40)[line] : T.screen & SCREEN_TALL ? x1.tallFont[code * 16 + line] : x1.font[code * 8 + (line >> 1)];
		return true;
	}
	if (port >= 0x1500 && port < 0x1800 && T.screen & SCREEN_DIRECT) {
		*value = M.patterns[(port >> 8) - 0x15][M.text[directAt(true)] * 8 + (port >> 1 & 7)];
		return true;
	}
	if (port == 0x0B00 && IS_Z) {
		*value = Z.bank;
		return true;
	}
	if (port == 0x0FFE || port == 0x0FFF) {
		// Reading these chooses the disks' density
		diskTo(clock);
		wd179xDensity(&M.disk, !(port & 1));
		*value = 0xFF;
		return true;
	}
	if (port >> 8 != 0x1F) {
		return false;
	}
	const uint8_t* const many = manyRegister(port);
	if (many) {
		*value = *many;
		return true;
	}
	switch (port >> 4 & 15) {
	case 0xE:
		*value = IS_Z ? T.black : 0xFF;
		break;
	case 0x8:
		*value = z80DmaRead(&T.dma);
		break;
	case 0x9:
		timersTo(clock);
		*value = port & 8 ? 0xFF : x1SerialRead(&T.serial, port);
		timersLook();
		break;
	case 0xA:
		timersTo(clock);
		*value = z80CtcRead(&T.ctc, port & 3, clock);
		break;
	case 0xF:
		// Its switches: start from an ordinary disk, or a high-density one when that's in, on a 15 kHz monitor
		*value = x1.drives.disk[0] && arqDiskHigh(x1.drives.disk[0]) ? 0xF5 : 0xF1;
		break;
	default:
		*value = 0xFF;
		break;
	}
	return true;
}

static bool turboWrite(uint16_t port, uint8_t value, uint32_t clock) {
	if (port >> 3 == 0x0700 >> 3) {
		if (port & 4) {
			timersTo(clock);
			z80CtcWrite(&T.boardCtc, port & 3, value, clock);
			timersTo(clock);
		} else {
			soundTo(clock);
			opmTo(clock);
			if (port & 1) {
				x1OpmWrite(&T.opm, value);
			} else {
				x1OpmAddress(&T.opm, value);
			}
		}
		return true;
	}
	if ((port & 0xFFFC) == 0x0E80) {
		if (!(port & 2)) {
			T.kanjiNext = port & 1 ? (uint16_t) (value << 8 | (T.kanjiNext & 0xFF)) : (uint16_t) ((T.kanjiNext & 0xFF00) | value);
		} else if (!(port & 1)) {
			T.kanjiAt = value & 1 && !T.romRead ? T.kanjiNext : T.kanjiAt;
			T.romRead = value & 1;
		}
		return true;
	}
	if (port == 0x0B00 && IS_Z) {
		Z.bank = value & BANK_BITS;
		return true;
	}
	if (port >= 0x1500 && port < 0x1800 && T.screen & SCREEN_DIRECT) {
		M.patterns[(port >> 8) - 0x15][M.text[directAt(true)] * 8 + (port >> 1 & 7)] = value;
		return true;
	}
	if (port >> 8 != 0x1F) {
		return false;
	}
	uint8_t* const many = manyRegister(port);
	if (many) {
		*many = value;
		return true;
	}
	switch (port >> 4 & 15) {
	case 0x8:
		z80DmaWrite(&T.dma, &dmaWiring, value);
		timersLook();
		break;
	case 0x9:
		if (!(port & 8)) {
			timersTo(clock);
			x1SerialWrite(&T.serial, port, value, clock);
			timersLook();
		}
		break;
	case 0xA:
		timersTo(clock);
		z80CtcWrite(&T.ctc, port & 3, value, clock);
		timersTo(clock);
		break;
	case 0xD:
		T.screen = value;
		break;
	case 0xE:
		T.black = value;
		break;
	default:
		break;
	}
	return true;
}

// The graphics that the ports reach
static inline uint8_t (*reached(void))[0x4000] {
	return IS_TURBO && T.screen & SCREEN_REACHED ? T.graphics : M.graphics;
}

static uint8_t portB(uint32_t clock) {
	tapeTo(clock);
	bool const heard = M.deck == X1_PLAY && tapeThere() && tapeLevel(M.tapeAt), stopped = M.deckStopped;
	M.deckStopped = 0;
	const struct Mc6845* const c = &M.crtc;
	return (uint8_t) ((c->down ? 0x80 : 0) | (M.sent < M.replies ? 0 : 0x20) | (M.ramOnly ? 0x10 : 0) | (c->vsync ? 4 : 0) | (heard ? 2 : 0) | !stopped);
}

static uint8_t portRead(uint16_t port, uint32_t clock) {
	M.several = 0;
	if (port >= 0x4000) {
		return reached()[(port >> 14) - 1][port & 0x3FFF];
	}
	uint8_t value;
	if (IS_TURBO && port >= 0x3800) {
		return T.kanji[port & 0x7FF];
	}
	if (IS_TURBO && port < 0x2000 && turboRead(port, clock, &value)) {
		return value;
	}
	if (port >= 0x2000) {
		return port & 0x1000 ? M.text[port & 0x7FF] : M.attributes[port & 0x7FF];
	}
	if (port >= 0x0FF8 && port <= 0x0FFB) {
		diskTo(clock);
		return wd179xRead(&M.disk, &x1.drives, port & 3);
	}
	switch (port >> 8) {
	case 0x10: case 0x11: case 0x12:
		return manyReached() ? manyRead(port) : 0xFF;
	case 0x14:
		return x1.font[patternAt()];
	case 0x15: case 0x16: case 0x17:
		return M.patterns[(port >> 8) - 0x15][patternAt()];
	case 0x18:
		return port & 1 ? mc6845Read(&M.crtc) : 0xFF;
	case 0x19:
		return subRead();
	case 0x1A:
		return (port & 3) == 1 ? portB(clock) : (port & 3) == 2 ? M.portC : (port & 3) ? 0xFF : M.portA;
	case 0x1B:
		return x1AyLoad(&M.ay, M.ay.address);
	default:
		return 0xFF;
	}
}

static void portCWritten(uint8_t value, uint32_t clock) {
	if ((M.portC ^ value) & TAPE_OUT) {
		tapeTo(clock);
	}
	// Several colours are written at once from this bit's fall to the next read of any port
	if (M.portC & SEVERAL && !(value & SEVERAL)) {
		M.several = 1;
	}
	M.portC = value;
}

static void portWrite(uint16_t port, uint8_t value, uint32_t clock) {
	if (M.several) {
		// A quarter of the ports for all three, and one for each two
		unsigned const which = port >> 14;
		for (unsigned c = 0; c < 3; c++) {
			if (c + 1 != which) {
				reached()[c][port & 0x3FFF] = value;
			}
		}
		return;
	}
	if (port >= 0x4000) {
		reached()[(port >> 14) - 1][port & 0x3FFF] = value;
		return;
	}
	if (IS_TURBO && port >= 0x3800) {
		T.kanji[port & 0x7FF] = value;
		return;
	}
	if (IS_TURBO && port < 0x2000 && turboWrite(port, value, clock)) {
		return;
	}
	if (port >= 0x2000) {
		(port & 0x1000 ? M.text : M.attributes)[port & 0x7FF] = value;
		return;
	}
	if (port >= 0x0FF8 && port <= 0x0FFF) {
		diskTo(clock);
		if (port < 0x0FFC) {
			wd179xWrite(&M.disk, &x1.drives, port & 3, value);
		} else if (port == 0x0FFC) {
			wd179xSelect(&M.disk, value & 3, value >> 4 & 1);
			if (value & 0x80) {
				M.motorLeft = 0;
				wd179xMotor(&M.disk, true);
			} else if (M.disk.motor && !M.motorLeft) {
				M.motorLeft = MOTOR_ON;
			}
		}
		return;
	}
	switch (port >> 8) {
	case 0x10: case 0x11: case 0x12:
		if (manyReached()) {
			manyWrite(port, value);
			break;
		}
		M.planes[(port >> 8) - 0x10] = value;
		break;
	case 0x13:
		M.priority = value;
		break;
	case 0x15: case 0x16: case 0x17:
		M.patterns[(port >> 8) - 0x15][patternAt()] = value;
		break;
	case 0x18:
		if (port & 1) {
			mc6845Write(&M.crtc, value);
		} else {
			mc6845Address(&M.crtc, value);
		}
		break;
	case 0x19:
		subWrite(value);
		break;
	case 0x1A:
		if (!(port & 3)) {
			M.portA = value;
		} else if ((port & 3) == 2) {
			portCWritten(value, clock);
		} else if ((port & 3) == 3) {
			unsigned const bit = value >> 1 & 7;
			M.portA = value & 0x80 ? 0 : M.portA;
			portCWritten(value & 0x80 ? 0 : (uint8_t) ((M.portC & ~(1u << bit)) | (value & 1u) << bit), clock);
		}
		break;
	case 0x1B:
		soundTo(clock);
		x1AyStore(&M.ay, M.ay.address, value);
		break;
	case 0x1C:
		M.ay.address = value & 15;
		break;
	case 0x1D:
		M.ramOnly = 0;
		break;
	case 0x1E:
		M.ramOnly = 1;
		break;
	default:
		break;
	}
}

// --- The CPU (its clocks are counted before each access) ---

// (writes to banks there aren't)
static uint8_t outside;

static uint8_t* banked(uint16_t address) {
	return (Z.bank & 15) < 2 ? &Z.banks[Z.bank & 1][address] : &outside;
}

static inline uint8_t memoryRead(uint16_t address) {
	if (IS_Z && address < 0x8000 && !(Z.bank & BANK_OWN)) {
		return (Z.bank & 15) < 2 ? *banked(address) : 0xFF;
	}
	if (address >= 0x8000 || M.ramOnly) {
		return M.ram[address];
	}
	// The plain X1's ROM is slower by a T-state. (Its tape routine waits 35 rounds of DEC A, JP NZ to the middle of a wave, and the
	// same routine copied to RAM by games and BASIC has 46: as long, if each of the ROM's four reads has one more. The turbo's ROM has
	// 47, so that one isn't slower. Sharp's diagram is said to have a wait in fetches alone, but with that several tapes don't load.)
	M.clock += !IS_TURBO;
	return x1.rom[IS_TURBO ? address : address & 0xFFF];
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	if (IS_Z && address < 0x8000 && !(Z.bank & BANK_OWN)) {
		*banked(address) = value;
		return;
	}
	M.ram[address] = value;
}

// The text's and the graphics' memory is shared: half of each character's time is the picture's and half the processor's. An access waits
// for the next of its halves and is over with it, but for the one wait that every port has. (X1 Center found the waits to follow from both
// clocks' phase, 15 or 24 kHz and 40 or 80 columns, and the means are this rule's; a turbo II's DMA, measured by X1turbo Agency, writes
// a byte in the two or three characters that this gives.) ahead is how many clocks after M.clock the access is.
static void videoMemoryWait(unsigned ahead) {
	uint64_t const each = characterTime(), past = (M.videoRest + (uint64_t) (M.clock - M.videoClock + ahead) * VIDEO_HZ) % each;
	M.clock += (uint32_t) (((past ? each - past : 0) + each / 2 + VIDEO_HZ - 1) / VIDEO_HZ) - 1;
}

static bool isVideoMemory(uint16_t port) {
	return port >= 0x2000 || M.several;
}

// In the direct mode a character's pattern is reached in the next horizontal blank: the processor stands still until then
static void patternWait(uint16_t port) {
	if (!IS_TURBO || !(T.screen & SCREEN_DIRECT) || port < 0x1400 || port >= 0x1800) {
		return;
	}
	unsigned const across = M.crtc.regs[0] + 1u, shown = M.crtc.regs[1], column = M.crtc.column;
	uint64_t const left = (uint64_t) (column < shown ? shown - column : shown < across && column < across ? shown + across - column : 1) * characterTime();
	M.clock += (uint32_t) ((left - M.videoRest + VIDEO_HZ - 1) / VIDEO_HZ);
	videoTo(M.clock);
}

static uint8_t portIn(uint16_t port) {
	videoTo(M.clock);
	patternWait(port);
	uint8_t const value = portRead(port, M.clock);
	if (port >= 0x2000) {
		videoMemoryWait(0);
	}
	return value;
}

static void portOut(uint16_t port, uint8_t value) {
	videoTo(M.clock);
	patternWait(port);
	bool const waits = isVideoMemory(port);
	portWrite(port, value, M.clock);
	if (waits) {
		videoMemoryWait(0);
	}
}

static uint8_t dmaRead(uint16_t address) {
	return memoryRead(address);
}

static void dmaWrite(uint16_t address, uint8_t value) {
	memoryWrite(address, value);
}

// (The clock is still at the byte's start here. On the turbo II a read from the graphics to memory had no waits, but one between two
// writes there did.)
static uint8_t dmaIn(uint16_t port) {
	videoTo(M.clock);
	patternWait(port);
	uint8_t const value = portRead(port, M.clock);
	const uint8_t* const r = T.dma.registers;
	if (port >= 0x2000 && r[(r[0] & 4 ? 2 : 1) * Z80DMA_GROUP] & 8) {
		videoMemoryWait(4);
	}
	return value;
}

static void dmaOut(uint16_t port, uint8_t value) {
	videoTo(M.clock);
	patternWait(port);
	bool const waits = isVideoMemory(port);
	portWrite(port, value, M.clock);
	if (waits) {
		videoMemoryWait(8);
	}
}

#define z80 M.cpu
#define Z80_STEP(n) (M.clock += (n))
#define Z80_READ(address) memoryRead((address))
#define Z80_FETCH(address) memoryRead((address))
#define Z80_WRITE(address, data) memoryWrite((address), (data))
#define Z80_IN(address) portIn((address))
#define Z80_OUT(address, data) portOut((address), (data))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "z80.inc"
#pragma GCC diagnostic pop
#undef z80

// --- The machine ---

void x1Reset(void) {
	z80Reset();
	M.ramOnly = M.several = M.portC = M.portA = 0;
	M.deck = X1_STOP;
	M.deckStopped = 0;
	M.command = M.wants = M.replies = M.sent = 0;
	M.vector = M.keyInterrupt = 0;
	x1AyPower(&M.ay);
	wd179xDensity(&M.disk, false);
	wd179xReset(&M.disk, &x1.drives);
	wd179xMotor(&M.disk, false);
	M.motorLeft = 0;
	if (IS_TURBO) {
		T.screen = T.black = T.romRead = 0;
		if (IS_Z) {
			Z.mode = Z.order = Z.access = Z.latch = 0;
			Z.bank = BANK_OWN;
		}
		x1SerialReset(&T.serial);
		z80CtcReset(&T.ctc);
		z80CtcReset(&T.boardCtc);
		z80DmaPower(&T.dma);
		x1OpmReset(&T.opm);
		timersTo(M.clock);
	}
}

size_t x1StateSize(unsigned model) {
	return model == X1_TURBO_Z ? sizeof(struct X1State) : model == X1_TURBO ? offsetof(struct X1State, z) : offsetof(struct X1State, turbo);
}

void x1Key(unsigned key) {
	if (key & X1_JOY) {
		x1.sticks[0] |= (uint8_t) key;
	} else if (key & X1_HOLDS) {
		x1.modifiers |= (uint8_t) key;
	} else if (key < X1_KEYS) {
		x1.keys[key] = 1;
	}
}

bool x1MouseUsed(void) {
	return IS_TURBO && T.serial.used;
}

uint8_t* x1RamAt(int bank, uint16_t address) {
	(void) bank;
	return &M.ram[address];
}

void x1Power(unsigned model) {
	memset(&M, 0, sizeof(M));
	M.model = model;
	M.soundClock = SLOT;
	x1SetTime(2557u * DAY);   // 1 January 1987
	M.deck = X1_STOP;
	resampleFilter(&filter, X1_HZ / SLOT);
	z80Power(MOSFET_NMOS);
	mc6845Power(&M.crtc, MC6845_HD6845S);
	if (IS_TURBO) {
		z80CtcPower(&T.ctc);
		z80CtcPower(&T.boardCtc);
		x1OpmPower(&T.opm);
	}
	if (IS_Z) {
		for (unsigned i = 0; i < 0x1000; i++) {
			Z.colours[i] = (uint16_t) i;
		}
		for (unsigned i = 0; i < 8; i++) {
			Z.text[i] = (uint8_t) ((i >> 2 & 1) * 0x30 | (i >> 1 & 1) * 0x0C | (i & 1) * 3);
		}
	}
	x1Reset();
}

// The chips that may interrupt, the first of them first, and each holding back those after it until its program returns with RETI
static void turboInterrupts(void) {
	struct Z80Ctc* const timers[2] = { &T.boardCtc, &T.ctc };
	for (unsigned i = 0; i < 2; i++) {
		int const vector = z80CtcAsks(timers[i]);
		if (vector >= 0) {
			if (z80Irq((uint8_t) vector)) {
				z80CtcTaken(timers[i]);
				timersLook();
			}
			return;
		}
		if (served(timers[i])) {
			return;
		}
	}
	int const vector = z80DmaAsks(&T.dma), serial = x1SerialAsks(&T.serial);
	if (vector >= 0) {
		if (z80Irq((uint8_t) vector)) {
			z80DmaTaken(&T.dma);
			timersLook();
		}
	} else if (serial >= 0 && !T.dma.served && z80Irq((uint8_t) serial)) {
		x1SerialTaken(&T.serial);
		timersLook();
	}
}

static void returned(void) {
	if (served(&T.boardCtc)) {
		z80CtcReturned(&T.boardCtc);
	} else if (served(&T.ctc)) {
		z80CtcReturned(&T.ctc);
	} else if (T.dma.served) {
		z80DmaReturned(&T.dma);
	} else {
		x1SerialReturned(&T.serial);
	}
	timersLook();
}

// The DMA has the bus for as long as the disk has bytes for it, or lets the CPU go on after each
static void dmaRuns(void) {
	while (!frameOver) {
		diskTo(M.clock);
		z80DmaReady(&T.dma, &dmaWiring, !M.disk.drq);
		unsigned const took = z80DmaStep(&T.dma, &dmaWiring);
		if (!took) {
			return;
		}
		M.clock += took;
		videoTo(M.clock);
		if (z80DmaLetsGo(&T.dma)) {
			return;
		}
	}
}

static void turboInstruction(void) {
	uint16_t const pc = M.cpu.pc;
	bool returns = false;
	if (timersAsk) {
		returns = memoryRead(pc) == 0xED && memoryRead((uint16_t) (pc + 1)) == 0x4D;
	}
	z80Instruction();
	if (returns) {
		returned();
	}
	if (M.clock >= timerNext) {
		timersTo(M.clock);
	}
	if (T.dma.enabled) {
		dmaRuns();
		timersLook();
	}
	if (timersAsk) {
		turboInterrupts();
	}
}

void x1RunFrame(void) {
	x1.soundFrames = 0;
	frameOver = false;
	M.line = M.shown = 0;
	x1.height = IS_TURBO && T.screen & SCREEN_FAST ? X1_HEIGHT_MOST : X1_HEIGHT;
	if (!x1.skipVideo) {
		memset(x1.picture, 0, sizeof(x1.picture));
	}
	basicTypes();
	keyboard();
	if (IS_TURBO) {
		T.serial.x += x1.mouseX;
		T.serial.y += x1.mouseY;
		T.serial.buttons = x1.mouseButtons;
		if (!T.serial.used) {
			T.serial.x = T.serial.y = 0;
		}
	}
	while (!frameOver) {
		if (M.keyInterrupt && z80Irq(M.vector)) {
			M.keyInterrupt = 0;
		}
		if (IS_TURBO) {
			turboInstruction();
		} else {
			z80Instruction();
		}
		videoTo(M.clock);
	}
	soundTo(M.clock);
	diskTo(M.clock);
	tapeTo(M.clock);
	uint32_t const over = M.clock;
	M.timeRest += over;
	M.time += M.timeRest / X1_HZ;
	M.timeRest %= X1_HZ;
	M.clock = M.videoClock = 0;
	M.soundClock -= over;
	M.diskClock -= over;
	M.tapeClock -= over;
	if (IS_TURBO) {
		timersTo(over);
		opmTo(over);
		z80CtcFrame(&T.ctc, over);
		z80CtcFrame(&T.boardCtc, over);
		x1SerialFrame(&T.serial, over);
		timerNext -= timerNext == INT64_MAX ? 0 : over;
		T.opmClock -= over;
	}
	M.frames++;
}

bool x1Loaded(unsigned model) {
	if (M.model != model) {
		return false;
	}
	z80Loaded();
	mc6845Loaded(&M.crtc);
	x1AyLoaded(&M.ay);
	resampleLoaded(&M.sound, &filter);
	M.ay.address &= 15;
	M.clock = M.videoClock = M.diskClock = M.tapeClock = 0;
	uint32_t const most = tapeThere() ? tapeEnd() : 0;
	M.tapeAt = M.tapeAt < most ? M.tapeAt : most;
	M.tapeRest %= X1_HZ;
	M.tapeTo = M.deck == X1_REWIND || M.deck == X1_BEFORE ? (M.tapeTo < M.tapeAt ? M.tapeTo : M.tapeAt) : M.tapeTo < M.tapeAt || M.tapeTo > most ? most : M.tapeTo;
	M.videoRest %= (uint32_t) (2 * CHARACTER);
	M.soundClock = M.soundClock > SLOT ? SLOT : M.soundClock;
	M.key = M.key < X1_KEYS ? M.key : 0;
	M.replies = M.replies > 8 ? 0 : M.replies;
	M.wants = M.wants > 8 ? 0 : M.wants;
	M.keyFrames %= 64;
	M.basic = M.basic > BASIC_MENU_2 ? BASIC_NONE : M.basic;
	M.motorLeft = M.motorLeft > MOTOR_ON ? MOTOR_ON : M.motorLeft;
	wd179xLoaded(&M.disk, &x1.drives);
	if (IS_TURBO) {
		z80CtcLoaded(&T.ctc);
		z80CtcLoaded(&T.boardCtc);
		z80DmaLoaded(&T.dma);
		x1OpmLoaded(&T.opm);
		T.opmClock = T.opmClock > 64 ? 0 : T.opmClock;
		x1SerialLoaded(&T.serial);
		T.romRead &= 1;
		Z.latch &= 15;
		timersLook();
	}
	return true;
}
