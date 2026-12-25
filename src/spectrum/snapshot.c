/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "spectrum.h"

#include <string.h>

// Snapshots: .z80 (its three versions, by worldofspectrum.org/faq/reference/z80format.htm) and .sna.

enum { SNA_48K = 49179, SNA_128K = 131103, SNA_128K_LONG = 147487 };

static uint16_t le16(const uint8_t* p) {
	return (uint16_t) (p[0] | p[1] << 8);
}

static bool isSna(size_t size) {
	return size == SNA_48K || size == SNA_128K || size == SNA_128K_LONG;
}

int specSnapshotModel(const uint8_t* d, size_t size) {
	if (isSna(size)) {
		// (Only one made with TR-DOS's ROM paged in needs a Pentagon)
		return size == SNA_48K ? SPEC_48K : d[SNA_48K + 3] == 1 ? SPEC_PENTAGON : SPEC_128K;
	}
	if (size < 31) {
		return -1;
	}
	if (le16(d + 6)) {
		return SPEC_48K;
	}
	unsigned const more = size > 38 ? le16(d + 30) : 0;
	if (more != 23 && more != 54 && more != 55) {
		return -1;
	}
	unsigned const hardware = d[34];
	bool const modified = d[37] & 0x80;
	if (hardware <= 1 || (more > 23 && hardware == 3)) {
		return modified ? SPEC_16K : SPEC_48K;
	}
	switch (hardware) {
	case 3: case 4: case 5: case 6: return modified ? SPEC_PLUS2 : SPEC_128K;
	case 12: return SPEC_PLUS2;
	case 7: case 8: return modified ? SPEC_PLUS2A : SPEC_PLUS3;
	case 13: return SPEC_PLUS2A;
	case 9: return SPEC_PENTAGON;
	default: return -1;
	}
}

// A run of bytes packed as ED ED count value; true when it fills its place exactly
static bool unpack(uint8_t* out, size_t room, const uint8_t* in, size_t size, size_t* used) {
	size_t at = 0, n = 0;
	while (n < room && at < size) {
		if (at + 4 <= size && in[at] == 0xED && in[at + 1] == 0xED) {
			size_t const count = in[at + 2];
			if (count > room - n) {
				return false;
			}
			memset(out + n, in[at + 3], count);
			n += count;
			at += 4;
		} else {
			out[n++] = in[at++];
		}
	}
	*used = at;
	return n == room;
}

static void flags(void) {
	uint8_t const f = spec.m.cpu.af.byte.lo;
	spec.m.cpu.cf = f & 1, spec.m.cpu.nf = f >> 1 & 1, spec.m.cpu.pf = f >> 2 & 1, spec.m.cpu.xf = f >> 3 & 1;
	spec.m.cpu.hf = f >> 4 & 1, spec.m.cpu.yf = f >> 5 & 1, spec.m.cpu.zf = f >> 6 & 1, spec.m.cpu.sf = f >> 7;
}

static bool loadSna(const uint8_t* d, size_t size) {
	struct Z80* const c = &spec.m.cpu;
	c->ir.byte.hi = d[0];
	c->hl_.word = le16(d + 1), c->de_.word = le16(d + 3), c->bc_.word = le16(d + 5), c->af_.word = le16(d + 7);
	c->hl.word = le16(d + 9), c->de.word = le16(d + 11), c->bc.word = le16(d + 13);
	c->iy.word = le16(d + 15), c->ix.word = le16(d + 17);
	c->iff1 = c->iff2 = d[19] >> 2 & 1;
	c->ir.byte.lo = d[20];
	c->af.word = le16(d + 21);
	c->sp = le16(d + 23);
	c->im = d[25] < 3 ? d[25] : 1;
	spec.m.border = d[26] & 7;
	const uint8_t* const ram = d + 27;
	memcpy(spec.m.ram[5], ram, 0x4000);
	memcpy(spec.m.ram[2], ram + 0x4000, 0x4000);
	if (size == SNA_48K) {
		memcpy(spec.m.ram[0], ram + 0x8000, 0x4000);
		// Its PC is on the stack, as the RETN that starts it finds it
		unsigned pc = 0;
		for (unsigned i = 0; i < 2; i++) {
			uint16_t const a = (uint16_t) (c->sp + i);
			pc |= a < 0x4000 ? 0 : (unsigned) ram[a - 0x4000] << 8 * i;
		}
		c->pc = (uint16_t) pc;
		c->sp = (uint16_t) (c->sp + 2);
	} else {
		const uint8_t* p = d + SNA_48K;
		c->pc = le16(p);
		unsigned const top = p[2] & 7;
		specPage(p[2]);
		specPageTrdos(p[3] == 1);
		memcpy(spec.m.ram[top], ram + 0x8000, 0x4000);
		p += 4;
		for (unsigned bank = 0; bank < 8 && p + 0x4000 <= d + size; bank++) {
			if (bank != 5 && bank != 2 && bank != top) {
				memcpy(spec.m.ram[bank], p, 0x4000);
				p += 0x4000;
			}
		}
	}
	return true;
}

