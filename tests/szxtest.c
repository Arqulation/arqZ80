/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// szxtest: .szx snapshots made here, each loaded or refused
#include "spectrum/spectrum.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static int failures;
#define CHECK(x) do { if (!(x)) { failures++; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static uint8_t file[0x40000];
static size_t length;

static void put32(uint8_t* p, uint32_t v) {
	p[0] = (uint8_t) v, p[1] = (uint8_t) (v >> 8), p[2] = (uint8_t) (v >> 16), p[3] = (uint8_t) (v >> 24);
}

static void header(uint8_t machine) {
	memset(file, 0, sizeof(file));
	memcpy(file, "ZXST", 4);
	file[4] = 1, file[5] = 5, file[6] = machine;
	length = 8;
}

static uint8_t* block(const char* name, const void* data, size_t size) {
	memcpy(file + length, name, 4);
	put32(file + length + 4, (uint32_t) size);
	uint8_t* const at = file + length + 8;
	if (data) {
		memcpy(at, data, size);
	}
	length += 8 + size;
	return at;
}

// A page filled with its number and 0xA0, with `size` bytes of it before compressing
static void page(unsigned number, bool packed, size_t size) {
	static uint8_t whole[0x8000], b[0x8000 + 64];
	memset(whole, (int) (0xA0 + number), sizeof(whole));
	uLongf held = sizeof(b) - 3;
	b[0] = packed, b[1] = 0, b[2] = (uint8_t) number;
	if (packed) {
		compress2(b + 3, &held, whole, (uLong) size, 9);
	} else {
		memcpy(b + 3, whole, size);
		held = (uLongf) size;
	}
	block("RAMP", b, 3 + held);
}

static uint8_t* processor(uint16_t pc, uint8_t flags) {
	uint8_t r[37] = { 0x34, 0x12, 0x78, 0x56, 0xBC, 0x9A, 0xF0, 0xDE, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0x00, 0x90 };
	r[22] = (uint8_t) pc, r[23] = (uint8_t) (pc >> 8);
	r[24] = 0x3F, r[25] = 0x7E, r[26] = 1, r[27] = 1, r[28] = 2;
	put32(r + 29, 1234);
	r[34] = flags, r[35] = 0xCD, r[36] = 0xAB;
	return block("Z80R", r, sizeof(r));
}

static void ports(uint8_t p7ffd, uint8_t p1ffd) {
	uint8_t const p[8] = { 5, p7ffd, p1ffd, 0x10 };
	block("SPCR", p, sizeof(p));
}

static void pages(uint8_t machine, bool packed) {
	if (machine == 0) {
		page(5, packed, 0x4000);
	} else if (machine == 1) {
		page(5, packed, 0x4000), page(2, packed, 0x4000), page(0, packed, 0x4000);
	} else {
		for (unsigned i = 0; i < 8; i++) {
			page(i, packed, 0x4000);
		}
	}
}

static void whole(uint8_t machine, bool packed) {
	header(machine);
	processor(0x8000, 0);
	ports(3, 0);
	pages(machine, packed);
}

static bool load(void) {
	// (a copy of just its size, so that a read past its end is caught)
	uint8_t* const data = malloc(length);
	memcpy(data, file, length);
	int const model = specSnapshotModel(data, length);
	bool ok = model >= 0;
	if (ok) {
		specPower((unsigned) model);
		ok = specSnapshot(data, length);
	}
	free(data);
	return ok;
}

static bool refused(void) {
	return !load();
}

