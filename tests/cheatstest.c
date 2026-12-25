/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// cheatstest: the ways a cheat can be written, and bytes put back when one is turned off
#include "cheats.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(x) do { if (!(x)) { failures++; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static uint8_t memory[0x10000], banks[8][0x4000];

static uint8_t* at(int bank, uint16_t address) {
	return address < 0x4000 ? NULL : bank >= 0 && address >= 0xC000 ? &banks[bank][address & 0x3FFF] : &memory[address];
}

static void fresh(void) {
	cheatsClear();
	memset(memory, 0x55, sizeof(memory));
	memset(banks, 0x55, sizeof(banks));
}

// What one code leaves at an address
static int after(const char* code, uint16_t address) {
	fresh();
	if (!cheatsSet(0, true, code)) {
		return -1;
	}
	cheatsRun(at);
	return memory[address];
}

int main(void) {
	CHECK(after("Z 8 35136 0 195", 35136) == 0);
	CHECK(after("M 8 35136 1 0\\nZ 8 35137 2 0", 35137) == 2 && memory[35136] == 1);
	CHECK(after("M 8 35136 1 0\nZ 8 35137 2 0\n", 35137) == 2 && memory[35136] == 1);
	CHECK(after("Z 8 35136 7", 35136) == 7);
	CHECK(after("POKE 35136,9", 35136) == 9);
	CHECK(after("poke 35136 , 9: POKE &8941,&1f", 0x8941) == 0x1F && memory[35136] == 9);
	CHECK(after("8940:0A", 0x8940) == 0x0A);
	CHECK(after("8940:0A+8941=0B", 0x8941) == 0x0B);
	CHECK(after("3/C000:12", 0xC000) == 0x55 && banks[3][0] == 0x12);
	CHECK(after("Z 3 49152 18 0", 0xC000) == 0x55 && banks[3][0] == 18);
	CHECK(after("POKE 100,1", 100) == 0x55);  // ROM
	static const char* const wrong[] = { "", "hello", "Z 8 35136", "Z 8 65536 0 0", "Z 8 35136 256 0", "POKE 35136", "POKE 35136,256",
		"8940", "8940:", "8940:100", "9/C000:00", "8940:0A nonsense", "Z 16 35136 0 0" };
	for (size_t i = 0; i < sizeof(wrong) / sizeof(*wrong); i++) {
		fresh();
		if (cheatsSet(0, true, wrong[i]) || cheatsAny()) {
			failures++;
			printf("taken: \"%s\"\n", wrong[i]);
		}
	}
	// Turned off, a byte is as it was; but not one the game has since changed
	fresh();
	memory[0x9000] = 0x35;
	CHECK(cheatsSet(1, true, "9000:00+9001:01"));
	cheatsRun(at);
	CHECK(!memory[0x9000] && memory[0x9001] == 1);
	memory[0x9000] = 0x36;
	cheatsRun(at);
	CHECK(!memory[0x9000]);
	memory[0x9001] = 0x77;
	CHECK(cheatsSet(1, false, "9000:00+9001:01"));
	cheatsRun(at);
	CHECK(memory[0x9000] == 0x36 && memory[0x9001] == 0x77 && !cheatsAny());
	// A state saved with it on: the .pok's own byte before is what there is to go by
	fresh();
	memory[0x9000] = 0;
	CHECK(cheatsSet(0, true, "Z 8 36864 0 195"));
	cheatsRun(at);
	cheatsSet(0, false, NULL);
	cheatsRun(at);
	CHECK(memory[0x9000] == 195);
	// Set again the same, as a frontend does for all when one changes
	fresh();
	CHECK(cheatsSet(0, true, "9000:00") && cheatsSet(0, true, "9000:00"));
	cheatsRun(at);
	CHECK(cheatsSet(0, true, "9000:00"));
	cheatsRun(at);
	CHECK(!memory[0x9000]);
	cheatsSet(0, false, NULL);
	cheatsRun(at);
	CHECK(memory[0x9000] == 0x55);
	// Two on one byte, both turned off
	fresh();
	CHECK(cheatsSet(0, true, "9000:01") && cheatsSet(1, true, "9000:02"));
	cheatsRun(at);
	CHECK(memory[0x9000] == 2);
	cheatsOff();
	cheatsRun(at);
	CHECK(memory[0x9000] == 0x55 && !cheatsAny());
	printf("%d failed\n", failures);
	return failures != 0;
}
