/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdint.h>

// A machine's sound, made in slots of a fixed length, taken down to 48,000 samples a second by a windowed sinc.

enum { SOUND_RATE = 48000, SOUND_TAPS = 72, SOUND_PHASES = 64 };

// A save state's
struct Resample {
	uint32_t phase;          // slots, in 1/slotRate of a sample's length
	uint32_t at;
	int16_t slots[2][SOUND_TAPS * 2];
	int32_t in[2], out[2];   // the DC blocker
};

struct ResampleFilter {
	uint32_t slotRate;       // slots a second
	int16_t taps[SOUND_PHASES][SOUND_TAPS];
};

void resampleFilter(struct ResampleFilter* f, uint32_t slotRate);
// A slot in; whether a sample came out of it
int resampleSlot(struct Resample* r, const struct ResampleFilter* f, int left, int right, int16_t sample[2]);
void resampleLoaded(struct Resample* r, const struct ResampleFilter* f);
