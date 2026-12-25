/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "cheats.h"

#include <ctype.h>
#include <string.h>

enum { MOST = 1024 };

struct Write {
	uint16_t address, cheat;
	int8_t bank;
	uint8_t value;
	uint8_t before;       // what was there, once known
	bool known, off;
};

static struct Write writes[MOST];
static unsigned count;

static const char* spaces(const char* at) {
	while (*at == ' ' || *at == '\t') {
		at++;
	}
	return at;
}

// A number, decimal or after a sign for hexadecimal (or hexadecimal always), moving past it; -1 without one up to most
static long number(const char** at, bool hex, long most) {
	const char* p = spaces(*at);
	if (*p == '&' || *p == '#' || *p == '$') {
		hex = true;
		p++;
	} else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
		hex = true;
		p += 2;
	}
	long value = 0;
	const char* const first = p;
	for (; hex ? isxdigit((unsigned char) *p) : isdigit((unsigned char) *p); p++) {
		int const c = tolower((unsigned char) *p);
		value = value * (hex ? 16 : 10) + (c <= '9' ? c - '0' : c - 'a' + 10);
		if (value > most) {
			return -1;
		}
	}
	*at = p;
	return p == first ? -1 : value;
}

static bool word(const char** at, const char* what) {
	const char* p = spaces(*at);
	for (; *what; what++, p++) {
		if (toupper((unsigned char) *p) != *what) {
			return false;
		}
	}
	*at = p;
	return true;
}

// One write, moving past it
static bool parse(const char** at, struct Write* w) {
	const char* p = spaces(*at);
	long bank = 8, address, value, before = 0;
	if ((toupper((unsigned char) *p) == 'M' || toupper((unsigned char) *p) == 'Z') && (p[1] == ' ' || p[1] == '\t')) {
		p++;
		bank = number(&p, false, 15);
		address = number(&p, false, 0xFFFF);
		value = number(&p, false, 0xFF);  // (256 asks the player for one, which can't be done here)
		before = *spaces(p) >= '0' && *spaces(p) <= '9' ? number(&p, false, 0xFF) : 0;
	} else if (word(&p, "POKE")) {
		address = number(&p, false, 0xFFFF);
		p = spaces(p);
		value = *p == ',' ? (p++, number(&p, false, 0xFF)) : -1;
	} else {
		address = number(&p, true, 0xFFFF);
		if (*p == '/') {
			bank = address <= 7 ? address : -1;
			p++;
			address = number(&p, true, 0xFFFF);
		}
		value = *p == ':' || *p == '=' ? (p++, number(&p, true, 0xFF)) : -1;
	}
	if (bank < 0 || address < 0 || value < 0 || before < 0) {
		return false;
	}
	*w = (struct Write) { .address = (uint16_t) address, .bank = (int8_t) (bank & 8 ? -1 : bank), .value = (uint8_t) value,
		.before = (uint8_t) before, .known = before != 0 };
	*at = p;
	return true;
}

// Past what may be between two, or to the end: false when there's something else there
static bool between(const char** at) {
	const char* p = *at;
	const char* const from = p;
	for (;; p++) {
		if (p[0] == '\\' && (p[1] == 'n' || p[1] == 'r')) {
			p++;
		} else if (!*p || !strchr(" \t\r\n+;:", *p)) {
			break;
		}
	}
	bool const some = p != from || !*p;
	*at = p;
	return some;
}

void cheatsClear(void) {
	count = 0;
}

void cheatsOff(void) {
	for (unsigned i = 0; i < count; i++) {
		writes[i].off = true;
	}
}

bool cheatsAny(void) {
	return count != 0;
}

bool cheatsSet(unsigned index, bool on, const char* code) {
	for (unsigned i = 0; i < count; i++) {
		writes[i].off |= writes[i].cheat == index;
	}
	if (!on || !code) {
		return true;
	}
	unsigned const first = count;
	between(&code);
	bool good = *code != 0;
	while (good && *code) {
		good = count < MOST && parse(&code, &writes[count]) && between(&code);
		if (good) {
			writes[count++].cheat = (uint16_t) index;
		}
	}
	count = good ? count : first;
	return good;
}

void cheatsRun(CheatsAt* at) {
	// Those turned off first, the last first, as two may have changed the same byte
	for (unsigned i = count; i--;) {
		struct Write const w = writes[i];
		if (w.off) {
			uint8_t* const byte = at(w.bank, w.address);
			if (byte && w.known && *byte == w.value) {
				*byte = w.before;
			}
			memmove(&writes[i], &writes[i + 1], (--count - i) * sizeof(*writes));
		}
	}
	for (unsigned i = 0; i < count; i++) {
		struct Write* const w = &writes[i];
		uint8_t* const byte = at(w->bank, w->address);
		if (byte && *byte != w->value) {
			w->before = *byte;
			w->known = true;
			*byte = w->value;
		}
	}
}
