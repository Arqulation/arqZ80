/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
// Runs a PC-8801mkIISR with no frontend: pc88run <folder of ROMs> <folder for pictures, or -> <disk or tape, or ->...
//   PC88RUN_FRAMES=n     how long each runs (1800)
//   PC88RUN_MODE=n       V2 (0), V1H (1), V1S (2), N (3) or N80 (4)
//   PC88RUN_FAST=1       the CPU runs at 8 MHz
//   PC88RUN_LATER=1      the later models' disk unit, with ma_disk.rom
//   PC88RUN_CARD=n       a memory card of n banks of 32K
//   PC88RUN_BOARD=n      a YM2608 in the YM2203's place (1), or a Sound Board II (2)
//   PC88RUN_PCM=file     the sound is written there: 48,000 Hz, left and right, 16 bits
//   PC88RUN_PAD=1        its digits are the number pad's
//   PC88RUN_MOUSE=n      the mouse moves n right and down a frame, for 60 frames in each 120, and back
//   PC88RUN_CLICK=n      its left button is pressed for 10 frames in each 120 from frame n on
//   PC88RUN_AFTER=n      end n frames after a tape has been started and has stopped
//   PC88RUN_SCRIPT=n     how a tape is started (enum Pc88Script), and not by what's on it
//   PC88RUN_15=1         a 15 kHz monitor
//   PC88RUN_SECOND=file  a disk for the second drive; PC88RUN_SIDE=n the image in the file for the first
//   PC88RUN_RECORD=file  a blank tape is in the deck, and what's recorded on it is written there
//   PC88RUN_TYPE=text    typed from frame PC88RUN_FROM (400) on, a key every 8 frames (~ is RETURN)
//   PC88RUN_KEYS=1       keys and the joystick are pressed for the second half
//   PC88RUN_EVERY=n      a picture every n frames
//   PC88RUN_PLAIN=1      no dictionary ROM
//   PC88RUN_COPIES=1     drives 3 and 4 are drives 1 and 2 again
//   PC88RUN_CHECK=1      a state is saved and loaded after every frame, which must change nothing
//   PC88RUN_DUMP=folder  the machine's state at the end is written there
//   PC88RUN_TRACE=1      where both processors are, at each picture
#include "pc88/pc88.h"
#include "pc88disc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

static struct ArqDisk* openDisk(const char* name, int which) {
	size_t const size = readFile("", name, file, sizeof(file));
	size_t at = 0;
	for (; which > 0 && at + 0x2B0 < size; which--) {   // (a .d88 can hold more than one)
		at += (size_t) file[at + 0x1C] | (size_t) file[at + 0x1D] << 8 | (size_t) file[at + 0x1E] << 16;
	}
	return arqDiskOpenHigh(file + at, size - at);
}

static struct ArqTape* openTape(const char* name) {
	struct ArqTape* const tape = arqTapeOpen(file, readFile("", name, file, sizeof(file)));
	if (tape && !tape->serial) {
		arqTapeClose(tape);
		return NULL;
	}
	return tape;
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
	int const each = PC88_HEIGHT_MOST / pc88.height;
	fprintf(out, "P6\n%d %d\n255\n", PC88_WIDTH, PC88_HEIGHT_MOST);
	for (int i = 0; i < PC88_HEIGHT_MOST * PC88_WIDTH; i++) {
		unsigned const v = pc88.picture[i / PC88_WIDTH / each * PC88_WIDTH + i % PC88_WIDTH];
		uint8_t const rgb[3] = { (uint8_t) ((v >> 11) * 255 / 31), (uint8_t) ((v >> 5 & 63) * 255 / 63), (uint8_t) ((v & 31) * 255 / 31) };
		fwrite(rgb, 1, 3, out);
	}
	fclose(out);
}

// PC88RUN_CDLOG: what the CD-ROM drive is asked
static void cdLog(const struct Pc88CdState* s, bool failed) {
	static unsigned lines;
	if (lines++ < (unsigned) number("PC88RUN_CDLOG", 0)) {
		printf("CD frame %u pc=%04X %s", pc88.m.frames, pc88.m.cpu.pc, failed ? "FAILS" : "");
		for (unsigned i = 0; i < s->length; i++) {
			printf(" %02X", s->command[i]);
		}
		printf("  sense %02X head %d\n", s->sense, (int) s->head);
	}
}