int main(void) {
	static const struct { uint8_t machine; int model; } machines[] = { { 0, SPEC_16K }, { 1, SPEC_48K }, { 2, SPEC_128K },
		{ 3, SPEC_PLUS2 }, { 4, SPEC_PLUS2A }, { 5, SPEC_PLUS3 }, { 7, SPEC_PENTAGON } };
	for (size_t i = 0; i < sizeof(machines) / sizeof(*machines); i++) {
		for (int packed = 0; packed < 2; packed++) {
			whole(machines[i].machine, packed);
			CHECK(specSnapshotModel(file, length) == machines[i].model);
			CHECK(load());
			CHECK(spec.m.ram[5][0] == 0xA5 && spec.m.ram[5][0x3FFF] == 0xA5);
		}
	}

	// The processor, the ports and the AY
	whole(2, true);
	uint8_t ay[18] = { 0, 9 };
	ay[2 + 8] = 13;
	block("AY\0\0", ay, sizeof(ay));
	CHECK(load());
	struct Z80 const* const c = &spec.m.cpu;
	CHECK(c->af.word == 0x1234 && c->bc.word == 0x5678 && c->de.word == 0x9ABC && c->hl.word == 0xDEF0);
	CHECK(c->af_.word == 0x0201 && c->ix.word == 0x0A09 && c->iy.word == 0x0C0B && c->sp == 0x9000 && c->pc == 0x8000);
	CHECK(c->ir.byte.hi == 0x3F && c->ir.byte.lo == 0x7E && c->iff1 && c->iff2 && c->im == 2 && c->wz.word == 0xABCD);
	CHECK(!c->halt && !c->ei && spec.m.clock == 1234 && spec.m.border == 5 && spec.m.ear == 2 && spec.m.paging == 3);
	CHECK(spec.m.ay.address == 9);

	// Before version 1.4 there's no MEMPTR
	file[5] = 1;
	CHECK(load() && spec.m.cpu.wz.word == 0);

	// +2A and +3 memory; EI just run
	whole(5, false);
	file[length - 8 * (8 + 3 + 0x4000) - 8 + 2] = 4;
	CHECK(load() && spec.m.paging3 == 4);
	header(1);
	processor(0x8000, 1), ports(0, 0), pages(1, false);
	CHECK(load() && spec.m.cpu.ei);

	// A HALT at 8000: PC past it or on it, the CPU is halted past it
	for (unsigned pc = 0x8000; pc <= 0x8001; pc++) {
		header(1);
		processor((uint16_t) pc, 2), ports(0, 0), page(5, false, 0x4000), page(0, false, 0x4000);
		static uint8_t b[3 + 0x4000] = { 0, 0, 2, 0x76 };
		block("RAMP", b, sizeof(b));
		CHECK(load() && spec.m.cpu.halt && spec.m.cpu.pc == 0x8001);
	}

	// Blocks passed over, and a Pentagon's TR-DOS
	whole(1, true);
	block("TAPE", NULL, 100), block("JOY\0", NULL, 6), block("abcd", NULL, 0);
	CHECK(load());
	whole(7, true);
	uint8_t beta[10] = { 4 };
	block("B128", beta, sizeof(beta));
	CHECK(load() && spec.m.trdos);

	// Memory arqZ80 isn't given
	static const struct { const char* name; uint8_t data[8]; size_t size; } other[] = {
		{ "ROM\0", { 0 }, 8 }, { "IF2R", { 0 }, 8 }, { "DOCK", { 0 }, 8 }, { "LEC\0", { 0 }, 4 }, { "ZXCF", { 0 }, 4 },
		{ "B128", { 4 }, 8 }, { "IF1\0", { 4 }, 8 }, { "MFCE", { 0, 1 }, 2 }, { "OPUS", { 1 }, 8 }, { "PLSD", { 1 }, 8 },
		{ "SNET", { 1 }, 8 }, { "USPE", { 1 }, 1 }, { "ZXAT", { 0 }, 8 } };
	for (size_t i = 0; i < sizeof(other) / sizeof(*other); i++) {
		whole(1, true);
		block(other[i].name, other[i].data, other[i].size);
		CHECK(refused());
	}

	// Machines it hasn't, and another major version
	for (unsigned machine = 0; machine < 256; machine++) {
		if (machine > 7 || machine == 6) {
			whole(2, true);
			file[6] = (uint8_t) machine;
			CHECK(specSnapshotModel(file, length) == -1);
		}
	}
	whole(1, true);
	file[4] = 2;
	CHECK(refused());

	// Missing, doubled and wrong blocks
	header(1), ports(0, 0), pages(1, true);
	CHECK(refused());
	header(1), processor(0, 0), pages(1, true);
	CHECK(refused());
	header(1), processor(0, 0), ports(0, 0), page(5, true, 0x4000), page(2, true, 0x4000);
	CHECK(refused());
	whole(1, true), page(5, true, 0x4000);
	CHECK(refused());
	whole(1, true), page(8, true, 0x4000);
	CHECK(refused());
	whole(1, true), processor(0, 0);
	CHECK(refused());
	header(1), processor(0, 0)[28] = 3, ports(0, 0), pages(1, true);
	CHECK(refused());

	// Pages of the wrong size, and too large a file or page
	static const size_t sizes[] = { 0, 1, 0x3FFF, 0x4001, 0x8000 };
	for (size_t i = 0; i < sizeof(sizes) / sizeof(*sizes); i++) {
		for (int packed = 0; packed < 2; packed++) {
			header(0), processor(0, 0), ports(0, 0), page(5, packed, sizes[i]);
			CHECK(refused());
		}
	}
	header(0), processor(0, 0), ports(0, 0);
	static uint8_t big[3 + 0x4401] = { 1, 0, 5 };
	block("RAMP", big, sizeof(big));
	CHECK(refused());
	whole(0, true);
	size_t const most = (16 << 20) + 1;
	uint8_t* const huge = calloc(most, 1);
	memcpy(huge, file, length);
	memcpy(huge + length, "TAPE", 4);
	put32(huge + length + 4, (uint32_t) (most - length - 8));
	CHECK(specSnapshotModel(huge, most) == -1);
	free(huge);

	// A length past the end
	whole(0, true);
	put32(block("abcd", NULL, 0) - 4, 0xFFFFFFFF);
	CHECK(refused());

	// Cut short anywhere
	whole(1, true);
	size_t const all = length;
	for (size_t n = 1; n < all; n++) {
		length = n;
		CHECK(refused());
	}

	// Bytes changed at random: no crash, whatever is said
	srand(1);
	for (int round = 0; round < 20000; round++) {
		whole((uint8_t) (round % 3), true);
		for (int i = rand() % 4; i >= 0; i--) {
			file[(size_t) rand() % length] = (uint8_t) rand();
		}
		if (load() && !(round % 100)) {
			specRunFrame();
		}
	}

	printf(failures ? "%d failed\n" : "ok\n", failures);
	return failures != 0;
}
