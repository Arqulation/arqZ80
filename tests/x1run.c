/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
// Runs a Sharp X1 with no frontend: x1run <folder of ROMs> <folder for pictures, or -> <disk, or ->...
//   X1RUN_FRAMES=n    how long each runs (1800)
//   X1RUN_SECOND=file a disk for the second drive
//   X1RUN_TYPE=text   typed from frame 300 on, a key every 10 frames (~ is RETURN, capitals are with SHIFT)
//   X1RUN_BASIC=file a disk with BASIC for a tape, which it's started from, and X1RUN_DB_BASIC=file dB-BASIC's
//   X1RUN_KEYS=1      keys and the joystick are pressed for the second half
//   X1RUN_AFTER=n     a tape's run ends once its deck has been still for n frames, with keys pressed in the second half of them
//   X1RUN_EVERY=n     a picture every n frames
//   X1RUN_TURBO=1     an X1 turbo
//   X1RUN_Z=1         an X1 turbo Z
//   X1RUN_MOUSE="f:x,y,b;..."  from frame f on the mouse moves by x and y each frame, with those buttons down (1 left, 2 right)
//   X1RUN_STATE=file  the machine's state at the end is written there
//   X1RUN_RECORD=file a blank tape is in the deck, and what's recorded on it is written there
//   X1RUN_CHECK=1     a state is saved and loaded after every frame, which must change nothing
#include "x1/x1.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static uint8_t file[16 << 20];

static size_t readFile(const char* folder, const char* name, uint8_t* to, size_t most) {
	char path[4096];
	snprintf(path, sizeof(path), "%s%s%s", folder, *folder ? "/" : "", name);
	FILE* const f = fopen(path, "rb");
	size_t const size = f ? fread(to, 1, most, f) : 0;
	if (f) {
		fclose(f);
	}
	return size;
}

static struct ArqDisk* openDisk(const char* name) {
	size_t const size = readFile("", name, file, sizeof(file));
	const char* const dot = strrchr(name, '.');
	return dot && !strcasecmp(dot, ".2d") ? arqDiskOpenSectors(file, size, 2, 16, 1) : arqDiskOpenHigh(file, size);
}

static struct ArqTape* openTape(const char* name) {
	return arqTapeOpen(file, readFile("", name, file, sizeof(file)));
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
	int const each = X1_HEIGHT_MOST / x1.height;
	fprintf(out, "P6\n%d %d\n255\n", X1_WIDTH, X1_HEIGHT_MOST);
	for (int i = 0; i < X1_HEIGHT_MOST * X1_WIDTH; i++) {
		unsigned const v = x1.picture[i / X1_WIDTH / each * X1_WIDTH + i % X1_WIDTH];
		uint8_t const rgb[3] = { (uint8_t) ((v >> 11) * 255 / 31), (uint8_t) ((v >> 5 & 63) * 255 / 63), (uint8_t) ((v & 31) * 255 / 31) };
		fwrite(rgb, 1, 3, out);
	}
	fclose(out);
}

