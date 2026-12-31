/* Copyright (c) 2026 Magnominus
 * SPDX-License-Identifier: GPL-2.0-or-later */

// What arqZ80 adds to the shared app (app-hooks.h has what each hook is for).

#include "app-hooks.h"
#include "computer.h"
#include "rc_consoles.h"

// By the computer the core runs, which it knows once the game is loaded: their files are of the same kinds
static uint32_t cheevosConsole(const uint8_t* data, size_t size) {
	(void) data;
	(void) size;
	switch (coreComputer()) {
	case COMPUTER_SPECTRUM: return RC_CONSOLE_ZX_SPECTRUM;
	case COMPUTER_CPC: return RC_CONSOLE_AMSTRAD_PC;
	case COMPUTER_ZX81: return RC_CONSOLE_ZX81;
	case COMPUTER_X1: return RC_CONSOLE_SHARPX1;
	case COMPUTER_PC88: return RC_CONSOLE_PC8800;
	default: return RC_CONSOLE_UNKNOWN;
	}
}

const struct AppHooks appHooks = {
	.cheevosConsole = cheevosConsole,
};
