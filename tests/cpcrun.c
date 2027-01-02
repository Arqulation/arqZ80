/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
// Runs a CPC with no frontend: cpcrun <464|464drive|664|6128> <its ROM> <AMSDOS ROM, or -> <picture.ppm> [disk or tape]
//   or <464plus|6128plus|gx4000> <cartridge> - <picture.ppm> [disk or tape]
//   CPCRUN_FRAMES=n   how long (200)
//   CPCRUN_CRTC=n     the 6845's type (0)
//   CPCRUN_CRTC_SHOWN=1   its registers at the end
//   CPCRUN_KEYS=s, CPCRUN_KEY_AT=n, CPCRUN_KEY_GAP=n, CPCRUN_KEY_HOLD=n   keys to press (below), and when
//   CPCRUN_RELOAD=1   a state is saved and loaded after every frame, which must change nothing
#include "cpc/cpc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static size_t readFile(const char* path, uint8_t* to, size_t most) {
	FILE* const f = fopen(path, "rb");
	size_t const size = f ? fread(to, 1, most, f) : 0;
	if (f) {
		fclose(f);
	}
	return size;
}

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

int main(int argc, char** argv) {
	if (argc < 5) {
		return 2;
	}
	unsigned const model = !strcmp(argv[1], "464") ? CPC_464 : !strcmp(argv[1], "464drive") ? CPC_464DRIVE : !strcmp(argv[1], "664") ? CPC_664 :
		!strcmp(argv[1], "464plus") ? CPC_464PLUS : !strcmp(argv[1], "6128plus") ? CPC_6128PLUS : !strcmp(argv[1], "gx4000") ? CPC_GX4000 : CPC_6128;
	static uint8_t file[4 << 20];
	if (cpcIsPlus(model)) {
		if (!cpcInsertCartridge(file, readFile(argv[2], file, sizeof(file)))) {
			printf("no cartridge\n");
			return 2;
		}
		memset(cpc.analogue, 32, sizeof(cpc.analogue));
	} else if (readFile(argv[2], cpc.rom[0], 0x8000) != 0x8000 || (cpcHasDisk(model) && readFile(argv[3], cpc.rom[2], 0x4000) != 0x4000)) {
		printf("no ROM\n");
		return 2;
	}
	for (unsigned i = 0; i < 32; i++) {
		static const uint8_t five[3] = { 0, 16, 31 }, six[3] = { 0, 32, 63 };
		uint8_t c[3];
		cpcColour(i, c);
		cpc.palette[i] = (uint16_t) (five[c[0]] << 11 | six[c[1]] << 5 | five[c[2]]);
	}
	cpcPower(model, (unsigned) number("CPCRUN_CRTC", 0));
	struct ArqDisk* disk = NULL;
	if (argc > 5) {
		disk = arqDiskOpen(file, readFile(argv[5], file, sizeof(file)));
		struct ArqTape* const tape = disk ? NULL : arqTapeOpen(file, readFile(argv[5], file, sizeof(file)));
		cpcInsertTape(tape);
		printf("%s\n", disk ? "disk opened" : tape ? "tape opened" : "not read");
	}
	cpc.drives = (struct Upd765Drives) { .heads = { 1, 0 }, .cylinders = 42, .clock = 4000000 };
	cpcInsertDisk(0, disk, 0);
	cpcStartMedia();
	printf("types %s\n", !disk && cpc.tapeFile ? "for the tape" : cpc.command[0] ? cpc.command : "nothing");
	int const frames = number("CPCRUN_FRAMES", 200);
	bool const reloading = getenv("CPCRUN_RELOAD") != NULL;
	static struct CpcState saved;
	uint32_t sound = 2166136261u;
	long samples = 0;
	struct timespec from, to;
	clock_gettime(CLOCK_MONOTONIC, &from);
	for (int f = 0; f < frames; f++) {
		memset(cpc.keys, 0, sizeof(cpc.keys));
		// CPCRUN_KEYS: digits to press, one every CPCRUN_KEY_GAP frames, the first at CPCRUN_KEY_AT
		static const uint8_t digits[10] = { 32, 64, 65, 57, 56, 49, 48, 41, 40, 33 };
		const char* const typed = getenv("CPCRUN_KEYS");
		int const gap = number("CPCRUN_KEY_GAP", 100), since = f - number("CPCRUN_KEY_AT", 500);
		if (typed && since >= 0 && since / gap < (int) strlen(typed) && since % gap < number("CPCRUN_KEY_HOLD", 5)) {
			char const c = typed[since / gap];
			unsigned const key = c >= '0' && c <= '9' ? digits[c - '0'] : c == 'f' ? CPC_JOY_FIRE1 : c == 'g' ? CPC_JOY_FIRE2 : c == 'r' ? CPC_JOY_RIGHT :
				c == 'a' ? CPC_F1 : c == 'b' ? CPC_F2 : 47; // anything else: space
			cpc.keys[key / 8] = (uint8_t) (1u << key % 8);
		}
		cpcRunFrame();
		sound = hash(sound, cpc.samples, (size_t) cpc.soundFrames * 4);
		samples += cpc.soundFrames;
		if (reloading) {
			saved = cpc.m;
			memset(&cpc.m, 0xA5, sizeof(cpc.m));
			cpc.m = saved;
			if (!cpcLoaded(model)) {
				return 1;
			}
		}
	}
	clock_gettime(CLOCK_MONOTONIC, &to);
	double const seconds = (double) (to.tv_sec - from.tv_sec) + (double) (to.tv_nsec - from.tv_nsec) / 1e9;
	printf("%s\t%08x\t%08x\tsamples=%.1f\tpc=%04X\tfps=%.0f\n", argv[1], hash(2166136261u, cpc.picture, sizeof(cpc.picture)), sound,
		(double) samples / frames, cpc.m.cpu.pc, frames / seconds);
	if (getenv("CPCRUN_CRTC_SHOWN")) {
		for (int i = 0; i < 16; i++) {
			printf("R%d=%d ", i, cpc.m.crtc.regs[i]);
		}
		printf("control %02X mode %u\n", cpc.m.control, cpc.m.mode);
		const struct PlusState* const p = &cpc.m.plus;
		printf("locked %u rom %02X raster %u split %u to %04X scroll %02X vector %02X dma %u\n", p->locked, p->rom, p->raster, p->split, p->splitTo,
			p->scroll, p->vector, p->running);
	}
	FILE* const out = fopen(argv[4], "wb");
	if (out) {
		fprintf(out, "P6\n%d %d\n255\n", CPC_WIDTH, CPC_HEIGHT * 2);
		for (int y = 0; y < CPC_HEIGHT * 2; y++) {
			for (int x = 0; x < CPC_WIDTH; x++) {
				unsigned const v = cpc.picture[y / 2 * CPC_WIDTH + x];
				fputc((int) (v >> 11) * 255 / 31, out);
				fputc((int) (v >> 5 & 63) * 255 / 63, out);
				fputc((int) (v & 31) * 255 / 31, out);
			}
		}
		fclose(out);
	}
	if (cpc.tapeFile) {
		printf("tape at block %u of %u, %s\n", cpc.m.tape.block, cpc.tapeFile->count, cpcTapeRuns() ? "running" : "stopped");
	}
	struct ArqTape* const last = cpc.tapeFile;
	cpcInsertTape(NULL);
	arqTapeClose(last);
	arqDiskClose(disk);
	return 0;
}