static void type(char c) {
	static const uint8_t others[] = { 0, PC88_XFER, PC88_DECIDE, PC88_PC, PC88_WIDE, PC88_XFER, PC88_KANA, PC88_F1 };
	if (c > 0 && c < 8) {   // the keys with no character: 1 to 7, and 5 is with CTRL
		pc88.keys[others[(int) c]] = 1;
		pc88.keys[PC88_CONTROL] = c == 5;
		return;
	}
	if (getenv("PC88RUN_PAD") && c >= '0' && c <= '9') {
		pc88.keys[PC88_PAD0 + (c - '0')] = 1;
		return;
	}
	static const char plain[] = "@abcdefghijklmnopqrstuvwxyz[\\]^-0123456789:;,./_", shifted[] = "~ABCDEFGHIJKLMNOPQRSTUVWXYZ{|}~=~!\"#$%&'()*+<>?";
	const char* at = c == '~' || !c ? NULL : strchr(plain, c);
	if (c == '~') {
		pc88.keys[PC88_RETURN] = 1;
	} else if (c == ' ') {
		pc88.keys[PC88_SPACE] = 1;
	} else if (at) {
		pc88.keys[PC88_AT_SIGN + (at - plain)] = 1;
	} else if ((at = strchr(shifted, c))) {
		pc88.keys[PC88_AT_SIGN + (at - shifted)] = 1;
		pc88.keys[PC88_SHIFT] = 1;
	}
}

