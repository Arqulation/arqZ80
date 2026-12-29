/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The PC-8801's cassette deck and the 8251 that makes bytes of what it hears, and the keys that start a tape.

#include "pc88.h"

#include <string.h>

#define D pc88.m.deck

enum { WIDTH_1200 = 0x10, WIDTH_RS232 = 0x20, WIDTH_MOTOR = 8 };
enum { STATUS_SENDS = 1, STATUS_SENT = 4, STATUS_READY = 2, STATUS_OVERRUN = 0x10 };
enum { COMMAND_SEND = 1, COMMAND_RECEIVE = 4, COMMAND_FORGIVE = 0x10, COMMAND_RTS = 0x20, COMMAND_RESET = 0x40 };
enum { BYTE_1200 = 44, BYTE_600 = 88, START_CLOCKS = 480, RECORDS_ON = 5 * ARQ_RECORD_HZ };

static bool runs(void) {
	return pc88.tape && (pc88.m.width & WIDTH_MOTOR) && !D.records && D.block < pc88.tape->count;
}

// Whether what's sent goes on the tape
static bool canRecord(void) {
	return pc88.record && (pc88.m.width & WIDTH_MOTOR) && !(pc88.m.width & WIDTH_RS232);
}

static unsigned byteClocks(void) {
	return pc88.m.width & WIDTH_1200 ? BYTE_1200 : BYTE_600;
}

static void record(uint8_t byte) {
	if (!D.records) {
		arqRecordCut(pc88.record, D.fromBlock, D.fromByte);
		D.records = 1;
		D.byte = D.at = 0;
	}
	if (D.idle >= byteClocks()) {
		arqRecordTone(pc88.record, D.idle);
	}
	arqRecordByte(pc88.record, byte, byteClocks());
	D.idle = 0;
	D.sending = (uint16_t) byteClocks();
}

static void recordTick(void) {
	if (!D.sending) {
		D.idle++;
	} else if (!--D.sending && D.full) {
		D.full = 0;
		record(D.next);
	}
}

static void nextBlock(void) {
	D.block++;
	D.byte = D.at = 0;
}

static void receive(uint8_t byte) {
	D.status |= D.status & STATUS_READY ? STATUS_OVERRUN : STATUS_READY;
	D.data = byte;
	pc88SerialAsks(true);
}

bool pc88SerialMouse(void) {
	return D.seven && (pc88.m.width & WIDTH_RS232) && (D.command & (COMMAND_RECEIVE | COMMAND_RTS)) == (COMMAND_RECEIVE | COMMAND_RTS);
}

void pc88SerialHears(uint8_t byte) {
	receive(byte);
}

static void hear(uint8_t byte, bool right) {
	if (D.starting || !(D.command & COMMAND_RECEIVE) || (pc88.m.width & WIDTH_RS232) || !right) {
		return;
	}
	receive(byte);
	D.heard = 1;
	D.fromBlock = D.block;
	D.fromByte = D.byte + 1;
}

// The tape goes on by one of its clocks
static void tick(void) {
	const struct ArqTapeBlock* const b = &pc88.tape->blocks[D.block];
	D.starting -= D.starting != 0;
	unsigned const each = byteClocks();
	if (b->kind != ARQ_TAPE_SERIAL) {
		if (++D.at >= b->pilotPulses) {
			nextBlock();
		}
		return;
	}
	if (!b->number) {
		// (An image with no times: the next byte waits until the last has been read, as if there were gaps wherever they're needed)
		if ((D.status & STATUS_READY) || !(D.command & COMMAND_RECEIVE)) {
			D.at = 0;
			return;
		}
		if (D.starting) {
			return;
		}
	}
	if (++D.at >= (b->number ? (unsigned) b->number : each)) {
		D.at = 0;
		hear(pc88.tape->file[b->at + D.byte], !b->number || (unsigned) b->number == each);
		if (++D.byte >= b->size) {
			nextBlock();
		}
	}
}

