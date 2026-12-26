/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include "disc.h"
#include "pc88/cd.h"

static void pc88DiscRead(void* image, int32_t lba, uint8_t* raw) {
	discReadRaw(image, lba, raw);
}

// A disc image as the PC-88's drive takes it
static inline struct Pc88Disc pc88DiscOf(struct Disc* image) {
	struct Toc toc;
	discToc(image, &toc);
	struct Pc88Disc d = { .image = image, .read = pc88DiscRead, .first = toc.first_track, .last = toc.last_track, .end = (int32_t) toc.tracks[100].lba };
	for (unsigned i = d.first; i <= d.last && i < 100; i++) {
		d.tracks[i].lba = (int32_t) toc.tracks[i].lba;
		d.tracks[i].control = toc.tracks[i].control;
	}
	return d;
}
