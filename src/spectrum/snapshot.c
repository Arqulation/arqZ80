/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "spectrum.h"

#include <string.h>
#include <zlib.h>

// Snapshots: .z80 (its three versions, by worldofspectrum.org/faq/reference/z80format.htm), .sna, and .szx (ZX-State,
// by spectaculator.com/docs/zx-state/).

enum { SNA_48K = 49179, SNA_128K = 131103, SNA_128K_LONG = 147487 };

static uint16_t le16(const uint8_t* p) {
	return (uint16_t) (p[0] | p[1] << 8);
}

static bool isSna(size_t size) {
	return size == SNA_48K || size == SNA_128K || size == SNA_128K_LONG;
}

// .szx: an 8-byte header and then blocks, each a 4-byte name, its length and that many bytes. Read: Z80R (the
// processor), SPCR (the ports), AY (the sound chip) and RAMP (a 16K page of RAM). A file that needs other memory
// than this in the processor's sight is refused: a ROM of its own, an Interface 2 or Timex cartridge, or an
// interface's ROM or RAM paged in (but for a Pentagon's TR-DOS, by B128). Every other block is passed over, among
// them the tape, the disks, the joysticks and the keyboard.
enum { SZX_MOST = 16 << 20, SZX_PACKED_MOST = 0x4000 + 0x400 };

struct Szx {
	int model;
	uint8_t minor;
	const uint8_t* cpu;
	const uint8_t* ports;
	const uint8_t* ay;
	bool trdos;
	unsigned pages;          // a bit for each page the file has
	uint8_t ram[8][0x4000];
};

static uint32_t le32(const uint8_t* p) {
	return le16(p) | (uint32_t) le16(p + 2) << 16;
}

static bool isSzx(const uint8_t* d, size_t size) {
	return size >= 8 && !memcmp(d, "ZXST", 4);
}

// The machines arqZ80 has, by the header's number; -1 for one it hasn't
static int szxModel(uint8_t machine) {
	static const int8_t models[] = { SPEC_16K, SPEC_48K, SPEC_128K, SPEC_PLUS2, SPEC_PLUS2A, SPEC_PLUS3, -1, SPEC_PENTAGON };
	return machine < sizeof(models) ? models[machine] : -1;
}

static bool szxPage(struct Szx* s, const uint8_t* b, size_t length) {
	if (length < 3 || b[2] >= 8 || s->pages & 1u << b[2]) {
		return false;
	}
	size_t const held = length - 3;
	if (!(le16(b) & 1)) {
		if (held != 0x4000) {
			return false;
		}
		memcpy(s->ram[b[2]], b + 3, 0x4000);
	} else {
		if (held > SZX_PACKED_MOST) {
			return false;
		}
		uLongf out = 0x4000;
		uLong in = (uLong) held;
		if (uncompress2(s->ram[b[2]], &out, b + 3, &in) != Z_OK || out != 0x4000 || in != held) {
			return false;
		}
	}
	s->pages |= 1u << b[2];
	return true;
}

// A block kept once, at least as long as its fields
static bool szxKeep(const uint8_t** at, const uint8_t* b, size_t length, size_t fields) {
	if (*at || length < fields) {
		return false;
	}
	*at = b;
	return true;
}

static bool szxBlock(struct Szx* s, const uint8_t* name, const uint8_t* b, size_t length) {
	if (!memcmp(name, "Z80R", 4)) {
		return szxKeep(&s->cpu, b, length, 37) && b[28] < 3;
	}
	if (!memcmp(name, "SPCR", 4)) {
		return szxKeep(&s->ports, b, length, 8);
	}
	if (!memcmp(name, "AY\0\0", 4)) {
		return szxKeep(&s->ay, b, length, 18);
	}
	if (!memcmp(name, "RAMP", 4)) {
		return szxPage(s, b, length);
	}
	// A Beta 128: paged in is flag 4, and a ROM of its own flag 2
	if (!memcmp(name, "B128", 4)) {
		if (length < 4) {
			return false;
		}
		if (!(le32(b) & 4)) {
			return true;
		}
		s->trdos = true;
		return s->model == SPEC_PENTAGON && !(le32(b) & 2);
	}
	if (!memcmp(name, "ROM\0", 4) || !memcmp(name, "IF2R", 4) || !memcmp(name, "DOCK", 4) || !memcmp(name, "LEC\0", 4) || !memcmp(name, "ZXCF", 4)) {
		return false;
	}
	// The interfaces that say whether their memory is paged in
	if (!memcmp(name, "IF1\0", 4)) {
		return length >= 2 && !(le16(b) & 4);
	}
	if (!memcmp(name, "MFCE", 4)) {
		return length >= 2 && !(b[1] & 1);
	}
	if (!memcmp(name, "OPUS", 4) || !memcmp(name, "PLSD", 4) || !memcmp(name, "SNET", 4)) {
		return length >= 4 && !(le32(b) & 1);
	}
	if (!memcmp(name, "USPE", 4)) {
		return length >= 1 && !b[0];
	}
	if (!memcmp(name, "ZXAT", 4)) {
		return length >= 8 && b[7] == 0xFF;
	}
	return true;
}

