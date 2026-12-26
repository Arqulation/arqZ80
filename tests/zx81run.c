/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
// Runs a ZX80 or ZX81 with no frontend: zx81run <80|81> <its ROM> <picture.ppm> [tape]
//   ZX81RUN_FRAMES=n  how long (400)
//   ZX81RUN_RAM=n     its RAM, in K (16)
//   ZX81RUN_KEYS=s    keys to press after ZX81RUN_KEY_AT=n frames, one every ZX81RUN_KEY_GAP=n: letters, digits, - for
//                     NEWLINE, _ for SPACE and anything else for none; " is SHIFT with P
//   ZX81RUN_RELOAD=1  a state is saved and loaded after every frame, which must change nothing
//   ZX81RUN_TEXT=1    the screen's text at the end
#include "zx81/zx81.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint32_t hash(uint32_t h, const void* data, size_t size) {
	const uint8_t* const p = data;
	for (size_t i = 0; i < size; i++) {
		h = (h ^ p[i]) * 16777619u;
	}
	return h;
}

static int number(const char* name, int otherwise) {
	const char* const v = getenv(name);
	return v ? atoi(v) : otherwise;
}

static size_t readFile(const char* path, uint8_t* to, size_t most) {
	FILE* const f = fopen(path, "rb");
	size_t const size = f ? fread(to, 1, most, f) : 0;
	if (f) {
		fclose(f);
	}
	return size;
}

static void press(char c) {
	if (c == '"') {
		zx81Key(ZX81_SHIFT);
		c = 'P';
	}
	static const char rows[8][6] = { " ZXCV", "ASDFG", "QWERT", "12345", "09876", "POIUY", "-LKJH", "_.MNB" };
	for (unsigned r = 0; r < 8; r++) {
		const char* const at = strchr(rows[r], toupper((unsigned char) c));
		if (at && *at && c != ' ') {
			zx81Key(r * 8 + (unsigned) (at - rows[r]));
		}
	}
}

static void text(void) {
	static const char set[] = " ##########\"L$:?()><=+-*/;,.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
	unsigned at = zx81.m.ram[0xC] | zx81.m.ram[0xD] << 8;
	printf("text ");
	for (unsigned i = 0, rows = 0; i < 800 && rows < 25; i++, at++) {
		uint8_t const c = zx81.m.ram[at & (zx81.m.ramSize - 1)];
		if (c == 0x76) {
			putchar('|');
			rows++;
		} else {
			putchar(c & 0x40 ? '~' : set[c & 63]);
		}
	}
	putchar('\n');
}

int main(int argc, char** argv) {
	if (argc < 4) {
		return 2;
	}
	unsigned model = !strcmp(argv[1], "80") ? ZX_80 : ZX_81;
	size_t size;
	zx81Rom(model, &size);
	if (readFile(argv[2], zx81.rom, sizeof(zx81.rom)) != size) {
		printf("no ROM\n");
		return 2;
	}
	zx81.paper = 0xFFFF;
	zx81Power(model, (uint32_t) number("ZX81RUN_RAM", 16) << 10);
	if (argc > 4) {
		static uint8_t file[16 << 20];
		int const best = zx81InsertTape(file, readFile(argv[4], file, sizeof(file)), argv[4]);
		printf("for %s, %u programs\n", best == ZX_80 ? "a ZX80" : best == ZX_81 ? "a ZX81" : "neither", zx81.programCount);
		zx81StartTape();
	}
	int const frames = number("ZX81RUN_FRAMES", 400), from = number("ZX81RUN_KEY_AT", 400), gap = number("ZX81RUN_KEY_GAP", 40);
	const char* const keys = getenv("ZX81RUN_KEYS");
	bool const reloading = getenv("ZX81RUN_RELOAD") != NULL;
	static struct Zx81State saved;
	uint32_t sound = 2166136261u;
	long samples = 0;
	struct timespec begun, ended;
	clock_gettime(CLOCK_MONOTONIC, &begun);
	for (int f = 0; f < frames; f++) {
		memset(zx81.keys, 0, sizeof(zx81.keys));
		if (keys && f >= from && (f - from) / gap < (int) strlen(keys) && (f - from) % gap < 6) {
			press(keys[(f - from) / gap]);
		}
		zx81RunFrame();
		sound = hash(sound, zx81.samples, (size_t) zx81.soundFrames * 4);
		samples += zx81.soundFrames;
		if (reloading) {
			saved = zx81.m;
			memset(&zx81.m, 0xA5, sizeof(zx81.m));
			zx81.m = saved;
			if (!zx81Loaded(model)) {
				return 1;
			}
		}
	}
	clock_gettime(CLOCK_MONOTONIC, &ended);
	double const seconds = (double) (ended.tv_sec - begun.tv_sec) + (double) (ended.tv_nsec - begun.tv_nsec) / 1e9;
	printf("zx%s\t%08x\t%08x\tsamples=%.1f\tpc=%04X\tfps=%.0f\n", argv[1], hash(2166136261u, zx81.picture, sizeof(zx81.picture)), sound,
		(double) samples / frames, zx81.m.cpu.pc, frames / seconds);
	printf("tape at %u of program %u, typing %u, flags %02X\n", zx81.m.at, zx81.m.program, zx81.m.typing, zx81.m.ram[1]);
	if (getenv("ZX81RUN_TEXT")) {
		text();
	}
	FILE* const out = fopen(argv[3], "wb");
	if (out) {
		fprintf(out, "P6\n%d %d\n255\n", ZX81_WIDTH, ZX81_HEIGHT);
		for (int i = 0; i < ZX81_WIDTH * ZX81_HEIGHT; i++) {
			for (int c = 0; c < 3; c++) {
				fputc(zx81.picture[i] ? 255 : 0, out);
			}
		}
		fclose(out);
	}
	zx81InsertTape(NULL, 0, "");
	return 0;
}
