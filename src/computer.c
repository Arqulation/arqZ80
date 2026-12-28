/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "computer.h"
#include "disksector.h"

#include <ctype.h>
#include <string.h>

static bool has(const char* text, size_t length, const char* word) {
	size_t const n = strlen(word);
	for (size_t i = 0; i + n <= length; i++) {
		size_t k = 0;
		while (k < n && tolower((unsigned char) text[i + k]) == word[k]) {
			k++;
		}
		if (k == n) {
			return true;
		}
	}
	return false;
}

enum Computer computerOfPath(const char* path) {
	// The innermost folder that says; the file's own name doesn't count
	size_t end = strlen(path);
	while (end && path[end - 1] != '/' && path[end - 1] != '\\') {
		end--;
	}
	while (end) {
		size_t start = --end;
		while (start && path[start - 1] != '/' && path[start - 1] != '\\') {
			start--;
		}
		const char* const name = path + start;
		size_t const length = end - start;
		if (has(name, length, "spectrum") || has(name, length, "zxs") || has(name, length, "specpls3")) {
			return COMPUTER_SPECTRUM;
		}
		if (has(name, length, "amstrad") || has(name, length, "cpc")) {
			return COMPUTER_CPC;
		}
		if (has(name, length, "zx81") || has(name, length, "zx80") || has(name, length, "ts1000") || has(name, length, "ts1500")) {
			return COMPUTER_ZX81;
		}
		if ((length >= 2 && has(name, 2, "x1") && (length == 2 || !isdigit((unsigned char) name[2]))) || has(name, length, "sharp - x1") || has(name, length, "sharpx1")) {
			return COMPUTER_X1;
		}
		if (has(name, length, "pc88") || has(name, length, "pc-88") || has(name, length, "pc8801") || has(name, length, "pc80")) {
			return COMPUTER_PC88;
		}
		end = start;
	}
	return COMPUTER_UNKNOWN;
}

enum Computer computerOfD88(struct ArqDisk* disk) {
	// An X1's ROM starts what its first sector names, as a file of the kind "Sys"; a PC-88's runs the sector itself
	uint8_t s[DISK_SECTOR / 2];
	unsigned first;
	if (!diskSmallSector(disk, 0, 0, 0, s, &first) || (s[0] == 1 && !memcmp(s + 14, "Sys", 3))) {
		return COMPUTER_X1;
	}
	for (unsigned i = 1; i < sizeof(s); i++) {
		if (s[i] != s[0]) {
			return COMPUTER_PC88;
		}
	}
	return COMPUTER_X1;
}

bool d88Starts(struct ArqDisk* disk, enum Computer computer) {
	uint8_t s[DISK_SECTOR / 2];
	unsigned first;
	if (!diskSmallSector(disk, 0, 0, 0, s, &first)) {
		return false;
	}
	if (computer == COMPUTER_X1) {
		return s[0] == 1 && !memcmp(s + 14, "Sys", 3);
	}
	// A PC-88's is a program: not a few values over and over, nor the jump to itself that some data disks have, and
	// it soon calls, jumps or sets a port, which a game's data hardly does
	bool seen[256] = { false };
	unsigned values = 0;
	for (unsigned i = 0; i < sizeof(s); i++) {
		values += !seen[s[i]];
		seen[s[i]] = true;
	}
	bool goes = memchr(s, 0x18, 4);  // (JR, over a name)
	for (unsigned i = 0; i < 64; i++) {
		goes |= s[i] == 0xC3 || s[i] == 0xCD || s[i] == 0xD3 || s[i] == 0xED;
	}
	return values > 12 && goes;
}

enum Computer computerOfDisk(struct ArqDisk* disk, unsigned side) {
	unsigned const says = arqDiskPlatforms(disk);
	bool const spectrum = says >> ARQ_DISK_SPECTRUM & 1, cpc = says >> ARQ_DISK_AMSTRAD_CPC & 1;
	if (spectrum != cpc) {
		return spectrum ? COMPUTER_SPECTRUM : COMPUTER_CPC;
	}
	uint8_t s[DISK_SECTOR];
	unsigned first, sum = 0;
	if (!diskSector(disk, side, 0, 0, s, &first)) {
		return COMPUTER_SPECTRUM;
	}
	for (unsigned i = 0; i < DISK_SECTOR; i++) {
		sum += s[i];
	}
	// The +3's ROM starts a disk whose first sector adds up to 3. Sectors from 1 are its own format; it reads the
	// CPC's two as well, so for those its files are looked at: +3DOS puts its name in each
	if ((sum & 0xFF) == 3 || (first != 0x41 && first != 0xC1)) {
		return COMPUTER_SPECTRUM;
	}
	unsigned const reserved = first == 0x41 ? 2 : 0;
	for (unsigned e = 0; e < 64; e++) {
		uint8_t file[DISK_SECTOR];
		if (!(e & 15) && !diskSector(disk, side, reserved, e / 16, s, &first)) {
			break;
		}
		const uint8_t* const entry = s + (e & 15) * 32;
		unsigned const sector = entry[16] * 2u;
		if (entry[0] < 16 && !entry[12] && entry[16] && diskSector(disk, side, reserved + sector / 9, sector % 9, file, &first) &&
			!memcmp(file, "PLUS3DOS\x1A", 9)) {
			return COMPUTER_SPECTRUM;
		}
	}
	return COMPUTER_CPC;
}
