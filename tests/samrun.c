/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
// Runs a SAM Coupé with no frontend: samrun <ROM> <folder for pictures, or -> <disk or tape, or ->...
//   SAMRUN_FRAMES=n     how long each runs (1500)
//   SAMRUN_EVERY=n      a picture every n frames
//   SAMRUN_256=1        256 KB; SAMRUN_PACK=1 has the 1 MB pack
//   SAMRUN_KEYS=n       keys are pressed for the second half, or from SAMRUN_FROM to SAMRUN_TO: 1 several, or one by its number
//   SAMRUN_MOUSE=x,y    the mouse goes so far each frame of the second half, with its left button pressed at times
//   SAMRUN_CHECK=1      a state is saved and loaded after every frame, which must change nothing
//   SAMRUN_TRACE=n      from frame n, where the CPU is at the frame's end
#include "sam/sam.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t file[4 << 20];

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

static void shot(const char* folder, const char* name, int frame) {
	char path[4096];
	const char* const slash = strrchr(name, '/');
	snprintf(path, sizeof(path), "%s/%s-%05d.ppm", folder, slash ? slash + 1 : name, frame);
	FILE* const out = strcmp(folder, "-") ? fopen(path, "wb") : NULL;
	if (!out) {
		return;
	}
	fprintf(out, "P6\n%d %d\n255\n", SAM_WIDTH, SAM_HEIGHT * 2);
	for (int i = 0; i < SAM_HEIGHT * 2 * SAM_WIDTH; i++) {
		unsigned const v = sam.picture[i / SAM_WIDTH / 2 * SAM_WIDTH + i % SAM_WIDTH];
		uint8_t const rgb[3] = { (uint8_t) ((v >> 11) * 255 / 31), (uint8_t) ((v >> 5 & 63) * 255 / 63), (uint8_t) ((v & 31) * 255 / 31) };
		fwrite(rgb, 1, 3, out);
	}
	fclose(out);
}

int main(int argc, char** argv) {
	if (argc < 4 || readFile(argv[1], sam.rom, sizeof(sam.rom)) != sizeof(sam.rom)) {
		fprintf(stderr, "samrun <ROM> <pictures> <disk>...\n");
		return 2;
	}
	for (unsigned i = 0; i < 128; i++) {
		unsigned const bright = i >> 3 & 1, b = (i >> 4 & 1) << 2 | (i & 1) << 1 | bright, r = (i >> 5 & 1) << 2 | (i >> 1 & 1) << 1 | bright, g = (i >> 6 & 1) << 2 | (i >> 2 & 1) << 1 | bright;
		sam.palette[i] = (uint16_t) (r * 31 / 7 << 11 | g * 63 / 7 << 5 | b * 31 / 7);
	}
	int const frames = number("SAMRUN_FRAMES", 1500), every = number("SAMRUN_EVERY", 0), trace = number("SAMRUN_TRACE", 1 << 30);
	unsigned const pages = getenv("SAMRUN_256") ? 16 : getenv("SAMRUN_PACK") ? SAM_PAGES + SAM_PACK : SAM_PAGES;
	for (int n = 3; n < argc; n++) {
		samPower(pages);
		size_t const size = strcmp(argv[n], "-") ? readFile(argv[n], file, sizeof(file)) : 0;
		struct ArqTape* const tape = size && !strncmp((const char*) file, "ZXTape!", 7) ? arqTapeOpen(file, size) : NULL;
		samInsertTape(tape);
		if (tape) {
			printf("a SAM's: %d, ", samTapeIs(tape));
			samStartTape();
		}
		struct ArqDisk* disk = size && !tape ? arqDiskOpen(file, size) : NULL;
		disk = disk || !size || tape ? disk : arqDiskOpenSectors(file, size, 2, 10, 2);
		if (size && !disk && !tape) {
			printf("%s\tnot a disk\n", argv[n]);
			continue;
		}
		samInsertDisk(0, disk);
		if (disk) {
			samStartDisk();
		}
		uint32_t sound = 2166136261u, last = 0;
		int moved = 0;
		long samples = 0;
		struct timespec from, to;
		int mouse = 0;
		clock_gettime(CLOCK_MONOTONIC, &from);
		for (int f = 1; f <= frames; f++) {
			static const uint8_t press[] = { SAM_SPACE, SAM_RETURN, SAM_1, SAM_0, SAM_Y, SAM_S };
			memset(sam.keys, 0, sizeof(sam.keys));
			if (getenv("SAMRUN_KEYS") && f > number("SAMRUN_FROM", frames / 2) && f <= number("SAMRUN_TO", frames) && f % 40 < 8) {
				int const one = number("SAMRUN_KEYS", 1);
				samKey(one > 1 ? one : press[f / 40 % sizeof(press)]);
			}
			sam.mouseX = sam.mouseY = sam.mouseButtons = 0;
			if (getenv("SAMRUN_MOUSE") && f > frames / 2) {
				sscanf(getenv("SAMRUN_MOUSE"), "%d,%d", &sam.mouseX, &sam.mouseY);
				sam.mouseButtons = f % 100 < 10;
			}
			samRunFrame();
			mouse += samMouseUsed();
			samples += sam.soundFrames;
			sound = hash(sound, sam.samples, (size_t) sam.soundFrames * 4);
			uint32_t const p = hash(2166136261u, sam.picture, sizeof(sam.picture));
			moved = p != last ? f : moved;
			last = p;
			if (every && f % every == 0) {
				shot(argv[2], argv[n], f);
			}
			if (f >= trace) {
				printf("%d pc %04x sp %04x low %02x high %02x video %02x line %02x\n", f, sam.m.cpu.pc, sam.m.cpu.sp, sam.m.low, sam.m.high, sam.m.video, sam.m.lineWanted);
			}
			if (getenv("SAMRUN_CHECK")) {
				static struct SamState kept;
				kept = sam.m;
				memset(&sam.m, 0x5A, sizeof(sam.m));
				sam.m = kept;
				if (!samLoaded(pages)) {
					printf("a state doesn't load\n");
				}
			}
		}
		clock_gettime(CLOCK_MONOTONIC, &to);
		double const took = (double) (to.tv_sec - from.tv_sec) + (double) (to.tv_nsec - from.tv_nsec) / 1e9;
		const char* const slash = strrchr(argv[n], '/');
		printf("%s\t%08x\t%08x\tmoved=%d\tmode=%d\tpc=%04x\tsamples=%ld\tfps=%.0f\tmouse=%d\n", slash ? slash + 1 : argv[n], last, sound, moved, (sam.m.video >> 5 & 3) + 1, sam.m.cpu.pc, samples, frames / took, mouse);
		if (!every) {
			shot(argv[2], argv[n], frames);
		}
		samInsertDisk(0, NULL);
		arqDiskClose(disk);
		samInsertTape(NULL);
		arqTapeClose(tape);
	}
	return 0;
}
