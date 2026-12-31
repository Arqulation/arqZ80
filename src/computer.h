/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "disk.h"

// Which computer a game is for: the Spectrum +3 and the Amstrad CPC have the same drives and share .dsk images.

enum Computer { COMPUTER_UNKNOWN, COMPUTER_SPECTRUM, COMPUTER_CPC, COMPUTER_ZX81, COMPUTER_X1, COMPUTER_PC88, COMPUTER_SAM };

// By the folders a game is in, as frontends name them
enum Computer computerOfPath(const char* path);
// By what the disk says or has on it: the Spectrum or the CPC
enum Computer computerOfDisk(struct ArqDisk* disk, unsigned side);
// Whether a SAM Coupé can start from it
bool diskStartsSam(struct ArqDisk* disk);
// Whether an X1 or a PC-88 can start from it, or it's one with a game's data or to save on
bool d88Starts(struct ArqDisk* disk, enum Computer computer);
// The same, for one of a game's disks by its name: 0 for no, and more for one that's called the system's than for one called the data's or
// the player's, which often starts too, to say it's the wrong one
unsigned d88StartsNamed(struct ArqDisk* disk, enum Computer computer, const char* name);
// The computer the core is running (libretro.c), for the standalone app
enum Computer coreComputer(void);
