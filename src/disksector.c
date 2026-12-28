/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "disksector.h"

#include <string.h>

static unsigned cellByte(const struct ArqDiskTrack* t, uint32_t cell) {
	unsigned v = 0;
	for (unsigned i = 0; i < 8; i++) {
		uint32_t const at = (cell + 2 * i + 1) % t->count;
		v = v << 1 | (t->cells[at >> 3] >> (~at & 7) & 1);
	}
	return v;
}

static bool sector(struct ArqDisk* disk, unsigned side, unsigned track, unsigned nth, uint8_t* out, unsigned size, unsigned* first) {
	const struct ArqDiskTrack* const t = arqDiskTrack(disk, track, side);
	uint32_t fields[64];
	unsigned ids[64], count = 0, lowest = 256;
	uint16_t shift = 0;
	int id = -1;
	// Each of a field's three sync marks is seen; the last has the field's mark after it
	for (uint32_t i = 0; i < t->count + 16 && count < 64; i++) {
		uint32_t const k = i % t->count;
		shift = (uint16_t) (shift << 1 | (t->cells[k >> 3] >> (~k & 7) & 1));
		if (shift != 0x4489 || i < 15) {
			continue;
		}
		unsigned const mark = cellByte(t, k + 1);
		if (mark == 0xFE) {
			id = 128u << (cellByte(t, k + 1 + 4 * 16) & 3) == size ? (int) cellByte(t, k + 1 + 3 * 16) : -1;
		} else if ((mark == 0xFB || mark == 0xF8) && id >= 0) {
			fields[count] = k + 1 + 16;
			ids[count++] = (unsigned) id;
			lowest = (unsigned) id < lowest ? (unsigned) id : lowest;
			id = -1;
		}
	}
	for (unsigned i = 0; i < count; i++) {
		if (ids[i] == lowest + nth) {
			for (unsigned b = 0; b < size; b++) {
				out[b] = (uint8_t) cellByte(t, fields[i] + 16 * b);
			}
			*first = lowest;
			return true;
		}
	}
	return false;
}

bool diskSector(struct ArqDisk* disk, unsigned side, unsigned track, unsigned nth, uint8_t out[DISK_SECTOR], unsigned* first) {
	return sector(disk, side, track, nth, out, DISK_SECTOR, first);
}

bool diskSmallSector(struct ArqDisk* disk, unsigned side, unsigned track, unsigned nth, uint8_t out[DISK_SECTOR / 2], unsigned* first) {
	return sector(disk, side, track, nth, out, DISK_SECTOR / 2, first);
}

bool diskFirst(struct ArqDisk* disk, uint8_t out[DISK_SECTOR / 2]) {
	uint8_t whole[DISK_SECTOR * 2];
	unsigned first;
	for (unsigned size = DISK_SECTOR / 2; size <= sizeof(whole); size *= 2) {
		if ((sector(disk, 0, 0, 0, whole, size, &first) && first == 1) || (sector(disk, 0, 0, 1, whole, size, &first) && first == 0)) {
			memcpy(out, whole, DISK_SECTOR / 2);
			return true;
		}
	}
	return false;
}
