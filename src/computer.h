/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "disk.h"

// Which computer a game is for: the Spectrum +3 and the Amstrad CPC have the same drives and share .dsk images.

enum Computer { COMPUTER_UNKNOWN, COMPUTER_SPECTRUM, COMPUTER_CPC, COMPUTER_ZX81, COMPUTER_X1 };

// By the folders a game is in, as frontends name them
enum Computer computerOfPath(const char* path);
// By what the disk says or has on it: the Spectrum or the CPC
enum Computer computerOfDisk(struct ArqDisk* disk, unsigned side);