void pc88TapeTo(uint32_t clock) {
	if (clock <= D.clock) {
		return;
	}
	uint32_t const clocks = clock - D.clock;
	D.clock = clock;
	bool const mouse = pc88SerialMouse();
	if (!runs() && !canRecord() && !mouse) {
		return;
	}
	for (D.rest += clocks * ARQ_RECORD_HZ; D.rest >= PC88_HZ; D.rest -= PC88_HZ) {
		if (canRecord()) {
			recordTick();
		}
		if (runs()) {
			tick();
		}
		if (mouse) {
			pc88MouseTick();
		}
	}
	D.rest %= PC88_HZ;
}

void pc88TapeFrame(uint32_t clocks) {
	pc88TapeTo(clocks);
	D.clock -= clocks;
}

// The motor starts or stops
void pc88TapeMotor(bool on) {
	if (D.records) {
		D.records = 0;
		D.block = UINT32_MAX;   // (past the last, however many there are now)
	}
	D.fromBlock = D.block;
	D.fromByte = D.byte;
	D.idle = 0;
	D.sending = D.full = 0;
	if (!on || !runs()) {
		return;
	}
	D.starting = START_CLOCKS;
	const struct ArqTapeBlock* const b = &pc88.tape->blocks[D.block];
	const uint8_t* const p = pc88.tape->file + b->at + D.byte;
	if (b->kind == ARQ_TAPE_SERIAL && !b->number && D.byte > 1 && p[-2] == 0x3A && !p[-1] && *p == 0x3A && D.byte + 1 < b->size) {
		D.byte++;   // (the end of a machine code file, which goes by as the deck starts. An image with no times has it wait)
	}
}

// OUT 0,0 in the games kept as .cmt, whose own loaders were replaced with it when they were made: the next machine code
// file goes to where it belongs at once. The computer has nothing at that port, so a tape with times has no use for it
void pc88TapeAtOnce(void) {
	const struct ArqTape* const t = pc88.tape;
	if (!t || D.block >= t->count || t->blocks[D.block].kind != ARQ_TAPE_SERIAL || t->blocks[D.block].number) {
		return;
	}
	const uint8_t* const p = t->file + t->blocks[D.block].at;
	uint32_t const size = t->blocks[D.block].size;
	uint32_t at = D.byte;
	while (at + 5 < size && !(p[at] == 0x3A && !((p[at + 1] + p[at + 2] + p[at + 3]) & 0xFF) && p[at + 4] == 0x3A)) {
		at++;
	}
	if (at + 5 >= size) {
		return;
	}
	uint16_t to = (uint16_t) (p[at + 1] << 8 | p[at + 2]);
	for (at += 4; at + 1 < size && p[at] == 0x3A && p[at + 1]; at += 3 + p[at + 1]) {
		for (uint32_t i = 0; i < p[at + 1] && at + 2 + i < size; i++) {
			pc88.m.ram[to++] = p[at + 2 + i];
		}
	}
	D.byte = at + 2 < size ? at + 2 : size - 1;   // (one image has no 3A after the last block's 0)
	D.at = 0;
	D.heard = 1;
}

bool pc88TapeCarrier(void) {
	return runs() && !D.starting && pc88.tape->blocks[D.block].kind != ARQ_TAPE_SILENCE;
}

uint8_t pc88SerialRead(unsigned port) {
	if (port & 1) {
		return D.status | (!canRecord() ? STATUS_SENDS | STATUS_SENT : D.full ? 0 : D.sending ? STATUS_SENDS : STATUS_SENDS | STATUS_SENT);
	}
	D.status &= (uint8_t) ~STATUS_READY;
	pc88SerialAsks(false);
	return D.data;
}

