/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The PC-8801mkIISR's sound: a YM2203 (three FM channels and a PSG), and the 2,400 Hz beeper. A later model has a YM2608 in the
// YM2203's place, and a Sound Board II is one beside it. All of them run at 4 MHz or twice that, and both kinds make an FM sample
// in the same time.

#include "pc88.h"

#include <string.h>

#define S pc88.m.sound
#define O pc88.m.opna

#define OPN_NAME(x) pc88Opn##x
#define OPN_CHANNELS 7
#define OPN_DAC 0
#define OPN_OPNB 1
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "opn.inc"
#define AY8910_NAME(x) pc88Ay##x
#define AY8910_PORT_IN(s, n) ((s) == &S.ay ? pc88Socket(n) : 0xFF)   // (the card's go nowhere)
#include "ay8910.inc"
#pragma GCC diagnostic pop

enum { SLOT = 16, FM_SAMPLE = 72, BUSY = 192, ENVELOPE = 16, BEEP = 832 };

static struct ResampleFilter filter;

// 1.5 dB a step: a channel's own 16 levels are the first and the odd ones, the envelope's are all of them.
static const int32_t levels[32] = {
	0, 91, 108, 128, 152, 181, 215, 256, 304, 362, 431, 512, 609, 724, 861, 1024,
	1218, 1448, 1722, 2048, 2435, 2896, 3444, 4096, 4871, 5793, 6889, 8192, 9742, 11585, 13777, 16384,
};

static int32_t levelOf(const struct Ay8910* chip, unsigned channel, uint8_t level) {
	// (Each step of the AY-3-8910's envelope is two of this one's.)
	bool const upper = level && (!(chip->regs[8 + channel] & ENVELOPE) || chip->envelopeHolding || chip->envelopeHalf == (chip->envelopeAttack != 0));
	return levels[level * 2 + upper];
}

// The DAC beside it, a YM3014, takes 10 bits and an exponent.
static int32_t dac(int32_t x) {
	x = x < -32768 ? -32768 : x > 32767 ? 32767 : x;
	int shift = 0;
	for (int32_t const size = x < 0 ? ~x : x; size >> shift >= 0x200; shift++) {
	}
	return x & -(1 << shift);
}

static bool inside(void) {
	return pc88.m.board == PC88_BOARD_INSIDE;
}

static bool card(void) {
	return pc88.m.board == PC88_BOARD_CARD;
}

static struct OpnaMemory memory(void) {
	return (struct OpnaMemory) { pc88.hasDrums ? pc88.drums : NULL, { O.ram, O.ram, sizeof(O.ram) } };
}

static int32_t psg(struct Ay8910* ay, unsigned divider) {
	int32_t sum = 0;
	// (Its own clock goes by the divider too: half as many T-states to a step with each lower one.)
	for (unsigned steps = 1u << divider, i = 0; i < steps; i++) {
		uint8_t level[3];
		pc88AyStep(ay, level);
		for (unsigned c = 0; c < 3; c++) {
			sum += pc88.muted >> c & 1 ? 0 : levelOf(ay, c, level[c]) >> divider;
		}
	}
	return sum;
}

static void opnaSlot(void) {
	if (O.rest <= SLOT) {
		struct OpnaMemory const m = memory();
		opnaClock(&O.chip, &m, O.heard);
		O.rest += FM_SAMPLE / (O.chip.divider + 1u);
	}
	O.rest -= SLOT;
	O.busy -= O.busy < SLOT ? O.busy : SLOT;
}

static int16_t clamped(int32_t x) {
	return (int16_t) (x < -32768 ? -32768 : x > 32767 ? 32767 : x);
}

void pc88SoundTo(uint32_t clock) {
	bool const opna = inside() || (card() && O.used);
	while (S.clock <= clock) {
		int32_t sum = psg(&S.ay, inside() ? O.chip.divider : S.divider);
		if (!inside()) {
			if (S.fm_ <= SLOT) {
				int32_t out[2];
				pc88OpnClockWide(&S.fm, out);
				S.heard = dac(out[0] * 2);
				S.fm_ += FM_SAMPLE / (S.divider + 1u);
			}
			S.fm_ -= SLOT;
		}
		S.busy -= S.busy < SLOT ? S.busy : SLOT;
		if (opna) {
			opnaSlot();
			sum += card() ? psg(&O.ay, O.chip.divider) : 0;
		}
		S.beep = (S.beep + SLOT) % (2 * BEEP);
		bool const beeping = (pc88.m.strobe & 0x20) && S.beep < BEEP;
		int32_t const both = (pc88.muted & 8 ? 0 : S.heard / 2) + sum / 4 + (beeping || (pc88.m.strobe & 0x80) ? 3000 : 0);
		bool const more = opna && !(pc88.muted & 8);
		int32_t out[2] = { both + (more ? O.heard[0] : 0), both + (more ? O.heard[1] : 0) };
		if (pc88.cd.fitted) {
			pc88CdSound(S.clock, out);
		}
		int16_t sample[2];
		if (resampleSlot(&S.out, &filter, clamped(out[0]), clamped(out[1]), sample) && pc88.soundFrames < PC88_SOUND_MOST) {
			memcpy(&pc88.samples[pc88.soundFrames++ * 2], sample, sizeof(sample));
		}
		S.clock += SLOT;
	}
}

