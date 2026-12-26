/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

#include "pc88.h"

#include <string.h>

#define S pc88.cd.s

enum { FREE, COMMAND, BUSY, DATA_OUT, DATA_IN, STATUS, MESSAGE };
enum { NONE, SELECTED, RELEASE, SEIZE, TURN, RUN, SOUGHT, FINISH };   // what the drive does by itself, at stepAt
enum { STOPPED, STARTING, READY };
enum { SILENT, PAUSED, PLAYING, SEEKING };
enum { GOOD = 0, CHECK = 2 };
enum {
	NOT_READY = 0x04, NO_DISC = 0x0B, NOT_AUDIO = 0x1C, NOT_DATA = 0x1D, BAD_COMMAND = 0x20, BAD_ADDRESS = 0x21, BAD_PARAMETER = 0x22,
	NOT_PLAYING = 0x2C,
};

#define NEVER INT32_MAX
#define US(n) ((int32_t) ((n) * (PC88_HZ / 1e6)))
#define MS(n) US((n) * 1000.0)

enum { SECTOR = PC88_HZ / 75, SAMPLES = 588, AHEAD = 8, NEXT_BYTE = 10, DMA_CHANNEL = 1, DMA_TAKES = 4 };
#define SPIN_UP MS(1800)

static void step(int32_t at, unsigned what) {
	S.stepAt = at;
	S.step = (uint8_t) what;
}

static void freeBus(void) {
	S.phase = FREE;
	S.request = 0;
	S.requestAt = NEVER;
	S.reading = S.audioWait = 0;
	step(NEVER, NONE);
}

static const uint8_t* rawOf(int32_t lba) {
	struct Pc88Cd* const c = &pc88.cd;
	if (c->rawAt != lba) {
		memset(c->raw, 0, sizeof(c->raw));
		if (c->disc.read && lba >= 0 && lba < c->disc.end) {
			c->disc.read(c->disc.image, lba, c->raw);
		}
		c->rawAt = lba;
	}
	return c->raw;
}

// --- Where the head is ---

