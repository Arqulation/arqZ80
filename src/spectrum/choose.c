/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "spectrum.h"

#include <ctype.h>
#include <string.h>

// Which Spectrum a tape is for. Its name may say (No-Intro's and TOSEC's do: "48K", "[128K]", "48K-128K", "128K2a");
// else a game that has the 128's paging port in its code, LD BC,7FFD, is one that uses a 128 when it finds one.

// Whether a name has a word: `digits` then K, with nothing alphanumeric on either side
static bool says(const char* name, const char* word) {
	size_t const n = strlen(word);
	for (const char* p = name; *p; p++) {
		size_t i = 0;
		while (i < n && toupper((unsigned char) p[i]) == word[i]) {
			i++;
		}
		if (i == n && (p == name || !isalnum((unsigned char) p[-1])) && !isalnum((unsigned char) p[n])) {
			return true;
		}
	}
	return false;
}

static bool holds(const char* text, const char* word) {
	for (; *text; text++) {
		size_t i = 0;
		while (word[i] && tolower((unsigned char) text[i]) == word[i]) {
			i++;
		}
		if (!word[i]) {
			return true;
		}
	}
	return false;
}

int specTimexNamed(const char* path) {
	return holds(path, "tc2048") ? SPEC_TC2048 : holds(path, "tc2068") ? SPEC_TC2068 :
		holds(path, "ts2068") || holds(path, "timex") ? SPEC_TS2068 : -1;
}

unsigned specTapeModel(const struct ArqTape* tape, const char* name) {
	if (name) {
		// The +2A pages differently, and a tape may have a version for each
		if (says(name, "128K2A") || says(name, "+2A")) {
			return SPEC_PLUS2A;
		}
		if (says(name, "128K")) {
			return SPEC_128K;
		}
		if (says(name, "48K") || says(name, "16K")) {
			return SPEC_48K;
		}
	}
	static const uint8_t paging[3] = { 0x01, 0xFD, 0x7F };
	for (size_t i = 0; i + sizeof(paging) <= tape->size; i++) {
		if (!memcmp(tape->file + i, paging, sizeof(paging))) {
			return SPEC_128K;
		}
	}
	return SPEC_48K;
}

bool specTapeIn48(const struct ArqTape* tape, const char* name) {
	if (name && says(name, "128K")) {
		return false;
	}
	// The 128's BASIC runs code of its own from 5B00 to 5BFF, so a first program that loads something there, by its header, can't
	// have come from it
	static const uint8_t header[3] = { 0x13, 0x00, 0x00 };
	unsigned programs = 0;
	for (size_t i = 0; i + 20 <= tape->size && programs < 2; i++) {
		const uint8_t* const h = tape->file + i;
		if (memcmp(h, header, sizeof(header)) || h[3] > 3) {
			continue;
		}
		programs += !h[3];
		unsigned const from = h[16] | h[17] << 8, to = from + (h[14] | h[15] << 8);
		if (h[3] == 3 && from >= 0x4000 && from < 0x5C00 && to > 0x5B00 && to <= 0x10000) {
			return true;
		}
	}
	// 5B5C is where the 128's BASIC keeps what it last wrote to the paging port. It's 0 when the machine started in
	// its 48 BASIC, so a game that pages by it would bring the 128's ROM in. Its uses: LD with A, BC, DE or HL, and
	// the number in a BASIC line, as a PEEK has it.
	// And the 128's ROM paged in, by A = 0 to the port, needs what that BASIC sets up in memory for its interrupts
	static const uint8_t rom0[][7] = { { 0x01, 0xFD, 0x7F, 0xAF, 0xED, 0x79 }, { 0x01, 0xFD, 0x7F, 0x3E, 0x00, 0xED, 0x79 } };
	const uint8_t* const d = tape->file;
	for (size_t i = 0; i + 7 <= tape->size; i++) {
		if (d[i] == 0x01 && (!memcmp(d + i, rom0[0], 6) || !memcmp(d + i, rom0[1], 7))) {
			return false;
		}
	}
	for (size_t i = 1; i + 2 < tape->size; i++) {
		if (d[i] == 0x5C && d[i + 1] == 0x5B) {
			uint8_t const before = d[i - 1];
			if (before == 0x3A || before == 0x32 || before == 0x21 || before == 0x11 || before == 0x01 ||
				(i > 1 && d[i - 2] == 0xED && (before & 0xC7) == 0x43) || (i > 1 && !before && !d[i - 2] && !d[i + 2])) {
				return false;
			}
		}
	}
	return true;
}