static void opnaWrites(struct Ay8910* ay, unsigned port, uint8_t value) {
	struct OpnaMemory const m = memory();
	O.used = 1;
	if (!opnaWrite(&O.chip, &m, port, value)) {
		pc88AyStore(ay, (uint8_t) O.chip.address, value);
	} else if (port & 1) {
		O.busy = BUSY / 2 / (O.chip.divider + 1u);
	}
}

static uint8_t opnaReads(struct Ay8910* ay, unsigned port) {
	struct OpnaMemory const m = memory();
	int const value = opnaRead(&O.chip, &m, port);
	return value < 0 ? pc88AyLoad(ay, (uint8_t) O.chip.address) : (uint8_t) (value | (!(port & 1) && O.busy ? 0x80 : 0));
}

void pc88SoundWrite(unsigned port, uint8_t value) {
	if (port >= 0xA8) {
		if (port == 0xAA) {
			O.masked = value >> 7;
		} else if (card()) {
			opnaWrites(&O.ay, (port & 1) | (port & 4) >> 1, value);
		}
		return;
	}
	if (inside()) {
		opnaWrites(&S.ay, port & 3, value);
		return;
	}
	if (port & 2) {
		return;
	}
	if (!(port & 1)) {
		S.address = value;
		if (value == 0x2D || value == 0x2F || (value == 0x2E && !S.divider)) {
			S.divider = (uint8_t) (value - 0x2D);
		}
	} else if (S.address < 0x10) {
		pc88AyStore(&S.ay, S.address, value);
	} else {
		if ((S.address >= 0x24 && S.address <= 0x28) || (S.address >= 0x30 && S.address < 0xB4)) {
			pc88OpnWriteAddress(&S.fm, S.address);
			pc88OpnWriteData(&S.fm, S.address == 0x28 ? value & ~0x04 : value);   // (it has three voices)
		}
		S.busy = BUSY / (S.divider + 1u);
	}
}

uint8_t pc88SoundRead(unsigned port) {
	if (port >= 0xA8) {
		return card() ? opnaReads(&O.ay, (port & 1) | (port & 4) >> 1) : 0xFF;
	}
	if (inside()) {
		return opnaReads(&S.ay, port & 3);
	}
	if (port & 2) {
		return 0xFF;
	}
	if (port & 1) {
		return S.address < 0x10 ? pc88AyLoad(&S.ay, S.address) : 0;
	}
	return (uint8_t) ((pc88OpnReadStatus(&S.fm) & 3) | (S.busy ? 0x80 : 0));
}

bool pc88SoundInterrupt(bool silent) {
	return (!silent && (inside() ? opnaIrq(&O.chip) : (pc88OpnReadStatus(&S.fm) & 3) != 0)) || (card() && O.used && !O.masked && opnaIrq(&O.chip));
}

void pc88SoundReset(void) {
	pc88OpnPower(&S.fm);
	pc88AyPower(&S.ay);
	S.divider = S.address = 0;
	S.fm_ = FM_SAMPLE;
	S.busy = 0;
	S.heard = 0;
	opnaPower(&O.chip);
	pc88AyPower(&O.ay);
	O.rest = FM_SAMPLE;
	O.busy = 0;
	O.heard[0] = O.heard[1] = 0;
	O.masked = O.used = 0;
}

void pc88SoundPower(void) {
	resampleFilter(&filter, PC88_HZ / SLOT);
	S.clock = SLOT;
	pc88SoundReset();
}

void pc88SoundFrame(uint32_t clocks) {
	pc88SoundTo(clocks);
	S.clock -= clocks;
}

void pc88SoundLoaded(void) {
	pc88OpnLoaded(&S.fm);
	pc88AyLoaded(&S.ay);
	resampleLoaded(&S.out, &filter);
	S.clock = S.clock > SLOT ? SLOT : S.clock;
	S.divider = S.divider < 3 ? S.divider : 0;
	S.fm_ = S.fm_ > 2 * FM_SAMPLE ? FM_SAMPLE : S.fm_;
	S.busy = S.busy > BUSY ? BUSY : S.busy;
	S.beep %= 2 * BEEP;
	if (pc88.m.board != PC88_BOARD_NONE) {
		opnaLoaded(&O.chip);
		pc88AyLoaded(&O.ay);
		O.rest = O.rest > 2 * FM_SAMPLE ? FM_SAMPLE : O.rest;
		O.busy = O.busy > BUSY ? BUSY : O.busy;
	}
}