int main(int argc, char** argv) {
	unsigned const model = getenv("X1RUN_Z") ? X1_TURBO_Z : getenv("X1RUN_TURBO") ? X1_TURBO : X1_PLAIN;
	static const char* const kanji[4] = { "kanji4.rom", "kanji2.rom", "kanji3.rom", "kanji1.rom" };
	for (size_t i = 0; argc > 3 && i < 4; i++) {
		readFile(argv[1], kanji[i], &x1.kanji[i << 15], 0x8000);
	}
	if (argc > 3) {
		readFile(argv[1], "fnt0816.x1", x1.tallFont, sizeof(x1.tallFont));
	}
	size_t const size = model != X1_PLAIN ? 0x8000 : X1_ROM_SIZE;
	if (argc < 4 || readFile(argv[1], model != X1_PLAIN ? "ipl.x1t" : "ipl.x1", x1.rom, size) != size ||
		readFile(argv[1], "fnt0808.x1", x1.font, sizeof(x1.font)) != sizeof(x1.font)) {
		fprintf(stderr, "x1run <ROMs> <pictures> <disk>...\n");
		return 2;
	}
	for (unsigned i = 0; i < 8; i++) {
		x1.palette[i] = (uint16_t) ((i & 2 ? 0xF800 : 0) | (i & 4 ? 0x07E0 : 0) | (i & 1 ? 0x001F : 0));
	}
	int const frames = number("X1RUN_FRAMES", 1800), every = number("X1RUN_EVERY", 0);
	bool const pressing = getenv("X1RUN_KEYS"), checking = getenv("X1RUN_CHECK");
	for (int n = 3; n < argc; n++) {
		x1.drives = (struct Wd179xDrives) { .heads = { 2, 2 }, .cylinders = X1_CYLINDERS, .kind = WD179X_2793 };
		x1Power(model);
		const char* const dot = strrchr(argv[n], '.');
		struct ArqTape* const tape = dot && (!strcasecmp(dot, ".tap") || !strcasecmp(dot, ".wav")) ? openTape(argv[n]) : NULL;
		const char* const basic = x1TapeBasic(tape) == X1_HU_BASIC ? getenv("X1RUN_BASIC") : x1TapeBasic(tape) ? getenv("X1RUN_DB_BASIC") : NULL;
		struct ArqDisk* const disk = basic ? openDisk(basic) : strcmp(argv[n], "-") && !tape ? openDisk(argv[n]) : NULL;
		x1InsertTape(tape);
		static uint8_t image[1 << 20];
		static struct ArqTapeRecord record = { .image = image, .room = sizeof(image) };
		if (getenv("X1RUN_RECORD")) {
			arqRecordClearSamples(&record, X1_RECORD_HZ);
			x1InsertBlank(&record);
		}
		const char* const typed = getenv("X1RUN_TYPE");
		if (basic) {
			x1StartBasic(x1TapeBasic(tape));
		}
		struct ArqDisk* const second = getenv("X1RUN_SECOND") ? openDisk(getenv("X1RUN_SECOND")) : NULL;
		x1InsertDisk(0, disk);
		x1InsertDisk(1, second);
		uint32_t sound = 2166136261u, last = 0;
		int moved = 0, still = 0, ran = 0;
		int const after = tape ? number("X1RUN_AFTER", 0) : 0;
		long samples = 0;
		struct timespec from, to;
		clock_gettime(CLOCK_MONOTONIC, &from);
		for (int f = 1; f <= frames && (!after || still < after); f++) {
			ran = f;
			still = x1TapeRuns() || f < 300 ? 0 : still + 1;
			static const uint8_t press[] = { X1_SPACE, X1_RETURN, '1', X1_F1, 'Y', X1_PAD0 + 6 };
			uint8_t const key = press[f / 40 % sizeof(press)];
			memset(x1.keys, 0, sizeof(x1.keys));
			x1.modifiers = 0;
			x1.sticks[0] = 0;
			if (pressing && (after ? still > after / 2 : f > frames / 2) && f % 40 < 8) {
				x1.keys[key] = 1;
				x1.sticks[0] = X1_TRIGGER1;
			}
			unsigned const at = f >= 300 ? (unsigned) (f - 300) : ~0u;
			if (typed && at / 10 < strlen(typed) && at % 10 < 5) {
				x1Key(typed[at / 10] == '~' ? X1_RETURN : (unsigned) typed[at / 10]);
				if (typed[at / 10] >= 'A' && typed[at / 10] <= 'Z') {
					x1Key(X1_HOLDS | X1_SHIFT);
				}
			}
			x1.mouseX = x1.mouseY = x1.mouseButtons = 0;
			for (const char* m = getenv("X1RUN_MOUSE"); m; m = strchr(m, ';') ? strchr(m, ';') + 1 : NULL) {
				int from, x, y;
				unsigned buttons;
				if (sscanf(m, "%d:%d,%d,%u", &from, &x, &y, &buttons) == 4 && f >= from) {
					x1.mouseX = x, x1.mouseY = y, x1.mouseButtons = (uint8_t) buttons;
				}
			}
			x1RunFrame();
			sound = hash(sound, x1.samples, (size_t) x1.soundFrames * 4);
			samples += x1.soundFrames;
			uint32_t const h = hash(2166136261u, x1.picture, (size_t) x1.height * X1_WIDTH * 2);
			moved += h != last;
			last = h;
			if (checking) {
				static struct X1State saved;
				saved = x1.m;
				memset(&x1.m, 0xA5, sizeof(x1.m));
				x1.m = saved;
				x1Loaded(model);
			}
			if (every && !(f % every)) {
				shot(argv[2], argv[n], f);
			}
		}
		clock_gettime(CLOCK_MONOTONIC, &to);
		FILE* const state = getenv("X1RUN_STATE") ? fopen(getenv("X1RUN_STATE"), "wb") : NULL;
		if (state) {
			fwrite(&x1.m, x1StateSize(model), 1, state);
			fclose(state);
		}
		double const seconds = (double) (to.tv_sec - from.tv_sec) + (double) (to.tv_nsec - from.tv_nsec) / 1e9;
		if (!every) {
			shot(argv[2], argv[n], ran);
		}
		printf("%s\t%08x\t%08x\tmoved=%d\tsamples=%.1f\tpc=%04X\tcylinder=%u\ttape=%u/%u deck=%u basic=%u\tfps=%.0f\n", disk || tape ? argv[n] : "no disk", last, sound, moved,
			(double) samples / ran, x1.m.cpu.pc, x1.m.disk.cylinder[0], x1.m.tapeAt, arqTapeSamples(tape), x1.m.deck, x1TapeBasic(tape), ran / seconds);
		size_t recorded = 0;
		uint8_t* const kept = getenv("X1RUN_RECORD") ? arqRecordFile(&record, &recorded) : NULL;
		FILE* const tapeFile = kept ? fopen(getenv("X1RUN_RECORD"), "wb") : NULL;
		if (tapeFile) {
			fwrite(kept, 1, recorded, tapeFile);
			fclose(tapeFile);
		}
		free(kept);
		x1InsertTape(NULL);
		arqTapeClose(tape);
		x1InsertDisk(0, NULL);
		x1InsertDisk(1, NULL);
		arqDiskClose(disk);
		arqDiskClose(second);
	}
	return 0;
}
