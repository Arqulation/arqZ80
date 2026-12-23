/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
// Which computer each disk image is for, by what's on it: whichtest <image>...
#include "computer.h"

#include <stdio.h>

int main(int argc, char** argv) {
	static uint8_t data[8 << 20];
	for (int i = 1; i < argc; i++) {
		FILE* const f = fopen(argv[i], "rb");
		size_t const size = f ? fread(data, 1, sizeof(data), f) : 0;
		if (f) {
			fclose(f);
		}
		struct ArqDisk* const disk = arqDiskOpen(data, size);
		printf("%s\t%s\n", !disk ? "none" : computerOfDisk(disk, 0) == COMPUTER_CPC ? "cpc" : "spectrum", argv[i]);
		arqDiskClose(disk);
	}
	return 0;
}
