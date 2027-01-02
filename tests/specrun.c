/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "spectrum/spectrum.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// specrun <folder of ROMs> <file>...: runs each .tap, .tzx, .z80, .sna or .szx with no frontend and prints, a line a
// file, the model, the picture's hash at the end, how many of the last 200 frames changed it, whether pressing
// keys and the joystick changed it from what it would have been, how far the tape got, and the frames a second.
//   SPECRUN_FRAMES=n     how long (3000)
//   SPECRUN_MODEL=n      spectrum.h's SpecModel in place of the one chosen
//   SPECRUN_SHOTS=dir    the picture at the end, and after the keys, as dir/N.ppm and dir/N-keys.ppm
//   SPECRUN_USR0=0 or 1  whether tapes load from a 128's 48 BASIC, in place of what specTapeIn48 says
//   SPECRUN_TAPE=1       a line whenever the tape starts, stops or comes to another block
//   SPECRUN_EVERY=n      with one file: a picture every n frames too, as dir/fN.ppm
//   SPECRUN_REAL=1       the tape's pulses, not its bytes at once
//   SPECRUN_KEYS=n       how long keys are pressed (640 frames), and SPECRUN_PRESS=... which, once each, in place of the usual
//   SPECRUN_ANGLE=n      where in its turn a disk starts, in milliseconds
//   SPECRUN_CHECK=1      a state saved and loaded halfway must play the same
//   SPECRUN_RELOAD=1     a state is saved and loaded after every frame, which must change nothing

