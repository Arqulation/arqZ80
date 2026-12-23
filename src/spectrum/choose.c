/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "spectrum.h"

#include <ctype.h>
#include <string.h>

// Which Spectrum a tape is for. Its name may say (No-Intro's and TOSEC's do: "48K", "[128K]", "48K-128K");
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

unsigned specTapeModel(const struct ArqTape* tape, const char* name) {
	if (name) {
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