static bool loadZ80(const uint8_t* d, size_t size, bool has128) {
	struct Z80* const c = &spec.m.cpu;
	uint8_t const some = d[12] == 0xFF ? 1 : d[12];
	c->af.word = (uint16_t) (d[0] << 8 | d[1]);
	c->bc.word = le16(d + 2), c->hl.word = le16(d + 4), c->pc = le16(d + 6), c->sp = le16(d + 8);
	c->ir.byte.hi = d[10];
	c->ir.byte.lo = (uint8_t) ((d[11] & 0x7F) | some << 7);
	spec.m.border = some >> 1 & 7;
	c->de.word = le16(d + 13), c->bc_.word = le16(d + 15), c->de_.word = le16(d + 17), c->hl_.word = le16(d + 19);
	c->af_.word = (uint16_t) (d[21] << 8 | d[22]);
	c->iy.word = le16(d + 23), c->ix.word = le16(d + 25);
	c->iff1 = d[27] != 0, c->iff2 = d[28] != 0;
	c->im = (d[29] & 3) < 3 ? d[29] & 3 : 1;
	size_t used;
	if (c->pc) {
		// Version 1: the 48K in one piece
		static uint8_t whole[0xC000];
		if (some & 0x20) {
			if (!unpack(whole, sizeof(whole), d + 30, size - 30, &used)) {
				return false;
			}
		} else {
			if (size - 30 < sizeof(whole)) {
				return false;
			}
			memcpy(whole, d + 30, sizeof(whole));
		}
		memcpy(spec.m.ram[5], whole, 0x4000);
		memcpy(spec.m.ram[2], whole + 0x4000, 0x4000);
		memcpy(spec.m.ram[0], whole + 0x8000, 0x4000);
		return true;
	}
	unsigned const more = le16(d + 30);
	c->pc = le16(d + 32);
	if (has128) {
		specPage(d[35]);
		specPage3(more > 54 ? d[86] : 4);
		for (unsigned r = 0; r < 16; r++) {
			specAyWrite(r, d[39 + r]);
		}
		spec.m.ay.address = d[38] & 15;
	}
	size_t at = 32 + (size_t) more;
	unsigned loaded = 0;
	while (at + 3 <= size) {
		size_t const length = le16(d + at);
		unsigned const page = d[at + 2];
		at += 3;
		// Page numbers from 3: a 128K's banks in order; a 48K's by where they are
		int const bank = has128 ? (int) page - 3 : page == 8 ? 5 : page == 4 ? 2 : page == 5 ? 0 : -1;
		size_t const packed = length == 0xFFFF ? 0x4000 : length;
		if (packed > size - at) {
			return loaded != 0;
		}
		if (bank >= 0 && bank < 8) {
			if (length == 0xFFFF) {
				memcpy(spec.m.ram[bank], d + at, 0x4000);
			} else if (!unpack(spec.m.ram[bank], 0x4000, d + at, packed, &used)) {
				return false;
			}
			loaded++;
		}
		at += packed;
	}
	return loaded != 0;
}

bool specSnapshot(const uint8_t* d, size_t size) {
	int const model = specSnapshotModel(d, size);
	if (model < 0 || !(isSna(size) ? loadSna(d, size) : loadZ80(d, size, specHas128(spec.m.model)))) {
		return false;
	}
	flags();
	return true;
}