static uint8_t* readFile(const char* path, size_t* size) {
	FILE* const f = fopen(path, "rb");
	if (!f) {
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long const length = ftell(f);
	rewind(f);
	uint8_t* const data = malloc(length > 0 ? (size_t) length : 1);
	*size = fread(data, 1, length > 0 ? (size_t) length : 0, f);
	fclose(f);
	return data;
}

static uint32_t hash(uint32_t h, const void* data, size_t size) {
	for (const uint8_t* p = data; size--; p++) {
		h = (h ^ *p) * 16777619;
	}
	return h;
}

static uint32_t pictureHash(void) {
	return spec.isWide ? hash(2166136261u, spec.wide, sizeof(spec.wide)) : hash(2166136261u, spec.picture, sizeof(spec.picture));
}

static void shot(const char* folder, const char* name) {
	char path[4096];
	snprintf(path, sizeof(path), "%s/%s.ppm", folder, name);
	FILE* const f = fopen(path, "wb");
	if (!f) {
		return;
	}
	int const width = SPEC_WIDTH * (spec.isWide ? 2 : 1);
	fprintf(f, "P6 %d %d 255\n", width, SPEC_HEIGHT);
	for (int i = 0; i < width * SPEC_HEIGHT; i++) {
		unsigned const p = spec.isWide ? spec.wide[i] : spec.picture[i];
		uint8_t const rgb[3] = { (uint8_t) (p >> 11 << 3), (uint8_t) (p >> 5 << 2), (uint8_t) (p << 3) };
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
}

static bool roms(const char* folder, unsigned model) {
	static const char* const names[SPEC_MODELS][4] = {
		{ "48.rom", NULL }, { "48.rom", NULL }, { "128-0.rom", "128-1.rom" }, { "plus2-0.rom", "plus2-1.rom" },
		{ "plus3-0.rom", "plus3-1.rom", "plus3-2.rom", "plus3-3.rom" }, { "plus3-0.rom", "plus3-1.rom", "plus3-2.rom", "plus3-3.rom" },
		{ "tc2048.rom", NULL }, { "tc2068-0.rom", "tc2068-1.rom" }, { "tc2068-0.rom", "tc2068-1.rom" },
		{ "128p-0.rom", "128p-1.rom", "trdos.rom" },
	};
	for (int i = 0; i < 4 && names[model][i]; i++) {
		char path[4096];
		size_t size = 0;
		snprintf(path, sizeof(path), "%s/%s", folder, names[model][i]);
		uint8_t* const rom = readFile(path, &size);
		if (!rom || (size != 0x4000 && size != 0x2000)) {
			fprintf(stderr, "no %s\n", path);
			return false;
		}
		memcpy(spec.rom[i], rom, size);
		free(rom);
	}
	return true;
}

static int number(const char* name, int fallback) {
	return getenv(name) ? atoi(getenv(name)) : fallback;
}

// The keys most games start and are played with, one after another, and the joystick's fire with them
static void press(int frame) {
	static const uint8_t keys[] = { SPEC_ENTER, SPEC_SPACE, SPEC_1, SPEC_0, SPEC_S, SPEC_5, SPEC_Q, SPEC_P, SPEC_O, SPEC_A, SPEC_M, SPEC_2, SPEC_K, SPEC_J, SPEC_Y, SPEC_N };
	memset(spec.keys, 0, sizeof(spec.keys));
	spec.kempston = 0;
	const char* const typed = getenv("SPECRUN_PRESS");  // these keys once each, a tenth of a second every two
	if (typed) {
		if (frame / 100 < (int) strlen(typed) && frame % 100 < 6) {
			static const char order[] = "^zxcvasdfgqwert1234509876poiuy_lkjh $mnb";  // SpecKey's: _ is ENTER, ^ and $ the shifts
			const char* const key = strchr(order, typed[frame / 100]);
			if (key) {
				specKey((unsigned) (key - order));
			}
		}
		return;
	}
	if (frame % 20 < 8) {
		specKey(keys[frame / 20 % (int) sizeof(keys)]);
		spec.kempston = (uint8_t) (frame / 20 % 3 ? 1u << (frame / 20 % 5) : SPEC_KEMPSTON_FIRE);
	}
}

int main(int argc, char** argv) {
	if (argc < 3) {
		fprintf(stderr, "specrun <ROMs> <file>...\n");
		return 2;
	}
	int const after = number("SPECRUN_KEYS", 640);  // how long it's left alone, and then has keys pressed
	int const frames = number("SPECRUN_FRAMES", 3000), every = number("SPECRUN_EVERY", 0), wanted = number("SPECRUN_MODEL", -1);
	const char* const shots = getenv("SPECRUN_SHOTS");
	bool const checking = getenv("SPECRUN_CHECK") != NULL, reloading = getenv("SPECRUN_RELOAD") != NULL;
	for (int i = 0; i < 16; i++) {
		unsigned const v = i & 8 ? 0xFF : 0xD7;
		spec.palette[i] = (uint16_t) ((i & 2 ? v >> 3 << 11 : 0) | (i & 4 ? v >> 2 << 5 : 0) | (i & 1 ? v >> 3 : 0));
	}
	bool const tracing = getenv("SPECRUN_TAPE") != NULL;
	spec.hasKempston = true;
	spec.instantLoad = !getenv("SPECRUN_REAL");
	static struct SpecState saved;
	int failures = 0;
	for (int n = 1; n < argc - 1; n++) {
		const char* const path = argv[n + 1];
		const char* const slash = strrchr(path, '/');
		size_t size = 0;
		uint8_t* const data = readFile(path, &size);
		const char* const dot = strrchr(path, '.');
		bool const isTape = data && dot && (!strcasecmp(dot, ".tap") || !strcasecmp(dot, ".tzx"));
		struct ArqTape* const tape = isTape ? arqTapeOpen(data, size) : NULL;
		bool const isDisk = data && dot && (!strcasecmp(dot, ".dsk") || !strcasecmp(dot, ".ipf") || !strcasecmp(dot, ".trd") || !strcasecmp(dot, ".scl"));
		struct ArqDisk* const disk = isDisk ? arqDiskOpen(data, size) : NULL;
		bool const isDock = data && dot && (!strcasecmp(dot, ".dck") || !strcasecmp(dot, ".bin"));
		specInsertDock(NULL, 0);
		int model = isDock ? (specInsertDock(data, size) ? SPEC_TS2068 : -1) : isDisk ? (!disk ? -1 : arqDiskKind(disk) == ARQ_DISK_TRD ? SPEC_PENTAGON : SPEC_PLUS3) : tape ? (int) specTapeModel(tape, slash ? slash + 1 : path) : data && !isTape ? specSnapshotModel(data, size) : -1;
		if (model < 0) {
			printf("%d\tBAD\t%s\n", n, path);
			free(data);
			failures++;
			continue;
		}
		model = wanted >= 0 ? wanted : model;
		if (!roms(argv[1], (unsigned) model)) {
			return 2;
		}
		spec.betaDrives = (struct Wd179xDrives) { .disk = { spec.betaDrives.disk[0] }, .heads = { 2, 0 }, .cylinders = 84, .kind = WD179X_2793, .alwaysReady = true };
		specPower((unsigned) model);
		struct ArqTape* const previous = spec.tapeFile;
		specInsertTape(tape);
		arqTapeClose(previous);
		spec.drives = (struct Upd765Drives) { .heads = { 1, 0 }, .cylinders = 42, .clock = 4000000, .disk = { spec.drives.disk[0] } };
		struct ArqDisk* const before = spec.drives.disk[0];
		specInsertDisk(0, disk, 0);
		arqDiskClose(before);
		if (getenv("SPECRUN_ANGLE")) {
			spec.m.disk.angle = (uint32_t) number("SPECRUN_ANGLE", 0) % 200 * 1000000u;
		}
		memset(spec.keys, 0, sizeof(spec.keys));
		spec.kempston = 0;
		if (tape || disk) {
			int const in48 = number("SPECRUN_USR0", -1);
			specLoadTape(in48 < 0 ? tape && specTapeIn48(tape, slash ? slash + 1 : path) : in48 != 0);
		} else if (!isDock && !specSnapshot(data, size)) {
			printf("%d\tBAD\t%s\n", n, path);
			free(data);
			failures++;
			continue;
		}
		free(data);
		struct timespec from, to;
		clock_gettime(CLOCK_MONOTONIC, &from);
		uint32_t last = 0, soundHash = 2166136261u;
		int moved = 0;
		char name[32];
		for (int f = 0; f < frames; f++) {
			memset(spec.keys, 0, sizeof(spec.keys));
			specRunFrame();
			if (reloading) {
				saved = spec.m;
				spec.m = saved;
				specLoaded((unsigned) model);
			}
			if (tracing) {
				static uint32_t block, playing;
				if (spec.m.tape.block != block || spec.m.tapePlaying != playing) {
					printf("frame %d: tape %s, block %u of %u byte %u stage %u, PC %04X SP %04X IX %04X DE %04X\n", f,
						spec.m.tapePlaying ? "plays" : "stopped", spec.m.tape.block, spec.tapeFile ? spec.tapeFile->count : 0, spec.m.tape.byte,
						spec.m.tape.stage, spec.m.cpu.pc, spec.m.cpu.sp, spec.m.cpu.ix.word, spec.m.cpu.de.word);
				}
				block = spec.m.tape.block, playing = spec.m.tapePlaying;
			}
			soundHash = hash(soundHash, spec.sound, (size_t) spec.soundFrames * 4);
			if (f >= frames - 200) {
				uint32_t const h = pictureHash();
				moved += h != last;
				last = h;
			}
			if (every && f % every == 0 && shots) {
				snprintf(name, sizeof(name), "f%05d", f);
				shot(shots, name);
			}
		}
		clock_gettime(CLOCK_MONOTONIC, &to);
		double const seconds = (double) (to.tv_sec - from.tv_sec) + (double) (to.tv_nsec - from.tv_nsec) / 1e9;
		if (shots) {
			snprintf(name, sizeof(name), "%d", n);
			shot(shots, name);
		}
		uint32_t const end = last;
		uint32_t const tapeAt = spec.m.tape.block;
		// Left alone, then again from here with keys pressed
		saved = spec.m;
		uint32_t alone[2] = { 2166136261u, 2166136261u }, pressed = 2166136261u, again[2] = { 2166136261u, 2166136261u };
		for (int f = 0; f < after; f++) {
			memset(spec.keys, 0, sizeof(spec.keys));
			specRunFrame();
			alone[0] = hash(alone[0], spec.picture, sizeof(spec.picture));
			alone[1] = hash(alone[1], spec.sound, (size_t) spec.soundFrames * 4);
		}
		if (checking) {
			spec.m = saved;
			specLoaded((unsigned) model);
			for (int f = 0; f < after; f++) {
				specRunFrame();
				again[0] = hash(again[0], spec.picture, sizeof(spec.picture));
				again[1] = hash(again[1], spec.sound, (size_t) spec.soundFrames * 4);
			}
			failures += again[0] != alone[0] || again[1] != alone[1];
		}
		spec.m = saved;
		specLoaded((unsigned) model);
		for (int f = 0; f < after; f++) {
			press(f);
			specRunFrame();
			pressed = hash(pressed, spec.picture, sizeof(spec.picture));
			if (every && f % every == every - 1 && shots) {
				snprintf(name, sizeof(name), "k%05d", f);
				shot(shots, name);
			}
		}
		if (tracing) {
			printf("ends at PC %04X SP %04X IFF %u IM %u halted %u\n", spec.m.cpu.pc, spec.m.cpu.sp, spec.m.cpu.iff1, spec.m.cpu.im, spec.m.cpu.halt);
		}
		if (shots) {
			snprintf(name, sizeof(name), "%d-keys", n);
			shot(shots, name);
		}
		static const char* const models[SPEC_MODELS] = { "16K", "48K", "128K", "+2", "+2A", "+3", "TC2048", "TC2068", "TS2068", "Pentagon" };
		printf("%d\t%s\t%08x\t%08x\tmoved=%d\t%s\ttape=%u/%u\tfps=%.0f\t%s%s\n", n, models[model], end, soundHash, moved,
			pressed != alone[0] ? "answers" : "deaf", tapeAt, tape ? tape->count : 0, frames / seconds,
			!checking ? "" : again[0] == alone[0] && again[1] == alone[1] ? "same " : "STATE DIFFERS ", slash ? slash + 1 : path);
		fflush(stdout);
	}
	return failures != 0;
}