void pc88SerialWrite(unsigned port, uint8_t value) {
	if (!(port & 1)) {
		if (!canRecord() || !(D.command & COMMAND_SEND)) {
			return;   // (nothing listens)
		}
		if (D.sending) {
			D.next = value;
			D.full = 1;
		} else {
			record(value);
		}
		return;
	}
	if (D.wantsMode) {
		D.wantsMode = 0;
		D.seven = (value & 0x0C) == 8;
		return;
	}
	if (value & COMMAND_RESET) {
		D.wantsMode = 1;
		D.seven = 0;
		value = 0;
		if ((D.status & STATUS_READY) && runs() && !pc88.tape->blocks[D.block].number && D.byte) {
			D.byte--;   // (it wasn't read, and such an image has no gap to lose it in)
		}
		D.status = 0;
		pc88SerialAsks(false);
	}
	if (value & COMMAND_FORGIVE) {
		D.status &= (uint8_t) ~STATUS_OVERRUN;
	}
	D.command = value;
	if (pc88SerialMouse()) {
		pc88MouseListened();
	}
}

void pc88SerialReset(void) {
	D.status = D.command = D.seven = 0;
	D.wantsMode = 1;
}

void pc88InsertTape(const struct ArqTape* tape) {
	pc88.tape = tape && tape->serial ? tape : NULL;
	pc88.record = NULL;
	D.block = D.byte = D.at = 0;
	D.fromBlock = D.fromByte = D.records = 0;
	D.sending = D.full = 0;
}

void pc88InsertBlank(struct ArqTapeRecord* to, const struct ArqTape* tape) {
	pc88InsertTape(tape);
	pc88.record = to;
}

void pc88TapeGrew(const struct ArqTape* tape) {
	pc88.tape = tape;
	if (D.block > (tape ? tape->count : 0)) {
		D.block = tape ? tape->count : 0;
	}
}

bool pc88TapeRuns(void) {
	return runs() || (canRecord() && D.records && D.idle < RECORDS_ON) || (D.typing && pc88.tape);
}

// --- Starting it ---

enum { PROMPT_FRAMES = 330, KEY_FRAMES = 10, KEY_HELD = 5, STOPPED_FRAMES = 60, STUCK_FRAMES = 1200 };

static int rawAt(const struct ArqTape* t, uint32_t n) {
	for (uint32_t i = 0; i < t->count; i++) {
		const struct ArqTapeBlock* const b = &t->blocks[i];
		if (b->kind == ARQ_TAPE_SERIAL) {
			if (n < b->size) {
				return t->file[b->at + n];
			}
			n -= b->size;
		}
	}
	return -1;
}

// The byte so far into the tape's files, or -1. Noise the recorder took for bytes before the first isn't theirs: FFs, or anything
// before the ten D3s that a BASIC program starts with
static int byteAt(const struct ArqTape* t, uint32_t n) {
	enum { NOISE_MOST = 64, SEARCH_MOST = 512, MARKS = 10 };
	uint32_t noise = 0;
	while (noise < NOISE_MOST && rawAt(t, noise) == 0xFF) {
		noise++;
	}
	noise = noise < NOISE_MOST ? noise : 0;
	int const first = rawAt(t, noise);
	if (first != '$' && first != 0x3A && first != 0xD3) {
		unsigned marks = 0;
		uint32_t i = noise;
		while (i < SEARCH_MOST && marks < MARKS) {
			marks = rawAt(t, i++) == 0xD3 ? marks + 1 : 0;
		}
		noise = marks == MARKS ? i - MARKS : noise;
	}
	return rawAt(t, n + noise);
}

static uint32_t clocksPerByte(const struct ArqTape* t) {
	uint32_t b = 0;
	while (b < t->count && t->blocks[b].kind != ARQ_TAPE_SERIAL) {
		b++;
	}
	return b < t->count ? (uint32_t) t->blocks[b].number : 0;
}

enum Pc88Script pc88TapeKind(const struct ArqTape* t) {
	int const first = byteAt(t, 0), high = byteAt(t, 1);
	if (first == '$') {
		return PC88_SCRIPT_MONITOR;
	}
	if (first == 0x3A) {
		return high >= 0xEC ? PC88_SCRIPT_MONITOR : PC88_SCRIPT_N_MONITOR;
	}
	// A program begins with where its second line is: N-BASIC's are at 8021, N88-BASIC's at 1
	if (first != 0xD3) {
		return PC88_SCRIPT_NONE;
	}
	uint32_t n = 0;
	while (byteAt(t, n) == 0xD3) {
		n++;
	}
	return byteAt(t, n + 7) >= 0x80 ? PC88_SCRIPT_N_BASIC : clocksPerByte(t) > (BYTE_1200 + BYTE_600) / 2 ? PC88_SCRIPT_BASIC_600 : PC88_SCRIPT_BASIC;
}

