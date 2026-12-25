/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The PC-8801mkIISR's sound: a YM2203 (three FM channels and a PSG), and the 2,400 Hz beeper.

#include "pc88.h"

#include <string.h>

#define S pc88.m.sound

#define OPN_NAME(x) pc88Opn##x
#define OPN_CHANNELS 7
#define OPN_DAC 0
#define OPN_OPNB 1
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "opn.inc"
#define AY8910_NAME(x) pc88Ay##x
#define AY8910_PORT_IN(s, n) ((uint8_t) ~((n) ? pc88.stick >> 4 : pc88.stick & 15))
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

void pc88SoundTo(uint32_t clock) {
	while (S.clock <= clock) {
		int32_t sum = 0;
		// (The PSG's own clock goes by the divider too: half as many T-states to a step with each lower one.)
		for (unsigned steps = 1u << S.divider, i = 0; i < steps; i++) {
			uint8_t level[3];
			pc88AyStep(&S.ay, level);
			for (unsigned c = 0; c < 3; c++) {
				sum += pc88.muted >> c & 1 ? 0 : levelOf(&S.ay, c, level[c]) >> S.divider;
			}
		}
		if (S.fm_ <= SLOT) {
			int32_t out[2];
			pc88OpnClockWide(&S.fm, out);
			S.heard = dac(out[0] * 2);
			S.fm_ += FM_SAMPLE / (S.divider + 1u);
		}
		S.fm_ -= SLOT;
		S.busy -= S.busy < SLOT ? S.busy : SLOT;
		S.beep = (S.beep + SLOT) % (2 * BEEP);
		bool const beeping = (pc88.m.strobe & 0x20) && S.beep < BEEP;
		int32_t mixed = (pc88.muted & 8 ? 0 : S.heard / 2) + sum / 4 + (beeping || (pc88.m.strobe & 0x80) ? 3000 : 0);
		mixed = mixed < -32768 ? -32768 : mixed > 32767 ? 32767 : mixed;
		int16_t sample[2];
		if (resampleSlot(&S.out, &filter, mixed, mixed, sample) && pc88.soundFrames < PC88_SOUND_MOST) {
			memcpy(&pc88.samples[pc88.soundFrames++ * 2], sample, sizeof(sample));
		}
		S.clock += SLOT;
	}
}

void pc88SoundWrite(unsigned port, uint8_t value) {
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
	if (port & 1) {
		return S.address < 0x10 ? pc88AyLoad(&S.ay, S.address) : 0;
	}
	return (uint8_t) ((pc88OpnReadStatus(&S.fm) & 3) | (S.busy ? 0x80 : 0));
}

bool pc88SoundInterrupt(void) {
	return pc88OpnReadStatus(&S.fm) & 3;
}

void pc88SoundReset(void) {
	pc88OpnPower(&S.fm);
	pc88AyPower(&S.ay);
	S.divider = S.address = 0;
	S.fm_ = FM_SAMPLE;
	S.busy = 0;
	S.heard = 0;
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
}
