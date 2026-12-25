/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "spectrum.h"
#include "disksector.h"

#include <ctype.h>
#include <string.h>

// What starts a +3 disk. The ROM's Loader runs sector 1 of its first track when its bytes add up to 3, else a
// file called DISK. A disk with neither came with a program's name to type, which is found here: the first BASIC
// program in the directory with a line to start from, else the first one.

enum { SECTOR = DISK_SECTOR, SECTORS = 9, ENTRIES = 64 };

// A file's name as it's typed, without the spaces; false for one with characters that aren't typed here
static bool typedName(const uint8_t* entry, char name[13]) {
	unsigned n = 0;
	for (unsigned i = 1; i < 12; i++) {
		char const c = (char) (entry[i] & 0x7F);
		if (c == ' ') {
			continue;
		}
		if (!isalnum((unsigned char) c) && c != '-') {
			return false;
		}
		if (i > 8 && (n == 0 || !memchr(name, '.', n))) {
			name[n++] = '.';
		}
		name[n++] = c;
	}
	name[n] = 0;
	// +3DOS keeps a file's last version as .BAK
	return n > 0 && !strstr(name, ".BAK");
}

bool specDiskProgram(struct ArqDisk* disk, unsigned side, char name[13]) {
	uint8_t s[SECTOR];
	unsigned first, reserved = 1, blockSectors = 2, sum = 0, unused = 0;
	name[0] = 0;
	if (!diskSector(disk, side, 0, 0, s, &first)) {
		return false;
	}
	if (first == 1) {
		for (unsigned i = 0; i < SECTOR; i++) {
			sum += s[i];
		}
		if ((sum & 0xFF) == 3) {
			return false;
		}
		// The disk's own description, unless it's the plain format (all one byte)
		while (unused < 10 && s[unused] == s[0]) {
			unused++;
		}
		if (unused < 10) {
			if (s[3] != SECTORS || s[4] != 2 || s[5] > 4 || s[6] < 3 || s[6] > 5) {
				return false;
			}
			reserved = s[5];
			blockSectors = 1u << (s[6] - 2);
		}
	} else if (first == 0x41) {
		reserved = 2;       // the CPC's formats, which the +3 reads too
	} else if (first == 0xC1) {
		reserved = 0;
	} else {
		return false;
	}
	bool found = false;
	for (unsigned e = 0; e < ENTRIES; e++) {
		uint8_t file[SECTOR];
		char entryName[13];
		if (!(e & 15) && !diskSector(disk, side, reserved, e / 16, s, &first)) {
			break;
		}
		const uint8_t* const entry = s + (e & 15) * 32;
		// A file's first part, of user 0
		if (entry[0] || entry[12] || entry[14] || !entry[15] || !typedName(entry, entryName)) {
			continue;
		}
		if (!strcmp(entryName, "DISK")) {
			name[0] = 0;
			return false;
		}
		unsigned const sector = entry[16] * blockSectors;
		if (!entry[16] || !diskSector(disk, side, reserved + sector / SECTORS, sector % SECTORS, file, &first)) {
			continue;
		}
		// +3DOS's header: its name, then at 15 what SAVE wrote (0 for a program) and at 18 the line it starts from
		if (memcmp(file, "PLUS3DOS\x1A", 9) || file[15]) {
			continue;
		}
		bool const starts = file[19] < 0x80;
		if (starts || !name[0]) {
			// Not the end of the search: DISK may come after it
			if (!found) {
				strcpy(name, entryName);
			}
			found = found || starts;
		}
	}
	return name[0] != 0;
}

bool specTrdosProgram(struct ArqDisk* disk, char name[13]) {
	enum { SMALL = SECTOR / 2, ENTRY = 16, NAME = 8 };
	name[0] = 0;
	for (unsigned s = 0; s < 8; s++) {
		uint8_t entries[SMALL];
		unsigned first;
		if (!diskSmallSector(disk, 0, 0, s, entries, &first)) {
			break;
		}
		for (const uint8_t* e = entries; e < entries + SMALL; e += ENTRY) {
			if (!e[0]) {
				return name[0] != 0;
			}
			if (e[0] == 1 || e[NAME] != 'B') {
				continue;  // deleted, or not a BASIC program
			}
			if (!memcmp(e, "boot    ", NAME)) {
				strcpy(name, "boot");
				return true;
			}
			unsigned length = NAME;
			while (length && e[length - 1] == ' ') {
				length--;
			}
			bool typed = length > 0 && !name[0];
			for (unsigned i = 0; i < length && typed; i++) {
				uint8_t key[2];
				typed = e[i] != '"' && specCharKey((char) e[i], key);
			}
			if (typed) {
				memcpy(name, e, length);
				name[length] = 0;
			}
		}
	}
	return name[0] != 0;
}