// Whether the N-BASIC program that a tape starts with has a statement of N80-BASIC's, CMD, which N-BASIC takes for its disk's
bool pc88TapeWantsN80(const struct ArqTape* t) {
	enum { CMD = 0xB8, REM = 0x8F, DATA = 0x84, NAME = 6, LINE = 4 };
	if (pc88TapeKind(t) != PC88_SCRIPT_N_BASIC) {
		return false;
	}
	uint32_t n = 0;
	while (byteAt(t, n) == 0xD3) {
		n++;
	}
	n += NAME;
	while (n < 0x8000 && (byteAt(t, n) > 0 || byteAt(t, n + 1) > 0)) {   // (a line begins with where the next is, and its number)
		bool starts = true, quoted = false, rest = false;
		int c;
		for (n += LINE; (c = byteAt(t, n)) > 0; n++) {
			if (starts && !quoted && c == CMD) {
				return true;
			}
			quoted ^= c == '"';
			if (quoted || rest || c == ' ') {
				continue;
			}
			rest = c == REM || (starts && c == DATA);
			starts = c == ':';
			// A number is a byte that says how long it is, then itself
			n += c == 0x0B || c == 0x0C || c == 0x0E || c == 0x1C ? 2 : c == 0x0F ? 1 : c == 0x1D ? 4 : c == 0x1F ? 8 : 0;
		}
		n++;
	}
	return false;
}

// Past the machine code file at n
static uint32_t pastFile(const struct ArqTape* t, uint32_t n) {
	n += 4;
	while (byteAt(t, n) == 0x3A && byteAt(t, n + 1) > 0) {
		n += 3 + (uint32_t) byteAt(t, n + 1);
	}
	return n + 3;
}

enum { LEAVES = 2 };   // control B, out of the monitor

static uint8_t keyOf(char c, uint8_t* shift) {
	static const char plain[] = "0123456789:;,./", shifted[] = " !\"#$%&'()*+<>?";
	*shift = 0;
	if (c == LEAVES) {
		*shift = PC88_WITH_CONTROL;
		return PC88_A + 1;
	}
	if (c == '\r') {
		return PC88_RETURN;
	}
	if (c == ' ') {
		return PC88_SPACE;
	}
	if (c == '-' || c == '=') {
		*shift = c == '=';
		return PC88_MINUS;
	}
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
		*shift = c < 'a';
		return (uint8_t) (PC88_A + (c & 0x1F) - 1);
	}
	const char* at = strchr(plain, c);
	if (!at) {
		at = strchr(shifted, c);
		*shift = at != NULL;
		at = at ? plain + (at - shifted) : NULL;
	}
	if (!at) {
		return 0;
	}
	int const n = (int) (at - plain);
	return (uint8_t) (n < 10 ? PC88_0 + n : PC88_COLON + (n - 10));
}

