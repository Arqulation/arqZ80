/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "resample.h"

#include <math.h>

void resampleFilter(struct ResampleFilter* f, uint32_t slotRate) {
	f->slotRate = slotRate;
	// Cut off at 20 kHz, under a Blackman window
	double const cutoff = 20000.0 / slotRate;
	for (int p = 0; p < SOUND_PHASES; p++) {
		double taps[SOUND_TAPS], sum = 0;
		for (int i = 0; i < SOUND_TAPS; i++) {
			double const x = i - (SOUND_TAPS / 2 - 1) - p / (double) SOUND_PHASES, w = (x + SOUND_TAPS / 2) / SOUND_TAPS;
			double const sinc = fabs(x) < 1e-9 ? 2 * cutoff : sin(2 * M_PI * cutoff * x) / (M_PI * x);
			taps[i] = sinc * (0.42 - 0.5 * cos(2 * M_PI * w) + 0.08 * cos(4 * M_PI * w));
			sum += taps[i];
		}
		for (int i = 0; i < SOUND_TAPS; i++) {
			f->taps[p][i] = (int16_t) lrint(taps[i] / sum * 32768);
		}
	}
}

int resampleSlot(struct Resample* r, const struct ResampleFilter* f, int left, int right, int16_t sample[2]) {
	// Each slot is kept twice, so that the filter always reads a straight run
	uint32_t const at = r->at;
	r->slots[0][at] = r->slots[0][at + SOUND_TAPS] = (int16_t) left;
	r->slots[1][at] = r->slots[1][at + SOUND_TAPS] = (int16_t) right;
	r->at = at + 1 == SOUND_TAPS ? 0 : at + 1;
	r->phase += SOUND_RATE;
	if (r->phase < f->slotRate) {
		return 0;
	}
	r->phase -= f->slotRate;
	const int16_t* const taps = f->taps[r->phase * SOUND_PHASES / SOUND_RATE % SOUND_PHASES];
	for (int side = 0; side < 2; side++) {
		const int16_t* const in = &r->slots[side][r->at];
		int32_t sum = 0;
		for (int i = 0; i < SOUND_TAPS; i++) {
			sum += taps[SOUND_TAPS - 1 - i] * in[i];
		}
		// A DC blocker, as the output's capacitor: about 8 Hz
		int32_t const now = sum >> 15;
		int32_t out = (now - r->in[side]) * 256 + r->out[side];
		out -= out >> 10;
		r->in[side] = now;
		r->out[side] = out;
		out >>= 8;
		sample[side] = (int16_t) (out < -32768 ? -32768 : out > 32767 ? 32767 : out);
	}
	return 1;
}

void resampleLoaded(struct Resample* r, const struct ResampleFilter* f) {
	r->at %= SOUND_TAPS;
	r->phase %= f->slotRate;
}