// Reads a whole file before anything of the machine is touched
static bool readSzx(const uint8_t* d, size_t size, struct Szx* s) {
	if (size > SZX_MOST || d[4] != 1) {
		return false;
	}
	s->model = szxModel(d[6]);
	s->minor = d[5];
	s->cpu = s->ports = s->ay = NULL;
	s->trdos = false;
	s->pages = 0;
	if (s->model < 0) {
		return false;
	}
	for (size_t at = 8; at < size;) {
		if (size - at < 8) {
			return false;
		}
		size_t const length = le32(d + at + 4);
		if (length > size - at - 8 || !szxBlock(s, d + at, d + at + 8, length)) {
			return false;
		}
		at += 8 + length;
	}
	unsigned const needed = s->model == SPEC_16K ? 1u << 5 : s->model == SPEC_48K ? 1u << 5 | 1u << 2 | 1u << 0 : 0xFF;
	return s->cpu && s->ports && (s->pages & needed) == needed;
}

// The byte of RAM the processor sees at an address, or -1 in the ROM
static int szxByte(const struct Szx* s, uint16_t address) {
	if (address < 0x4000) {
		return -1;
	}
	unsigned const page = address < 0x8000 ? 5 : address < 0xC000 ? 2 : specHas128(spec.m.model) ? s->ports[1] & 7u : 0;
	return s->ram[page][address & 0x3FFF];
}

static bool loadSzx(const struct Szx* s) {
	struct Z80* const c = &spec.m.cpu;
	if (s->trdos && !specHasBeta(spec.m.model)) {
		return false;
	}
	for (unsigned page = 0; page < 8; page++) {
		if (s->pages & 1u << page) {
			memcpy(spec.m.ram[page], s->ram[page], 0x4000);
		}
	}
	spec.m.border = s->ports[0] & 7;
	spec.m.ear = s->ports[3] >> 3 & 3;
	specPage(s->ports[1]);
	specPage3(s->ports[2]);
	specPageTrdos(s->trdos);
	if (s->ay && specHasAy(spec.m.model)) {
		for (unsigned r = 0; r < 16; r++) {
			specAyWrite(r, s->ay[2 + r]);
		}
		spec.m.ay.address = s->ay[1] & 15;
	}
	const uint8_t* const b = s->cpu;
	c->af.word = le16(b), c->bc.word = le16(b + 2), c->de.word = le16(b + 4), c->hl.word = le16(b + 6);
	c->af_.word = le16(b + 8), c->bc_.word = le16(b + 10), c->de_.word = le16(b + 12), c->hl_.word = le16(b + 14);
	c->ix.word = le16(b + 16), c->iy.word = le16(b + 18), c->sp = le16(b + 20), c->pc = le16(b + 22);
	c->ir.byte.hi = b[24], c->ir.byte.lo = b[25];
	c->iff1 = b[26] != 0, c->iff2 = b[27] != 0;
	c->im = b[28];
	spec.m.clock = le32(b + 29) % specFrameClocks(spec.m.model);
	c->ei = b[34] & 1;
	c->halt = b[34] >> 1 & 1;
	c->q = b[34] >> 2 & 1;
	// (MEMPTR came with version 1.4)
	c->wz.word = s->minor >= 4 ? le16(b + 35) : 0;
	// A halted Z80 is past its HALT here; a file may leave PC on it
	if (c->halt && szxByte(s, c->pc) == 0x76 && szxByte(s, (uint16_t) (c->pc - 1)) != 0x76) {
		c->pc++;
	}
	return true;
}

// (128K: too large for the stack)
static struct Szx szx;

int specSnapshotModel(const uint8_t* d, size_t size) {
	if (isSzx(d, size)) {
		return readSzx(d, size, &szx) ? szx.model : -1;
	}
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
	if (model < 0 || !(isSzx(d, size) ? loadSzx(&szx) : isSna(size) ? loadSna(d, size) : loadZ80(d, size, specHas128(spec.m.model)))) {
		return false;
	}
	flags();
	return true;
}