static int32_t root(int64_t n) {
	int64_t r = 0;
	for (int64_t bit = INT64_C(1) << 40; bit; bit >>= 2) {
		if (n >= r + bit) {
			n -= r + bit;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
	}
	return (int32_t) r;
}

// How far from the middle a sector is, in µm: the track starts 25 mm out, is 1.6 µm wide, and a sector's part of it is about 16.7 mm long
static int32_t radius(int32_t lba) {
	return root(INT64_C(625000000) + (int64_t) (lba < 0 ? 0 : lba) * 8488);
}

static int32_t seekTime(int32_t from, int32_t to) {
	int32_t const away = to - from;
	if (away >= 0 && away < 8) {
		return away * SECTOR;   // it's coming by
	}
	int32_t const across = radius(to) - radius(from), um = across < 0 ? -across : across;
	return um < 100 ? MS(100) : MS(230) + um * 331;
}

static int trackAt(int32_t lba) {
	const struct Pc88Disc* const d = &pc88.cd.disc;
	int track = d->first;
	for (int i = d->first; i <= d->last && i < 100; i++) {
		track = lba >= d->tracks[i].lba ? i : track;
	}
	return track;
}

static bool dataAt(int32_t lba) {
	return pc88.cd.disc.tracks[trackAt(lba)].control & 4;
}

static void subchannelQ(int32_t lba, uint8_t* q) {
	const uint8_t* const bits = rawOf(lba) + 2352;
	memset(q, 0, 12);
	for (unsigned i = 0; i < 96; i++) {
		q[i / 8] = (uint8_t) (q[i / 8] | (bits[i] >> 6 & 1) << (7 - i % 8));
	}
}

// The same by the sector's own subchannel Q, which is right in the gap before a track too
static bool dataSector(int32_t lba) {
	uint8_t q[12];
	subchannelQ(lba, q);
	return (q[0] & 15) == 1 ? q[0] & 0x40 : dataAt(lba);
}

// --- The bus ---

static void enter(unsigned phase, int32_t at) {
	S.phase = (uint8_t) phase;
	S.at = 0;
	S.request = 0;
	S.requestAt = at;
}

static void finish(int32_t now, uint8_t status, uint8_t sense) {
	S.status = status;
	S.sense = sense;
	S.reading = S.audioWait = 0;
	step(NEVER, NONE);
	enter(STATUS, now + US(50));
	S.bus = status;
}

static void fail(int32_t now, uint8_t sense) {
	finish(now, CHECK, sense);
	if (pc88.cd.log) {
		pc88.cd.log(&S, true);
	}
}

static void reply(int32_t now, uint8_t length) {
	S.replyLength = length;
	enter(DATA_IN, now + US(50));
	S.bus = S.reply[0];
}

static unsigned sectorSize(void) {
	return S.whole ? PC88_CD_RAW : PC88_CD_SECTOR;
}

// The next sector of a read, if the head has been past it
static void nextSector(int32_t now) {
	if (S.wanted >= S.ahead) {
		S.requestAt = NEVER;   // (again when it has)
		return;
	}
	memcpy(S.sector, rawOf(S.wanted) + (S.whole ? 12 : 16), sectorSize());
	S.at = 0;
	S.bus = S.sector[0];
	S.requestAt = now + US(20);
	if (S.headAt == NEVER && S.ahead - S.wanted < AHEAD && S.ahead < pc88.cd.disc.end) {   // (the buffer has room again)
		S.headAt = now + SECTOR;
	}
}

static unsigned commandLength(uint8_t first) {
	return first >> 5 == 0 ? 6 : first >> 5 == 5 ? 12 : 10;
}

// A whole handshake: the byte on the bus is taken, or the program's is
static void take(int32_t now) {
	if (!S.request) {
		return;
	}
	S.request = 0;
	S.requestAt = NEVER;
	switch (S.phase) {
	case COMMAND:
		if (S.length < sizeof(S.command)) {
			S.command[S.length++] = S.out;
		}
		if (S.command[0] == 0xFF) {
			freeBus();
		} else if (S.length >= commandLength(S.command[0])) {
			S.phase = BUSY;
			step(now + US(300), RUN);
		} else {
			S.requestAt = now + US(20);
		}
		break;
	case DATA_OUT:
		S.whole = S.at++ == 4 ? S.out == 3 : S.whole;
		S.expected -= S.expected != 0;
		if (S.expected) {
			S.requestAt = now + NEXT_BYTE;
		} else {
			S.phase = BUSY;
			step(now + US(100), FINISH);
		}
		break;
	case DATA_IN:
		S.at++;
		if (S.reading) {
			if (S.at < sectorSize()) {
				S.bus = S.sector[S.at];
				S.requestAt = now + NEXT_BYTE;
				break;
			}
			S.wanted++;
			if (--S.left > 0) {
				nextSector(now);
				break;
			}
		} else if (S.at < S.replyLength) {
			S.bus = S.reply[S.at];
			S.requestAt = now + NEXT_BYTE;
			break;
		}
		finish(now, GOOD, 0);
		break;
	case STATUS:
		enter(MESSAGE, now + US(50));
		S.bus = 0;
		break;
	case MESSAGE:
		freeBus();
		break;
	}
}

static void selects(int32_t now) {
	switch (S.phase) {
	case FREE:
		if (S.step == NONE) {
			step(now + US(100), SELECTED);
		}
		break;
	case STATUS: case MESSAGE:
		break;
	default:   // the command is given up. What plays goes on
		S.reading = S.audioWait = 0;
		if (S.step < RELEASE || S.step > TURN) {
			step(now + US(986), RELEASE);
		}
	}
}

// --- Commands ---

static uint8_t bcd(int n) {
	return (uint8_t) (n / 10 % 10 << 4 | n % 10);
}

static int fromBcd(uint8_t b) {
	return (b >> 4) * 10 + (b & 15);
}

static void msf(uint8_t* to, int32_t frames) {
	to[0] = bcd(frames / 75 / 60);
	to[1] = bcd(frames / 75 % 60);
	to[2] = bcd(frames % 75);
}

// The place a play or a search names; -1 for none
static int32_t place(void) {
	const struct Pc88Disc* const d = &pc88.cd.disc;
	const uint8_t* const b = S.command;
	switch (b[9] >> 6) {
	case 0: return b[3] << 16 | b[4] << 8 | b[5];
	case 1: return (fromBcd(b[2]) * 60 + fromBcd(b[3])) * 75 + fromBcd(b[4]) - 150;
	case 2: {
		int const track = fromBcd(b[2]);
		return track < d->first ? -1 : track > d->last ? d->end : d->tracks[track].lba;
	}
	}
	return S.head;
}

static void silence(void) {
	S.audio = SILENT;
	S.endsAt = NEVER;
}

static void plays(int32_t now, int32_t lba) {
	S.audio = PLAYING;
	S.head = lba;
	S.headAt = NEVER;
	S.endsAt = now + SECTOR;
	subchannelQ(lba, S.q);
}

static void readSectors(int32_t now) {
	int32_t const lba = (S.command[1] & 0x1F) << 16 | S.command[2] << 8 | S.command[3];
	int32_t const count = S.command[4] ? S.command[4] : 256;
	if (lba + count > pc88.cd.disc.end) {
		fail(now, BAD_ADDRESS);
		return;
	}
	if (!dataSector(lba)) {
		fail(now, NOT_DATA);
		return;
	}
	bool const played = S.audio != SILENT;
	silence();
	S.reading = 1;
	S.left = count;
	if (played || lba < S.start || lba > S.ahead || lba < S.ahead - AHEAD) {
		int32_t const from = S.head;
		S.start = S.ahead = S.head = lba;
		S.headAt = now + seekTime(from, lba) + SECTOR;
	} else if (S.headAt == NEVER) {
		S.headAt = now + SECTOR;
	}
	S.wanted = lba;
	S.phase = DATA_IN;
	S.request = 0;
	S.at = 0;
	nextSector(now);
}

static void search(int32_t now) {
	int32_t const lba = place();
	if (lba < 0 || lba >= pc88.cd.disc.end) {
		fail(now, BAD_ADDRESS);
		return;
	}
	if (dataSector(lba)) {
		fail(now, NOT_AUDIO);
		return;
	}
	S.playFrom = lba;
	S.playTo = pc88.cd.disc.end;
	S.playAfter = S.command[1] & 1;
	silence();
	S.audio = SEEKING;
	S.headAt = NEVER;
	S.start = S.ahead = 0;
	int32_t const time = seekTime(S.head, lba);
	S.head = lba;
	step(now + time, SOUGHT);
}

static void play(int32_t now) {
	int32_t const to = place(), end = pc88.cd.disc.end;
	unsigned const mode = S.command[1] & 7;
	if (S.audio == SILENT) {
		fail(now, NOT_PLAYING);
		return;
	}
	S.playTo = S.command[9] >> 6 == 3 || to < 0 || to > end ? end : to;
	S.playMode = mode & 4 ? S.playMode : (uint8_t) mode;
	if (S.audio == PAUSED) {
		plays(now, S.head);
	}
	if (S.playMode == 1 || S.playMode == 2) {
		S.audioWait = 1;
		S.phase = BUSY;
	} else {
		finish(now, GOOD, 0);
	}
}

static void contents(int32_t now) {
	const struct Pc88Disc* const d = &pc88.cd.disc;
	memset(S.reply, 0, sizeof(S.reply));
	switch (S.command[1]) {
	case 0:
		S.reply[0] = bcd(d->first);
		S.reply[1] = bcd(d->last);
		reply(now, 4);
		return;
	case 1:
		msf(S.reply, d->end + 150);
		reply(now, 4);
		return;
	case 2: {
		if (S.command[2] == 0xAA) {
			msf(S.reply, d->end + 150);
			S.reply[3] = d->tracks[d->last].control;
			reply(now, 4);
			return;
		}
		int const track = fromBcd(S.command[2]), n = track ? track : d->first;
		if (n > d->last || n < d->first) {
			break;
		}
		msf(S.reply, d->tracks[n].lba + 150);
		S.reply[3] = d->tracks[n].control;
		reply(now, 4);
		return;
	}
	}
	fail(now, BAD_PARAMETER);
}

static void where(int32_t now) {
	S.reply[0] = S.audio == PLAYING ? 0 : S.audio == PAUSED ? 2 : 3;
	S.reply[1] = S.q[0] >> 4;
	S.reply[2] = S.q[1];
	S.reply[3] = S.q[2];
	memcpy(S.reply + 4, S.q + 3, 3);
	memcpy(S.reply + 7, S.q + 7, 3);
	reply(now, 10);
}

static void run(int32_t now) {
	uint8_t const what = S.command[0];
	if (pc88.cd.log) {
		pc88.cd.log(&S, false);
	}
	if (what == 0x03) {
		memset(S.reply, 0, sizeof(S.reply));
		S.reply[0] = 0x70;
		S.reply[2] = S.sense < 0x10 ? 2 : 5;   // not ready, or a bad request
		S.reply[7] = 2;
		S.reply[9] = S.sense;
		S.sense = 0;
		reply(now, !S.command[4] ? 4 : S.command[4] < 10 ? S.command[4] : 10);
		return;
	}
	if (pc88.cd.noDisc) {
		fail(now, NO_DISC);
		return;
	}
	if (S.motor == STOPPED) {
		S.motor = STARTING;
		S.motorAt = now + SPIN_UP;
	}
	if (S.motor == STARTING && now < S.motorAt) {
		if (what == 0) {
			fail(now, NOT_READY);
		} else {
			step(S.motorAt, RUN);   // anything else waits until the disc is up to speed
		}
		return;
	}
	S.motor = READY;
	S.motorAt = NEVER;
	switch (what) {
	case 0x00: finish(now, GOOD, 0); break;
	case 0x08: readSectors(now); break;
	case 0x15:
		S.expected = S.command[4];
		if (S.expected) {
			S.expected++;   // (the BIOS sends one more than it says)
			enter(DATA_OUT, now + US(50));
		} else {
			finish(now, GOOD, 0);
		}
		break;
	case 0xD8: search(now); break;
	case 0xD9: play(now); break;
	case 0xDA:
		if (S.audio == SILENT) {
			fail(now, NOT_PLAYING);
			break;
		}
		S.audio = PAUSED;
		S.endsAt = NEVER;
		finish(now, GOOD, 0);
		break;
	case 0xDD: where(now); break;
	case 0xDE: contents(now); break;
	default: fail(now, BAD_COMMAND);
	}
}

// --- Time ---

static void setNext(void) {
	int32_t next = S.requestAt < S.stepAt ? S.requestAt : S.stepAt;
	next = S.headAt < next ? S.headAt : next;
	pc88.cd.next = S.endsAt < next ? S.endsAt : next;
}

static void doStep(int32_t now) {
	unsigned const what = S.step;
	step(NEVER, NONE);
	switch (what) {
	case RELEASE:
		freeBus();
		step(now + US(17.6), SEIZE);
		break;
	case SELECTED: case SEIZE:
		S.phase = BUSY;
		step(now + US(53.8), TURN);
		break;
	case TURN:
		S.length = 0;
		enter(COMMAND, now + US(15.5));
		break;
	case RUN: run(now); break;
	case SOUGHT:
		S.audio = PAUSED;
		if (S.playAfter) {
			plays(now, S.head);
		}
		finish(now, GOOD, 0);
		break;
	case FINISH: finish(now, GOOD, 0); break;
	}
}

static void musicEnds(int32_t now) {
	if (S.playMode == 1 && S.playFrom < S.playTo) {
		int32_t const time = seekTime(S.head, S.playFrom);
		plays(now + time, S.playFrom);
		return;
	}
	silence();
	if (S.audioWait) {
		finish(now, GOOD, 0);
	}
}

// The 8257's channel 1 takes data from the drive, and the CPU waits for it
static void dma(int32_t now) {
	struct Pc88Dma* const d = &pc88.m.dma;
	if (!S.dma || S.phase != DATA_IN || !(d->mode & 1 << DMA_CHANNEL)) {
		return;
	}
	uint16_t const at = d->address[DMA_CHANNEL]++, count = d->count[DMA_CHANNEL];
	if (at >= 0xF000 && pc88FastText()) {
		pc88.m.fast[at & 0xFFF] = S.bus;
	} else {
		pc88.m.ram[at] = S.bus;
	}
	d->count[DMA_CHANNEL] = (uint16_t) ((count & 0xC000) | ((count - 1) & 0x3FFF));
	if (!(count & 0x3FFF)) {
		d->status |= 1 << DMA_CHANNEL;
		d->mode &= (uint8_t) (d->mode & 0x40 ? ~(1 << DMA_CHANNEL) : 0xFF);
	}
	pc88.m.clock += DMA_TAKES;
	take(now);
}

static void sectorEnds(int32_t now) {
	S.head++;
	if (S.head >= S.playTo || S.head >= pc88.cd.disc.end) {
		musicEnds(now);
		return;
	}
	subchannelQ(S.head, S.q);
	S.endsAt = now + SECTOR;
}

static void sectorRead(int32_t now) {
	bool const waited = S.reading && S.wanted == S.ahead;
	S.head = ++S.ahead;
	int32_t const from = S.reading || S.wanted > S.start ? S.wanted : S.start;
	S.headAt = S.ahead - from >= AHEAD || S.ahead >= pc88.cd.disc.end || !dataAt(S.ahead) ? NEVER : now + SECTOR;
	if (waited) {
		nextSector(now);
	}
}

void pc88CdTo(uint32_t clock) {
	while (pc88.cd.next <= (int32_t) clock) {
		int32_t const now = pc88.cd.next;
		if (S.stepAt == now) {
			doStep(now);
		}
		if (S.requestAt == now) {
			S.requestAt = NEVER;
			S.request = 1;
			dma(now);
		}
		if (S.headAt == now) {
			sectorRead(now);
		}
		if (S.endsAt == now) {
			sectorEnds(now);
		}
		setNext();
	}
}

void pc88CdFrame(uint32_t clocks) {
	pc88CdTo(clocks);
	int32_t* const times[] = { &S.requestAt, &S.stepAt, &S.motorAt, &S.headAt, &S.endsAt, &S.fadeAt };
	for (unsigned i = 0; i < sizeof(times) / sizeof(*times); i++) {
		if (*times[i] != NEVER) {
			*times[i] = *times[i] < -(1 << 28) ? -(1 << 28) : *times[i] - (int32_t) clocks;
		}
	}
	setNext();
}

// --- Sound ---

// Port 98: 2 and 3 no music, 4 and 5 it comes up, 6 and 7 it goes down, the odd ones slowly
static int32_t loudness(int32_t now) {
	if (S.fade < 2) {
		return 256;
	}
	if (S.fade < 4) {
		return 0;
	}
	int32_t const gone = now - S.fadeAt;
	if (gone > 0) {
		int64_t const f = S.faded + (int64_t) gone * 65536 / (!(S.fade & 1) ? MS(100) : S.fade & 2 ? MS(5000) : MS(1500));
		S.faded = f > 65536 ? 65536 : (int32_t) f;
		S.fadeAt = now;
	}
	return (S.fade & 2 ? 65536 - S.faded : S.faded) >> 8;
}

void pc88CdSound(uint32_t clock, int32_t* out) {
	if (S.audio != PLAYING || S.endsAt == NEVER) {
		return;
	}
	int32_t const now = (int32_t) clock, into = now - (S.endsAt - SECTOR);
	if (into < 0 || into >= SECTOR || dataAt(S.head)) {
		return;
	}
	const uint8_t* const at = rawOf(S.head) + (into * SAMPLES / SECTOR) * 4;
	int32_t const loud = loudness(now) * pc88.cd.volume;
	out[0] += (int16_t) (at[0] | at[1] << 8) * loud / (2 * 25600);
	out[1] += (int16_t) (at[2] | at[3] << 8) * loud / (2 * 25600);
}

// --- The interface ---

uint8_t pc88CdRead(unsigned port, uint32_t clock) {
	pc88CdTo(clock);
	switch (port) {
	case 0x90: {
		// BSY, REQ, MSG, C/D, I/O
		static const uint8_t lines[] = { 0, 0x90, 0x80, 0x80, 0x88, 0x98, 0xB8 };
		return (uint8_t) (lines[S.phase] | S.request << 6 | S.enabled);
	}
	case 0x91: {
		uint8_t const byte = S.bus;
		if (S.phase == DATA_IN || S.phase == STATUS || S.phase == MESSAGE) {
			take((int32_t) clock);
			setNext();
		}
		return byte;
	}
	case 0x98:   // (the BIOS goes by this clock before it asks the drive for anything, and leaves the drive alone without it)
		S.beat ^= !pc88.cd.noDisc;
		return (uint8_t) (S.beat << 7);
	case 0x99: return 0xCD;
	case 0x9B: case 0x9D: {
		int32_t level[2] = { 0, 0 };
		pc88CdSound(clock, level);
		int32_t const l = level[port == 0x9B];
		return (uint8_t) ((l < 0 ? -l : l) >> 7 & 0x7C);
	}
	}
	return 0xFF;
}

void pc88CdWrite(unsigned port, uint8_t value, uint32_t clock) {
	int32_t const now = (int32_t) clock;
	pc88CdTo(clock);
	switch (port) {
	case 0x90:
		if ((value & 1) && S.enabled) {
			selects(now);
		}
		break;
	case 0x91:
		S.out = value;
		if (S.phase == COMMAND || S.phase == DATA_OUT) {
			take(now);
		}
		break;
	case 0x94:
		if (value & 0x80) {
			freeBus();
			silence();
			S.length = 0;
			S.status = S.sense = 0;
		}
		break;
	case 0x98:
		S.fade = value & 7;
		S.faded = 0;
		S.fadeAt = now;
		break;
	case 0x99: S.rom = value >> 4 & 1; break;
	case 0x9F:
		S.enabled = value & 1;
		S.dma = value >> 6 & 1;
		if (S.request) {
			dma(now);
		}
		break;
	}
	setNext();
}

void pc88CdInsert(const struct Pc88Disc* disc) {
	struct Pc88Cd* const c = &pc88.cd;
	bool const busy = S.phase == DATA_IN || S.phase == BUSY;
	memset(&c->disc, 0, sizeof(c->disc));
	c->noDisc = !disc;
	if (disc) {
		c->disc = *disc;
	}
	c->rawAt = -1;
	S.motor = STOPPED;
	S.motorAt = S.headAt = NEVER;
	S.start = S.ahead = S.head = 0;
	silence();
	if (busy && S.step != TURN) {
		fail((int32_t) pc88.m.clock, NO_DISC);
	}
	setNext();
}

void pc88CdReset(void) {
	freeBus();
	silence();
	S.length = S.whole = 0;
	S.status = S.sense = 0;
	S.motor = STOPPED;
	S.motorAt = S.headAt = NEVER;
	S.head = S.start = S.ahead = S.wanted = S.left = 0;
	S.playMode = 3;
	S.playFrom = 0;
	S.playTo = pc88.cd.disc.end;
	S.enabled = S.dma = S.beat = S.fade = 0;
	S.rom = pc88.cd.fitted;
	S.switchesShown = 0;
	setNext();
}

void pc88CdPower(void) {
	// The memory switches as set up for this: 8 MHz, V2, a start from CD, and 80 by 25 characters
	static const uint8_t on[] = { 0x06, 0x0A, 0x0C, 0x0E, 0x10, 0x12, 0x13, 0x14 };
	static const char name[] = "\x0BNEC PC-8801";
	memset(&S, 0, sizeof(S));
	memset(S.switches, 0xFF, sizeof(S.switches));
	memset(S.switches, 0, 0x30);
	for (unsigned i = 0; i < sizeof(on); i++) {
		S.switches[on[i]] = 1;
	}
	S.switches[0x09] = 4;
	S.switches[0x11] = 0xFF;
	memcpy(&S.switches[0x20], name, sizeof(name) - 1);
	memcpy(&S.switches[0x30], S.switches, 0x30);   // (the BIOS compares the two)
	pc88CdReset();
}

static void inRange(int32_t* v, int32_t most) {
	*v = *v < 0 || *v > most ? 0 : *v;
}

void pc88CdLoaded(void) {
	int32_t const end = pc88.cd.disc.end;
	S.phase = S.phase > MESSAGE ? FREE : S.phase;
	S.step = S.step > FINISH ? NONE : S.step;
	S.motor = S.motor > READY ? STOPPED : S.motor;
	S.audio = S.audio > SEEKING ? SILENT : S.audio;
	S.length = S.length > sizeof(S.command) ? 0 : S.length;
	S.replyLength = S.replyLength > sizeof(S.reply) ? 0 : S.replyLength;
	S.at = S.at < (S.reading ? sectorSize() : sizeof(S.reply)) ? S.at : 0;
	S.request &= 1;
	S.enabled &= 1;
	S.dma &= 1;
	S.whole &= 1;
	S.rom &= 1;
	S.beat &= 1;
	S.fade &= 7;
	S.playMode &= 3;
	S.switchesShown &= 1;
	inRange(&S.faded, 65536);
	inRange(&S.head, end);
	inRange(&S.start, end);
	inRange(&S.ahead, end);
	inRange(&S.wanted, end);
	inRange(&S.left, 256);
	inRange(&S.playFrom, end);
	inRange(&S.playTo, end);
	int32_t* const times[] = { &S.requestAt, &S.stepAt, &S.motorAt, &S.headAt, &S.endsAt, &S.fadeAt };
	for (unsigned i = 0; i < sizeof(times) / sizeof(*times); i++) {
		*times[i] = *times[i] == NEVER ? NEVER : *times[i] < -(1 << 28) || *times[i] > 1 << 28 ? 0 : *times[i];
	}
	S.endsAt = S.audio == PLAYING ? (S.endsAt == NEVER ? 0 : S.endsAt) : NEVER;
	pc88.cd.rawAt = -1;
	setNext();
}