int main(int argc, char** argv) {
	if (argc < 4 || readFile(argv[1], "n88.rom", pc88.rom, sizeof(pc88.rom)) != sizeof(pc88.rom) ||
		readFile(argv[1], "n88sub.rom", pc88.subRom, PC88_SUB_ROM_SIZE) != PC88_SUB_ROM_SIZE ||
		readFile(argv[1], "n88knj1.rom", pc88.kanji[0], PC88_KANJI_SIZE) != PC88_KANJI_SIZE) {
		fprintf(stderr, "pc88run <ROMs> <pictures> <disk>...\n");
		return 2;
	}
	readFile(argv[1], "n88knj2.rom", pc88.kanji[1], PC88_KANJI_SIZE);
	pc88.hasDictionary = !getenv("PC88RUN_PLAIN") && readFile(argv[1], "n88jisho.rom", pc88.dictionary, sizeof(pc88.dictionary)) == sizeof(pc88.dictionary);
	readFile(argv[1], "n80.rom", pc88.nRom, sizeof(pc88.nRom));
	readFile(argv[1], "n80_2.rom", pc88.n80Rom, sizeof(pc88.n80Rom));
	if (number("PC88RUN_MODE", 0) == PC88_N80SR) {
		readFile(argv[1], "n80_2sr.rom", pc88.n80Rom, sizeof(pc88.n80Rom));
	}
	readFile(argv[1], "n80_3.rom", pc88.srRom, sizeof(pc88.srRom));
	readFile(argv[1], "fonthira.rom", pc88.hiragana, sizeof(pc88.hiragana));
	pc88.hasDrums = readFile(argv[1], "ym2608_adpcm_rom.bin", pc88.drums, sizeof(pc88.drums)) == sizeof(pc88.drums);
	FILE* const pcm = getenv("PC88RUN_PCM") ? fopen(getenv("PC88RUN_PCM"), "wb") : NULL;
	for (unsigned i = 0; i < 4; i++) {
		char name[16];
		snprintf(name, sizeof(name), "n88_%u.rom", i);
		readFile(argv[1], name, pc88.extensions[i], 0x2000);
	}
	pc88.later = getenv("PC88RUN_LATER") && readFile(argv[1], "ma_disk.rom", pc88.subRom, PC88_LATER_ROM_SIZE) == PC88_LATER_ROM_SIZE;
	unsigned const asked = (unsigned) number("PC88RUN_MODE", PC88_V2);
	bool const line24 = !getenv("PC88RUN_15");
	int const frames = number("PC88RUN_FRAMES", 1800), every = number("PC88RUN_EVERY", 0), typing = number("PC88RUN_FROM", 400);
	for (int n = 3; n < argc; n++) {
		pc88.drives = (struct Upd765Drives) { .heads = { 2, 2 }, .cylinders = PC88_CYLINDERS, .four = !getenv("PC88RUN_COPIES"), .clock = 4000000 };
		bool const memory = strstr(argv[n], ".n80");
		struct ArqTape* const tape = !memory && strcmp(argv[n], "-") ? openTape(argv[n]) : NULL;
		enum Pc88Script const script = tape ? (enum Pc88Script) number("PC88RUN_SCRIPT", (int) pc88TapeKind(tape)) : PC88_SCRIPT_NONE;
		unsigned const mode = memory ? PC88_N : !tape || getenv("PC88RUN_MODE") ? asked : script == PC88_SCRIPT_N_BASIC || script == PC88_SCRIPT_N_MONITOR ? pc88TapeWantsN80(tape) ? PC88_N80 : PC88_N : PC88_V1S;
		pc88.cardBanks = (unsigned) number("PC88RUN_CARD", 0);
		// PC88RUN_CD=image (- for an empty drive): a CD-ROM drive, with cdbios.rom among the ROMs
		const char* const cd = getenv("PC88RUN_CD");
		struct Disc* const disc = cd && strcmp(cd, "-") ? discOpen(cd) : NULL;
		pc88.cd.fitted = cd && readFile(argv[1], "cdbios.rom", pc88.cd.bios, sizeof(pc88.cd.bios)) == sizeof(pc88.cd.bios);
		pc88.cd.volume = 100;
		pc88.cd.log = cdLog;
		if (cd && (!pc88.cd.fitted || (!disc && strcmp(cd, "-")))) {
			printf("no CD-ROM: %s\n", pc88.cd.fitted ? cd : "cdbios.rom");
		}
		pc88Power(mode, line24, getenv("PC88RUN_FAST"), (enum Pc88Board) number("PC88RUN_BOARD", PC88_BOARD_NONE));
		struct Pc88Disc const inDrive = disc ? pc88DiscOf(disc) : (struct Pc88Disc) { 0 };
		pc88CdInsert(disc ? &inDrive : NULL);
		pc88InsertTape(tape);
		static uint8_t image[128 << 10];
		struct ArqTapeRecord blank = { .image = image, .room = sizeof(image) };
		if (getenv("PC88RUN_RECORD")) {
			arqRecordClear(&blank);
			pc88InsertBlank(&blank, NULL);
		}
		pc88StartTape(script);
		if (memory) {
			pc88LoadMemory(file, readFile("", argv[n], file, sizeof(file)));
		}
		struct ArqDisk* const disk = strcmp(argv[n], "-") && !tape && !memory ? openDisk(argv[n], number("PC88RUN_SIDE", 0)) : NULL;
		struct ArqDisk* const second = getenv("PC88RUN_SECOND") ? openDisk(getenv("PC88RUN_SECOND"), number("PC88RUN_SECOND_SIDE", 0)) : NULL;
		pc88InsertDisk(0, disk);
		pc88InsertDisk(1, second);
		uint32_t sound = 2166136261u, last = 0;
		int moved = 0, wants = 0;
		long samples = 0, clocks = 0;
		struct timespec from, to;
		clock_gettime(CLOCK_MONOTONIC, &from);
		int const after = number("PC88RUN_AFTER", 0);
		int idle = 0, f = 0;
		while (f < frames && !(tape && after && idle > after)) {
			f++;
			idle = pc88.m.deck.typing || (pc88.m.width & 8) ? 0 : idle + 1;
			memset(pc88.keys, 0, sizeof(pc88.keys));
			pc88.stick = 0;
			pc88.mouseX = pc88.mouseY = number("PC88RUN_MOUSE", 0) * (f % 120 < 60 ? 1 : -1);
			pc88.mouseButtons = (uint8_t) (getenv("PC88RUN_CLICK") && f >= number("PC88RUN_CLICK", 0) && (f - number("PC88RUN_CLICK", 0)) % 120 < 10);
			static const uint8_t press[] = { PC88_SPACE, PC88_RETURN, PC88_0 + 1, PC88_F1, PC88_A + 24, PC88_PAD0 + 6 };
			if (getenv("PC88RUN_KEYS") && f > frames / 2 && f % 40 < 8) {
				pc88.keys[press[f / 40 % sizeof(press)]] = 1;
				pc88.stick = PC88_JOY_A;
			}
			const char* const typed = getenv("PC88RUN_TYPE");
			unsigned const at = f >= typing ? (unsigned) (f - typing) : ~0u;
			if (typed && at / 8 < strlen(typed) && at % 8 < 4) {
				type(typed[at / 8]);
			}
			uint32_t const before = pc88.m.time * PC88_HZ + pc88.m.timeRest;
			pc88RunFrame();
			wants = wants || !pc88WantsV1() ? wants : f;
			clocks += (long) (pc88.m.time * PC88_HZ + pc88.m.timeRest - before);
			sound = hash(sound, pc88.samples, (size_t) pc88.soundFrames * 4);
			if (pcm) {
				fwrite(pc88.samples, 4, (size_t) pc88.soundFrames, pcm);
			}
			samples += pc88.soundFrames;
			uint32_t const h = hash(2166136261u, pc88.picture, (size_t) pc88.height * PC88_WIDTH * 2);
			moved += h != last;
			last = h;
			if (getenv("PC88RUN_CHECK")) {
				static struct Pc88State saved;
				saved = pc88.m;
				memset(&pc88.m, 0xA5, sizeof(pc88.m));
				pc88.m = saved;
				pc88Loaded(mode, line24);
			}
			if (every && !(f % every)) {
				shot(argv[2], argv[n], f);
				if (getenv("PC88RUN_TRACE")) {
					printf("%d\tpc=%04X sub=%04X cylinder=%u,%u ports 30=%02X 31=%02X 32=%02X 53=%02X text=%02X dma=%02X %ux%u kind=%u colours=%02X,%u motor=%X\n", f, pc88.m.cpu.pc, pc88.m.sub.cpu.pc,
						pc88.m.sub.disk.drives[0].cylinder, pc88.m.sub.disk.drives[1].cylinder, pc88.m.width, pc88.m.control, pc88.m.misc, pc88.m.layers, pc88.m.text.status,
						pc88.m.dma.mode, pc88.m.text.rows, pc88.m.text.height, pc88.m.text.kind, pc88.m.digital, pc88.m.analogue, pc88.m.sub.motor);
				}
			}
		}
		clock_gettime(CLOCK_MONOTONIC, &to);
		if (getenv("PC88RUN_DUMP")) {
			char path[4096];
			const char* const slash = strrchr(argv[n], '/');
			snprintf(path, sizeof(path), "%s/%s.state", getenv("PC88RUN_DUMP"), slash ? slash + 1 : argv[n]);
			FILE* const state = fopen(path, "wb");
			if (state) {
				fwrite(&pc88.m, sizeof(pc88.m), 1, state);
				fclose(state);
			}
			printf("ram at %zu, fast %zu, sub %zu, disk %zu\n", offsetof(struct Pc88State, ram), offsetof(struct Pc88State, fast), offsetof(struct Pc88State, sub.ram),
				offsetof(struct Pc88State, sub.disk));
		}
		double const seconds = (double) (to.tv_sec - from.tv_sec) + (double) (to.tv_nsec - from.tv_nsec) / 1e9;
		if (!every) {
			shot(argv[2], argv[n], f);
		}
		printf("%s\t%08x\t%08x\tmoved=%d\tsamples=%.1f\tclocks=%ld\tpc=%04X sub=%04X\tcylinder=%u\tV1 from %d\tfps=%.0f\n", argv[n], last, sound, moved, (double) samples / frames,
			clocks / frames, pc88.m.cpu.pc, pc88.m.sub.cpu.pc, pc88.m.sub.disk.drives[0].cylinder, wants, f / seconds);
		if (pc88.m.opna.used) {
			printf("\t%s: the YM2608, samples %02X, drums %02X, six channels %u\n", argv[n], pc88.m.opna.chip.samples.registers[0], pc88.m.opna.chip.drumRegister[1], pc88.m.opna.chip.asks >> 7);
		}
		size_t used = 0;
		for (size_t i = 0; i < pc88.cardBanks * (size_t) PC88_CARD_BANK; i++) {
			used += pc88.card[i] != 0;
		}
		if (used || pc88.m.cardMode || pc88.m.cardBank) {
			printf("\t%s: the memory card, %zu bytes, mode %02X, bank %u\n", argv[n], used, pc88.m.cardMode, pc88.m.cardBank);
		}
		if (pc88MouseUsed()) {
			printf("\t%s: a mouse\n", argv[n]);
		}
		if (tape) {
			printf("\ttape %s: script %u, %u of %u blocks, frame %d\n", argv[n], script, pc88.m.deck.block, tape->count, f);
		}
		FILE* const recorded = getenv("PC88RUN_RECORD") ? fopen(getenv("PC88RUN_RECORD"), "wb") : NULL;
		if (recorded) {
			fwrite(image, 1, blank.size, recorded);
			fclose(recorded);
			printf("\t%u bytes of tape\n", blank.size);
		}
		pc88InsertTape(NULL);
		arqTapeClose(tape);
		pc88InsertDisk(0, NULL);
		pc88InsertDisk(1, NULL);
		pc88CdInsert(NULL);
		if (disc) {
			discClose(disc);
		}
		arqDiskClose(disk);
		arqDiskClose(second);
	}
	if (pcm) {
		fclose(pcm);
	}
	return 0;
}
