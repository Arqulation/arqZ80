/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "cpc.h"
#include "disksector.h"

#include <stdio.h>
#include <string.h>

// What starts a CPC disk. Its box said what to type: RUN and a program's name, or |CPM for a disk that starts from
// its first sector. The name is found in the directory: the player was given one that's easy to see and to type, so
// the files the directory hides come last, then BASIC programs come before machine code, and DISC and DISK first.

enum { ENTRIES = 64, SECTORS = 9 };

static unsigned rank(const char* name, const char* type, bool hidden) {
	unsigned r = !strcmp(type, "BAS") ? 40 : !type[0] ? 30 : !strcmp(type, "BIN") ? 20 : 0;
	if (!r) {
		return 0;
	}
	r += !strcmp(name, "DISC") || !strcmp(name, "DISK") ? 50 : 0;
	return hidden ? r / 10 : r;
}

void cpcDiskCommand(struct ArqDisk* disk, unsigned side, char command[24]) {
	uint8_t s[DISK_SECTOR];
	unsigned first, best = 0;
	command[0] = 0;
	if (!diskSector(disk, side, 0, 0, s, &first)) {
		return;
	}
	// The three formats AMSDOS knows, by their first sector's number
	bool const system = first == 0x41;
	unsigned const reserved = system ? 2 : first == 0xC1 ? 0 : 1;
	unsigned same = 0;
	while (same < DISK_SECTOR && s[same] == s[0]) {
		same++;
	}
	bool const starts = system && same < DISK_SECTOR;
	for (unsigned e = 0; e < ENTRIES; e++) {
		if (!(e & 15) && !diskSector(disk, side, reserved, e / 16, s, &first)) {
			break;
		}
		const uint8_t* const entry = s + (e & 15) * 32;
		// A file's first part, of user 0, with something in it
		if (entry[0] || entry[12] || !entry[15]) {
			continue;
		}
		char name[9], type[4];
		bool good = true;
		for (unsigned i = 0; i < 11; i++) {
			char const c = (char) (entry[1 + i] & 0x7F);
			good = good && c >= ' ' && c != '"' && c < 'a';
			*(i < 8 ? &name[i] : &type[i - 8]) = c;
		}
		name[8] = type[3] = 0;
		for (unsigned i = 8; i && name[i - 1] == ' '; i--) {
			name[i - 1] = 0;
		}
		for (unsigned i = 3; i && type[i - 1] == ' '; i--) {
			type[i - 1] = 0;
		}
		unsigned const r = good && name[0] ? rank(name, type, entry[10] & 0x80) : 0;
		if (r > best) {
			best = r;
			snprintf(command, 24, "RUN\"%s%s%s", name, type[0] ? "." : "", type);
		}
	}
	if (!best && starts) {
		strcpy(command, "|CPM");
	}
}