// What's typed: a dot waits until the tape has been read and the deck has stopped
void pc88StartTape(enum Pc88Script script) {
	static const char* const words[] = { "", "\rload\"cas1:\r~run\r", "\rload\"cas2:\r~run\r", "cload\"", "\rmon\rr\r", "mon\rl\r" };
	const struct ArqTape* const t = pc88.tape;
	memset(D.text, 0, sizeof(D.text));
	D.typing = t && script > PC88_SCRIPT_NONE && script < sizeof(words) / sizeof(*words);
	D.wait = PROMPT_FRAMES;
	D.heard = D.stuck = 0;
	if (!D.typing) {
		return;
	}
	strcpy(D.text, words[script]);
	char* to = D.text + strlen(D.text);
	uint32_t n = 0;
	if (script == PC88_SCRIPT_N_BASIC) {   // (it wants the name)
		while (byteAt(t, n) == 0xD3) {
			n++;
		}
		uint8_t shift;
		for (int c, i = 0; i < 6 && (c = byteAt(t, n + (unsigned) i)) > 0 && keyOf((char) c, &shift); i++) {
			*to++ = (char) c;
		}
		strcpy(to, "\r~run\r");
	} else if (script == PC88_SCRIPT_MONITOR || script == PC88_SCRIPT_N_MONITOR) {
		if (byteAt(t, 0) == '$') {
			n = 9;
		}
		unsigned const address = (unsigned) (byteAt(t, n + 1) << 8 | (byteAt(t, n + 2) & 0xFF)) & 0xFFFF;
		if (script == PC88_SCRIPT_MONITOR && byteAt(t, n) == 0x3A && byteAt(t, pastFile(t, n)) == 0xD3) {   // (its BASIC program comes next)
			strcpy(to, clocksPerByte(t) > (BYTE_1200 + BYTE_600) / 2 ? "~\2load\"cas2:\r~run\r" : "~\2load\"cas1:\r~run\r");
		} else if (byteAt(t, n) == 0x3A && address < (script == PC88_SCRIPT_MONITOR ? 0xEC00 : 0xEA00)) {   // (or it's put where it starts itself)
			memcpy(to, "~g", 2);
			for (int i = 0; i < 4; i++) {
				to[2 + i] = "0123456789abcdef"[address >> (12 - 4 * i) & 15];
			}
			to[6] = '\r';
		} else {
			*to = '~';   // (what the tape puts in the keyboard's buffer isn't to be mixed with the player's keys)
		}
	}
}

// Once a frame
void pc88TapeTypes(void) {
	D.key = D.shift = 0;
	if (!D.typing) {
		return;
	}
	char const c = D.text[D.typing - 1];
	if (!c) {
		D.typing = 0;
		return;
	}
	if (c == '~' && (!D.heard || (pc88.m.width & WIDTH_MOTOR))) {
		D.wait = STOPPED_FRAMES;
		D.stuck = runs() ? 0 : (uint16_t) (D.stuck + 1);
		if (D.stuck > STUCK_FRAMES) {
			D.typing = 0;   // (the keys are the player's again)
		}
		return;
	}
	if (D.wait) {
		D.wait--;
		if (c != '~' && D.wait < KEY_HELD) {
			D.key = keyOf(c, &D.shift);
		}
		return;
	}
	D.typing++;
	D.wait = KEY_FRAMES;
	D.heard = D.stuck = 0;
}

bool pc88LoadMemory(const uint8_t* file, size_t size) {
	enum { LEAST = 0x7F40, MOST = 0x8000, STACK = 0x7F3E };
	if (size < LEAST || size > MOST) {
		return false;
	}
	bool const skip = pc88.skipVideo;
	pc88.skipVideo = true;
	for (int i = 0; i < PROMPT_FRAMES; i++) {
		pc88RunFrame();
	}
	pc88.skipVideo = skip;
	memcpy(pc88.m.ram + 0x8000, file, size);
	pc88.m.cpu.sp = (uint16_t) (file[STACK] | file[STACK + 1] << 8);
	pc88.m.cpu.pc = 0x8000 + STACK - 1;   // (a RET is there)
	return true;
}

void pc88TapeLoaded(void) {
	uint32_t const count = pc88.tape ? pc88.tape->count : 0;
	if (D.block >= count) {
		D.block = count;
		D.byte = D.at = 0;
	} else if (D.byte >= pc88.tape->blocks[D.block].size) {
		D.byte = 0;
	}
	D.clock = 0;
	D.rest %= PC88_HZ;
	D.text[sizeof(D.text) - 1] = 0;
	D.typing = D.typing <= sizeof(D.text) && pc88.tape ? D.typing : 0;
	D.key = D.key < PC88_KEYS ? D.key : 0;
}
