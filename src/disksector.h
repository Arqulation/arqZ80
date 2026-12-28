/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "disk.h"

// Reading a disk's directory and files without its machine, to find what starts it.

enum { DISK_SECTOR = 512 };

// The 512-byte sector with the nth number up from the track's lowest, that number in *first; false when it isn't there
bool diskSector(struct ArqDisk* disk, unsigned side, unsigned track, unsigned nth, uint8_t out[DISK_SECTOR], unsigned* first);
// The same for one of 256 bytes, as TR-DOS's are
bool diskSmallSector(struct ArqDisk* disk, unsigned side, unsigned track, unsigned nth, uint8_t out[DISK_SECTOR / 2], unsigned* first);
// The first 256 bytes of the disk's sector 1, of 256 bytes to 1 KB, whether or not there's a sector 0 as well
bool diskFirst(struct ArqDisk* disk, uint8_t out[DISK_SECTOR / 2]);
