/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ARQZ80_CHEATS_H
#define ARQZ80_CHEATS_H

// Cheats: bytes kept at a value in the machine's RAM, and put back as they were when a cheat is turned off (most of them
// change a game's code). A cheat is one or more of these, a line each, or with + or ; or a written \n between them:
//
//   POKE 35136,0        as magazines had them; hexadecimal after &, #, $ or 0x
//   8940:00             hexadecimal, as arqMSX and other arq emulators have it, and 3/C000:00 for a bank
//   Z 8 35136 0 195     .pok files' lines: the bank (8 whichever is there), the address, the value and the byte before
//                       (0 when it's not known); M for all but a cheat's last

#include <stdbool.h>
#include <stdint.h>

// Where a byte of RAM is, in a bank (-1 what's there now); NULL when there's no RAM at the address
typedef uint8_t* CheatsAt(int bank, uint16_t address);

void cheatsClear(void);              // forgets them all, putting nothing back
void cheatsOff(void);                // turns them all off, undone at the next cheatsRun
// False when it isn't understood (and it's left out). One that's turned off or replaced is undone at the next cheatsRun.
bool cheatsSet(unsigned index, bool on, const char* code);
bool cheatsAny(void);
void cheatsRun(CheatsAt* at);        // before each frame

#endif
