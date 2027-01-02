/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "cpc.h"
#include "disksector.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

// What starts a CPC disk. Its box said what to type: RUN and a program's name, or |CPM for a disk that starts from
// its first sector. The name is found in the directory: the player was given one that's easy to see and to type, so
// the files the directory hides come last, BASIC programs come before machine code, and DISC and DISK first. What
// isn't a program is left out, and one that another BASIC program loads comes after it.

enum { ENTRIES = 64, SECTORS = 9, LOOKED_AT = 32 * DISK_SECTOR };   // (16 KB is all that a file's first entry has)

struct Program {
	char name[9], type[4];
	unsigned rank, reserved;
	uint8_t blocks[16], records;
};

static unsigned rank(const char* name, const char* type, bool hidden) {
	unsigned r = !strcmp(type, "BAS") ? 40 : !type[0] ? 30 : !strcmp(type, "BIN") ? 20 : 0;
	if (!r) {
		return 0;
	}
	r += !strcmp(name, "DISC") || !strcmp(name, "DISK") ? 50 : 0;
	return hidden ? r / 10 : r;
}

// The start of a program's file; how many bytes of it there are
static unsigned readProgram(struct ArqDisk* disk, unsigned side, const struct Program* p, uint8_t out[LOOKED_AT]) {
	unsigned size = 0;
	for (unsigned i = 0; i < LOOKED_AT / DISK_SECTOR && size < p->records * 128u; i++) {
		unsigned const sector = p->blocks[i / 2] * 2u + i % 2;
		unsigned first;
		if (!p->blocks[i / 2] || !diskSector(disk, side, p->reserved + sector / SECTORS, sector % SECTORS, out + size, &first)) {
			break;
		}
		size += DISK_SECTOR;
	}
	return size < p->records * 128u ? size : p->records * 128u;
}

// AMSDOS's header: the sum of its first 67 bytes comes after them
static bool hasHeader(const uint8_t* file, unsigned size) {
	unsigned sum = 0;
	for (unsigned i = 0; i < 67 && size >= 128; i++) {
		sum += file[i];
	}
	return sum && sum == (file[67] | (unsigned) file[68] << 8);
}

// A protected BASIC program is in code: AMSDOS has two tables that it goes round for each 128 bytes, 11 long and 13
static void decode(uint8_t* file, unsigned size) {
	enum { FIRST = 11, SECOND = 13 };
	const uint8_t* const table = cpcIsPlus(cpc.m.model) ? cpc.cartridge[3] + 0x1378 : cpc.rom[2] + 0x1281;
	for (unsigned i = 128; i < size; i++) {
		file[i] ^= table[i % 128 % FIRST] ^ table[FIRST + i % 128 % SECOND];
	}
}

static bool sameLetters(const uint8_t* text, const char* name, unsigned length) {
	for (unsigned i = 0; i < length; i++) {
		if (toupper(text[i]) != name[i]) {
			return false;
		}
	}
	return true;
}

// Whether RUN has something to run in a file, by its start: machine code with an address to start at, BASIC, or a
// text of BASIC's lines, each with its number
static bool runs(const struct Program* p, const uint8_t* file, unsigned size) {
	if (hasHeader(file, size)) {
		bool const code = file[18] >> 1 & 7;   // (its kind: 0 BASIC, 1 machine code; bit 0 is that it's protected)
		return !code || file[26] || file[27];
	}
	unsigned i = 0;
	while (i < size && (file[i] == ' ' || file[i] == '\r' || file[i] == '\n')) {
		i++;
	}
	return i < size && isdigit(file[i]) && strcmp(p->type, "BIN");
}

// Whether a BASIC program has another's name in quotes, with its type or without, maybe with spaces after it, and with the
// ! that keeps its loading quiet or without
static bool names(const uint8_t* file, unsigned size, const struct Program* p) {
	unsigned const length = (unsigned) strlen(p->name), type = (unsigned) strlen(p->type);
	for (unsigned i = 128; i + length + type + 4 < size; i++) {
		unsigned end = i + 1 + (file[i + 1] == '!');
		if (file[i] != '"' || !sameLetters(file + end, p->name, length)) {
			continue;
		}
		end += length;
		if (file[end] == '.' && sameLetters(file + end + 1, p->type, type)) {
			return true;
		}
		while (end < size - 1 && file[end] == ' ') {
			end++;
		}
		if (file[end] == '"' || !file[end]) {   // (the line's end closes them too)
			return true;
		}
	}
	return false;
}

