/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "zx81.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// The programs on a tape. Neither machine's tapes have more than bits: a byte is 8 of them, a 0 of 4 pulses and a 1 of 9.
// A .tzx keeps them as symbols in its generalized data blocks, so the bytes are there to be read.

static uint32_t word(const uint8_t* p, unsigned bytes) {
	uint32_t v = 0;
	while (bytes--) {
		v = v << 8 | p[bytes];
	}
	return v;
}

// A block's body length by its number, or the rest of the file where it isn't known
static size_t blockLength(uint8_t id, const uint8_t* p, size_t left) {
	static const struct {
		uint8_t id, fixed, at, bytes, times;
	} kinds[] = {
		{ 0x10, 4, 2, 2, 1 }, { 0x11, 18, 15, 3, 1 }, { 0x12, 4, 0, 0, 0 }, { 0x13, 1, 0, 1, 2 }, { 0x14, 10, 7, 3, 1 }, { 0x15, 8, 5, 3, 1 },
		{ 0x18, 4, 0, 4, 1 }, { 0x19, 4, 0, 4, 1 }, { 0x20, 2, 0, 0, 0 }, { 0x21, 1, 0, 1, 1 }, { 0x22, 0, 0, 0, 0 }, { 0x24, 2, 0, 0, 0 },
		{ 0x25, 0, 0, 0, 0 }, { 0x30, 1, 0, 1, 1 }, { 0x31, 2, 1, 1, 1 }, { 0x32, 2, 0, 2, 1 }, { 0x33, 1, 0, 1, 3 }, { 0x35, 20, 16, 4, 1 },
		{ 0x5A, 9, 0, 0, 0 },
	};
	for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds); i++) {
		if (kinds[i].id == id) {
			if (left < kinds[i].fixed) {
				return left;
			}
			size_t const length = kinds[i].fixed + (size_t) word(p + kinds[i].at, kinds[i].bytes) * kinds[i].times;
			return length < left ? length : left;
		}
	}
	return left;
}

// A generalized block's data as bytes, where it has two symbols: the one with more pulses is a 1. Those of other computers'
// tapes have two pulses each
static size_t bitsOf(const uint8_t* p, size_t length, uint8_t* out) {
	if (length < 18) {
		return 0;
	}
	unsigned const pilotMost = p[10], pilotKinds = p[11] ? p[11] : 256, most = p[16], kinds = p[17];
	uint32_t const pilots = word(p + 6, 4), bits = word(p + 12, 4);
	size_t at = 18 + (pilots ? pilotKinds * (1 + 2 * (size_t) pilotMost) + 3 * (size_t) pilots : 0);
	size_t const symbol = 1 + 2 * (size_t) most;
	if (kinds != 2 || at > length || length - at < 2 * symbol || (length - at - 2 * symbol) < (size_t) bits / 8) {
		return 0;
	}
	unsigned pulses[2] = { 0, 0 };
	for (unsigned k = 0; k < 2; k++) {
		for (unsigned i = 0; i < most; i++) {
			pulses[k] += word(p + at + k * symbol + 1 + i * 2, 2) != 0;
		}
	}
	if (pulses[0] < 4 || pulses[1] < 4 || pulses[0] == pulses[1]) {
		return 0;
	}
	at += 2 * symbol;
	for (size_t i = 0; i < bits / 8; i++) {
		out[i] = pulses[1] > pulses[0] ? p[at + i] : (uint8_t) ~p[at + i];
	}
	return bits / 8;
}

static void add(size_t at, size_t size) {
	if (size && zx81.programCount < sizeof(zx81.programs) / sizeof(*zx81.programs)) {
		zx81.programs[zx81.programCount++] = (struct Zx81Program) { (uint32_t) at, (uint32_t) size };
	}
}

// A ZX80's program starts with its variables at 4000, among them where its lines and its variables end. A ZX81's starts with
// a name, whose last character has bit 7, and then a 0 (4009, the version)
static bool isZx80s(const uint8_t* p, size_t size) {
	for (size_t i = 0; i < 128 && i + 1 < size; i++) {
		if (p[i] & 0x80) {
			if (!p[i + 1]) {
				return false;
			}
			break;
		}
	}
	return size >= 40 && word(p + 8, 2) >= 0x4028 && word(p + 8, 2) <= word(p + 10, 2) && word(p + 10, 2) - 0x4000 <= size;
}

static bool ends(const char* name, const char* with) {
	size_t const n = strlen(name), w = strlen(with);
	if (n < w) {
		return false;
	}
	for (size_t i = 0; i < w; i++) {
		if (tolower((unsigned char) name[n - w + i]) != with[i]) {
			return false;
		}
	}
	return true;
}

bool zx81AddTape(const uint8_t* data, size_t size, const char* name) {
	uint32_t const before = zx81.programCount;
	// (a .tzx's bytes are fewer than its own, and a .p gets a name and perhaps its last byte)
	uint8_t* const more = data && size ? realloc(zx81.tape, zx81.tapeSize + size + 2) : NULL;
	if (!more) {
		return false;
	}
	zx81.tape = more;
	size_t made = zx81.tapeSize;
	if (size > 10 && !memcmp(data, "ZXTape!\x1A", 8)) {
		for (size_t at = 10; at < size;) {
			uint8_t const id = data[at++];
			size_t const length = blockLength(id, data + at, size - at);
			if (id == 0x19) {
				size_t const bytes = bitsOf(data + at, length, zx81.tape + made);
				add(made, bytes);
				made += bytes;
			}
			at += length;
		}
	} else {
		// A .p has no name of its own: any will do
		bool const named = ends(name, ".p81") || ends(name, ".o") || ends(name, ".80");
		zx81.tape[made] = 0xA6;
		memcpy(zx81.tape + made + !named, data, size);
		size_t bytes = size + !named;
		// One that lacks its last byte: that's always the 80 which ends the variables, just before the address in E_LINE
		if (!named && ends(name, ".p") && size > 0x74 && word(data + 11, 2) == 0x4009 + size + 1) {
			zx81.tape[made + bytes++] = 0x80;
		}
		add(made, bytes);
		made += bytes;
	}
	zx81.tapeSize = made;
	return zx81.programCount > before;
}

int zx81InsertTape(const uint8_t* data, size_t size, const char* name) {
	free(zx81.tape);
	zx81.tape = NULL;
	zx81.tapeSize = 0;
	zx81.programCount = 0;
	zx81.m.program = zx81.m.at = 0;
	if (!zx81AddTape(data, size, name)) {
		return -1;
	}
	if (memcmp(data, "ZXTape!", size < 7 ? size : 7)) {
		return ends(name, ".o") || ends(name, ".80") ? ZX_80 : ZX_81;
	}
	return isZx80s(zx81.tape + zx81.programs[0].at, zx81.programs[0].size) ? ZX_80 : ZX_81;
}