void cpcDiskCommand(struct ArqDisk* disk, unsigned side, char command[24]) {
	uint8_t s[DISK_SECTOR];
	static uint8_t file[LOOKED_AT];
	struct Program programs[ENTRIES];
	unsigned first, count = 0;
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
		struct Program* const p = &programs[count];
		bool good = true;
		for (unsigned i = 0; i < 11; i++) {
			char const c = (char) (entry[1 + i] & 0x7F);
			good = good && c >= ' ' && c != '"' && c < 'a';
			*(i < 8 ? &p->name[i] : &p->type[i - 8]) = c;
		}
		p->name[8] = p->type[3] = 0;
		for (unsigned i = 8; i && p->name[i - 1] == ' '; i--) {
			p->name[i - 1] = 0;
		}
		for (unsigned i = 3; i && p->type[i - 1] == ' '; i--) {
			p->type[i - 1] = 0;
		}
		p->rank = good && p->name[0] ? rank(p->name, p->type, entry[10] & 0x80) : 0;
		p->reserved = reserved;
		p->records = entry[15];
		memcpy(p->blocks, entry + 16, sizeof(p->blocks));
		count += p->rank != 0;
	}
	uint64_t leadsTo[ENTRIES] = { 0 };   // the others each BASIC program loads, a bit each
	for (unsigned i = 0; i < count; i++) {
		unsigned const size = readProgram(disk, side, &programs[i], file);
		if (!runs(&programs[i], file, size)) {
			programs[i].rank = 0;
		}
		if (!hasHeader(file, size) || file[18] > 1) {
			continue;
		}
		if (file[18]) {
			decode(file, size);
		}
		for (unsigned j = 0; j < count; j++) {
			leadsTo[i] |= (uint64_t) (i != j && names(file, size, &programs[j])) << j;
		}
	}
	// And those that they load in turn
	for (unsigned k = 0; k < count; k++) {
		for (unsigned i = 0; i < count; i++) {
			leadsTo[i] |= leadsTo[i] >> k & 1 ? leadsTo[k] : 0;
		}
	}
	// One that leads back to what loads it is no later than that: a menu's programs load the menu again
	bool loaded[ENTRIES] = { false };
	for (unsigned i = 0; i < count; i++) {
		for (unsigned j = 0; j < count; j++) {
			loaded[j] |= (leadsTo[i] >> j & 1) && !(leadsTo[j] >> i & 1);
		}
	}
	unsigned best = 0, chosen = 0, rankFirst = 0;
	for (unsigned i = 0; i < count; i++) {
		unsigned const r = programs[i].rank ? programs[i].rank * 2 + !loaded[i] : 0;
		if (r > best) {
			best = r;
			chosen = i;
		}
		rankFirst = programs[i].rank > programs[rankFirst].rank ? i : rankFirst;
	}
	// BASIC that was given machine code's type is still BASIC: one that loads the first of the BASIC programs comes before it
	for (unsigned i = 0; i < count && best; i++) {
		if (programs[i].rank == 20 && !loaded[i] && (leadsTo[i] >> rankFirst & 1) && !(leadsTo[rankFirst] >> i & 1)) {
			chosen = i;
			break;
		}
	}
	// RUN and a name alone looks for a file without a type, then BASIC's and then machine code's, so the first of those with
	// the name is the one the box meant, hidden or not
	static const char* const order[] = { "", "BAS", "BIN" };
	unsigned const named = chosen;
	for (unsigned k = 0; k < 3 && best && chosen == named && strcmp(programs[named].type, order[k]); k++) {
		for (unsigned i = 0; i < count && chosen == named; i++) {
			bool const same = !strcmp(programs[i].type, order[k]) && !strcmp(programs[i].name, programs[named].name);
			chosen = programs[i].rank && !loaded[i] && same ? i : chosen;
		}
	}
	if (best) {
		const struct Program* const p = &programs[chosen];
		snprintf(command, 24, "RUN\"%s%s%s", p->name, p->type[0] ? "." : "", p->type);
	} else if (starts) {
		strcpy(command, "|CPM");
	}
}
