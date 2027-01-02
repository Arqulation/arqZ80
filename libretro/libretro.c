/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "libretro.h"
#include "archive.h"
#include "cheats.h"
#include "disks.h"
#include "tapes.h"
#include "files.h"
#include "keys.h"
#include "options.h"
#include "osk.h"
#include "stickdpad.h"
#include "cpc/cpc.h"
#include "computer.h"
#include "spectrum/spectrum.h"
#include "pc88/pc88.h"
#include "pc88disc.h"
#include "sam/sam.h"
#include "x1/x1.h"
#include "zx81/zx81.h"

#include <file/archive_file.h>
#include <file/file_path.h>
#include <lists/string_list.h>
#include <zlib.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

// arqZ80 as a libretro core: the ZX Spectrum (src/spectrum), the Amstrad CPC (src/cpc), the ZX81 and ZX80 (src/zx81),
// Sharp's X1 (src/x1), NEC's PC-88 (src/pc88) and the SAM Coupé (src/sam).

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_log_printf_t log_cb;

static bool loaded;
static bool isCpc, isZx81, isX1, isPc88, isSam;  // the machine is a CPC, a ZX81 or ZX80, a Sharp X1, a PC-88 or a SAM Coupé; else a Spectrum
static unsigned model;         // which of them
static struct ArqDisk* diskIn; // the disk in the first drive, and the side that's up
static unsigned diskSide;
static unsigned quiet;         // frames since anything was loaded
static int usualBank;
static uint8_t* gameData;      // the game's file, kept to start it again
static size_t gameSize;
static bool isBeta;  // the game's disks are the Pentagon's
#define CD_IMAGES "cue|chd|ccd|iso|mds|ecm"
static struct Disc* gameDisc;      // the PC-88's CD
static struct Archive* discArchive; // the .zip or .7z it's in
static bool discAlone;             // with no floppy disks of the game's
static bool gameIsTape, gameIsDisk, gameIsMemory, gameIsCartridge, gameIsDock, gameIn48;
static bool stickIsDpad = true;  // the left stick presses the D-pad
static bool gameIsPlus;         // the game is a cartridge for a CPC Plus or a GX4000
static bool cpcAuto;            // the CPC is a 6128 that turns into a 6128 Plus for a program that asks for one
static const struct ArqDisk* startedDisk;  // the disk the CPC was started with, and its side
static unsigned startedSide;

// --- Options ---

static const struct KeysName keyNames[] = {
	{ "Space", SPEC_SPACE }, { "Enter", SPEC_ENTER }, { "Caps Shift", SPEC_CAPS }, { "Symbol Shift", SPEC_SYMBOL },
	{ "0", SPEC_0 }, { "1", SPEC_1 }, { "2", SPEC_2 }, { "3", SPEC_3 }, { "4", SPEC_4 }, { "5", SPEC_5 }, { "6", SPEC_6 },
	{ "7", SPEC_7 }, { "8", SPEC_8 }, { "9", SPEC_9 }, { "A", SPEC_A }, { "B", SPEC_B }, { "C", SPEC_C }, { "D", SPEC_D },
	{ "E", SPEC_E }, { "F", SPEC_F }, { "G", SPEC_G }, { "H", SPEC_H }, { "I", SPEC_I }, { "J", SPEC_J }, { "K", SPEC_K },
	{ "L", SPEC_L }, { "M", SPEC_M }, { "N", SPEC_N }, { "O", SPEC_O }, { "P", SPEC_P }, { "Q", SPEC_Q }, { "R", SPEC_R },
	{ "S", SPEC_S }, { "T", SPEC_T }, { "U", SPEC_U }, { "V", SPEC_V }, { "W", SPEC_W }, { "X", SPEC_X }, { "Y", SPEC_Y },
	{ "Z", SPEC_Z }, { NULL, 0 },
};

static const struct KeysName cpcKeyNames[] = {
	{ "Joystick Fire 1", CPC_JOY_FIRE1 }, { "Joystick Fire 2", CPC_JOY_FIRE2 }, { "Joystick Up", CPC_JOY_UP },
	{ "Space", CPC_SPACE }, { "Return", CPC_RETURN }, { "Enter", CPC_SMALL_ENTER }, { "Esc", CPC_ESC }, { "Tab", CPC_TAB },
	{ "Shift", CPC_SHIFT }, { "Control", CPC_CONTROL }, { "Copy", CPC_COPY }, { "Del", CPC_DEL }, { "Clr", CPC_CLR },
	{ "Cursor Up", CPC_UP }, { "Cursor Down", CPC_DOWN }, { "Cursor Left", CPC_LEFT }, { "Cursor Right", CPC_RIGHT },
	{ "0", CPC_0 }, { "1", CPC_1 }, { "2", CPC_2 }, { "3", CPC_3 }, { "4", CPC_4 }, { "5", CPC_5 }, { "6", CPC_6 }, { "7", CPC_7 },
	{ "8", CPC_8 }, { "9", CPC_9 }, { "A", CPC_A }, { "B", CPC_B }, { "C", CPC_C }, { "D", CPC_D }, { "E", CPC_E }, { "F", CPC_F },
	{ "G", CPC_G }, { "H", CPC_H }, { "I", CPC_I }, { "J", CPC_J }, { "K", CPC_K }, { "L", CPC_L }, { "M", CPC_M }, { "N", CPC_N },
	{ "O", CPC_O }, { "P", CPC_P }, { "Q", CPC_Q }, { "R", CPC_R }, { "S", CPC_S }, { "T", CPC_T }, { "U", CPC_U }, { "V", CPC_V },
	{ "W", CPC_W }, { "X", CPC_X }, { "Y", CPC_Y }, { "Z", CPC_Z }, { "F0", CPC_F0 }, { "F1", CPC_F1 }, { "F2", CPC_F2 },
	{ "F3", CPC_F3 }, { "F4", CPC_F4 }, { "F5", CPC_F5 }, { "F6", CPC_F6 }, { "F7", CPC_F7 }, { "F8", CPC_F8 }, { "F9", CPC_F9 }, { NULL, 0 },
};

static const struct KeysName zx81KeyNames[] = {
	{ "Space", ZX81_SPACE }, { "New Line", ZX81_NEWLINE }, { "Shift", ZX81_SHIFT }, { "Full Stop", ZX81_DOT }, { "0", ZX81_0 },
	{ "1", ZX81_1 }, { "2", ZX81_2 }, { "3", ZX81_3 }, { "4", ZX81_4 }, { "5", ZX81_5 }, { "6", ZX81_6 }, { "7", ZX81_7 },
	{ "8", ZX81_8 }, { "9", ZX81_9 }, { "A", ZX81_A }, { "B", ZX81_B }, { "C", ZX81_C }, { "D", ZX81_D }, { "E", ZX81_E },
	{ "F", ZX81_F }, { "G", ZX81_G }, { "H", ZX81_H }, { "I", ZX81_I }, { "J", ZX81_J }, { "K", ZX81_K }, { "L", ZX81_L },
	{ "M", ZX81_M }, { "N", ZX81_N }, { "O", ZX81_O }, { "P", ZX81_P }, { "Q", ZX81_Q }, { "R", ZX81_R }, { "S", ZX81_S },
	{ "T", ZX81_T }, { "U", ZX81_U }, { "V", ZX81_V }, { "W", ZX81_W }, { "X", ZX81_X }, { "Y", ZX81_Y }, { "Z", ZX81_Z }, { NULL, 0 },
};
static const struct KeysName x1KeyNames[] = {
	{ "Joystick Trigger 1", X1_JOY | X1_TRIGGER1 }, { "Joystick Trigger 2", X1_JOY | X1_TRIGGER2 }, { "Space", X1_SPACE }, { "Return", X1_RETURN }, { "Esc", X1_ESC }, { "Tab", X1_TAB },
	{ "Shift", X1_HOLDS | X1_SHIFT }, { "Control", X1_HOLDS | X1_CONTROL }, { "Graph", X1_HOLDS | X1_GRAPH }, { "Break", X1_BREAK }, { "Del", X1_DEL }, { "Home", X1_HOME },
	{ "Cursor Up", X1_UP }, { "Cursor Down", X1_DOWN }, { "Cursor Left", X1_LEFT }, { "Cursor Right", X1_RIGHT }, { "0", '0' }, { "1", '1' },
	{ "2", '2' }, { "3", '3' }, { "4", '4' }, { "5", '5' }, { "6", '6' }, { "7", '7' },
	{ "8", '8' }, { "9", '9' }, { "A", 'A' }, { "B", 'B' }, { "C", 'C' }, { "D", 'D' },
	{ "E", 'E' }, { "F", 'F' }, { "G", 'G' }, { "H", 'H' }, { "I", 'I' }, { "J", 'J' },
	{ "K", 'K' }, { "L", 'L' }, { "M", 'M' }, { "N", 'N' }, { "O", 'O' }, { "P", 'P' },
	{ "Q", 'Q' }, { "R", 'R' }, { "S", 'S' }, { "T", 'T' }, { "U", 'U' }, { "V", 'V' },
	{ "W", 'W' }, { "X", 'X' }, { "Y", 'Y' }, { "Z", 'Z' }, { "F1", X1_F1 + 0 }, { "F2", X1_F1 + 1 },
	{ "F3", X1_F1 + 2 }, { "F4", X1_F1 + 3 }, { "F5", X1_F1 + 4 }, { "Pad 0", X1_PAD0 + 0 }, { "Pad 1", X1_PAD0 + 1 }, { "Pad 2", X1_PAD0 + 2 },
	{ "Pad 3", X1_PAD0 + 3 }, { "Pad 4", X1_PAD0 + 4 }, { "Pad 5", X1_PAD0 + 5 }, { "Pad 6", X1_PAD0 + 6 }, { "Pad 7", X1_PAD0 + 7 }, { "Pad 8", X1_PAD0 + 8 },
	{ "Pad 9", X1_PAD0 + 9 },
	{ NULL, 0 },
};

// The PC-88's keys are its own; its joystick's are marked as such
enum { PC88_JOY = 0x100 };
static const struct KeysName pc88KeyNames[] = {
	{ "Joystick Trigger 1", PC88_JOY | PC88_JOY_A }, { "Joystick Trigger 2", PC88_JOY | PC88_JOY_B }, { "Space", PC88_SPACE }, { "Return", PC88_RETURN }, { "Esc", PC88_ESC }, { "Tab", PC88_TAB },
	{ "Shift", PC88_SHIFT }, { "Control", PC88_CONTROL }, { "Graph", PC88_GRAPH }, { "Stop", PC88_STOP }, { "Del", PC88_DEL }, { "Home", PC88_HOME },
	{ "Help", PC88_HELP }, { "Copy", PC88_COPY }, { "Roll Up", PC88_ROLL_UP }, { "Roll Down", PC88_ROLL_DOWN }, { "Cursor Up", PC88_UP }, { "Cursor Down", PC88_DOWN },
	{ "Cursor Left", PC88_LEFT }, { "Cursor Right", PC88_RIGHT }, { "0", PC88_0 + 0 }, { "1", PC88_0 + 1 }, { "2", PC88_0 + 2 }, { "3", PC88_0 + 3 },
	{ "4", PC88_0 + 4 }, { "5", PC88_0 + 5 }, { "6", PC88_0 + 6 }, { "7", PC88_0 + 7 }, { "8", PC88_0 + 8 }, { "9", PC88_0 + 9 },
	{ "A", PC88_A + 0 }, { "B", PC88_A + 1 }, { "C", PC88_A + 2 }, { "D", PC88_A + 3 }, { "E", PC88_A + 4 }, { "F", PC88_A + 5 },
	{ "G", PC88_A + 6 }, { "H", PC88_A + 7 }, { "I", PC88_A + 8 }, { "J", PC88_A + 9 }, { "K", PC88_A + 10 }, { "L", PC88_A + 11 },
	{ "M", PC88_A + 12 }, { "N", PC88_A + 13 }, { "O", PC88_A + 14 }, { "P", PC88_A + 15 }, { "Q", PC88_A + 16 }, { "R", PC88_A + 17 },
	{ "S", PC88_A + 18 }, { "T", PC88_A + 19 }, { "U", PC88_A + 20 }, { "V", PC88_A + 21 }, { "W", PC88_A + 22 }, { "X", PC88_A + 23 },
	{ "Y", PC88_A + 24 }, { "Z", PC88_A + 25 }, { "F1", PC88_F1 + 0 }, { "F2", PC88_F1 + 1 }, { "F3", PC88_F1 + 2 }, { "F4", PC88_F1 + 3 },
	{ "F5", PC88_F1 + 4 }, { "Pad 0", PC88_PAD0 + 0 }, { "Pad 1", PC88_PAD0 + 1 }, { "Pad 2", PC88_PAD0 + 2 }, { "Pad 3", PC88_PAD0 + 3 }, { "Pad 4", PC88_PAD0 + 4 },
	{ "Pad 5", PC88_PAD0 + 5 }, { "Pad 6", PC88_PAD0 + 6 }, { "Pad 7", PC88_PAD0 + 7 }, { "Pad 8", PC88_PAD0 + 8 }, { "Pad 9", PC88_PAD0 + 9 },
	{ NULL, 0 },
};

static const struct KeysName samKeyNames[] = {
	{ "Space", SAM_SPACE }, { "Return", SAM_RETURN }, { "Esc", SAM_ESC }, { "Tab", SAM_TAB }, { "Shift", SAM_SHIFT }, { "Symbol", SAM_SYMBOL },
	{ "Control", SAM_CONTROL }, { "Edit", SAM_EDIT }, { "Inv", SAM_INV }, { "Delete", SAM_DELETE }, { "Caps", SAM_CAPS }, { "Cursor Up", SAM_UP },
	{ "Cursor Down", SAM_DOWN }, { "Cursor Left", SAM_LEFT }, { "Cursor Right", SAM_RIGHT }, { "0", SAM_0 }, { "1", SAM_1 }, { "2", SAM_2 },
	{ "3", SAM_3 }, { "4", SAM_4 }, { "5", SAM_5 }, { "6", SAM_6 }, { "7", SAM_7 }, { "8", SAM_8 },
	{ "9", SAM_9 }, { "A", SAM_A }, { "B", SAM_B }, { "C", SAM_C }, { "D", SAM_D }, { "E", SAM_E },
	{ "F", SAM_F }, { "G", SAM_G }, { "H", SAM_H }, { "I", SAM_I }, { "J", SAM_J }, { "K", SAM_K },
	{ "L", SAM_L }, { "M", SAM_M }, { "N", SAM_N }, { "O", SAM_O }, { "P", SAM_P }, { "Q", SAM_Q },
	{ "R", SAM_R }, { "S", SAM_S }, { "T", SAM_T }, { "U", SAM_U }, { "V", SAM_V }, { "W", SAM_W },
	{ "X", SAM_X }, { "Y", SAM_Y }, { "Z", SAM_Z }, { "F0", SAM_F0 }, { "F1", SAM_F1 }, { "F2", SAM_F2 },
	{ "F3", SAM_F3 }, { "F4", SAM_F4 }, { "F5", SAM_F5 }, { "F6", SAM_F6 }, { "F7", SAM_F7 }, { "F8", SAM_F8 },
	{ "F9", SAM_F9 },
	{ NULL, 0 },
};

// The pad's buttons that press keys: their option, and the key they have until the player picks another. The
// numbers are what menus ask for most ("1 keyboard, 2 Kempston, 0 start").
static const struct {
	unsigned id;
	const char* option;
	const char* label;
	int key;
	const char* cpcOption;
	int cpcKey;
	const char* zx81Option;
	int zx81Key;
	const char* x1Option;
	int x1Key;
	const char* pc88Option;
	int pc88Key;
	const char* samOption;
	int samKey;
} keyButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_A, "arq_z80_spec_key_a", "A", SPEC_SPACE, "arq_z80_cpc_key_a", CPC_JOY_FIRE2, "arq_z80_zx81_key_a", ZX81_NEWLINE, "arq_z80_x1_key_a", X1_JOY | X1_TRIGGER2, "arq_z80_pc88_key_a", PC88_JOY | PC88_JOY_B, "arq_z80_sam_key_a", SAM_SPACE },
	{ RETRO_DEVICE_ID_JOYPAD_X, "arq_z80_spec_key_x", "X", SPEC_0, "arq_z80_cpc_key_x", CPC_SPACE, "arq_z80_zx81_key_x", ZX81_Y, "arq_z80_x1_key_x", X1_SPACE, "arq_z80_pc88_key_x", PC88_A + 25, "arq_z80_sam_key_x", SAM_0 },
	{ RETRO_DEVICE_ID_JOYPAD_Y, "arq_z80_spec_key_y", "Y", SPEC_S, "arq_z80_cpc_key_y", CPC_S, "arq_z80_zx81_key_y", ZX81_N, "arq_z80_x1_key_y", X1_RETURN, "arq_z80_pc88_key_y", PC88_A + 23, "arq_z80_sam_key_y", SAM_RETURN },
	{ RETRO_DEVICE_ID_JOYPAD_START, "arq_z80_spec_key_start", "Start", SPEC_ENTER, "arq_z80_cpc_key_start", CPC_RETURN, "arq_z80_zx81_key_start", ZX81_S, "arq_z80_x1_key_start", X1_RETURN, "arq_z80_pc88_key_start", PC88_RETURN, "arq_z80_sam_key_start", SAM_RETURN },
	{ RETRO_DEVICE_ID_JOYPAD_L, "arq_z80_spec_key_l", "L", SPEC_1, "arq_z80_cpc_key_l", CPC_1, "arq_z80_zx81_key_l", ZX81_1, "arq_z80_x1_key_l", '1', "arq_z80_pc88_key_l", PC88_SHIFT, "arq_z80_sam_key_l", SAM_1 },
	{ RETRO_DEVICE_ID_JOYPAD_R, "arq_z80_spec_key_r", "R", SPEC_2, "arq_z80_cpc_key_r", CPC_2, "arq_z80_zx81_key_r", ZX81_2, "arq_z80_x1_key_r", '2', "arq_z80_pc88_key_r", PC88_ESC, "arq_z80_sam_key_r", SAM_2 },
	{ RETRO_DEVICE_ID_JOYPAD_L2, "arq_z80_spec_key_l2", "L2", SPEC_3, "arq_z80_cpc_key_l2", CPC_3, "arq_z80_zx81_key_l2", ZX81_3, "arq_z80_x1_key_l2", X1_F1, "arq_z80_pc88_key_l2", PC88_F1, "arq_z80_sam_key_l2", SAM_3 },
	{ RETRO_DEVICE_ID_JOYPAD_R2, "arq_z80_spec_key_r2", "R2", SPEC_4, "arq_z80_cpc_key_r2", CPC_4, "arq_z80_zx81_key_r2", ZX81_4, "arq_z80_x1_key_r2", X1_F1 + 1, "arq_z80_pc88_key_r2", PC88_F1 + 1, "arq_z80_sam_key_r2", SAM_Y },
	{ RETRO_DEVICE_ID_JOYPAD_L3, "arq_z80_spec_key_l3", "L3", SPEC_5, "arq_z80_cpc_key_l3", CPC_5, "arq_z80_zx81_key_l3", ZX81_SPACE, "arq_z80_x1_key_l3", X1_ESC, "arq_z80_pc88_key_l3", PC88_0 + 1, "arq_z80_sam_key_l3", SAM_N },
	{ RETRO_DEVICE_ID_JOYPAD_R3, "arq_z80_spec_key_r3", "R3", SPEC_P, "arq_z80_cpc_key_r3", CPC_P, "arq_z80_zx81_key_r3", ZX81_P, "arq_z80_x1_key_r3", 'Y', "arq_z80_pc88_key_r3", PC88_0 + 2, "arq_z80_sam_key_r3", SAM_ESC },
};
enum { KEY_BUTTONS = sizeof(keyButtons) / sizeof(*keyButtons) };

enum { JOYSTICK_NONE, JOYSTICK_KEMPSTON, JOYSTICK_SINCLAIR_1, JOYSTICK_SINCLAIR_2, JOYSTICK_CURSOR, JOYSTICK_QAOP };
#define JOYSTICKS { { "none", "None" }, { "kempston", "Kempston" }, { "sinclair1", "Sinclair 1 (6 to 0)" }, \
	{ "sinclair2", "Sinclair 2 (1 to 5)" }, { "cursor", "Cursor (5 to 8, 0)" }, { "qaop", "Keys Q, A, O, P, Space" }, { NULL, NULL } }
static const struct OptionChoice joysticks[] = {
	{ "none", JOYSTICK_NONE }, { "kempston", JOYSTICK_KEMPSTON }, { "sinclair1", JOYSTICK_SINCLAIR_1 },
	{ "sinclair2", JOYSTICK_SINCLAIR_2 }, { "cursor", JOYSTICK_CURSOR }, { "qaop", JOYSTICK_QAOP },
};
#define SWITCH { { "enabled", "On" }, { "disabled", "Off" }, { NULL, NULL } }
#define CPC_KEY_OPTION(button, name, key) { "arq_z80_cpc_key_" button, name " Button's Key", name " Button", \
	"The Amstrad key this button of pad 1 presses.", NULL, "input_keys", { { NULL, NULL } }, key }
#define ZX81_KEY_OPTION(button, name, key) { "arq_z80_zx81_key_" button, name " Button's Key", name " Button", \
	"The ZX81 or ZX80 key this button of pad 1 presses. Space is also BREAK, which stops a BASIC program.", NULL, "input_keys", { { NULL, NULL } }, key }
#define X1_KEY_OPTION(button, name, key) { "arq_z80_x1_key_" button, name " Button's Key", name " Button", \
	"The X1 key this button of pad 1 presses.", NULL, "input_keys", { { NULL, NULL } }, key }
#define PC88_KEY_OPTION(button, name, key) { "arq_z80_pc88_key_" button, name " Button's Key", name " Button", \
	"The PC-88 key this button of pad 1 presses.", NULL, "input_keys", { { NULL, NULL } }, key }
#define SAM_KEY_OPTION(button, name, key) { "arq_z80_sam_key_" button, name " Button's Key", name " Button", \
	"The SAM Coupé key this button of pad 1 presses.", NULL, "input_keys", { { NULL, NULL } }, key }
#define KEY_OPTION(button, name, key) { "arq_z80_spec_key_" button, name " Button's Key", name " Button", \
	"The Spectrum key this button of pad 1 presses.", NULL, "input_keys", { { NULL, NULL } }, key }

static struct retro_core_option_v2_definition optionDefinitions[] = {
	{ "arq_z80_computer", "Computer", NULL,
		"The Spectrum and the Amstrad CPC share .dsk and .tzx files. Auto: by the game's folder, then by what's on the disk. "
		"ZX81 and ZX80 programs are known by their files, and Sharp X1, PC-88 and SAM Coupé disks by how they start. With no game, Auto is a Spectrum. Applies when a game is loaded.",
		NULL, "system", { { "auto", "Auto" }, { "spectrum", "ZX Spectrum" }, { "cpc", "Amstrad CPC" }, { "zx81", "ZX81" }, { "zx80", "ZX80" }, { "x1", "Sharp X1" }, { "pc88", "NEC PC-88" }, { "sam", "SAM Coupé" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_sam_memory", "Memory", NULL,
		"512K has the memory upgrade, which some games need; 1.5M has the 1 MB pack as well, for the few programs that use it. Applies when a game is loaded.",
		NULL, "system", { { "512k", "512K" }, { "256k", "256K" }, { "1536k", "1.5M" }, { NULL, NULL } }, "512k" },
	{ "arq_z80_zx81_ram", "Memory", NULL,
		"16K has the RAM pack on the back, which most programs need. 1K is the ZX81 or ZX80 alone. Applies on Restart.",
		NULL, "system", { { "16k", "16K" }, { "1k", "1K" }, { NULL, NULL } }, "16k" },
	{ "arq_z80_cpc_model", "Amstrad CPC Model", "Model",
		"Each needs its ROM in the system folder, and disks the drive's (cpc_amsdos.rom), as the 664 and 6128 always do. The Plus ones need "
		"their own cartridge there instead (cpc_plus.cpr), when the game isn't on one. A 464 gets its disk drive with a disk. A cartridge runs on a 6128 Plus unless "
		"another with a slot for it is chosen. Auto is a 6128, which starts again as a 6128 Plus when a disk or a tape asks for one and "
		"its cartridge is there. Applies when a game is loaded.",
		NULL, "system", { { "auto", "Auto" }, { "464", "464" }, { "664", "664" }, { "6128", "6128" }, { "464plus", "464 Plus" }, { "6128plus", "6128 Plus" },
			{ "gx4000", "GX4000" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_x1_model", "Sharp X1 Model", "Model",
		"The turbo needs its own ROM and characters in the system folder (iplrom.x1t and fnt0816.x1), and most of its games its kanji (MAME's x1turbo.zip). "
		"Auto: a turbo when they're there. The turbo Z has 4,096 colours, for the few programs made for it. Applies when a game is loaded.",
		NULL, "system", { { "auto", "Auto" }, { "x1", "X1" }, { "turbo", "X1 turbo" }, { "turboz", "X1 turbo Z" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_pc88_mode", "PC-88 Mode", "Mode",
		"The switch on the front of the PC-8801mkIISR. V2 is for games of 1985 and after, and V1S or V1H for those made for the PC-8801s before it. Auto starts in V2, "
		"and again in V1S if the game sets its colours as those did, says it's for V1 or shows nothing for about ten seconds; pick V1S for an older game that still doesn't run. N is for the PC-8001's programs, and N80 for the PC-8001mkII's, with that computer's ROM (n80_2.rom); N80SR for the PC-8001mkIISR's (n80_3.rom). Applies on Restart.",
		NULL, "system", { { "auto", "Auto" }, { "v2", "V2" }, { "v1h", "V1H (Fast)" }, { "v1s", "V1S (Standard)" }, { "n", "N" }, { "n80", "N80 (PC-8001mkII)" }, { "n80sr", "N80SR (PC-8001mkIISR)" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_pc88_speed", "PC-88 Speed", "Speed",
		"The processor's. 8 MHz is as on the models of 1986 and after, for programs that are slow or need one of those: many games run too fast with it. Auto: 8 MHz for a CD-ROM, which is made for it. Applies on Restart.",
		NULL, "system", { { "auto", "Auto" }, { "4", "4 MHz" }, { "8", "8 MHz" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_pc88_sound", "PC-88 Sound Chip", "Sound Chip",
		"The YM2203 of the PC-8801mkIISR has three FM channels. The YM2608 of the models of 1986 and after has six, in stereo, with drums and samples; a Sound Board II is "
		"the same one on a card, beside the YM2203. Few games look for either in both places. The drums need the chip's own ROM, ym2608_adpcm_rom.bin. A CD-ROM game always has the YM2608 built in, as its computer did. Applies when a game is loaded.",
		NULL, "system", { { "ym2203", "YM2203" }, { "ym2608", "YM2608 Built In" }, { "card", "YM2203 and Sound Board II" }, { NULL, NULL } }, "card" },
	{ "arq_z80_pc88_memory", "PC-88 Memory Card", "Memory Card",
		"More memory on a card. A few programs use it, to load from the disk less often or for more music. CD-ROM games have 128 KB at least. Save states grow with it. Applies when a game is loaded.",
		NULL, "system", { { "none", "None" }, { "128", "128 KB" }, { "512", "512 KB" }, { "1024", "1 MB" }, { "2048", "2 MB" }, { NULL, NULL } }, "none" },
	{ "arq_z80_pc88_monitor", "PC-88 Monitor", "Monitor",
		"The 24 kHz one shows 400 lines, and the 15 kHz one 200. Each has its own refresh rate, 55 or 62 Hz. Applies when a game is loaded.",
		NULL, "system", { { "24", "24 kHz" }, { "15", "15 kHz" }, { NULL, NULL } }, "24" },
	{ "arq_z80_cpc_crtc", "Video Chip", NULL,
		"Amstrad fitted several makes of the CPC's video chip, and a few games and demos need one of them. The Plus ones have their own. Applies on Restart.",
		NULL, "system", { { "0", "Type 0 (HD6845S)" }, { "1", "Type 1 (UM6845R)" }, { "2", "Type 2 (MC6845)" }, { "4", "Type 4 (AMS40226)" }, { NULL, NULL } }, "0" },
	{ "arq_z80_spec_model", "Spectrum Model", "Model",
		"Auto: the model a game's name or its code asks for, or its snapshot was made on; a .dsk disk is for the +3, a .trd or .scl one for the Pentagon. Each needs its ROMs in the "
		"system folder. Applies on Restart.",
		NULL, "system",
		{ { "auto", "Auto" }, { "16k", "16K" }, { "48k", "48K" }, { "128k", "128K" }, { "plus2", "+2" }, { "plus2a", "+2A" }, { "plus3", "+3" }, { "tc2048", "Timex TC2048" }, { "tc2068", "Timex TC2068" }, { "ts2068", "Timex TS2068 (60 Hz)" }, { "pentagon", "Pentagon" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_spec_issue2", "Issue 2 Keyboard", NULL,
		"A few of the earliest games read the keyboard in a way that works only on the first 48K boards. Turn this "
		"on for a game that acts as if a key is held.",
		NULL, "system", SWITCH, "disabled" },
	{ "arq_z80_spec_border", "Border", NULL,
		"How much of the border around the picture shows. Some games draw in it.",
		NULL, "video", { { "full", "Full" }, { "small", "Small" }, { "none", "None" }, { NULL, NULL } }, "small" },
	{ "arq_z80_spec_stereo", "AY Stereo", NULL,
		"The 128K's three music channels in the middle, as its TV output has them, or spread as stereo leads were "
		"wired: A left, B middle and C right, or A left, C middle and B right.",
		NULL, "audio", { { "mono", "Mono" }, { "abc", "ABC" }, { "acb", "ACB" }, { NULL, NULL } }, "mono" },
	{ "arq_z80_cpc_stereo", "Stereo", NULL,
		"The three channels as the speaker inside has them, or as the stereo socket on the back: A left, B middle and C right.",
		NULL, "audio", { { "mono", "Mono" }, { "stereo", "Stereo" }, { NULL, NULL } }, "stereo" },
	{ "arq_z80_spec_tape_sound", "Tape Sound", NULL, "Hear the tape while it plays.", NULL, "audio", SWITCH, "disabled" },
	{ "arq_z80_spec_joystick1", "Pad 1 Joystick", NULL,
		"The joystick pad 1 is. Most games ask which one you have when they start.",
		NULL, "input", JOYSTICKS, "kempston" },
	{ "arq_z80_spec_joystick2", "Pad 2 Joystick", NULL, "The joystick pad 2 is.", NULL, "input", JOYSTICKS, "sinclair2" },
	{ "arq_z80_zx81_stick", "Pad 1 Directions", NULL,
		"The keys the D-pad and B press. Neither computer had a joystick; most games use the arrows on 5 to 8.",
		NULL, "input", { { "cursor", "Keys 5, 6, 7, 8, 0" }, { "qaop", "Keys Q, A, O, P, Space" }, { "none", "None" }, { NULL, NULL } }, "cursor" },
	{ "arq_z80_sam_stick", "Pad 1 Directions", NULL,
		"The keys the D-pad and B press. The computer's joystick is its keys 6, 7, 8, 9 and 0, and pad 2 is the second one, on keys 1 to 5.",
		NULL, "input", { { "joystick", "Joystick" }, { "cursor", "Cursor Keys, Space" }, { "qaop", "Keys Q, A, O, P, Space" }, { "none", "None" }, { NULL, NULL } }, "joystick" },
	{ "arq_z80_pc88_stick", "Pad 1 Directions", NULL,
		"What the D-pad and B are. Many games only read the keyboard: the number pad's 8, 2, 4 and 6, or the cursor keys, with Space.",
		NULL, "input", { { "pad", "Joystick and Number Pad" }, { "cursor", "Joystick and Cursor Keys" }, { "joystick", "Joystick" }, { NULL, NULL } }, "pad" },
	{ "arq_z80_pc88_socket", "Joystick Socket", NULL,
		"What's in the socket on the front. Auto: a joystick, until a program looks for a mouse there. R2 and L2 are its buttons too then.",
		NULL, "input", { { "auto", "Auto" }, { "joystick", "Joystick" }, { "mouse", "Mouse" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_left_stick_dpad", "Left Stick as D-Pad", NULL,
		"The left stick presses the D-pad too. Off: the game ignores the left stick. On a CPC Plus or a GX4000 it's an analog joystick as well, "
		"either way, for a game that has one.",
		NULL, "input", SWITCH, "enabled" },
	{ "arq_z80_osk", "On-Screen Keyboard", NULL,
		"Select opens a keyboard over the picture. Each stick moves over half of it and L2 and R2 type, or the D-pad and A. "
		"Y holds a key down, X deletes, Start enters, and L and R change pages. On a touch screen, touch the keys.",
		NULL, "input", SWITCH, "enabled" },
	{ "arq_z80_osk_thumbs", "Two-Thumb Typing", NULL,
		"How two thumbs type on the on-screen keyboard. Buttons, for a controller without sticks: the D-pad moves over the "
		"left half and A, B, X and Y over the right, and L and R type.",
		NULL, "input", { { "sticks", "Sticks" }, { "buttons", "Buttons" }, { NULL, NULL } }, "sticks" },
	{ "arq_z80_osk_type", "Keyboard Typing Buttons", NULL,
		"Which buttons type on the on-screen keyboard. The other two then change pages, or delete and hold with Two-Thumb Typing on Buttons. "
		"Auto: L2 and R2 with sticks, L and R with buttons.",
		NULL, "input", { { "auto", "Auto" }, { "l_r", "L and R" }, { "l2_r2", "L2 and R2" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_osk_opacity", "Keyboard Opacity", NULL,
		"How much of the picture the on-screen keyboard's keys hide. At 100% nothing shows through them.",
		NULL, "input", { OSK_OPACITY_VALUES, { NULL, NULL } }, "50" },
	{ "arq_z80_osk_place", "Keyboard Position", NULL,
		"Where the on-screen keyboard opens. R3, or a finger on the arrow at its corner, moves it to the other end.",
		NULL, "input", { { "bottom", "Bottom" }, { "top", "Top" }, { NULL, NULL } }, "bottom" },
	KEY_OPTION("a", "A", "Space"), KEY_OPTION("x", "X", "0"), KEY_OPTION("y", "Y", "S"), KEY_OPTION("start", "Start", "Enter"),
	KEY_OPTION("l", "L", "1"), KEY_OPTION("r", "R", "2"), KEY_OPTION("l2", "L2", "3"), KEY_OPTION("r2", "R2", "4"),
	KEY_OPTION("l3", "L3", "5"), KEY_OPTION("r3", "R3", "P"),
	CPC_KEY_OPTION("a", "A", "Joystick Fire 2"), CPC_KEY_OPTION("x", "X", "Space"), CPC_KEY_OPTION("y", "Y", "S"),
	CPC_KEY_OPTION("start", "Start", "Return"), CPC_KEY_OPTION("l", "L", "1"), CPC_KEY_OPTION("r", "R", "2"),
	CPC_KEY_OPTION("l2", "L2", "3"), CPC_KEY_OPTION("r2", "R2", "4"), CPC_KEY_OPTION("l3", "L3", "5"), CPC_KEY_OPTION("r3", "R3", "P"),
	ZX81_KEY_OPTION("a", "A", "New Line"), ZX81_KEY_OPTION("x", "X", "Y"), ZX81_KEY_OPTION("y", "Y", "N"),
	ZX81_KEY_OPTION("start", "Start", "S"), ZX81_KEY_OPTION("l", "L", "1"), ZX81_KEY_OPTION("r", "R", "2"),
	ZX81_KEY_OPTION("l2", "L2", "3"), ZX81_KEY_OPTION("r2", "R2", "4"), ZX81_KEY_OPTION("l3", "L3", "Space"),
	ZX81_KEY_OPTION("r3", "R3", "P"),
	X1_KEY_OPTION("a", "A", "Joystick Trigger 2"),
	X1_KEY_OPTION("x", "X", "Space"),
	X1_KEY_OPTION("y", "Y", "Return"),
	X1_KEY_OPTION("start", "Start", "Return"),
	X1_KEY_OPTION("l", "L", "1"),
	X1_KEY_OPTION("r", "R", "2"),
	X1_KEY_OPTION("l2", "L2", "F1"),
	X1_KEY_OPTION("r2", "R2", "F2"),
	X1_KEY_OPTION("l3", "L3", "Esc"),
	X1_KEY_OPTION("r3", "R3", "Y"),
	PC88_KEY_OPTION("a", "A", "Joystick Trigger 2"),
	PC88_KEY_OPTION("x", "X", "Z"),
	PC88_KEY_OPTION("y", "Y", "X"),
	PC88_KEY_OPTION("start", "Start", "Return"),
	PC88_KEY_OPTION("l", "L", "Shift"),
	PC88_KEY_OPTION("r", "R", "Esc"),
	PC88_KEY_OPTION("l2", "L2", "F1"),
	PC88_KEY_OPTION("r2", "R2", "F2"),
	PC88_KEY_OPTION("l3", "L3", "1"),
	PC88_KEY_OPTION("r3", "R3", "2"),
	SAM_KEY_OPTION("a", "A", "Space"),
	SAM_KEY_OPTION("x", "X", "0"),
	SAM_KEY_OPTION("y", "Y", "Return"),
	SAM_KEY_OPTION("start", "Start", "Return"),
	SAM_KEY_OPTION("l", "L", "1"),
	SAM_KEY_OPTION("r", "R", "2"),
	SAM_KEY_OPTION("l2", "L2", "3"),
	SAM_KEY_OPTION("r2", "R2", "Y"),
	SAM_KEY_OPTION("l3", "L3", "N"),
	SAM_KEY_OPTION("r3", "R3", "Esc"),
	{ "arq_z80_x1_drive2", "Second Disk Drive", NULL,
		"The disk in the X1's second drive (some games call it drive 1). Auto: the game's second disk, or its next while that one is in the first drive. Change the first drive's "
		"disk in the frontend's disk control.",
		NULL, "media", { { "auto", "Auto" }, { "1", "Disk 1" }, { "2", "Disk 2" }, { "3", "Disk 3" }, { "4", "Disk 4" }, { "5", "Disk 5" }, { "6", "Disk 6" },
			{ "7", "Disk 7" }, { "8", "Disk 8" }, { "none", "Empty" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_pc88_drives", "PC-88 Disk Drives", "Disk Drives",
		"2D: the PC-8801mkIISR's. 2HD: the later models', which read high-density and 80-track disks too, and need their own ROM. Auto: 2HD for a game on a high-density disk. "
		"Applies when a game is loaded.",
		NULL, "media", { { "auto", "Auto" }, { "2d", "2D" }, { "2hd", "2HD" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_pc88_drive2", "Second Disk Drive", NULL,
		"The disk in the PC-88's second drive. Auto: the game's second disk, or its next while that one is in the first drive. Change the first drive's "
		"disk in the frontend's disk control.",
		NULL, "media", { { "auto", "Auto" }, { "1", "Disk 1" }, { "2", "Disk 2" }, { "3", "Disk 3" }, { "4", "Disk 4" }, { "5", "Disk 5" }, { "6", "Disk 6" },
			{ "7", "Disk 7" }, { "8", "Disk 8" }, { "none", "Empty" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_sam_drive2", "Second Disk Drive", NULL,
		"The disk in the SAM Coupé's second drive. Auto: the game's second disk, or its next while that one is in the first drive. Change the first drive's "
		"disk in the frontend's disk control.",
		NULL, "media", { { "auto", "Auto" }, { "1", "Disk 1" }, { "2", "Disk 2" }, { "3", "Disk 3" }, { "4", "Disk 4" }, { "5", "Disk 5" }, { "6", "Disk 6" },
			{ "7", "Disk 7" }, { "8", "Disk 8" }, { "none", "Empty" }, { NULL, NULL } }, "auto" },
	{ "arq_z80_autostart", "Start Tapes and Disks", NULL,
		"Load a tape or disk as soon as the computer starts. Off: type the command yourself. Applies on Restart.",
		NULL, "media", SWITCH, "enabled" },
	{ "arq_z80_tape_loading", "Tape Loading", NULL,
		"Fast: the tape plays several times faster, and the Spectrum's own loader takes its blocks at once. Real Time: as "
		"long as the tape took.",
		NULL, "media", { { "fast", "Fast" }, { "real", "Real Time" }, { NULL, NULL } }, "fast" },
	{ "arq_z80_archives", "Archives", NULL,
		"How a CD in a .zip or .7z is read. In Place reads it from the archive as it is (a .7z, or a CHD "
		"inside, goes to RAM). RAM refuses a disc it has no room for; Compressed RAM needs about a quarter "
		"less. Applies when a game next starts.",
		NULL, "media", { { "in_place", "In Place" }, { "ram", "RAM" }, { "ram_compressed", "Compressed RAM" }, { "storage", "Storage" }, { NULL, NULL } }, "in_place" },
	{ "arq_z80_channel_selection", "Channel Selection", NULL, "Show a switch for each sound channel.", NULL, "advanced", SWITCH, "disabled" },
	{ "arq_z80_channel_spec_beeper", "Beeper", NULL, "The Spectrum's speaker.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_spec_a", "AY Channel A", NULL, "The 128K's first music channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_spec_b", "AY Channel B", NULL, "The 128K's second music channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_spec_c", "AY Channel C", NULL, "The 128K's third music channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_cpc_a", "Channel A", NULL, "The Amstrad's first sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_cpc_b", "Channel B", NULL, "The Amstrad's second sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_cpc_c", "Channel C", NULL, "The Amstrad's third sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_zx81_a", "ZON X-81 Channel A", NULL, "The ZON X-81 sound box's first channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_zx81_b", "ZON X-81 Channel B", NULL, "The ZON X-81 sound box's second channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_zx81_c", "ZON X-81 Channel C", NULL, "The ZON X-81 sound box's third channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_x1_a", "Channel A", NULL, "The X1's first sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_x1_b", "Channel B", NULL, "The X1's second sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_x1_c", "Channel C", NULL, "The X1's third sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_x1_fm", "FM", NULL, "The X1 turbo's FM sound board.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_pc88_a", "Channel A", NULL, "The PC-88's first SSG sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_pc88_b", "Channel B", NULL, "The PC-88's second SSG sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_pc88_c", "Channel C", NULL, "The PC-88's third SSG sound channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_pc88_fm", "FM", NULL, "The PC-88's FM sound channels, and the YM2608's drums and samples.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_sam_1", "Channel 1", NULL, "The SAM Coupé's sound channel 1.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_sam_2", "Channel 2", NULL, "The SAM Coupé's sound channel 2.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_sam_3", "Channel 3", NULL, "The SAM Coupé's sound channel 3.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_sam_4", "Channel 4", NULL, "The SAM Coupé's sound channel 4.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_sam_5", "Channel 5", NULL, "The SAM Coupé's sound channel 5.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_sam_6", "Channel 6", NULL, "The SAM Coupé's sound channel 6.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_sam_7", "Beeper", NULL, "The SAM Coupé's speaker.", NULL, "advanced", SWITCH, "enabled" },
	{ NULL, NULL, NULL, NULL, NULL, NULL, { { NULL, NULL } }, NULL },
};

static struct retro_core_option_v2_category categories[] = {
	{ "system", "System", "The computer's model." },
	{ "video", "Video", "The border." },
	{ "audio", "Audio", "Stereo music and the tape's sound." },
	{ "input", "Input", "The joysticks and the on-screen keyboard." },
	{ "input_keys", "Input: Keys on the Pad", "The key each of the pad's other buttons presses." },
	{ "media", "Media and Saves", "How tapes and disks start and load." },
	{ "advanced", "Advanced", "Switches to mute sound channels." },
	{ NULL, NULL, NULL },
};

static struct retro_core_options_v2 options = { categories, optionDefinitions };

static bool showOptions(void) {
	bool const channels = optionIs(environ_cb, "arq_z80_channel_selection", "enabled");
	bool const other = isCpc || isZx81 || isX1 || isPc88 || isSam;
	bool const hasAy = !loaded || other || specHasAy(model), has128 = !loaded || other || specHas128(model);
	for (const struct retro_core_option_v2_definition* d = optionDefinitions; d->key; d++) {
		bool show = strncmp(d->key, "arq_z80_channel_", 16) || !strcmp(d->key, "arq_z80_channel_selection") || channels;
		// Only the machine that's running
		if (loaded && ((other && strstr(d->key, "_spec_")) || (!isCpc && strstr(d->key, "_cpc_")) || (!isZx81 && strstr(d->key, "_zx81_")) || (!isX1 && strstr(d->key, "_x1_")) || (!isPc88 && strstr(d->key, "_pc88_")) || (!isSam && strstr(d->key, "_sam_")))) {
			show = false;
		}
		// The ZX81's tapes always load at once, and the X1's ROM and the PC-88's start their games, but for tapes on the latter
		if (loaded && (isX1 || (isPc88 && !gameIsTape)) && !strcmp(d->key, "arq_z80_autostart")) {
			show = false;
		}
		if (loaded && (isZx81 || ((isPc88 || isSam) && !gameIsTape)) && !strcmp(d->key, "arq_z80_tape_loading")) {
			show = false;
		}
		if (!hasAy && (!strcmp(d->key, "arq_z80_spec_stereo") || !strcmp(d->key, "arq_z80_channel_spec_a") ||
			!strcmp(d->key, "arq_z80_channel_spec_b") || !strcmp(d->key, "arq_z80_channel_spec_c"))) {
			show = false;
		}
		if (loaded && has128 && !strcmp(d->key, "arq_z80_spec_issue2")) {
			show = false;
		}
		struct retro_core_option_display display = { d->key, show };
		environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display);
	}
	return true;
}

static unsigned borderShown = 32;  // of its 48 pixels at each side, and three quarters of it above and below
static int joystick[2], zx81Stick, pc88Stick, samStick;
static bool pc88Monitor = true;  // the 24 kHz one
static enum Pc88Board pc88Board;
static bool pc88Later;          // its disk drives are the later models'
static int pc88Found = -1;       // the mode that Auto has found the game needs
static bool pc88Auto;
static bool start(void);
// (The PC-8001mkII has a 15 kHz one)
static bool pc88Tall(void) {
	return pc88Is24(model, pc88Monitor);
}
static bool monitorChanged;      // by a restart in or out of N80: retro_run tells the frontend
static int buttonKey[KEY_BUTTONS];
static bool oskWanted, fastTape;

static unsigned borderRows(void) {
	return borderShown == 32 ? 24 : borderShown;
}

static void geometry(struct retro_game_geometry* g) {
	g->max_width = CPC_WIDTH;
	g->max_height = isX1 || isPc88 ? X1_HEIGHT_MOST : SPEC_HEIGHT;
	if (isPc88) {
		g->base_width = PC88_WIDTH;
		g->base_height = pc88Tall() ? PC88_HEIGHT_MOST : PC88_HEIGHT;
		g->aspect_ratio = 4.0f / 3.0f;
		return;
	}
	if (isSam) {
		// (Its dots come at 12 MHz, with two lines of the picture for each of these)
		g->base_width = SAM_WIDTH;
		g->base_height = SAM_HEIGHT;
		g->aspect_ratio = (float) SAM_WIDTH / (2 * SAM_HEIGHT) * 14.75f / 12.0f;
		return;
	}
	if (isX1) {
		// (A television's picture, with two lines for each of these)
		g->base_width = X1_WIDTH;
		g->base_height = X1_HEIGHT;
		g->aspect_ratio = 4.0f / 3.0f;
		return;
	}
	if (isZx81) {
		g->base_width = ZX81_WIDTH;
		g->base_height = ZX81_HEIGHT;
		g->aspect_ratio = (float) ZX81_WIDTH / ZX81_HEIGHT * 7.375f / 6.5f;
		return;
	}
	if (isCpc) {
		// Its pixels come at 16 MHz, two for each of a PAL picture's lines
		g->base_width = CPC_WIDTH;
		g->base_height = CPC_HEIGHT;
		g->aspect_ratio = (float) CPC_WIDTH / (2 * CPC_HEIGHT) * 14.75f / 16.0f;
		return;
	}
	g->base_width = SPEC_SCREEN_WIDTH + 2 * borderShown;
	g->base_height = SPEC_SCREEN_HEIGHT + 2 * borderRows();
	// The ULA's pixels come at 7 MHz; a PAL picture's would be square at 7.375 MHz
	g->aspect_ratio = (float) g->base_width / (float) g->base_height * 7.375f / 7.0f;
}

static void giveInputs(void);

// What's in the X1's second drive, the PC-88's or the SAM Coupé's. The blank disk isn't put there by itself,
// but for a CD's game, which can want one in each.
static void readDrive2(void) {
	static const struct OptionChoice which[] = { { "auto", 0 }, { "1", 1 }, { "2", 2 }, { "3", 3 }, { "4", 4 }, { "5", 5 }, { "6", 6 }, { "7", 7 }, { "8", 8 }, { "none", DISKS_NONE } };
	static int before = -1;
	int const now = optionChoice(environ_cb, isSam ? "arq_z80_sam_drive2" : isPc88 ? "arq_z80_pc88_drive2" : "arq_z80_x1_drive2", which, 10, 0);
	// (A state loaded brings its own back, until the option is changed)
	if (now != before || !loaded) {
		disksBeside(1, now || disksCount() > 1 || (gameDisc && discAlone) ? (unsigned) now : DISKS_NONE);
		before = now;
	}
}

static void readOptions(void) {
	static const struct OptionChoice borders[] = { { "full", 48 }, { "small", 32 }, { "none", 0 } };
	unsigned const border = (unsigned) optionChoice(environ_cb, "arq_z80_spec_border", borders, 3, 32);
	if (border != borderShown) {
		borderShown = border;
		struct retro_game_geometry g;
		geometry(&g);
		if (loaded && !isCpc && !isZx81 && !isX1 && !isPc88 && !isSam) {
			environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &g);
		}
	}
	static const struct OptionChoice stereos[] = { { "mono", 0 }, { "abc", 1 }, { "acb", 2 } };
	spec.stereo = (uint8_t) optionChoice(environ_cb, "arq_z80_spec_stereo", stereos, 3, 0);
	spec.issue2 = optionIs(environ_cb, "arq_z80_spec_issue2", "enabled");
	spec.tapeSound = optionIs(environ_cb, "arq_z80_spec_tape_sound", "enabled");
	fastTape = !optionIs(environ_cb, "arq_z80_tape_loading", "real");
	spec.instantLoad = fastTape;
	joystick[0] = optionChoice(environ_cb, "arq_z80_spec_joystick1", joysticks, 6, JOYSTICK_KEMPSTON);
	joystick[1] = optionChoice(environ_cb, "arq_z80_spec_joystick2", joysticks, 6, JOYSTICK_SINCLAIR_2);
	spec.hasKempston = joystick[0] == JOYSTICK_KEMPSTON || joystick[1] == JOYSTICK_KEMPSTON;
	static const struct OptionChoice sticks[] = { { "cursor", JOYSTICK_CURSOR }, { "qaop", JOYSTICK_QAOP }, { "none", JOYSTICK_NONE } };
	zx81Stick = optionChoice(environ_cb, "arq_z80_zx81_stick", sticks, 3, JOYSTICK_CURSOR);
	for (int i = 0; i < KEY_BUTTONS; i++) {
		buttonKey[i] = isSam ? keysOption(environ_cb, keyButtons[i].samOption, samKeyNames, keyButtons[i].samKey)
			: isPc88 ? keysOption(environ_cb, keyButtons[i].pc88Option, pc88KeyNames, keyButtons[i].pc88Key)
			: isX1 ? keysOption(environ_cb, keyButtons[i].x1Option, x1KeyNames, keyButtons[i].x1Key)
			: isZx81 ? keysOption(environ_cb, keyButtons[i].zx81Option, zx81KeyNames, keyButtons[i].zx81Key)
			: isCpc ? keysOption(environ_cb, keyButtons[i].cpcOption, cpcKeyNames, keyButtons[i].cpcKey)
			: keysOption(environ_cb, keyButtons[i].option, keyNames, keyButtons[i].key);
	}
	static const struct OptionChoice samSticks[] = { { "joystick", JOYSTICK_KEMPSTON }, { "cursor", JOYSTICK_CURSOR }, { "qaop", JOYSTICK_QAOP }, { "none", JOYSTICK_NONE } };
	samStick = optionChoice(environ_cb, "arq_z80_sam_stick", samSticks, 4, JOYSTICK_KEMPSTON);
	static const struct OptionChoice pc88Sticks[] = { { "pad", JOYSTICK_KEMPSTON }, { "cursor", JOYSTICK_CURSOR }, { "joystick", JOYSTICK_NONE } };
	static const struct OptionChoice sockets[] = { { "auto", PC88_SOCKET_AUTO }, { "joystick", PC88_SOCKET_JOYSTICK }, { "mouse", PC88_SOCKET_MOUSE } };
	pc88.socket = (uint8_t) optionChoice(environ_cb, "arq_z80_pc88_socket", sockets, 3, PC88_SOCKET_AUTO);
	pc88Stick = optionChoice(environ_cb, "arq_z80_pc88_stick", pc88Sticks, 3, JOYSTICK_KEMPSTON);
	oskWanted = !optionIs(environ_cb, "arq_z80_osk", "disabled");
	oskPadThumbs(optionIs(environ_cb, "arq_z80_osk_thumbs", "buttons"));
	static const struct OptionChoice typeWith[] = { { "auto", OSK_TYPE_AUTO }, { "l_r", OSK_TYPE_L_R }, { "l2_r2", OSK_TYPE_L2_R2 } };
	oskTypeWith((enum OskType) optionChoice(environ_cb, "arq_z80_osk_type", typeWith, 3, OSK_TYPE_AUTO));
	static const struct OptionChoice opacities[] = { { "10", 10 }, { "20", 20 }, { "30", 30 }, { "40", 40 }, { "60", 60 }, { "70", 70 }, { "80", 80 }, { "90", 90 }, { "100", 100 } };
	oskOpacity((unsigned) optionChoice(environ_cb, "arq_z80_osk_opacity", opacities, 9, 50));
	oskAtTop(optionIs(environ_cb, "arq_z80_osk_place", "top"));
	stickIsDpad = !optionIs(environ_cb, "arq_z80_left_stick_dpad", "disabled");
	static const char* const channels[4] = { "a", "b", "c", "beeper" };
	spec.muted = cpc.muted = zx81.muted = x1.muted = pc88.muted = sam.muted = 0;
	cpc.stereo = !optionIs(environ_cb, "arq_z80_cpc_stereo", "mono");
	for (int i = 0; i < 4; i++) {
		char key[40];
		snprintf(key, sizeof(key), "arq_z80_channel_spec_%s", channels[i]);
		if (optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, key, "disabled")) {
			spec.muted |= (uint8_t) (1u << i);
		}
		snprintf(key, sizeof(key), "arq_z80_channel_cpc_%s", channels[i]);
		if (i < 3 && optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, key, "disabled")) {
			cpc.muted |= (uint8_t) (1u << i);
		}
		snprintf(key, sizeof(key), "arq_z80_channel_zx81_%s", channels[i]);
		if (i < 3 && optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, key, "disabled")) {
			zx81.muted |= (uint8_t) (1u << i);
		}
		snprintf(key, sizeof(key), "arq_z80_channel_x1_%s", channels[i]);
		if (i < 3 && optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, key, "disabled")) {
			x1.muted |= (uint8_t) (1u << i);
		}
		snprintf(key, sizeof(key), "arq_z80_channel_pc88_%s", channels[i]);
		if (i < 3 && optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, key, "disabled")) {
			pc88.muted |= (uint8_t) (1u << i);
		}
	}
	for (int i = 0; i < 7; i++) {
		char key[40];
		snprintf(key, sizeof(key), "arq_z80_channel_sam_%d", i + 1);
		if (optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, key, "disabled")) {
			sam.muted |= (uint8_t) (1u << i);
		}
	}
	if (optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, "arq_z80_channel_x1_fm", "disabled")) {
		x1.muted |= 8;
	}
	if (optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, "arq_z80_channel_pc88_fm", "disabled")) {
		pc88.muted |= 8;
	}
	if (loaded && (isX1 || isPc88 || isSam)) {
		readDrive2();
	}
	if (loaded) {
		giveInputs();
	}
}

// The keys are asked for each frame (keysRead): this tells the frontend that the keyboard is the computer's own, for the app
// to keep its shortcuts off the letters, and RetroArch to turn Game Focus on where that's set to Detect
static void keyboardEvent(bool down, unsigned code, uint32_t character, uint16_t modifiers) {
	(void) down;
	(void) code;
	(void) character;
	(void) modifiers;
}

void retro_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	struct retro_keyboard_callback keyboard = { keyboardEvent };
	cb(RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, &keyboard);
	arqVfsSetup(cb);
	bool noGame = true;
	cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &noGame);
	static const struct retro_controller_description pads[] = { { "Joystick", RETRO_DEVICE_JOYPAD } };
	static const struct retro_controller_info info[] = { { pads, 1 }, { pads, 1 }, { NULL, 0 } };
	cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*) info);
#ifdef ARQ_Z80_IN_APP
	// The app needn't read a CD into memory, nor an archive with one. RetroArch must: for a path it unpacks a CD beside its archive,
	// over the player's own file of that name, and deletes it at the end
	static const struct retro_system_content_info_override whole[] = { { "chd|iso|ecm|zip|7z", true, false }, { NULL, false, false } };
	cb(RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE, (void*) whole);
#endif
	keysOptions(optionDefinitions, "arq_z80_spec_key_", keyNames);
	keysOptions(optionDefinitions, "arq_z80_cpc_key_", cpcKeyNames);
	keysOptions(optionDefinitions, "arq_z80_zx81_key_", zx81KeyNames);
	keysOptions(optionDefinitions, "arq_z80_x1_key_", x1KeyNames);
	keysOptions(optionDefinitions, "arq_z80_pc88_key_", pc88KeyNames);
	keysOptions(optionDefinitions, "arq_z80_sam_key_", samKeyNames);
	optionsGive(cb, &options);
	static struct retro_core_options_update_display_callback update = { showOptions };
	cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK, &update);
	struct retro_log_callback log;
	log_cb = cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log) ? log.log : NULL;
}

void retro_set_video_refresh(retro_video_refresh_t cb) {
	video_cb = cb;
}

void retro_set_audio_sample(retro_audio_sample_t cb) {
	(void) cb;
}

void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) {
	audio_batch_cb = cb;
}

void retro_set_input_poll(retro_input_poll_t cb) {
	input_poll_cb = cb;
}

void retro_set_input_state(retro_input_state_t cb) {
	input_state_cb = cb;
}

void retro_init(void) {
}

void retro_deinit(void) {
}

unsigned retro_api_version(void) {
	return RETRO_API_VERSION;
}

void retro_get_system_info(struct retro_system_info* info) {
	memset(info, 0, sizeof(*info));
	info->library_name = "arqZ80";
	info->library_version = "1.0.1";
	info->valid_extensions = CD_IMAGES "|tap|tzx|cdt|wav|z80|sna|szx|dsk|mgt|ipf|trd|scl|d88|mfm|2d|t88|cmt|n80|m3u|rom|dck|cpr|bin|p|p81|81|o|80|zip|7z";
	info->need_fullpath = false;
	info->block_extract = false;   // (so a tape or a disk in an archive has its own hash and patches; a CD is found in its archive anyway)
}

void retro_get_system_av_info(struct retro_system_av_info* info) {
	memset(info, 0, sizeof(*info));
	geometry(&info->geometry);
	// (The X1's frames are as long as a program makes them: these are its ROM's, 112 characters by 258 lines)
	info->timing.fps = isSam ? (double) SAM_HZ / (SAM_LINE * SAM_LINES) : isPc88 ? pc88FramesPerSecond(pc88Tall()) : isX1 ? 42954545.0 / (24 * 112 * 258) : isZx81 ? (double) ZX81_HZ / (ZX81_LINE * ZX81_LINES) : isCpc ? CPC_HZ / (64.0 * 312 * 4) : (double) specHz(model) / specFrameClocks(model);
	info->timing.sample_rate = SPEC_RATE;
}

void retro_set_controller_port_device(unsigned port, unsigned device) {
	(void) port;
	(void) device;
}

// --- Input ---

// The rubber keyboard's four rows of ten; its keywords in BASIC aren't on it, but for Symbol Shift's
enum { TARGET_KEY, TARGET_TAPE, TARGET_DELETE };
enum { TAPE_PLAY, TAPE_STOP, TAPE_REWIND };
#define K(label, row, x, width, key) { label, row, x, width, TARGET_KEY, key }
// Sinclair's deleted with two keys: here one key presses both
#define DELETE_KEY(x, width, shift, key) { "DEL", 0, x, width, TARGET_DELETE, (shift) << 8 | (key) }
static const struct OskKey keyboardKeys[] = {
	K("1\nEDIT\n!", 0, 0, 2, SPEC_1), K("2\nCAPS\n@", 0, 2, 2, SPEC_2), K("3\nTRUE\n#", 0, 4, 2, SPEC_3), K("4\nINV\n$", 0, 6, 2, SPEC_4), K("5\n{\n%", 0, 8, 2, SPEC_5),
	K("6\n~\n&", 0, 10, 2, SPEC_6), K("7\n^\n'", 0, 12, 2, SPEC_7), K("8\n}\n(", 0, 14, 2, SPEC_8), K("9\nGRAPH\n)", 0, 16, 2, SPEC_9), K("0\nDEL\n_", 0, 18, 2, SPEC_0),
	DELETE_KEY(20, 2, SPEC_CAPS, SPEC_0),
	K("Q\n\n<=", 1, 1, 2, SPEC_Q), K("W\n\n<>", 1, 3, 2, SPEC_W), K("E\n\n>=", 1, 5, 2, SPEC_E), K("R\n\n<", 1, 7, 2, SPEC_R), K("T\n\n>", 1, 9, 2, SPEC_T),
	K("Y\n\nAND", 1, 11, 2, SPEC_Y), K("U\n\nOR", 1, 13, 2, SPEC_U), K("I\n\nAT", 1, 15, 2, SPEC_I), K("O\n\n;", 1, 17, 2, SPEC_O), K("P\n\n\"", 1, 19, 2, SPEC_P),
	K("A\n\nSTOP", 2, 1, 2, SPEC_A), K("S\n\nNOT", 2, 3, 2, SPEC_S), K("D\n\nSTEP", 2, 5, 2, SPEC_D), K("F\n\nTO", 2, 7, 2, SPEC_F), K("G\n\nTHEN", 2, 9, 2, SPEC_G),
	K("H\n\n^", 2, 11, 2, SPEC_H), K("J\n\n-", 2, 13, 2, SPEC_J), K("K\n\n+", 2, 15, 2, SPEC_K), K("L\n\n=", 2, 17, 2, SPEC_L), K("ENTER", 2, 19, 3, SPEC_ENTER),
	K("CAPS\n\1", 3, 0, 3, SPEC_CAPS), K("Z\n\n:", 3, 3, 2, SPEC_Z), K("X\n\nPOUND", 3, 5, 2, SPEC_X), K("C\n\n?", 3, 7, 2, SPEC_C), K("V\n\n/", 3, 9, 2, SPEC_V),
	K("B\n\n*", 3, 11, 2, SPEC_B), K("N\n\n,", 3, 13, 2, SPEC_N), K("M\n\n.", 3, 15, 2, SPEC_M), K("SYM\n\2", 3, 17, 2, SPEC_SYMBOL),
	K("SPACE\nBREAK", 3, 19, 3, SPEC_SPACE),
};
static const struct OskKey tapeKeys[] = {
	{ "PLAY", 0, 0, 4, TARGET_TAPE, TAPE_PLAY }, { "STOP", 0, 4, 4, TARGET_TAPE, TAPE_STOP },
	{ "REWIND", 0, 8, 4, TARGET_TAPE, TAPE_REWIND },
};
// The CPC's keyboard, its number pad and cursor keys on a page of their own
static const struct OskKey cpcKeys[] = {
	K("ESC", 0, 0, 2, CPC_ESC), K("1\n!", 0, 2, 2, CPC_1), K("2\n\"", 0, 4, 2, CPC_2), K("3\n#", 0, 6, 2, CPC_3), K("4\n$", 0, 8, 2, CPC_4),
	K("5\n%", 0, 10, 2, CPC_5), K("6\n&", 0, 12, 2, CPC_6), K("7\n'", 0, 14, 2, CPC_7), K("8\n(", 0, 16, 2, CPC_8), K("9\n)", 0, 18, 2, CPC_9),
	K("0\n_", 0, 20, 2, CPC_0), K("-\n=", 0, 22, 2, CPC_MINUS), K("DEL", 0, 24, 3, CPC_DEL),
	K("TAB", 1, 0, 3, CPC_TAB), K("Q", 1, 3, 2, CPC_Q), K("W", 1, 5, 2, CPC_W), K("E", 1, 7, 2, CPC_E), K("R", 1, 9, 2, CPC_R),
	K("T", 1, 11, 2, CPC_T), K("Y", 1, 13, 2, CPC_Y), K("U", 1, 15, 2, CPC_U), K("I", 1, 17, 2, CPC_I), K("O", 1, 19, 2, CPC_O),
	K("P", 1, 21, 2, CPC_P), K("@\n|", 1, 23, 2, CPC_AT), K("[\n\5", 1, 25, 2, CPC_OPEN),
	K("CAPS", 2, 0, 3, CPC_CAPS), K("A", 2, 3, 2, CPC_A), K("S", 2, 5, 2, CPC_S), K("D", 2, 7, 2, CPC_D), K("F", 2, 9, 2, CPC_F),
	K("G", 2, 11, 2, CPC_G), K("H", 2, 13, 2, CPC_H), K("J", 2, 15, 2, CPC_J), K("K", 2, 17, 2, CPC_K), K("L", 2, 19, 2, CPC_L),
	K(":\n*", 2, 21, 2, CPC_COLON), K(";\n+", 2, 23, 2, CPC_SEMICOLON), K("]\n\6", 2, 25, 2, CPC_CLOSE),
	K("SHIFT\n\1", 3, 0, 4, CPC_SHIFT), K("Z", 3, 4, 2, CPC_Z), K("X", 3, 6, 2, CPC_X), K("C", 3, 8, 2, CPC_C), K("V", 3, 10, 2, CPC_V),
	K("B", 3, 12, 2, CPC_B), K("N", 3, 14, 2, CPC_N), K("M", 3, 16, 2, CPC_M), K(",\n<", 3, 18, 2, CPC_COMMA), K(".\n>", 3, 20, 2, CPC_DOT),
	K("/\n?", 3, 22, 2, CPC_SLASH), K("\\\n`", 3, 24, 2, CPC_BACKSLASH),
	K("CTRL", 4, 0, 4, CPC_CONTROL), K("COPY", 4, 4, 4, CPC_COPY), K("SPACE", 4, 8, 10, CPC_SPACE), K("RETURN", 4, 18, 6, CPC_RETURN),
};
static const struct OskKey cpcPadKeys[] = {
	K("F7", 0, 0, 2, CPC_F7), K("F8", 0, 2, 2, CPC_F8), K("F9", 0, 4, 2, CPC_F9), K("^", 0, 10, 2, CPC_UP), K("CLR", 0, 16, 3, CPC_CLR),
	K("F4", 1, 0, 2, CPC_F4), K("F5", 1, 2, 2, CPC_F5), K("F6", 1, 4, 2, CPC_F6), K("{", 1, 8, 2, CPC_LEFT), K("}", 1, 12, 2, CPC_RIGHT),
	K("F1", 2, 0, 2, CPC_F1), K("F2", 2, 2, 2, CPC_F2), K("F3", 2, 4, 2, CPC_F3), K("~", 2, 10, 2, CPC_DOWN),
	K("F0", 3, 0, 2, CPC_F0), K("F.", 3, 2, 2, CPC_FDOT), K("ENTER", 3, 4, 4, CPC_SMALL_ENTER), K("\3 POUND", 3, 10, 5, CPC_CARET),
};
// The CPC works its recorder itself, and the ZX81's loads at once: only winding back is left to the player
static const struct OskKey cpcTapeKeys[] = { { "REWIND", 0, 0, 4, TARGET_TAPE, TAPE_REWIND } };
static const struct OskPage cpcTapePage = { "TAPE", cpcTapeKeys, 1, NULL, NULL };
static const struct OskPage cpcPage = { "KEYBOARD", cpcKeys, sizeof(cpcKeys) / sizeof(*cpcKeys), "DEL", "RETURN" };
static const struct OskPage cpcPadPage = { "NUMBERS", cpcPadKeys, sizeof(cpcPadKeys) / sizeof(*cpcPadKeys), "CLR", "ENTER" };
static const struct OskPage keyboardPage = { "KEYBOARD", keyboardKeys, sizeof(keyboardKeys) / sizeof(*keyboardKeys), "DEL", "ENTER" };
static const struct OskPage tapePage = { "TAPE", tapeKeys, sizeof(tapeKeys) / sizeof(*tapeKeys), NULL, NULL };

static const struct OskKey zx81Keys[] = {
	K("1\nEDIT", 0, 0, 2, ZX81_1), K("2\nAND", 0, 2, 2, ZX81_2), K("3\nTHEN", 0, 4, 2, ZX81_3), K("4\nTO", 0, 6, 2, ZX81_4), K("5\n{", 0, 8, 2, ZX81_5), K("6\n~", 0, 10, 2, ZX81_6), K("7\n^", 0, 12, 2, ZX81_7), K("8\n}", 0, 14, 2, ZX81_8), K("9\nGRAPH", 0, 16, 2, ZX81_9), K("0\nDEL", 0, 18, 2, ZX81_0), DELETE_KEY(20, 3, ZX81_SHIFT, ZX81_0),
	K("Q\n\"\"", 1, 1, 2, ZX81_Q), K("W\nOR", 1, 3, 2, ZX81_W), K("E\nSTEP", 1, 5, 2, ZX81_E), K("R\n<=", 1, 7, 2, ZX81_R), K("T\n<>", 1, 9, 2, ZX81_T), K("Y\n>=", 1, 11, 2, ZX81_Y), K("U\n$", 1, 13, 2, ZX81_U), K("I\n(", 1, 15, 2, ZX81_I), K("O\n)", 1, 17, 2, ZX81_O), K("P\n\"", 1, 19, 2, ZX81_P),
	K("A\nSTOP", 2, 1, 2, ZX81_A), K("S\nLPRINT", 2, 3, 2, ZX81_S), K("D\nSLOW", 2, 5, 2, ZX81_D), K("F\nFAST", 2, 7, 2, ZX81_F), K("G\nLLIST", 2, 9, 2, ZX81_G), K("H\n**", 2, 11, 2, ZX81_H), K("J\n-", 2, 13, 2, ZX81_J), K("K\n+", 2, 15, 2, ZX81_K), K("L\n=", 2, 17, 2, ZX81_L),
	K("NEWLINE\nFUNCTION", 2, 19, 4, ZX81_NEWLINE), K("SHIFT\n\1", 3, 0, 3, ZX81_SHIFT),
	K("Z\n:", 3, 3, 2, ZX81_Z), K("X\n;", 3, 5, 2, ZX81_X), K("C\n?", 3, 7, 2, ZX81_C), K("V\n/", 3, 9, 2, ZX81_V), K("B\n*", 3, 11, 2, ZX81_B), K("N\n<", 3, 13, 2, ZX81_N), K("M\n>", 3, 15, 2, ZX81_M), K(".\n,", 3, 17, 2, ZX81_DOT),
	K("SPACE\nPOUND", 3, 19, 4, ZX81_SPACE),
};
static const struct OskPage zx81Page = { "KEYBOARD", zx81Keys, sizeof(zx81Keys) / sizeof(*zx81Keys), "DEL", "NEWLINE" };

// The ZX80's: the same keys, whose signs with SHIFT are partly others
static struct OskKey zx80Keys[sizeof(zx81Keys) / sizeof(*zx81Keys)];
static const struct OskPage zx80Page = { "KEYBOARD", zx80Keys, sizeof(zx80Keys) / sizeof(*zx80Keys), "DEL", "NEWLINE" };
static const char* zx80Label(const struct OskKey* k) {
	switch (k->target == TARGET_KEY ? (int) k->code : -1) {
	case ZX81_1: return "1\nNOT";
	case ZX81_2: return "2\nAND";
	case ZX81_3: return "3\nTHEN";
	case ZX81_4: return "4\nTO";
	case ZX81_9: return "9\nHOME";
	case ZX81_P: return "P\n*";
	case ZX81_O: return "O\n)";
	case ZX81_I: return "I\n(";
	case ZX81_U: return "U\n$";
	case ZX81_Y: return "Y\n\"";
	case ZX81_NEWLINE: return "NEWLINE\nEDIT";
	case ZX81_B: return "B\nOR";
	case ZX81_Q: return "Q"; case ZX81_W: return "W"; case ZX81_E: return "E"; case ZX81_R: return "R"; case ZX81_T: return "T";
	case ZX81_A: return "A"; case ZX81_S: return "S"; case ZX81_D: return "D"; case ZX81_F: return "F"; case ZX81_G: return "G";
	default: return k->label;
	}
}
static const struct OskPage* zx80PageMade(void) {
	for (unsigned i = 0; i < zx80Page.count; i++) {
		zx80Keys[i] = zx81Keys[i];
		zx80Keys[i].label = zx80Label(&zx81Keys[i]);
	}
	return &zx80Page;
}

// The X1's keyboard, and its number pad, function and cursor keys
static const struct OskKey x1Keys[] = {
	K("ESC", 0, 0, 2, X1_ESC), K("1\n!", 0, 2, 2, '1'), K("2\n\"", 0, 4, 2, '2'), K("3\n#", 0, 6, 2, '3'), K("4\n$", 0, 8, 2, '4'),
	K("5\n%", 0, 10, 2, '5'), K("6\n&", 0, 12, 2, '6'), K("7\n'", 0, 14, 2, '7'), K("8\n(", 0, 16, 2, '8'), K("9\n)", 0, 18, 2, '9'),
	K("0", 0, 20, 2, '0'), K("-\n=", 0, 22, 2, '-'), K("\3\n\4", 0, 24, 2, '^'), K("DEL\nINS", 0, 26, 3, X1_DEL), K("TAB", 1, 0, 3, X1_TAB),
	K("Q", 1, 3, 2, 'Q'), K("W", 1, 5, 2, 'W'), K("E", 1, 7, 2, 'E'), K("R", 1, 9, 2, 'R'), K("T", 1, 11, 2, 'T'),
	K("Y", 1, 13, 2, 'Y'), K("U", 1, 15, 2, 'U'), K("I", 1, 17, 2, 'I'), K("O", 1, 19, 2, 'O'), K("P", 1, 21, 2, 'P'),
	K("@\n`", 1, 23, 2, '@'), K("[\n\5", 1, 25, 2, '['), K("CTRL", 2, 0, 4, X1_HOLDS | X1_CONTROL), K("A", 2, 4, 2, 'A'), K("S", 2, 6, 2, 'S'),
	K("D", 2, 8, 2, 'D'), K("F", 2, 10, 2, 'F'), K("G", 2, 12, 2, 'G'), K("H", 2, 14, 2, 'H'), K("J", 2, 16, 2, 'J'),
	K("K", 2, 18, 2, 'K'), K("L", 2, 20, 2, 'L'), K(";\n+", 2, 22, 2, ';'), K(":\n*", 2, 24, 2, ':'), K("]\n\6", 2, 26, 2, ']'),
	K("SHIFT\n\1", 3, 0, 5, X1_HOLDS | X1_SHIFT), K("Z", 3, 5, 2, 'Z'), K("X", 3, 7, 2, 'X'), K("C", 3, 9, 2, 'C'), K("V", 3, 11, 2, 'V'),
	K("B", 3, 13, 2, 'B'), K("N", 3, 15, 2, 'N'), K("M", 3, 17, 2, 'M'), K(",\n<", 3, 19, 2, ','), K(".\n>", 3, 21, 2, '.'),
	K("/\n?", 3, 23, 2, '/'), K("_", 3, 25, 2, '_'), K("GRAPH", 4, 0, 4, X1_HOLDS | X1_GRAPH), K("KANA", 4, 4, 3, X1_HOLDS | X1_KANA), K("SPACE", 4, 7, 9, X1_SPACE),
	K("CAPS", 4, 16, 4, X1_HOLDS | X1_CAPS), K("RETURN", 4, 20, 6, X1_RETURN),
};
static const struct OskKey x1PadKeys[] = {
	K("7", 0, 0, 2, X1_PAD0 + 7), K("8", 0, 2, 2, X1_PAD0 + 8), K("9", 0, 4, 2, X1_PAD0 + 9), K("*", 0, 6, 2, X1_PAD_TIMES), K("/", 0, 8, 2, X1_PAD_DIVIDE),
	K("F1", 0, 12, 2, X1_F1), K("F2", 0, 14, 2, X1_F1 + 1), K("F3", 0, 16, 2, X1_F1 + 2), K("4", 1, 0, 2, X1_PAD0 + 4), K("5", 1, 2, 2, X1_PAD0 + 5),
	K("6", 1, 4, 2, X1_PAD0 + 6), K("+", 1, 6, 2, X1_PAD_PLUS), K("-", 1, 8, 2, X1_PAD_MINUS), K("F4", 1, 12, 2, X1_F1 + 3), K("F5", 1, 14, 2, X1_F5),
	K("^", 1, 16, 2, X1_UP), K("1", 2, 0, 2, X1_PAD0 + 1), K("2", 2, 2, 2, X1_PAD0 + 2), K("3", 2, 4, 2, X1_PAD0 + 3), K("=", 2, 6, 2, X1_PAD_EQUALS),
	K("{", 2, 12, 2, X1_LEFT), K("~", 2, 14, 2, X1_DOWN), K("}", 2, 16, 2, X1_RIGHT), K("0", 3, 0, 4, X1_PAD0), K(".", 3, 4, 2, X1_PAD_DOT),
	K("ENTER", 3, 6, 4, X1_PAD_RETURN), K("HOME", 3, 12, 3, X1_HOME), K("BREAK", 3, 15, 4, X1_BREAK),
};
static const struct OskPage x1Page = { "KEYBOARD", x1Keys, sizeof(x1Keys) / sizeof(*x1Keys), "DEL", "RETURN" };
static const struct OskPage x1PadPage = { "NUMBERS", x1PadKeys, sizeof(x1PadKeys) / sizeof(*x1PadKeys), NULL, "ENTER" };

// The PC-88's keyboard, laid out as the X1's here
static const struct OskKey pc88Keys[] = {
	K("ESC", 0, 0, 2, PC88_ESC), K("1\n!", 0, 2, 2, PC88_0 + 1), K("2\n\"", 0, 4, 2, PC88_0 + 2), K("3\n#", 0, 6, 2, PC88_0 + 3), K("4\n$", 0, 8, 2, PC88_0 + 4),
	K("5\n%", 0, 10, 2, PC88_0 + 5), K("6\n&", 0, 12, 2, PC88_0 + 6), K("7\n'", 0, 14, 2, PC88_0 + 7), K("8\n(", 0, 16, 2, PC88_0 + 8), K("9\n)", 0, 18, 2, PC88_0 + 9),
	K("0", 0, 20, 2, PC88_0 + 0), K("-\n=", 0, 22, 2, PC88_MINUS), K("\3\n\4", 0, 24, 2, PC88_CARET), K("DEL\nINS", 0, 26, 3, PC88_DEL), K("TAB", 1, 0, 3, PC88_TAB),
	K("Q", 1, 3, 2, PC88_A + 16), K("W", 1, 5, 2, PC88_A + 22), K("E", 1, 7, 2, PC88_A + 4), K("R", 1, 9, 2, PC88_A + 17), K("T", 1, 11, 2, PC88_A + 19),
	K("Y", 1, 13, 2, PC88_A + 24), K("U", 1, 15, 2, PC88_A + 20), K("I", 1, 17, 2, PC88_A + 8), K("O", 1, 19, 2, PC88_A + 14), K("P", 1, 21, 2, PC88_A + 15),
	K("@\n\4", 1, 23, 2, PC88_AT_SIGN), K("[\n\5", 1, 25, 2, PC88_BRACKET), K("CTRL", 2, 0, 4, PC88_CONTROL), K("A", 2, 4, 2, PC88_A + 0), K("S", 2, 6, 2, PC88_A + 18),
	K("D", 2, 8, 2, PC88_A + 3), K("F", 2, 10, 2, PC88_A + 5), K("G", 2, 12, 2, PC88_A + 6), K("H", 2, 14, 2, PC88_A + 7), K("J", 2, 16, 2, PC88_A + 9),
	K("K", 2, 18, 2, PC88_A + 10), K("L", 2, 20, 2, PC88_A + 11), K(";\n+", 2, 22, 2, PC88_SEMICOLON), K(":\n*", 2, 24, 2, PC88_COLON), K("]\n\6", 2, 26, 2, PC88_BRACKET_CLOSE),
	K("SHIFT\n\1", 3, 0, 5, PC88_SHIFT), K("Z", 3, 5, 2, PC88_A + 25), K("X", 3, 7, 2, PC88_A + 23), K("C", 3, 9, 2, PC88_A + 2), K("V", 3, 11, 2, PC88_A + 21),
	K("B", 3, 13, 2, PC88_A + 1), K("N", 3, 15, 2, PC88_A + 13), K("M", 3, 17, 2, PC88_A + 12), K(",\n<", 3, 19, 2, PC88_COMMA), K(".\n>", 3, 21, 2, PC88_DOT),
	K("/\n?", 3, 23, 2, PC88_SLASH), K("_", 3, 25, 2, PC88_UNDERLINE), K("GRAPH", 4, 0, 4, PC88_GRAPH), K("KANA", 4, 4, 3, PC88_KANA), K("SPACE", 4, 7, 9, PC88_SPACE),
	K("CAPS", 4, 16, 4, PC88_CAPS), K("RETURN", 4, 20, 6, PC88_RETURN),
};
static const struct OskKey pc88PadKeys[] = {
	K("7", 0, 0, 2, PC88_PAD0 + 7), K("8", 0, 2, 2, PC88_PAD0 + 8), K("9", 0, 4, 2, PC88_PAD0 + 9), K("*", 0, 6, 2, PC88_PAD_TIMES), K("/", 0, 8, 2, PC88_PAD_DIVIDE),
	K("F1", 0, 12, 2, PC88_F1), K("F2", 0, 14, 2, PC88_F1 + 1), K("F3", 0, 16, 2, PC88_F1 + 2), K("4", 1, 0, 2, PC88_PAD0 + 4), K("5", 1, 2, 2, PC88_PAD0 + 5),
	K("6", 1, 4, 2, PC88_PAD0 + 6), K("+", 1, 6, 2, PC88_PAD_PLUS), K("-", 1, 8, 2, PC88_PAD_MINUS), K("F4", 1, 12, 2, PC88_F1 + 3), K("F5", 1, 14, 2, PC88_F5),
	K("^", 1, 16, 2, PC88_UP), K("1", 2, 0, 2, PC88_PAD0 + 1), K("2", 2, 2, 2, PC88_PAD0 + 2), K("3", 2, 4, 2, PC88_PAD0 + 3), K("=", 2, 6, 2, PC88_PAD_EQUALS),
	K("{", 2, 12, 2, PC88_LEFT), K("~", 2, 14, 2, PC88_DOWN), K("}", 2, 16, 2, PC88_RIGHT), K("0", 3, 0, 4, PC88_PAD0), K(".", 3, 4, 2, PC88_PAD_DOT),
	K("RETURN", 3, 6, 4, PC88_RETURN), K("HOME", 3, 12, 3, PC88_HOME), K("STOP", 3, 15, 4, PC88_STOP),
	K("HELP", 4, 12, 3, PC88_HELP), K("COPY", 4, 15, 4, PC88_COPY), K("ROLL^", 4, 0, 5, PC88_ROLL_UP), K("ROLL~", 4, 5, 5, PC88_ROLL_DOWN),
	K("CONVERT", 5, 0, 5, PC88_XFER), K("DECIDE", 5, 5, 5, PC88_DECIDE), K("WIDE", 5, 12, 4, PC88_WIDE), K("PC", 5, 16, 3, PC88_PC),
};
static const struct OskPage pc88Page = { "KEYBOARD", pc88Keys, sizeof(pc88Keys) / sizeof(*pc88Keys), "DEL", "RETURN" };
static const struct OskPage pc88PadPage = { "NUMBERS", pc88PadKeys, sizeof(pc88PadKeys) / sizeof(*pc88PadKeys), NULL, "RETURN" };

static const struct OskKey samOskKeys[] = {
	K("ESC", 0, 0, 3, SAM_ESC), K("1\n!", 0, 3, 2, SAM_1), K("2\n@", 0, 5, 2, SAM_2), K("3\n#", 0, 7, 2, SAM_3), K("4\n$", 0, 9, 2, SAM_4), K("5\n%", 0, 11, 2, SAM_5),
	K("6\n&", 0, 13, 2, SAM_6), K("7\n'", 0, 15, 2, SAM_7), K("8\n(", 0, 17, 2, SAM_8), K("9\n)\n|", 0, 19, 2, SAM_9), K("0\n\4\n\4", 0, 21, 2, SAM_0), K("-\n/\n/", 0, 23, 2, SAM_MINUS),
	K("+\n*\n*", 0, 25, 2, SAM_PLUS), K("DEL", 0, 27, 3, SAM_DELETE), K("TAB", 1, 0, 4, SAM_TAB), K("Q\n\n<", 1, 4, 2, SAM_Q), K("W\n\n>", 1, 6, 2, SAM_W), K("E", 1, 8, 2, SAM_E),
	K("R\n\n[", 1, 10, 2, SAM_R), K("T\n\n]", 1, 12, 2, SAM_T), K("Y", 1, 14, 2, SAM_Y), K("U", 1, 16, 2, SAM_U), K("I", 1, 18, 2, SAM_I), K("O", 1, 20, 2, SAM_O),
	K("P", 1, 22, 2, SAM_P), K("=\n_\n_", 1, 24, 2, SAM_EQUALS), K("\"", 1, 26, 2, SAM_QUOTES), K("^", 1, 28, 2, SAM_UP), K("CAPS", 2, 0, 4, SAM_CAPS), K("A", 2, 4, 2, SAM_A),
	K("S", 2, 6, 2, SAM_S), K("D", 2, 8, 2, SAM_D), K("F\n\n\5", 2, 10, 2, SAM_F), K("G\n\n\6", 2, 12, 2, SAM_G), K("H\n\n\3", 2, 14, 2, SAM_H), K("J\n\n-", 2, 16, 2, SAM_J),
	K("K\n\n+", 2, 18, 2, SAM_K), K("L", 2, 20, 2, SAM_L), K(";\n\n+", 2, 22, 2, SAM_SEMICOLON), K(":\n\n*", 2, 24, 2, SAM_COLON), K("RETURN", 2, 26, 6, SAM_RETURN), K("SHIFT\n\1", 3, 0, 5, SAM_SHIFT),
	K("Z", 3, 5, 2, SAM_Z), K("X\n\n?", 3, 7, 2, SAM_X), K("C", 3, 9, 2, SAM_C), K("V", 3, 11, 2, SAM_V), K("B", 3, 13, 2, SAM_B), K("N", 3, 15, 2, SAM_N),
	K("M", 3, 17, 2, SAM_M), K(",\n\n<", 3, 19, 2, SAM_COMMA), K(".\n\n>", 3, 21, 2, SAM_DOT), K("INV", 3, 23, 3, SAM_INV), K("{", 3, 26, 2, SAM_LEFT), K("~", 3, 28, 2, SAM_DOWN),
	K("}", 3, 30, 2, SAM_RIGHT), K("SYMBOL\n\2", 4, 0, 5, SAM_SYMBOL), K("CTRL", 4, 5, 4, SAM_CONTROL), K("SPACE", 4, 9, 12, SAM_SPACE), K("EDIT", 4, 21, 4, SAM_EDIT), K("F1", 5, 0, 3, SAM_F1),
	K("F2", 5, 3, 3, SAM_F2), K("F3", 5, 6, 3, SAM_F3), K("F4", 5, 9, 3, SAM_F4), K("F5", 5, 12, 3, SAM_F5), K("F6", 5, 15, 3, SAM_F6), K("F7", 5, 18, 3, SAM_F7),
	K("F8", 5, 21, 3, SAM_F8), K("F9", 5, 24, 3, SAM_F9), K("F0", 5, 27, 3, SAM_F0),
};
static const struct OskPage samPage = { "KEYBOARD", samOskKeys, sizeof(samOskKeys) / sizeof(*samOskKeys), "DEL", "RETURN" };

static void giveInputs(void) {
	const struct OskPage* const samPages[2] = { &samPage, &cpcTapePage };
	const struct OskPage* const pc88Pages[2] = { &pc88Page, &pc88PadPage };
	const struct OskPage* const x1Pages[2] = { &x1Page, &x1PadPage };
	const struct OskPage* const zx81Pages[2] = { isZx81 && model == ZX_80 ? zx80PageMade() : &zx81Page, &cpcTapePage };
	const struct OskPage* const pages[2] = { &keyboardPage, &tapePage };
	const struct OskPage* const cpcPages[3] = { &cpcPage, &cpcPadPage, &cpcTapePage };
	oskUse(isSam ? samPages : isPc88 ? pc88Pages : isX1 ? x1Pages : isZx81 ? zx81Pages : isCpc ? cpcPages : pages, !loaded || !oskWanted ? 0 : isSam ? (sam.tapeFile ? 2 : 1) : isPc88 || isX1 ? 2 : isZx81 ? (zx81.programCount ? 2 : 1) : isCpc ? (cpc.tapeFile ? 3 : 2) : spec.tapeFile ? 2 : 1);
	static const struct {
		unsigned id;
		const char* name;
	} stick[] = {
		{ RETRO_DEVICE_ID_JOYPAD_UP, "Joystick Up" }, { RETRO_DEVICE_ID_JOYPAD_DOWN, "Joystick Down" },
		{ RETRO_DEVICE_ID_JOYPAD_LEFT, "Joystick Left" }, { RETRO_DEVICE_ID_JOYPAD_RIGHT, "Joystick Right" },
		{ RETRO_DEVICE_ID_JOYPAD_B, "Joystick Fire" },
	};
	static struct retro_input_descriptor list[2 * 5 + KEY_BUTTONS + 8];
	static char names[KEY_BUTTONS][24];
	unsigned n = 0;
	for (unsigned port = 0; port < 2; port++) {
		for (unsigned i = 0; i < 5; i++) {
			list[n++] = (struct retro_input_descriptor) { port, RETRO_DEVICE_JOYPAD, 0, stick[i].id, stick[i].name };
		}
	}
	for (int i = 0; i < KEY_BUTTONS; i++) {
		for (const struct KeysName* k = isSam ? samKeyNames : isPc88 ? pc88KeyNames : isX1 ? x1KeyNames : isZx81 ? zx81KeyNames : isCpc ? cpcKeyNames : keyNames; k->name; k++) {
			if (k->key == buttonKey[i]) {
				snprintf(names[i], sizeof(names[i]), "Key: %s", k->name);
				list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_JOYPAD, 0, keyButtons[i].id, names[i] };
			}
		}
	}
	if (oskHas()) {
		list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "On-Screen Keyboard" };
	}
	for (unsigned port = 0; port < 2 && (stickIsDpad || (isCpc && cpcIsPlus(model))); port++) {
		list[n++] = (struct retro_input_descriptor) { port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Joystick Left / Right" };
		list[n++] = (struct retro_input_descriptor) { port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Joystick Up / Down" };
	}
	if (isPc88 || isSam || (isX1 && model != X1_PLAIN)) {
		list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X, "Mouse X" };
		list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y, "Mouse Y" };
	}
	list[n] = (struct retro_input_descriptor) { 0, 0, 0, 0, NULL };
	environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, list);
}

static void pressKey(int key) {
	if (isSam) {
		samKey((unsigned) key);
	} else if (isPc88) {
		if (key & PC88_JOY) {
			pc88.stick |= (uint8_t) key;
		} else {
			pc88.keys[key] = 1;
		}
	} else if (isX1) {
		x1Key((unsigned) key);
	} else if (isZx81) {
		zx81Key((unsigned) key);
	} else if (isCpc) {
		cpcKey((unsigned) key);
	} else {
		specKey((unsigned) key);
	}
}

// The player's keyboard. The arrows and Backspace are Caps Shift with a digit, as the later Spectrums' own were;
// the signs a PC keyboard has are Symbol Shift with a letter.
static const struct KeysHeld heldKeys[] = {
	{ RETROK_a, SPEC_A, -1 }, { RETROK_b, SPEC_B, -1 }, { RETROK_c, SPEC_C, -1 }, { RETROK_d, SPEC_D, -1 }, { RETROK_e, SPEC_E, -1 },
	{ RETROK_f, SPEC_F, -1 }, { RETROK_g, SPEC_G, -1 }, { RETROK_h, SPEC_H, -1 }, { RETROK_i, SPEC_I, -1 }, { RETROK_j, SPEC_J, -1 },
	{ RETROK_k, SPEC_K, -1 }, { RETROK_l, SPEC_L, -1 }, { RETROK_m, SPEC_M, -1 }, { RETROK_n, SPEC_N, -1 }, { RETROK_o, SPEC_O, -1 },
	{ RETROK_p, SPEC_P, -1 }, { RETROK_q, SPEC_Q, -1 }, { RETROK_r, SPEC_R, -1 }, { RETROK_s, SPEC_S, -1 }, { RETROK_t, SPEC_T, -1 },
	{ RETROK_u, SPEC_U, -1 }, { RETROK_v, SPEC_V, -1 }, { RETROK_w, SPEC_W, -1 }, { RETROK_x, SPEC_X, -1 }, { RETROK_y, SPEC_Y, -1 },
	{ RETROK_z, SPEC_Z, -1 }, { RETROK_0, SPEC_0, -1 }, { RETROK_1, SPEC_1, -1 }, { RETROK_2, SPEC_2, -1 }, { RETROK_3, SPEC_3, -1 },
	{ RETROK_4, SPEC_4, -1 }, { RETROK_5, SPEC_5, -1 }, { RETROK_6, SPEC_6, -1 }, { RETROK_7, SPEC_7, -1 }, { RETROK_8, SPEC_8, -1 },
	{ RETROK_9, SPEC_9, -1 }, { RETROK_RETURN, SPEC_ENTER, -1 }, { RETROK_KP_ENTER, SPEC_ENTER, -1 }, { RETROK_SPACE, SPEC_SPACE, -1 },
	{ RETROK_LSHIFT, SPEC_CAPS, -1 }, { RETROK_RSHIFT, SPEC_CAPS, -1 }, { RETROK_LCTRL, SPEC_SYMBOL, -1 },
	{ RETROK_RCTRL, SPEC_SYMBOL, -1 }, { RETROK_LEFT, SPEC_5, SPEC_CAPS }, { RETROK_DOWN, SPEC_6, SPEC_CAPS },
	{ RETROK_UP, SPEC_7, SPEC_CAPS }, { RETROK_RIGHT, SPEC_8, SPEC_CAPS }, { RETROK_BACKSPACE, SPEC_0, SPEC_CAPS },
	{ RETROK_ESCAPE, SPEC_SPACE, SPEC_CAPS }, { RETROK_CAPSLOCK, SPEC_2, SPEC_CAPS }, { RETROK_COMMA, SPEC_N, SPEC_SYMBOL },
	{ RETROK_PERIOD, SPEC_M, SPEC_SYMBOL }, { RETROK_SLASH, SPEC_V, SPEC_SYMBOL }, { RETROK_SEMICOLON, SPEC_O, SPEC_SYMBOL },
	{ RETROK_QUOTE, SPEC_P, SPEC_SYMBOL }, { RETROK_MINUS, SPEC_J, SPEC_SYMBOL }, { RETROK_EQUALS, SPEC_L, SPEC_SYMBOL },
	{ RETROK_UNKNOWN, 0, 0 },
};

static const struct KeysHeld cpcHeldKeys[] = {
	{ RETROK_a, CPC_A, -1 }, { RETROK_b, CPC_B, -1 }, { RETROK_c, CPC_C, -1 }, { RETROK_d, CPC_D, -1 }, { RETROK_e, CPC_E, -1 },
	{ RETROK_f, CPC_F, -1 }, { RETROK_g, CPC_G, -1 }, { RETROK_h, CPC_H, -1 }, { RETROK_i, CPC_I, -1 }, { RETROK_j, CPC_J, -1 },
	{ RETROK_k, CPC_K, -1 }, { RETROK_l, CPC_L, -1 }, { RETROK_m, CPC_M, -1 }, { RETROK_n, CPC_N, -1 }, { RETROK_o, CPC_O, -1 },
	{ RETROK_p, CPC_P, -1 }, { RETROK_q, CPC_Q, -1 }, { RETROK_r, CPC_R, -1 }, { RETROK_s, CPC_S, -1 }, { RETROK_t, CPC_T, -1 },
	{ RETROK_u, CPC_U, -1 }, { RETROK_v, CPC_V, -1 }, { RETROK_w, CPC_W, -1 }, { RETROK_x, CPC_X, -1 }, { RETROK_y, CPC_Y, -1 },
	{ RETROK_z, CPC_Z, -1 }, { RETROK_0, CPC_0, -1 }, { RETROK_1, CPC_1, -1 }, { RETROK_2, CPC_2, -1 }, { RETROK_3, CPC_3, -1 },
	{ RETROK_4, CPC_4, -1 }, { RETROK_5, CPC_5, -1 }, { RETROK_6, CPC_6, -1 }, { RETROK_7, CPC_7, -1 }, { RETROK_8, CPC_8, -1 },
	{ RETROK_9, CPC_9, -1 }, { RETROK_RETURN, CPC_RETURN, -1 }, { RETROK_SPACE, CPC_SPACE, -1 }, { RETROK_ESCAPE, CPC_ESC, -1 },
	{ RETROK_TAB, CPC_TAB, -1 }, { RETROK_BACKSPACE, CPC_DEL, -1 }, { RETROK_DELETE, CPC_CLR, -1 }, { RETROK_CAPSLOCK, CPC_CAPS, -1 },
	{ RETROK_LSHIFT, CPC_SHIFT, -1 }, { RETROK_RSHIFT, CPC_SHIFT, -1 }, { RETROK_LCTRL, CPC_CONTROL, -1 }, { RETROK_RCTRL, CPC_CONTROL, -1 },
	{ RETROK_LALT, CPC_COPY, -1 }, { RETROK_UP, CPC_UP, -1 }, { RETROK_DOWN, CPC_DOWN, -1 }, { RETROK_LEFT, CPC_LEFT, -1 },
	{ RETROK_RIGHT, CPC_RIGHT, -1 }, { RETROK_COMMA, CPC_COMMA, -1 }, { RETROK_PERIOD, CPC_DOT, -1 }, { RETROK_SLASH, CPC_SLASH, -1 },
	{ RETROK_SEMICOLON, CPC_COLON, -1 }, { RETROK_QUOTE, CPC_SEMICOLON, -1 }, { RETROK_MINUS, CPC_MINUS, -1 }, { RETROK_EQUALS, CPC_CARET, -1 },
	{ RETROK_LEFTBRACKET, CPC_AT, -1 }, { RETROK_RIGHTBRACKET, CPC_OPEN, -1 }, { RETROK_BACKSLASH, CPC_CLOSE, -1 },
	{ RETROK_BACKQUOTE, CPC_BACKSLASH, -1 }, { RETROK_KP0, CPC_F0, -1 }, { RETROK_KP1, CPC_F1, -1 }, { RETROK_KP2, CPC_F2, -1 },
	{ RETROK_KP3, CPC_F3, -1 }, { RETROK_KP4, CPC_F4, -1 }, { RETROK_KP5, CPC_F5, -1 }, { RETROK_KP6, CPC_F6, -1 }, { RETROK_KP7, CPC_F7, -1 },
	{ RETROK_KP8, CPC_F8, -1 }, { RETROK_KP9, CPC_F9, -1 }, { RETROK_KP_PERIOD, CPC_FDOT, -1 }, { RETROK_KP_ENTER, CPC_SMALL_ENTER, -1 },
	{ RETROK_UNKNOWN, 0, 0 },
};

// On the ZX81 and ZX80 the arrows are SHIFT with 5 to 8, and Backspace (RUBOUT) SHIFT with 0
static const struct KeysHeld zx81HeldKeys[] = {
	{ RETROK_0, ZX81_0, -1 }, { RETROK_1, ZX81_1, -1 }, { RETROK_2, ZX81_2, -1 }, { RETROK_3, ZX81_3, -1 },
	{ RETROK_4, ZX81_4, -1 }, { RETROK_5, ZX81_5, -1 }, { RETROK_6, ZX81_6, -1 }, { RETROK_7, ZX81_7, -1 },
	{ RETROK_8, ZX81_8, -1 }, { RETROK_9, ZX81_9, -1 }, { RETROK_a, ZX81_A, -1 }, { RETROK_b, ZX81_B, -1 },
	{ RETROK_c, ZX81_C, -1 }, { RETROK_d, ZX81_D, -1 }, { RETROK_e, ZX81_E, -1 }, { RETROK_f, ZX81_F, -1 },
	{ RETROK_g, ZX81_G, -1 }, { RETROK_h, ZX81_H, -1 }, { RETROK_i, ZX81_I, -1 }, { RETROK_j, ZX81_J, -1 },
	{ RETROK_k, ZX81_K, -1 }, { RETROK_l, ZX81_L, -1 }, { RETROK_m, ZX81_M, -1 }, { RETROK_n, ZX81_N, -1 },
	{ RETROK_o, ZX81_O, -1 }, { RETROK_p, ZX81_P, -1 }, { RETROK_q, ZX81_Q, -1 }, { RETROK_r, ZX81_R, -1 },
	{ RETROK_s, ZX81_S, -1 }, { RETROK_t, ZX81_T, -1 }, { RETROK_u, ZX81_U, -1 }, { RETROK_v, ZX81_V, -1 },
	{ RETROK_w, ZX81_W, -1 }, { RETROK_x, ZX81_X, -1 }, { RETROK_y, ZX81_Y, -1 }, { RETROK_z, ZX81_Z, -1 },
	{ RETROK_RETURN, ZX81_NEWLINE, -1 }, { RETROK_KP_ENTER, ZX81_NEWLINE, -1 }, { RETROK_SPACE, ZX81_SPACE, -1 },
	{ RETROK_LSHIFT, ZX81_SHIFT, -1 }, { RETROK_RSHIFT, ZX81_SHIFT, -1 }, { RETROK_PERIOD, ZX81_DOT, -1 }, { RETROK_COMMA, ZX81_DOT, ZX81_SHIFT },
	{ RETROK_LEFT, ZX81_5, ZX81_SHIFT }, { RETROK_DOWN, ZX81_6, ZX81_SHIFT }, { RETROK_UP, ZX81_7, ZX81_SHIFT },
	{ RETROK_RIGHT, ZX81_8, ZX81_SHIFT }, { RETROK_BACKSPACE, ZX81_0, ZX81_SHIFT }, { RETROK_QUOTE, ZX81_P, ZX81_SHIFT },
	{ RETROK_SEMICOLON, ZX81_X, ZX81_SHIFT }, { RETROK_SLASH, ZX81_V, ZX81_SHIFT }, { RETROK_MINUS, ZX81_J, ZX81_SHIFT },
	{ RETROK_EQUALS, ZX81_L, ZX81_SHIFT }, { RETROK_UNKNOWN, 0, 0 },
};

static const struct KeysHeld x1HeldKeys[] = {
	{ RETROK_a, 'A', -1 }, { RETROK_b, 'B', -1 }, { RETROK_c, 'C', -1 }, { RETROK_d, 'D', -1 }, { RETROK_e, 'E', -1 },
	{ RETROK_f, 'F', -1 }, { RETROK_g, 'G', -1 }, { RETROK_h, 'H', -1 }, { RETROK_i, 'I', -1 }, { RETROK_j, 'J', -1 },
	{ RETROK_k, 'K', -1 }, { RETROK_l, 'L', -1 }, { RETROK_m, 'M', -1 }, { RETROK_n, 'N', -1 }, { RETROK_o, 'O', -1 },
	{ RETROK_p, 'P', -1 }, { RETROK_q, 'Q', -1 }, { RETROK_r, 'R', -1 }, { RETROK_s, 'S', -1 }, { RETROK_t, 'T', -1 },
	{ RETROK_u, 'U', -1 }, { RETROK_v, 'V', -1 }, { RETROK_w, 'W', -1 }, { RETROK_x, 'X', -1 }, { RETROK_y, 'Y', -1 },
	{ RETROK_z, 'Z', -1 }, { RETROK_0, '0', -1 }, { RETROK_1, '1', -1 }, { RETROK_2, '2', -1 }, { RETROK_3, '3', -1 },
	{ RETROK_4, '4', -1 }, { RETROK_5, '5', -1 }, { RETROK_6, '6', -1 }, { RETROK_7, '7', -1 }, { RETROK_8, '8', -1 },
	{ RETROK_9, '9', -1 }, { RETROK_RETURN, X1_RETURN, -1 }, { RETROK_SPACE, X1_SPACE, -1 }, { RETROK_ESCAPE, X1_ESC, -1 }, { RETROK_TAB, X1_TAB, -1 },
	{ RETROK_BACKSPACE, X1_DEL, -1 }, { RETROK_DELETE, X1_DEL, -1 }, { RETROK_HOME, X1_HOME, -1 }, { RETROK_PAUSE, X1_BREAK, -1 }, { RETROK_UP, X1_UP, -1 },
	{ RETROK_DOWN, X1_DOWN, -1 }, { RETROK_LEFT, X1_LEFT, -1 }, { RETROK_RIGHT, X1_RIGHT, -1 }, { RETROK_LSHIFT, X1_HOLDS | X1_SHIFT, -1 }, { RETROK_RSHIFT, X1_HOLDS | X1_SHIFT, -1 },
	{ RETROK_LCTRL, X1_HOLDS | X1_CONTROL, -1 }, { RETROK_RCTRL, X1_HOLDS | X1_CONTROL, -1 }, { RETROK_LALT, X1_HOLDS | X1_GRAPH, -1 }, { RETROK_RALT, X1_HOLDS | X1_KANA, -1 }, { RETROK_CAPSLOCK, X1_HOLDS | X1_CAPS, -1 },
	{ RETROK_COMMA, ',', -1 }, { RETROK_PERIOD, '.', -1 }, { RETROK_SLASH, '/', -1 }, { RETROK_SEMICOLON, ';', -1 }, { RETROK_QUOTE, ':', -1 },
	{ RETROK_MINUS, '-', -1 }, { RETROK_EQUALS, '^', -1 }, { RETROK_LEFTBRACKET, '@', -1 }, { RETROK_RIGHTBRACKET, '[', -1 }, { RETROK_BACKSLASH, ']', -1 },
	{ RETROK_BACKQUOTE, '_', -1 }, { RETROK_KP_MINUS, X1_PAD_MINUS, -1 }, { RETROK_KP_PLUS, X1_PAD_PLUS, -1 }, { RETROK_KP_MULTIPLY, X1_PAD_TIMES, -1 }, { RETROK_KP_DIVIDE, X1_PAD_DIVIDE, -1 },
	{ RETROK_KP_EQUALS, X1_PAD_EQUALS, -1 }, { RETROK_KP_PERIOD, X1_PAD_DOT, -1 }, { RETROK_KP_ENTER, X1_PAD_RETURN, -1 }, { RETROK_KP0, X1_PAD0 + 0, -1 }, { RETROK_KP1, X1_PAD0 + 1, -1 },
	{ RETROK_KP2, X1_PAD0 + 2, -1 }, { RETROK_KP3, X1_PAD0 + 3, -1 }, { RETROK_KP4, X1_PAD0 + 4, -1 }, { RETROK_KP5, X1_PAD0 + 5, -1 }, { RETROK_KP6, X1_PAD0 + 6, -1 },
	{ RETROK_KP7, X1_PAD0 + 7, -1 }, { RETROK_KP8, X1_PAD0 + 8, -1 }, { RETROK_KP9, X1_PAD0 + 9, -1 }, { RETROK_F1, X1_F1 + 0, -1 }, { RETROK_F2, X1_F1 + 1, -1 },
	{ RETROK_F3, X1_F1 + 2, -1 }, { RETROK_F4, X1_F1 + 3, -1 }, { RETROK_F5, X1_F1 + 4, -1 }, { RETROK_UNKNOWN, 0, 0 },
};

// (Its number pad is the function keys)
static const struct KeysHeld samHeldKeys[] = {
	{ RETROK_a, SAM_A, -1 }, { RETROK_b, SAM_B, -1 }, { RETROK_c, SAM_C, -1 }, { RETROK_d, SAM_D, -1 }, { RETROK_e, SAM_E, -1 },
	{ RETROK_f, SAM_F, -1 }, { RETROK_g, SAM_G, -1 }, { RETROK_h, SAM_H, -1 }, { RETROK_i, SAM_I, -1 }, { RETROK_j, SAM_J, -1 },
	{ RETROK_k, SAM_K, -1 }, { RETROK_l, SAM_L, -1 }, { RETROK_m, SAM_M, -1 }, { RETROK_n, SAM_N, -1 }, { RETROK_o, SAM_O, -1 },
	{ RETROK_p, SAM_P, -1 }, { RETROK_q, SAM_Q, -1 }, { RETROK_r, SAM_R, -1 }, { RETROK_s, SAM_S, -1 }, { RETROK_t, SAM_T, -1 },
	{ RETROK_u, SAM_U, -1 }, { RETROK_v, SAM_V, -1 }, { RETROK_w, SAM_W, -1 }, { RETROK_x, SAM_X, -1 }, { RETROK_y, SAM_Y, -1 },
	{ RETROK_z, SAM_Z, -1 }, { RETROK_0, SAM_0, -1 }, { RETROK_1, SAM_1, -1 }, { RETROK_2, SAM_2, -1 }, { RETROK_3, SAM_3, -1 },
	{ RETROK_4, SAM_4, -1 }, { RETROK_5, SAM_5, -1 }, { RETROK_6, SAM_6, -1 }, { RETROK_7, SAM_7, -1 }, { RETROK_8, SAM_8, -1 },
	{ RETROK_9, SAM_9, -1 }, { RETROK_F1, SAM_F1, -1 }, { RETROK_F2, SAM_F2, -1 }, { RETROK_F3, SAM_F3, -1 }, { RETROK_F4, SAM_F4, -1 },
	{ RETROK_F5, SAM_F5, -1 }, { RETROK_F6, SAM_F6, -1 }, { RETROK_F7, SAM_F7, -1 }, { RETROK_F8, SAM_F8, -1 }, { RETROK_F9, SAM_F9, -1 },
	{ RETROK_F10, SAM_F0, -1 }, { RETROK_KP0, SAM_F0, -1 }, { RETROK_KP1, SAM_F1, -1 }, { RETROK_KP2, SAM_F2, -1 }, { RETROK_KP3, SAM_F3, -1 },
	{ RETROK_KP4, SAM_F4, -1 }, { RETROK_KP5, SAM_F5, -1 }, { RETROK_KP6, SAM_F6, -1 }, { RETROK_KP7, SAM_F7, -1 }, { RETROK_KP8, SAM_F8, -1 },
	{ RETROK_KP9, SAM_F9, -1 }, { RETROK_RETURN, SAM_RETURN, -1 }, { RETROK_KP_ENTER, SAM_RETURN, -1 }, { RETROK_SPACE, SAM_SPACE, -1 }, { RETROK_ESCAPE, SAM_ESC, -1 },
	{ RETROK_TAB, SAM_TAB, -1 }, { RETROK_CAPSLOCK, SAM_CAPS, -1 }, { RETROK_BACKSPACE, SAM_DELETE, -1 }, { RETROK_DELETE, SAM_DELETE, -1 }, { RETROK_LSHIFT, SAM_SHIFT, -1 },
	{ RETROK_RSHIFT, SAM_SHIFT, -1 }, { RETROK_LCTRL, SAM_CONTROL, -1 }, { RETROK_RCTRL, SAM_CONTROL, -1 }, { RETROK_LALT, SAM_SYMBOL, -1 }, { RETROK_RALT, SAM_SYMBOL, -1 },
	{ RETROK_INSERT, SAM_INV, -1 }, { RETROK_BACKQUOTE, SAM_EDIT, -1 }, { RETROK_UP, SAM_UP, -1 }, { RETROK_DOWN, SAM_DOWN, -1 }, { RETROK_LEFT, SAM_LEFT, -1 },
	{ RETROK_RIGHT, SAM_RIGHT, -1 }, { RETROK_COMMA, SAM_COMMA, -1 }, { RETROK_PERIOD, SAM_DOT, -1 }, { RETROK_SEMICOLON, SAM_SEMICOLON, -1 }, { RETROK_QUOTE, SAM_COLON, -1 },
	{ RETROK_BACKSLASH, SAM_QUOTES, -1 }, { RETROK_MINUS, SAM_MINUS, -1 }, { RETROK_EQUALS, SAM_EQUALS, -1 }, { RETROK_KP_PLUS, SAM_PLUS, -1 }, { RETROK_KP_MINUS, SAM_MINUS, -1 },
	{ RETROK_UNKNOWN, 0, 0 },
};

static const struct KeysHeld pc88HeldKeys[] = {
	{ RETROK_a, PC88_A + 0, -1 }, { RETROK_b, PC88_A + 1, -1 }, { RETROK_c, PC88_A + 2, -1 }, { RETROK_d, PC88_A + 3, -1 },
	{ RETROK_e, PC88_A + 4, -1 }, { RETROK_f, PC88_A + 5, -1 }, { RETROK_g, PC88_A + 6, -1 }, { RETROK_h, PC88_A + 7, -1 },
	{ RETROK_i, PC88_A + 8, -1 }, { RETROK_j, PC88_A + 9, -1 }, { RETROK_k, PC88_A + 10, -1 }, { RETROK_l, PC88_A + 11, -1 },
	{ RETROK_m, PC88_A + 12, -1 }, { RETROK_n, PC88_A + 13, -1 }, { RETROK_o, PC88_A + 14, -1 }, { RETROK_p, PC88_A + 15, -1 },
	{ RETROK_q, PC88_A + 16, -1 }, { RETROK_r, PC88_A + 17, -1 }, { RETROK_s, PC88_A + 18, -1 }, { RETROK_t, PC88_A + 19, -1 },
	{ RETROK_u, PC88_A + 20, -1 }, { RETROK_v, PC88_A + 21, -1 }, { RETROK_w, PC88_A + 22, -1 }, { RETROK_x, PC88_A + 23, -1 },
	{ RETROK_y, PC88_A + 24, -1 }, { RETROK_z, PC88_A + 25, -1 }, { RETROK_0, PC88_0 + 0, -1 }, { RETROK_1, PC88_0 + 1, -1 },
	{ RETROK_2, PC88_0 + 2, -1 }, { RETROK_3, PC88_0 + 3, -1 }, { RETROK_4, PC88_0 + 4, -1 }, { RETROK_5, PC88_0 + 5, -1 },
	{ RETROK_6, PC88_0 + 6, -1 }, { RETROK_7, PC88_0 + 7, -1 }, { RETROK_8, PC88_0 + 8, -1 }, { RETROK_9, PC88_0 + 9, -1 },
	{ RETROK_RETURN, PC88_RETURN, -1 }, { RETROK_ESCAPE, PC88_ESC, -1 }, { RETROK_TAB, PC88_TAB, -1 }, { RETROK_BACKSPACE, PC88_DEL, -1 },
	{ RETROK_DELETE, PC88_DEL, -1 }, { RETROK_HOME, PC88_HOME, -1 }, { RETROK_PAUSE, PC88_STOP, -1 }, { RETROK_UP, PC88_UP, -1 },
	{ RETROK_DOWN, PC88_DOWN, -1 }, { RETROK_LEFT, PC88_LEFT, -1 }, { RETROK_RIGHT, PC88_RIGHT, -1 }, { RETROK_LSHIFT, PC88_SHIFT, -1 },
	{ RETROK_RSHIFT, PC88_SHIFT, -1 }, { RETROK_LCTRL, PC88_CONTROL, -1 }, { RETROK_RCTRL, PC88_CONTROL, -1 }, { RETROK_LALT, PC88_GRAPH, -1 },
	{ RETROK_RALT, PC88_KANA, -1 }, { RETROK_CAPSLOCK, PC88_CAPS, -1 }, { RETROK_PAGEUP, PC88_ROLL_DOWN, -1 }, { RETROK_PAGEDOWN, PC88_ROLL_UP, -1 },
	{ RETROK_END, PC88_HELP, -1 }, { RETROK_PRINT, PC88_COPY, -1 }, { RETROK_COMMA, PC88_COMMA, -1 }, { RETROK_PERIOD, PC88_DOT, -1 },
	{ RETROK_SLASH, PC88_SLASH, -1 }, { RETROK_SEMICOLON, PC88_SEMICOLON, -1 }, { RETROK_QUOTE, PC88_COLON, -1 }, { RETROK_MINUS, PC88_MINUS, -1 },
	{ RETROK_EQUALS, PC88_CARET, -1 }, { RETROK_LEFTBRACKET, PC88_AT_SIGN, -1 }, { RETROK_RIGHTBRACKET, PC88_BRACKET, -1 }, { RETROK_BACKSLASH, PC88_BRACKET_CLOSE, -1 },
	{ RETROK_BACKQUOTE, PC88_UNDERLINE, -1 }, { RETROK_KP_MINUS, PC88_PAD_MINUS, -1 }, { RETROK_KP_PLUS, PC88_PAD_PLUS, -1 }, { RETROK_KP_MULTIPLY, PC88_PAD_TIMES, -1 },
	{ RETROK_KP_DIVIDE, PC88_PAD_DIVIDE, -1 }, { RETROK_KP_EQUALS, PC88_PAD_EQUALS, -1 }, { RETROK_KP_PERIOD, PC88_PAD_DOT, -1 }, { RETROK_KP_ENTER, PC88_RETURN, -1 },
	{ RETROK_SPACE, PC88_SPACE, -1 }, { RETROK_KP0, PC88_PAD0 + 0, -1 }, { RETROK_KP1, PC88_PAD0 + 1, -1 }, { RETROK_KP2, PC88_PAD0 + 2, -1 },
	{ RETROK_KP3, PC88_PAD0 + 3, -1 }, { RETROK_KP4, PC88_PAD0 + 4, -1 }, { RETROK_KP5, PC88_PAD0 + 5, -1 }, { RETROK_KP6, PC88_PAD0 + 6, -1 },
	{ RETROK_KP7, PC88_PAD0 + 7, -1 }, { RETROK_KP8, PC88_PAD0 + 8, -1 }, { RETROK_KP9, PC88_PAD0 + 9, -1 }, { RETROK_F1, PC88_F1 + 0, -1 },
	{ RETROK_F2, PC88_F1 + 1, -1 }, { RETROK_F3, PC88_F1 + 2, -1 }, { RETROK_F4, PC88_F1 + 3, -1 }, { RETROK_F5, PC88_F1 + 4, -1 },
	{ RETROK_F6, PC88_XFER, -1 }, { RETROK_F7, PC88_DECIDE, -1 }, { RETROK_F8, PC88_WIDE, -1 }, { RETROK_F9, PC88_PC, -1 },
	{ RETROK_UNKNOWN, 0, 0 },
};

static bool button(unsigned port, unsigned id) {
	return input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, id) != 0;
}

// A pad's directions and fire, as the Kempston's bits
static unsigned stickBits(unsigned port, bool withStick) {
	unsigned const stick = withStick ? stickDpadHeld(input_state_cb, port) : 0;
	return (button(port, RETRO_DEVICE_ID_JOYPAD_RIGHT) || stick & 1u << RETRO_DEVICE_ID_JOYPAD_RIGHT ? SPEC_KEMPSTON_RIGHT : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_LEFT) || stick & 1u << RETRO_DEVICE_ID_JOYPAD_LEFT ? SPEC_KEMPSTON_LEFT : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_DOWN) || stick & 1u << RETRO_DEVICE_ID_JOYPAD_DOWN ? SPEC_KEMPSTON_DOWN : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_UP) || stick & 1u << RETRO_DEVICE_ID_JOYPAD_UP ? SPEC_KEMPSTON_UP : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_B) ? SPEC_KEMPSTON_FIRE : 0u);
}

// The CPC Plus's analogue joysticks, in a socket of their own: 0 is left or up, and the middle 32. Their buttons are the
// other joysticks' too
static void readAnalogue(void) {
	for (unsigned i = 0; i < 4; i++) {
		int const v = i < 2 && oskTakesPad() ? 0 : input_state_cb(i / 2, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT,
			i & 1 ? RETRO_DEVICE_ID_ANALOG_Y : RETRO_DEVICE_ID_ANALOG_X);
		cpc.analogue[i] = (uint8_t) ((v + 0x8000) >> 10);
	}
}

// The CPC's two joysticks are keys: the second's are letters and digits
static void pressCpcStick(unsigned port, unsigned bits) {
	static const uint8_t keys[2][5] = {
		{ CPC_JOY_RIGHT, CPC_JOY_LEFT, CPC_JOY_DOWN, CPC_JOY_UP, CPC_JOY_FIRE1 }, { CPC_T, CPC_R, CPC_5, CPC_6, CPC_G },
	};
	for (unsigned i = 0; i < 5; i++) {
		if (bits >> i & 1) {
			cpcKey(keys[port][i]);
		}
	}
}

static void pressZx81Stick(unsigned bits) {
	static const uint8_t keys[2][5] = { { ZX81_8, ZX81_5, ZX81_6, ZX81_7, ZX81_0 }, { ZX81_P, ZX81_O, ZX81_A, ZX81_Q, ZX81_SPACE } };
	for (unsigned i = 0; i < 5 && zx81Stick != JOYSTICK_NONE; i++) {
		if (bits >> i & 1) {
			zx81Key(keys[zx81Stick == JOYSTICK_QAOP][i]);
		}
	}
}

static uint8_t x1Stick(unsigned bits) {
	return (uint8_t) ((bits & SPEC_KEMPSTON_UP ? X1_UPWARD : 0) | (bits & SPEC_KEMPSTON_DOWN ? X1_DOWNWARD : 0) | (bits & SPEC_KEMPSTON_LEFT ? X1_LEFTWARD : 0) |
		(bits & SPEC_KEMPSTON_RIGHT ? X1_RIGHTWARD : 0) | (bits & SPEC_KEMPSTON_FIRE ? X1_TRIGGER1 : 0));
}

// The joystick, with the keys that most games without one use
static void pressSamStick(unsigned bits, int kind, unsigned port) {
	static const struct {
		unsigned bit;
		uint8_t sticks[2], cursor, qaop;
	} directions[] = {
		{ SPEC_KEMPSTON_UP, { SAM_9, SAM_4 }, SAM_UP, SAM_Q }, { SPEC_KEMPSTON_DOWN, { SAM_8, SAM_3 }, SAM_DOWN, SAM_A },
		{ SPEC_KEMPSTON_LEFT, { SAM_6, SAM_1 }, SAM_LEFT, SAM_O }, { SPEC_KEMPSTON_RIGHT, { SAM_7, SAM_2 }, SAM_RIGHT, SAM_P },
		{ SPEC_KEMPSTON_FIRE, { SAM_0, SAM_5 }, SAM_SPACE, SAM_SPACE },
	};
	for (size_t i = 0; i < sizeof(directions) / sizeof(*directions) && kind != JOYSTICK_NONE; i++) {
		if (bits & directions[i].bit) {
			samKey(kind == JOYSTICK_CURSOR ? directions[i].cursor : kind == JOYSTICK_QAOP ? directions[i].qaop : directions[i].sticks[port]);
		}
	}
}

static void pressPc88Stick(unsigned bits) {
	static const struct {
		unsigned bit;
		uint8_t stick, pad, cursor;
	} directions[] = {
		{ SPEC_KEMPSTON_UP, PC88_JOY_UP, PC88_PAD8, PC88_UP }, { SPEC_KEMPSTON_DOWN, PC88_JOY_DOWN, PC88_PAD0 + 2, PC88_DOWN },
		{ SPEC_KEMPSTON_LEFT, PC88_JOY_LEFT, PC88_PAD0 + 4, PC88_LEFT }, { SPEC_KEMPSTON_RIGHT, PC88_JOY_RIGHT, PC88_PAD0 + 6, PC88_RIGHT },
		{ SPEC_KEMPSTON_FIRE, PC88_JOY_A, PC88_SPACE, PC88_SPACE },
	};
	for (size_t i = 0; i < sizeof(directions) / sizeof(*directions); i++) {
		if (bits & directions[i].bit) {
			pc88.stick |= directions[i].stick;
			if (pc88Stick != JOYSTICK_NONE) {
				pc88.keys[pc88Stick == JOYSTICK_CURSOR ? directions[i].cursor : directions[i].pad] = 1;
			}
		}
	}
}

static void pressStick(int type, unsigned bits) {
	// The keys for right, left, down, up and fire
	static const uint8_t keys[][5] = {
		[JOYSTICK_SINCLAIR_1] = { SPEC_7, SPEC_6, SPEC_8, SPEC_9, SPEC_0 },
		[JOYSTICK_SINCLAIR_2] = { SPEC_2, SPEC_1, SPEC_3, SPEC_4, SPEC_5 },
		[JOYSTICK_CURSOR] = { SPEC_8, SPEC_5, SPEC_6, SPEC_7, SPEC_0 },
		[JOYSTICK_QAOP] = { SPEC_P, SPEC_O, SPEC_A, SPEC_Q, SPEC_SPACE },
	};
	if (type == JOYSTICK_KEMPSTON) {
		spec.kempston |= (uint8_t) bits;
	} else if (type != JOYSTICK_NONE) {
		for (unsigned i = 0; i < 5; i++) {
			if (bits >> i & 1) {
				specKey(keys[type][i]);
			}
		}
	}
}

static void pressOsk(const struct OskKey* k) {
	if (k->target == TARGET_KEY) {
		pressKey((int) k->code);
	} else if (k->target == TARGET_DELETE) {
		pressKey((int) (k->code >> 8));
		pressKey((int) (k->code & 0xFF));
	} else if (isSam) {
		samRewindTape();
	} else if (isZx81) {
		zx81RewindTape();
	} else if (isCpc) {
		cpcRewindTape();
	} else if (k->code == TAPE_PLAY) {
		specPlayTape(true);
		spec.m.tapeByHand = spec.m.tapePlaying;
	} else if (k->code == TAPE_STOP) {
		specPlayTape(false);
	} else {
		specRewindTape();
	}
}

// The mouse's move by the right stick, finer near its middle
static int stickMouse(unsigned axis) {
	int const v = oskTakesPad() ? 0 : input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, axis) / 328;   // to 100
	int const past = v > 15 ? v - 15 : v < -15 ? v + 15 : 0;
	return past ? past * abs(past) * 10 / (85 * 85) + (past > 0 ? 1 : -1) : 0;
}

// The X1 turbo's, the PC-88's or the SAM Coupé's is used by the program
static bool mouseUsed(void) {
	return isSam ? samMouseUsed() : isPc88 ? pc88MouseUsed() : isX1 && x1MouseUsed();
}

// Its buttons are also R2 and L2 once it's used
static void readMouse(void) {
	bool const pads = mouseUsed() && !oskTakesPad();
	x1.mouseX = input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X) + stickMouse(RETRO_DEVICE_ID_ANALOG_X);
	x1.mouseY = input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_Y) + stickMouse(RETRO_DEVICE_ID_ANALOG_Y);
	if (oskOpen()) {
		// (A finger on its keys may be the frontend's mouse too)
		x1.mouseX = x1.mouseY = 0;
	}
	x1.mouseButtons = oskOpen() ? 0 : (input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT) || (pads && button(0, RETRO_DEVICE_ID_JOYPAD_R2)) ? 1 : 0) |
		(input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_RIGHT) || (pads && button(0, RETRO_DEVICE_ID_JOYPAD_L2)) ? 2 : 0);
	sam.mouseX = x1.mouseX;
	sam.mouseY = x1.mouseY;
	sam.mouseButtons = x1.mouseButtons;
	pc88.mouseX = x1.mouseX;
	pc88.mouseY = x1.mouseY;
	pc88.mouseButtons = x1.mouseButtons;
}

static void readInput(void) {
	memset(spec.keys, 0, sizeof(spec.keys));
	memset(cpc.keys, 0, sizeof(cpc.keys));
	memset(zx81.keys, 0, sizeof(zx81.keys));
	memset(x1.keys, 0, sizeof(x1.keys));
	x1.modifiers = 0;
	memset(pc88.keys, 0, sizeof(pc88.keys));
	pc88.stick = 0;
	memset(sam.keys, 0, sizeof(sam.keys));
	memset(x1.sticks, 0, sizeof(x1.sticks));
	spec.kempston = 0;
	memset(spec.sticks, 0, sizeof(spec.sticks));
	keysRead(input_state_cb, isSam ? samHeldKeys : isPc88 ? pc88HeldKeys : isX1 ? x1HeldKeys : isZx81 ? zx81HeldKeys : isCpc ? cpcHeldKeys : heldKeys, pressKey);
	if (oskHas()) {
		oskUpdate(oskButtons(input_state_cb, 0, button(0, RETRO_DEVICE_ID_JOYPAD_SELECT)));
		oskForEachDown(pressOsk);
	}
	if (!oskTakesPad()) {
		if (isSam) {
			pressSamStick(stickBits(0, stickIsDpad), samStick, 0);
		} else if (isPc88) {
			pressPc88Stick(stickBits(0, stickIsDpad));
		} else if (isX1) {
			x1.sticks[0] |= x1Stick(stickBits(0, stickIsDpad));
		} else if (isZx81) {
			pressZx81Stick(stickBits(0, stickIsDpad));
		} else if (isCpc) {
			pressCpcStick(0, stickBits(0, stickIsDpad));
		} else {
			pressStick(joystick[0], stickBits(0, stickIsDpad));
			spec.sticks[0] = (uint8_t) stickBits(0, stickIsDpad);
		}
		for (int i = 0; i < KEY_BUTTONS; i++) {
			bool const mouse = mouseUsed() && (keyButtons[i].id == RETRO_DEVICE_ID_JOYPAD_L2 || keyButtons[i].id == RETRO_DEVICE_ID_JOYPAD_R2);
			if (buttonKey[i] >= 0 && !mouse && button(0, keyButtons[i].id)) {
				pressKey(buttonKey[i]);
			}
		}
	}
	if (isSam) {
		readMouse();
		pressSamStick(stickBits(1, stickIsDpad), JOYSTICK_KEMPSTON, 1);
	} else if (isPc88) {
		readMouse();
	} else if (isX1) {
		readMouse();
		x1.sticks[1] = x1Stick(stickBits(1, stickIsDpad)) | (button(1, RETRO_DEVICE_ID_JOYPAD_A) ? X1_TRIGGER2 : 0);
	} else if (isCpc) {
		pressCpcStick(1, stickBits(1, stickIsDpad));
		readAnalogue();
	} else if (!isZx81) {
		pressStick(joystick[1], stickBits(1, stickIsDpad));
		spec.sticks[1] = (uint8_t) stickBits(1, stickIsDpad);
	}
}

// --- Running ---

// Frames run for each one shown while a loader reads the tape, with Tape Loading on Fast: what a Cortex-A55 has time
// for. A CPC's and an X1's take it longer
enum { FAST_FRAMES = 12, CPC_FAST_FRAMES = 6, X1_FAST_FRAMES = 4, PC88_FAST_FRAMES = 4, SAM_FAST_FRAMES = 4 };

// Whether the tape and the disk have been still for a while. Cheats wait for it: what's loaded may be checked, unpacked
// or moved first, and a byte changed too early spoils that
static bool hasLoaded(void) {
	enum { QUIET = 250 };
	static uint32_t before;
	const struct Upd765* const disk = isCpc ? &cpc.m.disk : &spec.m.disk;
	uint32_t const now = isSam ? sam.m.tape.block << 20 ^ sam.m.tape.byte ^ (uint32_t) (sam.m.disk[0].busy << 24 | sam.m.disk[1].busy << 16 | sam.m.disk[1].cylinder[0] << 8 | sam.m.disk[0].cylinder[0]) : isPc88 ? pc88.m.deck.block << 20 ^ pc88.m.deck.byte ^ (uint32_t) (pc88.m.sub.motor << 16 | pc88.m.sub.disk.drives[1].cylinder << 8 | pc88.m.sub.disk.drives[0].cylinder) : isX1 ? (x1TapeRuns() ? 1 + x1.m.tapeAt : (uint32_t) (x1.m.disk.motor << 16 | x1.m.disk.cylinder[1] << 8 | x1.m.disk.cylinder[0])) : (isZx81 ? zx81.m.program << 16 ^ zx81.m.at : isCpc ? cpc.m.tape.block << 20 ^ cpc.m.tape.byte : spec.m.tape.block << 20 ^ spec.m.tape.byte) ^
		(isZx81 ? 0 : disk->moved << 8 ^ disk->drives[0].cylinder);
	quiet = now != before ? 0 : quiet;
	before = now;
	if (quiet < QUIET) {
		// The bank that's at a 128K's C000 most often until then is the game's own, where a cheat with no bank belongs:
		// a frame may start with another there, as for music
		static unsigned times[8];
		if (!quiet) {
			memset(times, 0, sizeof(times));
			usualBank = 0;
		}
		times[spec.m.paging & 7]++;
		for (int i = 0; i < 8; i++) {
			usualBank = times[i] > times[usualBank] ? i : usualBank;
		}
		quiet++;
	}
	return quiet == QUIET;
}

static uint8_t* pc88CheatAt(int bank, uint16_t address) {
	(void) bank;
	return &pc88.m.ram[address];
}

static uint8_t* specCheatAt(int bank, uint16_t address) {
	return specRamAt(bank < 0 ? usualBank : bank, address);
}

static void midiFlush(void);

// The picture for the frontend. The on-screen keyboard goes over a copy: the machine's own keeps what it doesn't draw anew.
static void show(const uint16_t* picture, unsigned stride, unsigned width, unsigned height) {
	static uint16_t copy[640 * 400];
	_Static_assert((int) (PC88_WIDTH * PC88_HEIGHT_MOST) <= 640 * 400 && (int) (X1_WIDTH * X1_HEIGHT_MOST) <= 640 * 400 && (int) (CPC_WIDTH * CPC_HEIGHT) <= 640 * 400 &&
		(int) (SAM_WIDTH * SAM_HEIGHT) <= 640 * 400 && (int) (SPEC_WIDTH * 2 * SPEC_HEIGHT) <= 640 * 400, "the largest picture");
	if (oskOpen()) {
		for (unsigned y = 0; y < height; y++) {
			memcpy(&copy[y * width], &picture[y * stride], width * sizeof(*copy));
		}
		oskDraw(copy, width, width, height);
		picture = copy;
		stride = width;
	}
	video_cb(picture, width, height, stride * sizeof(*picture));
}

void retro_run(void) {
	input_poll_cb();
	bool updated = false;
	if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
		optionsForget();
		readOptions();
	}
	if (monitorChanged) {
		monitorChanged = false;
		struct retro_system_av_info info;
		retro_get_system_av_info(&info);
		environ_cb(RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO, &info);
	}
	readInput();
	if (hasLoaded() && cheatsAny()) {
		cheatsRun(isSam ? samRamAt : isPc88 ? pc88CheatAt : isX1 ? x1RamAt : isZx81 ? zx81RamAt : isCpc ? cpcRamAt : specCheatAt);
	}
	int av = RETRO_AV_ENABLE_VIDEO;
	bool dupe = false;
	spec.skipVideo = cpc.skipVideo = zx81.skipVideo = x1.skipVideo = pc88.skipVideo = sam.skipVideo = environ_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &av) && !(av & RETRO_AV_ENABLE_VIDEO) &&
		environ_cb(RETRO_ENVIRONMENT_GET_CAN_DUPE, &dupe) && dupe;
	if (isSam) {
		bool const skip = sam.skipVideo;
		for (int i = 1; i < SAM_FAST_FRAMES && fastTape && samTapeRuns(); i++) {
			sam.skipVideo = true;
			samRunFrame();
			sam.mouseX = sam.mouseY = 0;
		}
		sam.skipVideo = skip;
		samRunFrame();
		midiFlush();
		disksFrame(sam.m.disk[0].motor || sam.m.disk[1].motor);
		if (sam.soundFrames) {
			audio_batch_cb(sam.samples, (size_t) sam.soundFrames);
		}
		if (sam.skipVideo) {
			video_cb(NULL, SAM_WIDTH, SAM_HEIGHT, SAM_WIDTH * sizeof(uint16_t));
		} else {
			show(sam.picture, SAM_WIDTH, SAM_WIDTH, SAM_HEIGHT);
		}
		return;
	}
	if (isPc88) {
		if (pc88Auto && pc88WantsV1()) {
			pc88Found = PC88_V1S;
			start();
		}
		bool const skip = pc88.skipVideo;
		for (int i = 1; i < PC88_FAST_FRAMES && fastTape && pc88TapeRuns(); i++) {
			pc88.skipVideo = true;
			pc88RunFrame();
		}
		pc88.skipVideo = skip;
		pc88RunFrame();
		disksFrame(pc88.m.sub.motor);
		tapesFrame(pc88.m.width & 8);
		if (pc88.soundFrames) {
			audio_batch_cb(pc88.samples, (size_t) pc88.soundFrames);
		}
		if (pc88.skipVideo) {
			video_cb(NULL, PC88_WIDTH, (unsigned) pc88.height, PC88_WIDTH * sizeof(uint16_t));
		} else {
			show(pc88.picture, PC88_WIDTH, PC88_WIDTH, (unsigned) pc88.height);
		}
		return;
	}
	if (isX1) {
		bool const skip = x1.skipVideo;
		for (int i = 1; i < X1_FAST_FRAMES && fastTape && x1TapeRuns(); i++) {
			x1.skipVideo = true;
			x1RunFrame();
		}
		x1.skipVideo = skip;
		x1RunFrame();
		tapesFrame(x1TapeRuns());
		disksFrame(x1.m.disk.motor);
		if (x1.soundFrames) {
			audio_batch_cb(x1.samples, (size_t) x1.soundFrames);
		}
		if (x1.skipVideo) {
			video_cb(NULL, X1_WIDTH, (unsigned) x1.height, X1_WIDTH * sizeof(uint16_t));
		} else {
			show(x1.picture, X1_WIDTH, X1_WIDTH, (unsigned) x1.height);
		}
		return;
	}
	if (isZx81) {
		zx81RunFrame();
		if (zx81.soundFrames) {
			audio_batch_cb(zx81.samples, (size_t) zx81.soundFrames);
		}
		if (zx81.skipVideo) {
			video_cb(NULL, ZX81_WIDTH, ZX81_HEIGHT, ZX81_WIDTH * sizeof(uint16_t));
		} else {
			show(zx81.picture, ZX81_WIDTH, ZX81_WIDTH, ZX81_HEIGHT);
		}
		return;
	}
	if (isCpc) {
		bool const skip = cpc.skipVideo;
		for (int i = 1; i < CPC_FAST_FRAMES && fastTape && cpcTapeRuns(); i++) {
			cpc.skipVideo = true;
			cpcRunFrame();
		}
		cpc.skipVideo = skip;
		cpcRunFrame();
		// At once, so that no state is saved in between. Not with another disk in: what was done since would be lost
		if (cpcAskedForPlus() && cpcAuto && diskIn == startedDisk && diskSide == startedSide) {
			model = CPC_6128PLUS;
			start();
		}
		disksFrame(cpc.m.disk.motor);
		if (cpc.soundFrames) {
			audio_batch_cb(cpc.samples, (size_t) cpc.soundFrames);
		}
		if (cpc.skipVideo) {
			video_cb(NULL, CPC_WIDTH, CPC_HEIGHT, CPC_WIDTH * sizeof(uint16_t));
		} else {
			show(cpc.picture, CPC_WIDTH, CPC_WIDTH, CPC_HEIGHT);
		}
		return;
	}
	specRunFrame();
	for (int i = 1; i < FAST_FRAMES && fastTape && spec.m.tapePlaying && !spec.m.tapeByHand; i++) {
		specRunFrame();
	}
	disksFrame(spec.m.disk.motor);
	if (spec.soundFrames) {
		audio_batch_cb(spec.sound, (size_t) spec.soundFrames);
	}
	unsigned const width = SPEC_SCREEN_WIDTH + 2 * borderShown, height = SPEC_SCREEN_HEIGHT + 2 * borderRows();
	size_t const pitch = SPEC_WIDTH * sizeof(uint16_t);
	if (spec.skipVideo) {
		video_cb(NULL, width, height, pitch);
		return;
	}
	if (spec.isWide) {
		uint16_t* const dots = &spec.wide[((SPEC_BORDER - borderRows()) * SPEC_WIDTH + SPEC_BORDER - borderShown) * 2];
		show(dots, SPEC_WIDTH * 2, width * 2, height);
		return;
	}
	uint16_t* const shown = &spec.picture[(SPEC_BORDER - borderRows()) * SPEC_WIDTH + SPEC_BORDER - borderShown];
	show(shown, SPEC_WIDTH, width, height);
}

// --- Loading ---

static uint32_t crc(const uint8_t* data, size_t size) {
	return (uint32_t) crc32(crc32(0, NULL, 0), data, (uInt) size);
}

static uint8_t* fromArchive(const char* archive, const char* name, size_t* size) {
	char inner[4096];
	int const n = snprintf(inner, sizeof(inner), "%s#%s", archive, name);
	void* data = NULL;
	int64_t length = 0;
	if (n < 0 || (size_t) n >= sizeof(inner) || !file_archive_compressed_read(inner, &data, NULL, &length) || length <= 0) {
		free(data);
		return NULL;
	}
	*size = (size_t) length;
	return data;
}

// A file of the system folder, or one in a zip there: x1turbo.zip#kanji1.rom
static uint8_t* systemFile(const char* name, size_t* size) {
	const char* const inner = strchr(name, '#');
	const char* system = NULL;
	if (!inner) {
		return arqSystemFile(environ_cb, name, size);
	}
	if (!environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system) || !system) {
		return NULL;
	}
	char path[4096];
	int const n = snprintf(path, sizeof(path), "%s/%.*s", system, (int) (inner - name), name);
	struct stat s;
	return n < 0 || (size_t) n >= sizeof(path) || stat(path, &s) ? NULL : fromArchive(path, inner + 1, size);
}

// A ROM by its CRC-32 from the system folder: under the names it usually has, then any file there of its size
static bool findRom(uint32_t wanted, size_t length, uint8_t* out) {
	static const struct {
		uint32_t crc;
		const char* names[6];
	} known[] = {
		{ 0xDDEE531F, { "48.rom", "zx48.rom", "spectrum.rom", NULL } }, { 0xE76799D2, { "128-0.rom", "zx128_0.rom", NULL } },
		{ 0xB96A36BE, { "128-1.rom", "zx128_1.rom", NULL } }, { 0x5D2E8C66, { "plus2-0.rom", "zxp2_0.rom", NULL } },
		{ 0x98B1320B, { "plus2-1.rom", "zxp2_1.rom", NULL } }, { 0x17373DA2, { "plus3-0.rom", NULL } },
		{ 0xF1D1D99E, { "plus3-1.rom", NULL } }, { 0x3DBF351D, { "plus3-2.rom", NULL } }, { 0x04448EAA, { "plus3-3.rom", NULL } },
		{ 0x1FE22ECD, { "cpc_amsdos.rom", NULL } }, { 0x4B1DD6EB, { "zx81.rom", NULL } }, { 0x4C7FC597, { "zx80.rom", NULL } },
		{ 0xF1B5FA67, { "tc2048.rom", NULL } }, { 0xBF44EC3F, { "tc2068-0.rom", NULL } }, { 0xAE16233A, { "tc2068-1.rom", NULL } },
		{ 0x124AD9E0, { "128p-0.rom", "pentagon-0.rom", NULL } }, { 0x10751ABA, { "trdos.rom", "trd503.rom", NULL } },
		{ 0x7B28D9DE, { "ipl.x1", "iplrom.x1", "xmil/IPLROM.X1", NULL } }, { 0xE70011D3, { "iplrom.x1", "IPLROM.X1", "xmil/IPLROM.X1", NULL } },
		{ X1_BASIC, { "cz8cb01.2d", NULL } }, { X1_DB_BASIC, { "db-basic.2d", NULL } }, { X1_FONT, { "fnt0808.x1", "FNT0808.X1", "xmil/FNT0808.X1", NULL } },
		{ 0x84A47530, { "fnt0808_turbo.x1", "fnt0808.x1", "x1turbo.zip#fnt0808_turbo.x1", NULL } }, { 0x2E8B767C, { "iplrom.x1t", "IPLROM.X1T", "ipl.x1t", "x1turbo.zip#ipl.x1t", NULL } },
		{ 0x112F80A2, { "ipl.bin", NULL } }, { 0x8F9FB213, { "fnt0816.x1", "FNT0816.X1", "xmil/FNT0816.X1", NULL } }, { 0x34818D54, { "ank.fnt", NULL } },
		{ 0x3E39DE89, { "x1turbo.zip#kanji4.rom", "kanji4.rom", NULL } }, { 0xE710628A, { "x1turbo.zip#kanji2.rom", "kanji2.rom", NULL } }, { 0x8CAE13AE, { "x1turbo.zip#kanji3.rom", "kanji3.rom", NULL } }, { 0x5874F70B, { "x1turbo.zip#kanji1.rom", "kanji1.rom", NULL } },
		{ 0xA0FC0473, { "n88.rom", "N88.ROM", "quasi88/n88.rom", "pc8801mk2sr.zip#mk2sr_n88.rom", NULL } }, { 0x27E1857D, { "n80.rom", "N80.ROM", "quasi88/n80.rom", "pc8801mk2sr.zip#mk2sr_n80.rom", NULL } },
		{ 0x03CCE7B6, { "n80_2.rom", "N80_2.ROM", "quasi88/n80_2.rom", "pc8001mk2.zip#n80_2.rom", NULL } }, { 0xDCB71282, { "n80_2sr.rom", "pc8001mk2sr.zip#n80_2sr.rom", NULL } },
		{ 0xD99EF247, { "n80_3.rom", "N80_3.ROM", "quasi88/n80_3.rom", "pc8001mk2sr.zip#n80_3.rom", NULL } }, { 0xFE7059D5, { "fonthira.rom", "pc8001mk2sr.zip#fonthira.rom", NULL } },
		{ 0x710A63EC, { "n88_0.rom", "N88_0.ROM", "quasi88/n88_0.rom", "pc8801mk2sr.zip#mk2sr_n88_0.rom", NULL } }, { 0xC0BD2AA6, { "n88_1.rom", "N88_1.ROM", "quasi88/n88_1.rom", "pc8801mk2sr.zip#n88_1.rom", NULL } },
		{ 0xAF2B6EFA, { "n88_2.rom", "N88_2.ROM", "quasi88/n88_2.rom", "pc8801mk2sr.zip#n88_2.rom", NULL } }, { 0x7713C519, { "n88_3.rom", "N88_3.ROM", "quasi88/n88_3.rom", "pc8801mk2sr.zip#n88_3.rom", NULL } },
		{ 0x6178BD43, { "n88knj1.rom", "N88KNJ1.ROM", "quasi88/n88knj1.rom", "pc8801mk2sr.zip#kanji1.rom", NULL } }, { 0x154803CC, { "n88knj2.rom", "N88KNJ2.ROM", "quasi88/n88knj2.rom", "pc8801mk2sr.zip#kanji2.rom", NULL } },
		{ 0x2158D307, { "n88sub.rom", "N88SUB.ROM", "quasi88/n88sub.rom", "disk.rom", NULL } },
		{ 0xBD6EB062, { "n88jisho.rom", "N88JISHO.ROM", "jisyo.rom", "quasi88/n88jisho.rom", "pc8801mc.zip#mc_jisyo.rom", NULL } },
		{ 0x5C230221, { "cdbios.rom", "CDBIOS.ROM", "quasi88/cdbios.rom", "pc8801mc.zip#cdbios.rom", NULL } },
		{ 0x23C9E0D8, { "ym2608_adpcm_rom.bin", "ym2608.zip#ym2608_adpcm_rom.bin", "pc8801_23.zip#ym2608_adpcm_rom.bin", NULL } },
		{ 0xE535C25D, { "samcoupe.rom", "samcoupe.zip#rom30.z5", "mame/bios/samcoupe.zip#rom30.z5", NULL } }, { 0x0B7E3585, { "samcoupe.rom", "samcoupe.zip#rom31.z5", "mame/bios/samcoupe.zip#rom31.z5", NULL } },
		{ 0xA222ECF0, { "ma_disk.rom", "pc80s31k.zip#ma_disk.rom", "mame/bios/pc80s31k.zip#ma_disk.rom", NULL } }, { 0x2447516B, { "m2mr_disk.rom", "pc80s31k.zip#m2mr_disk.rom", "mame/bios/pc80s31k.zip#m2mr_disk.rom", NULL } },
	};
	for (size_t i = 0; i < sizeof(known) / sizeof(*known); i++) {
		for (int n = 0; known[i].crc == wanted && known[i].names[n]; n++) {
			size_t size = 0;
			uint8_t* const data = systemFile(known[i].names[n], &size);
			bool const good = data && size == length && crc(data, size) == wanted;
			if (good) {
				memcpy(out, data, length);
			}
			free(data);
			if (good) {
				return true;
			}
		}
	}
	const char* system = NULL;
	if (!environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system) || !system) {
		return false;
	}
	DIR* const folder = opendir(system);
	bool found = false;
	for (struct dirent* entry; folder && !found && (entry = readdir(folder));) {
		char path[4096];
		struct stat s;
		int const n = snprintf(path, sizeof(path), "%s/%s", system, entry->d_name);
		if (n < 0 || (size_t) n >= sizeof(path) || stat(path, &s) || !S_ISREG(s.st_mode) || (s.st_size != (off_t) length && s.st_size != 0x4000 && s.st_size != 0x6000 && s.st_size != 0x8000 && s.st_size != 0x10000)) {
			continue;
		}
		size_t size = 0;
		uint8_t* const data = arqReadFile(path, &size);
		// A model's ROMs may be one file
		for (size_t at = 0; data && !found && at + length <= size; at += length) {
			if (crc(data + at, length) == wanted) {
				memcpy(out, data + at, length);
				found = true;
			}
		}
		free(data);
	}
	if (folder) {
		closedir(folder);
	}
	return found;
}

// The cartridge that came with a Plus one, with its firmware and BASIC
static bool findPlusCartridge(void) {
	static const char* const names[] = { "cpc_plus.cpr", "cpc_plus.bin", "cpc_plus.rom", "cpcplus.cpr", "system.cpr", "sysuk.bin" };
	bool found = false;
	for (size_t i = 0; i < sizeof(names) / sizeof(*names) && !found; i++) {
		size_t size = 0;
		uint8_t* const data = arqSystemFile(environ_cb, names[i], &size);
		found = data && cpcInsertCartridge(data, size);
		free(data);
	}
	return found;
}

static bool findCpcRoms(unsigned wanted) {
	static const char* const names[CPC_MODELS] = { [CPC_464] = "464", [CPC_664] = "664", [CPC_6128] = "6128", [CPC_464DRIVE] = "464" };
	if (cpcIsPlus(wanted)) {
		if (gameIsPlus || findPlusCartridge()) {
			return true;
		}
		arqLoadError(environ_cb, log_cb, "arqZ80", "The Amstrad CPC Plus needs the cartridge it came with in the system folder (cpc_plus.cpr)");
		return false;
	}
	uint32_t crcs[3];
	unsigned const count = cpcRoms(wanted, crcs);
	for (unsigned i = 0; i < count; i++) {
		if (!findRom(crcs[i], 0x4000, cpc.rom[i])) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The Amstrad CPC %s needs %s%s%s in the system folder", names[wanted],
				i == 2 ? "its disk drive's ROM (cpc_amsdos" : "its ROM (cpc", i == 2 ? "" : names[wanted], ".rom)");
			return false;
		}
	}
	return true;
}

static enum X1Basic tapeBasic;
static struct ArqDisk* basicDisk;  // Sharp's BASIC, in the X1's drive for a tape that's in it

// A turbo's ROM and characters, and the kanji if they're there
static bool findTurboRoms(void) {
	static const uint32_t kanji[4] = { 0x3E39DE89, 0xE710628A, 0x8CAE13AE, 0x5874F70B };
	if (!(findRom(0x2E8B767C, 0x8000, x1.rom) || findRom(0x112F80A2, 0x8000, x1.rom)) ||
		!(findRom(0x8F9FB213, 0x1000, x1.tallFont) || findRom(0x34818D54, 0x1000, x1.tallFont)) ||
		!(findRom(X1_FONT, X1_FONT_SIZE, x1.font) || findRom(0x84A47530, X1_FONT_SIZE, x1.font))) {
		return false;
	}
	memset(x1.kanji, 0, sizeof(x1.kanji));
	for (size_t i = 0; i < 4; i++) {
		if (!findRom(kanji[i], 0x8000, &x1.kanji[i << 15]) && log_cb) {
			log_cb(RETRO_LOG_WARN, "arqZ80: the X1 turbo has no kanji without x1turbo.zip, or its kanji1.rom to kanji4.rom\n");
			break;
		}
	}
	return true;
}

static bool findX1Roms(void) {
	bool found = false;
	bool const z = optionIs(environ_cb, "arq_z80_x1_model", "turboz"), turbo = z || optionIs(environ_cb, "arq_z80_x1_model", "turbo");
	model = X1_PLAIN;
	if ((turbo || !optionIs(environ_cb, "arq_z80_x1_model", "x1")) && findTurboRoms()) {
		model = z ? X1_TURBO_Z : X1_TURBO;
		found = true;
	} else if (turbo) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The Sharp X1 turbo needs its ROM and characters in the system folder (iplrom.x1t, fnt0816.x1, fnt0808.x1)");
		return false;
	}
	for (unsigned i = 0; x1Roms[i] && !found; i++) {
		found = findRom(x1Roms[i], X1_ROM_SIZE, x1.rom);
	}
	if (!found || (model == X1_PLAIN && !findRom(X1_FONT, X1_FONT_SIZE, x1.font))) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The Sharp X1 needs its %s in the system folder (%s)", found ? "characters" : "ROM", found ? "fnt0808.x1" : "iplrom.x1");
		return false;
	}
	tapeBasic = gameIsTape ? x1TapeBasic(tapesIn()) : X1_NO_BASIC;
	if (tapeBasic) {
		bool const sharps = tapeBasic == X1_HU_BASIC;
		uint8_t* const image = malloc(X1_BASIC_SIZE);
		if (image && findRom(sharps ? X1_BASIC : X1_DB_BASIC, X1_BASIC_SIZE, image)) {
			basicDisk = arqDiskOpenSectors(image, X1_BASIC_SIZE, 2, 16, 1);
		}
		free(image);
		if (!basicDisk) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "This tape is a BASIC program, and needs %s in the system folder (%s)", sharps ? "Sharp's BASIC" : "dB-BASIC", sharps ? "cz8cb01.2d" : "db-basic.2d");
			return false;
		}
		x1InsertDisk(0, basicDisk);
		x1.drives.protect[0] = true;
	}
	return true;
}

// The archive in a path, which may have a file of it after a #; false when it has none
static bool archiveOf(const char* path, char* archive, size_t size) {
	const char* const hash = path_get_archive_delim(path);
	snprintf(archive, size, "%.*s", hash ? (int) (hash - path) : (int) strlen(path), path);
	if (hash && archiveIs(archive)) {
		return true;
	}
	snprintf(archive, size, "%s", path);
	return archiveIs(archive);
}

// A CD's image, or an archive with one in it
static bool isCdImage(const char* path) {
	char whole[4096];
	if (!archiveOf(path, whole, sizeof(whole))) {
		return !arqHasExtension(path, "m3u") && disksIs(path, CD_IMAGES);
	}
	struct string_list* const images = file_archive_get_file_list(whole, CD_IMAGES);
	bool const any = images && images->size;
	string_list_free(images);
	return any;
}

// The disc in an archive, read as the Archives option says; why not in error
static struct Disc* openCdArchive(const char* path, char* error, size_t size) {
	static const struct OptionChoice modes[] = { { "in_place", ARCHIVE_IN_PLACE }, { "ram", ARCHIVE_RAM }, { "ram_compressed", ARCHIVE_RAM_COMPRESSED },
		{ "storage", ARCHIVE_STORAGE } };
	enum ArchiveMode const mode = (enum ArchiveMode) optionChoice(environ_cb, "arq_z80_archives", modes, 4, ARCHIVE_IN_PLACE);
	const char* folder = NULL;
	if (mode == ARCHIVE_STORAGE && !environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &folder)) {
		folder = NULL;
	}
	discArchive = archiveOpen(path, mode, folder, error, size);
	if (!discArchive) {
		return NULL;
	}
	if (archiveMode(discArchive) != ARCHIVE_IN_PLACE) {
		char text[512];
		archiveDescribe(discArchive, text, sizeof(text));
		struct retro_message message = { text, 600 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
	}
	return discOpen(archiveImage(discArchive));
}

// The PC-88's CD-ROM: the game, or in a playlist, the first of it, with floppy disks after it. When there's one that can't be
// opened, error has why
static bool openCd(const char* path, char* error, size_t size) {
	char whole[4096];
	snprintf(whole, sizeof(whole), "%s", path);
	if (arqHasExtension(path, "m3u")) {
		size_t size = 0;
		char* const text = (char*) arqReadFile(path, &size);
		char line[2048] = "";
		for (const char* at = text; at && *at; at += strcspn(at, "\r\n"), at += strspn(at, "\r\n")) {
			at += !strncmp(at, "\xEF\xBB\xBF", 3) ? 3 : 0;
			if (*at != '#') {
				snprintf(line, sizeof(line), "%.*s", (int) strcspn(at, "|\r\n"), at);
				break;
			}
		}
		free(text);
		int const folder = path_is_absolute(line) ? 0 : (int) (path_basename(path) - path);
		int const n = snprintf(whole, sizeof(whole), "%.*s%s", folder, path, line);
		if (n < 0 || (size_t) n >= sizeof(whole)) {
			return false;
		}
	}
	if (!isCdImage(whole)) {
		return false;
	}
	snprintf(error, size, "The CD's image couldn't be read");
	char archive[4096];
	gameDisc = archiveOf(whole, archive, sizeof(archive)) ? openCdArchive(archive, error, size) : discOpen(whole);
	if (!gameDisc) {
		archiveClose(discArchive);
		discArchive = NULL;
	}
	return gameDisc;
}

static bool findSrRoms(void) {
	if (!findRom(0xFE7059D5, PC88_FONT_SIZE, pc88.hiragana)) {
		memcpy(pc88.hiragana, &pc88.kanji[0][0x1000], PC88_FONT_SIZE);
	}
	return findRom(0xD99EF247, PC88_SR_ROM_SIZE, pc88.srRom) && (findRom(0xDCB71282, PC88_ROM_SIZE, pc88.n80Rom) || findRom(0x03CCE7B6, PC88_ROM_SIZE, pc88.n80Rom));
}

static bool findPc88Roms(void) {
	static const uint32_t extensions[4] = { 0x710A63EC, 0xC0BD2AA6, 0xAF2B6EFA, 0x7713C519 };
	static const char* const names[] = { "n88.rom", "n88_0.rom", "n88_1.rom", "n88_2.rom", "n88_3.rom", "n88sub.rom", "n88knj1.rom" };
	unsigned found = 0;
	if (findRom(0xA0FC0473, PC88_ROM_SIZE, pc88.rom)) {
		found++;
		while (found < 5 && findRom(extensions[found - 1], sizeof(pc88.extensions[0]), pc88.extensions[found - 1])) {
			found++;
		}
		found += found == 5 && findRom(0x2158D307, PC88_SUB_ROM_SIZE, pc88.subRom);
		pc88.later = found == 6 && pc88Later && (findRom(0xA222ECF0, PC88_LATER_ROM_SIZE, pc88.subRom) || findRom(0x2447516B, PC88_LATER_ROM_SIZE, pc88.subRom));
		found += found == 6 && findRom(0x6178BD43, PC88_KANJI_SIZE, pc88.kanji[0]);
	}
	if (found < sizeof(names) / sizeof(*names)) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The PC-88 needs the ROMs of a PC-8801mkIISR in the system folder (%s)", names[found]);
		return false;
	}
	if (pc88Later && !pc88.later) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The PC-88's high-density drives need their ROM in the system folder (ma_disk.rom, or MAME's pc80s31k.zip)");
		return false;
	}
	memset(pc88.kanji[1], 0xFF, sizeof(pc88.kanji[1]));
	findRom(0x154803CC, PC88_KANJI_SIZE, pc88.kanji[1]);
	pc88.hasDictionary = findRom(0xBD6EB062, PC88_DICTIONARY_SIZE, pc88.dictionary);
	pc88.hasDrums = pc88Board != PC88_BOARD_NONE && findRom(0x23C9E0D8, OPNA_DRUMS, pc88.drums);
	if (gameDisc && !findRom(0x5C230221, PC88_CD_ROM_SIZE, pc88.cd.bios)) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The PC-88's CD-ROM drive needs its ROM in the system folder (cdbios.rom, or MAME's pc8801mc.zip)");
		return false;
	}
	if (!findRom(0x27E1857D, PC88_ROM_SIZE, pc88.nRom) && model == PC88_N) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The PC-88's N mode needs its ROM in the system folder (n80.rom)");
		return false;
	}
	if (model == PC88_N80 && !findRom(0x03CCE7B6, PC88_ROM_SIZE, pc88.n80Rom)) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The PC-88's N80 mode needs the PC-8001mkII's ROM in the system folder (n80_2.rom, or MAME's pc8001mk2.zip)");
		return false;
	}
	if (model == PC88_N80SR && !findSrRoms()) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "The PC-88's N80SR mode needs the PC-8001mkIISR's ROM in the system folder (n80_3.rom, or MAME's pc8001mk2sr.zip)");
		return false;
	}
	return true;
}

static bool findRoms(unsigned wanted) {
	if (isSam) {
		if (!findRom(0xE535C25D, SAM_ROM_SIZE, sam.rom) && !findRom(0x0B7E3585, SAM_ROM_SIZE, sam.rom)) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The SAM Coupé needs its ROM, version 3.0 or 3.1, in the system folder (samcoupe.rom, or MAME's samcoupe.zip)");
			return false;
		}
		return true;
	}
	if (isPc88) {
		return findPc88Roms();
	}
	if (isX1) {
		return findX1Roms();
	}
	if (isZx81) {
		size_t size;
		uint32_t const rom = zx81Rom(wanted, &size);
		if (!findRom(rom, size, zx81.rom)) {
			const char* const name = wanted == ZX_80 ? "80" : "81";
			arqLoadError(environ_cb, log_cb, "arqZ80", "The ZX%s needs its ROM in the system folder (zx%s.rom)", name, name);
			return false;
		}
		return true;
	}
	if (isCpc) {
		return findCpcRoms(wanted);
	}
	static const char* const names[SPEC_MODELS] = { "ZX Spectrum 16K", "ZX Spectrum 48K", "ZX Spectrum 128K", "ZX Spectrum +2",
		"ZX Spectrum +2A", "ZX Spectrum +3", "Timex TC2048", "Timex TC2068", "Timex TS2068", "Pentagon" };
	static const char* const files[SPEC_MODELS] = { "48.rom", "48.rom", "128-0.rom and 128-1.rom", "plus2-0.rom and plus2-1.rom",
		"plus3-0.rom to plus3-3.rom", "plus3-0.rom to plus3-3.rom", "tc2048.rom", "tc2068-0.rom and tc2068-1.rom", "tc2068-0.rom and tc2068-1.rom",
		"128p-0.rom, 128p-1.rom and trdos.rom" };
	uint32_t crcs[4];
	unsigned const count = specRoms(wanted, crcs);
	for (unsigned i = 0; i < count; i++) {
		if (!findRom(crcs[i], specHasDock(wanted) && i ? 0x2000 : 0x4000, spec.rom[i])) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The %s needs its ROM in the system folder (%s)", names[wanted], files[wanted]);
			return false;
		}
	}
	return true;
}

// The game's file and its name. A frontend may hand over a whole archive, or a file from one (archive#file).
// Some zips hold a system ROM with a tape: then the game is the tape, and a 48K's ROM says it's for a 48K.
static uint8_t* gameFile(const struct retro_game_info* game, char* name, size_t room, bool* with48k, size_t* size) {
	*with48k = false;
	const char* const path = game->path ? game->path : "";
	const char* const hash = path_get_archive_delim(path);
	char archive[4096];
	snprintf(archive, sizeof(archive), "%.*s", hash ? (int) (hash - path) : (int) strlen(path), path);
	if (path_is_compressed_file(archive)) {
		struct string_list* const list = file_archive_get_file_list(archive, "tap|tzx|cdt|wav|t88|cmt|n80|z80|sna|szx|dsk|mgt|ipf|trd|scl|d88|mfm|2d|rom|dck|cpr|bin|p|p81|81|o|80");
		const char* pick = NULL;
		for (size_t i = 0; list && i < list->size; i++) {
			const char* const file = list->elems[i].data;
			if (!arqHasExtension(file, "rom")) {
				pick = !pick || arqHasExtension(pick, "rom") ? file : pick;
				continue;
			}
			size_t romSize = 0;
			uint8_t* const rom = fromArchive(archive, file, &romSize);
			*with48k |= rom && romSize == 0x4000 && crc(rom, romSize) == 0xDDEE531F;
			free(rom);
			pick = pick ? pick : file;
		}
		// The one the frontend picked, unless that's a ROM and there's a game
		if (hash && !(arqHasExtension(hash + 1, "rom") && pick && !arqHasExtension(pick, "rom"))) {
			pick = hash + 1;
		}
		uint8_t* data = pick ? fromArchive(archive, pick, size) : NULL;
		snprintf(name, room, "%s", pick ? path_basename(pick) : "");
		// A ZX81's program can be on several tapes, characters before the game: after the first come the rest, as on one
		bool after = false;
		for (size_t i = 0; data && list && i < list->size && arqHasExtension(pick, "tzx"); i++) {
			const char* const file = list->elems[i].data;
			if (!after || !arqHasExtension(file, "tzx")) {
				after |= !strcmp(file, pick);
				continue;
			}
			size_t more = 0;
			uint8_t* const next = fromArchive(archive, file, &more);
			uint8_t* const both = next ? realloc(data, *size + more) : NULL;
			if (both) {
				data = both;
				memcpy(data + *size, next, more);
				*size += more;
			}
			free(next);
		}
		if (list) {
			string_list_free(list);
		}
		return data;
	}
	snprintf(name, room, "%s", path_basename(path));
	if (game->data && game->size) {
		uint8_t* const data = malloc(game->size);
		if (data) {
			memcpy(data, game->data, game->size);
			*size = game->size;
		}
		return data;
	}
	return arqReadFile(path, size);
}

// A playlist's ZX81 or ZX80 tapes, which play one after another as if on one. Returns the model, or -1 when its first isn't one
static int openZx81Playlist(const char* path) {
	if (optionIs(environ_cb, "arq_z80_computer", "spectrum") || optionIs(environ_cb, "arq_z80_computer", "cpc")) {
		return -1;
	}
	size_t size = 0;
	char* const text = (char*) arqReadFile(path, &size);
	int found = -1;
	for (const char* at = text; at && *at; at += strcspn(at, "\r\n"), at += strspn(at, "\r\n")) {
		at += !strncmp(at, "\xEF\xBB\xBF", 3) ? 3 : 0;
		int const length = (int) strcspn(at, "|\r\n");
		if (!length || *at == '#') {
			continue;
		}
		char line[2048], whole[4096], name[1024];
		snprintf(line, sizeof(line), "%.*s", length, at);
		int const folder = path_is_absolute(line) ? 0 : (int) (path_basename(path) - path);
		int const n = snprintf(whole, sizeof(whole), "%.*s%s", folder, path, line);
		if (n < 0 || (size_t) n >= sizeof(whole)) {
			continue;
		}
		struct retro_game_info const file = { .path = whole };
		bool with48k;
		size_t tapeSize = 0;
		uint8_t* const tape = gameFile(&file, name, sizeof(name), &with48k, &tapeSize);
		bool const good = tape && (arqHasExtension(name, "tzx") || arqHasExtension(name, "p") || arqHasExtension(name, "p81") || arqHasExtension(name, "81") || arqHasExtension(name, "o") || arqHasExtension(name, "80"));
		if (found >= 0) {
			if (good) {
				zx81AddTape(tape, tapeSize, name);
			}
		} else if (tape) {
			found = good ? zx81InsertTape(tape, tapeSize, name) : -1;
		}
		free(tape);
		if (found < 0) {
			break;
		}
	}
	free(text);
	return found;
}

// --- Disks ---

static void insertDisk(struct ArqDisk* disk, unsigned side) {
	diskIn = disk;
	diskSide = side;
	if (isSam) {
		samInsertDisk(0, disk);
	} else if (isPc88) {
		pc88InsertDisk(0, disk);
	} else if (isX1) {
		x1InsertDisk(0, disk);
	} else if (isCpc) {
		cpcInsertDisk(0, disk, side);
	} else {
		specInsertDisk(0, disk, side);
	}
}

// A formatted disk with nothing on it, as a .dsk: 40 tracks of nine sectors, all E5. The +3's sectors are numbered
// from 1, those of the CPC's data disks from C1
enum { BLANK_TRACKS = 40, BLANK_TRACK = 0x100 + 9 * 512, BLANK_SIZE = 0x100 + BLANK_TRACKS * BLANK_TRACK };

enum { TRD_TRACK = 16 * 256, TRD_SIZE = 160 * TRD_TRACK, TRD_INFO = 0x800 };

static uint8_t* blankDisk(void) {
	if (isBeta) {
		// TR-DOS's: 80 tracks, both sides, all free but the first
		uint8_t* const image = calloc(1, TRD_SIZE);
		if (image) {
			uint8_t* const info = image + TRD_INFO;
			info[0xE2] = 1;
			info[0xE3] = 0x16;
			info[0xE5] = 2544 & 0xFF;
			info[0xE6] = 2544 >> 8;
			info[0xE7] = 16;
			memset(info + 0xEA, ' ', 9);
			memset(info + 0xF5, ' ', 8);
		}
		return image;
	}
	uint8_t* const image = calloc(1, BLANK_SIZE);
	if (!image) {
		return NULL;
	}
	memcpy(image, "MV - CPCEMU Disk-File\r\nDisk-Info\r\n", 34);
	image[0x30] = BLANK_TRACKS;
	image[0x31] = 1;
	image[0x32] = BLANK_TRACK & 0xFF;
	image[0x33] = BLANK_TRACK >> 8;
	for (unsigned t = 0; t < BLANK_TRACKS; t++) {
		uint8_t* const track = image + 0x100 + t * BLANK_TRACK;
		memcpy(track, "Track-Info\r\n", 12);
		track[0x10] = (uint8_t) t;
		track[0x14] = 2;
		track[0x15] = 9;
		track[0x16] = 0x4E;
		track[0x17] = 0xE5;
		for (unsigned s = 0; s < 9; s++) {
			uint8_t* const id = track + 0x18 + 8 * s;
			id[0] = (uint8_t) t;
			id[2] = (uint8_t) (s + (isCpc ? 0xC1 : 1));
			id[3] = 2;
		}
		memset(track + 0x100, 0xE5, 9 * 512);
	}
	return image;
}

// The X1's: a .2d says nothing of itself, and a blank one is 40 tracks of 16 sectors on both sides
enum { X1_BLANK = 40 * 2 * 16 * 256 };
// A high-density one is a .d88 with 77 tracks of 26 on both sides
enum { D88_HEAD = 0x2B0, D88_KIND = 0x1B, D88_SIZE = 0x1C, D88_TRACKS = 0x20, D88_HIGH = 0x20, HIGH_TRACKS = 77 * 2, HIGH_SECTORS = 26, HIGH_SECTOR = 16 + 256 };
enum { HIGH_BLANK = D88_HEAD + HIGH_TRACKS * HIGH_SECTORS * HIGH_SECTOR };

static void put32(uint8_t* p, uint32_t value) {
	for (int i = 0; i < 4; i++) {
		p[i] = (uint8_t) (value >> 8 * i);
	}
}

// The PC-88's: 40 tracks of 16 on both sides
enum { LOW_TRACKS = 40 * 2, LOW_SECTORS = 16, LOW_BLANK = D88_HEAD + LOW_TRACKS * LOW_SECTORS * HIGH_SECTOR };

static uint8_t* blankD88(bool high) {
	unsigned const tracks = high ? HIGH_TRACKS : LOW_TRACKS, sectors = high ? HIGH_SECTORS : LOW_SECTORS;
	uint32_t const size = high ? HIGH_BLANK : LOW_BLANK;
	uint8_t* const image = calloc(1, size);
	if (!image) {
		return NULL;
	}
	image[D88_KIND] = high ? D88_HIGH : 0;
	put32(image + D88_SIZE, size);
	for (unsigned t = 0; t < tracks; t++) {
		uint32_t const at = D88_HEAD + t * sectors * HIGH_SECTOR;
		put32(image + D88_TRACKS + t * 4, at);
		for (unsigned s = 0; s < sectors; s++) {
			// Its ID, how many the track has, and its size
			uint8_t* const sector = image + at + s * HIGH_SECTOR;
			sector[0] = (uint8_t) (t >> 1), sector[1] = t & 1, sector[2] = (uint8_t) (s + 1), sector[3] = 1;
			sector[4] = (uint8_t) sectors;
			sector[15] = 256 >> 8;
			memset(sector + 16, 0xE5, 256);
		}
	}
	return image;
}

static struct ArqDisk* openX1Disk(const uint8_t* data, size_t size, const char* name) {
	// (And one that's named .d88, but hasn't its size where a .d88 has)
	bool const sectors = size == X1_BLANK && (data[28] | data[29] << 8 | data[30] << 16 | (uint32_t) data[31] << 24) != size;
	return arqHasExtension(name, "2d") || sectors ? arqDiskOpenSectors(data, size, 2, 16, 1) : arqDiskOpenHigh(data, size);
}

static size_t x1ChangesMost(const struct ArqDisk* disk, unsigned cylinders, unsigned heads) {
	return arqDiskChangesMost(disk, arqDiskHigh(disk) ? X1_CYLINDERS_HIGH : cylinders, heads);
}

static void insertX1Disk(unsigned drive, struct ArqDisk* disk) {
	x1InsertDisk(drive, disk);
}

static unsigned x1Starts(struct ArqDisk* disk, const char* name) {
	return d88StartsNamed(disk, COMPUTER_X1, name);
}

static bool openX1DisksWith(const struct retro_game_info* game, uint8_t* blank, size_t blankSize) {
	static const struct DisksKind kind = {
		openX1Disk, arqDiskClose, arqDiskChanged, arqDiskChangesSize, x1ChangesMost, arqDiskChangesSave, arqDiskChangesLoad,
	};
	struct DisksGame const how = {
		.extensions = "d88|mfm|2d", .cylinders = X1_CYLINDERS, .heads = 2, .insert = insertDisk, .blank = blank, .blankSize = blank ? blankSize : 0,
		.kind = &kind, .more = 1, .insertMore = insertX1Disk, .starts = x1Starts,
	};
	isCpc = isBeta = isPc88 = false;
	isX1 = true;  // (which insertDisk goes by)
	isX1 = disksOpen(environ_cb, log_cb, game, &how);
	free(blank);
	if (isX1) {
		readDrive2();
	}
	return isX1;
}

static bool openX1Disks(const struct retro_game_info* game) {
	uint8_t* const blank = malloc(X1_BLANK);
	if (blank) {
		memset(blank, 0xE5, X1_BLANK);
	}
	bool const good = openX1DisksWith(game, blank, X1_BLANK);
	if (good && x1.drives.disk[0] && arqDiskHigh(x1.drives.disk[0])) {
		// Again, with a blank disk of its own kind
		disksForget();
		return openX1DisksWith(game, blankD88(true), HIGH_BLANK);
	}
	return good;
}

static struct ArqDisk* openPc88Disk(const uint8_t* data, size_t size, const char* name) {
	(void) name;
	return arqDiskOpenHigh(data, size);
}

static size_t pc88ChangesMost(const struct ArqDisk* disk, unsigned cylinders, unsigned heads) {
	return arqDiskChangesMost(disk, pc88Later ? PC88_CYLINDERS_LATER : cylinders, heads);
}

static unsigned pc88Starts(struct ArqDisk* disk, const char* name) {
	return d88StartsNamed(disk, COMPUTER_PC88, name);
}

static bool openPc88DisksWith(const struct retro_game_info* game) {
	static const struct DisksKind kind = {
		openPc88Disk, arqDiskClose, arqDiskChanged, arqDiskChangesSize, pc88ChangesMost, arqDiskChangesSave, arqDiskChangesLoad,
	};
	uint8_t* const blank = blankD88(pc88Later);
	struct DisksGame const how = {
		.extensions = "d88|mfm", .cylinders = PC88_CYLINDERS, .heads = 2, .insert = insertDisk, .blank = blank, .blankSize = !blank ? 0 : pc88Later ? HIGH_BLANK : LOW_BLANK,
		.kind = &kind, .more = 1, .insertMore = pc88InsertDisk, .starts = pc88Starts,
		.blanks = gameDisc ? 2 : 1, .blankAlone = gameDisc && discAlone, .others = CD_IMAGES,
	};
	isCpc = isBeta = isX1 = false;
	isPc88 = true;  // (which insertDisk goes by)
	isPc88 = disksOpen(environ_cb, log_cb, game, &how);
	free(blank);
	if (isPc88) {
		readDrive2();
	}
	return isPc88;
}

static bool openPc88Disks(const struct retro_game_info* game) {
	static const struct OptionChoice drives[] = { { "auto", -1 }, { "2d", 0 }, { "2hd", 1 } };
	int const which = optionChoice(environ_cb, "arq_z80_pc88_drives", drives, 3, -1);
	pc88Later = which == 1;
	bool const good = openPc88DisksWith(game);
	if (good && which < 0 && pc88.drives.disk[0] && arqDiskHigh(pc88.drives.disk[0])) {
		// Again, for the later drives
		pc88Later = true;
		disksForget();
		return openPc88DisksWith(game);
	}
	return good;
}

// The SAM Coupé's: 80 tracks of ten sectors on both sides, which a .mgt and most .dsk files hold side by side
enum { SAM_TRACKS = 80, SAM_SECTORS = 10, SAM_DISK = SAM_TRACKS * 2 * SAM_SECTORS * 512 };

static struct ArqDisk* openSamDisk(const uint8_t* data, size_t size, const char* name) {
	(void) name;
	return size == SAM_DISK ? arqDiskOpenSectors(data, size, 2, SAM_SECTORS, 2) : arqDiskOpen(data, size);
}

static unsigned samStarts(struct ArqDisk* disk, const char* name) {
	(void) name;
	return diskStartsSam(disk);
}

static bool openSamDisks(const struct retro_game_info* game) {
	static const struct DisksKind kind = {
		openSamDisk, arqDiskClose, arqDiskChanged, arqDiskChangesSize, arqDiskChangesMost, arqDiskChangesSave, arqDiskChangesLoad,
	};
	uint8_t* const blank = calloc(1, SAM_DISK);   // (its directory is empty)
	struct DisksGame const how = {
		.extensions = "dsk|mgt", .cylinders = SAM_CYLINDERS, .heads = 2, .insert = insertDisk, .blank = blank, .blankSize = blank ? SAM_DISK : 0,
		.kind = &kind, .more = 1, .insertMore = samInsertDisk, .starts = samStarts,
	};
	isCpc = isBeta = isX1 = isPc88 = false;
	isSam = true;  // (which insertDisk goes by)
	isSam = disksOpen(environ_cb, log_cb, game, &how);
	free(blank);
	if (isSam) {
		readDrive2();
	}
	return isSam;
}

// The X1 and the PC-88 share .d88 images, and .mfm
static bool openD88(const struct retro_game_info* game) {
	static const struct OptionChoice computers[] = { { "x1", COMPUTER_X1 }, { "pc88", COMPUTER_PC88 } };
	int computer = optionChoice(environ_cb, "arq_z80_computer", computers, 2, COMPUTER_UNKNOWN);
	computer = computer == COMPUTER_UNKNOWN && game->path ? (int) computerOfPath(game->path) : computer;
	if (computer == COMPUTER_PC88) {
		return openPc88Disks(game);
	}
	bool const good = openX1Disks(game);
	if (good && computer != COMPUTER_X1 && diskIn && !d88Starts(diskIn, COMPUTER_X1)) {
		// (No disk of it starts an X1. One that's only for its BASIC is still an X1's if it's a .2d, which the PC-88 has none of)
		disksForget();
		return openPc88Disks(game) || openX1Disks(game);
	}
	return good;
}

// The CPC's drive and the +3's are for 3" disks: 40 tracks and a few more, and one head. A disk with more tracks was made on a drive that
// people added, of 80, and one with both sides too on one with two heads
enum { SMALL_CYLINDERS = 42, WIDE_CYLINDERS = 84 };

// What a wide disk's save state takes more than one from before it had its drive, which still loads
static size_t wideMore;

static void fitDrive(bool wide, bool both) {
	cpc.drives.cylinders = spec.drives.cylinders = wide ? WIDE_CYLINDERS : SMALL_CYLINDERS;
	cpc.drives.heads[0] = spec.drives.heads[0] = both ? 2 : 1;
}

// It has something on that side past where the small drive's head goes. (An image may only say it has as many tracks)
static bool isWide(struct ArqDisk* disk, unsigned head) {
	for (unsigned c = SMALL_CYLINDERS; head < arqDiskHeads(disk) && c < arqDiskCylinders(disk); c++) {
		const struct ArqDiskTrack* const track = arqDiskTrack(disk, c, head);
		for (uint32_t i = 0; i < track->count / 8; i++) {
			if (!track->weak || track->weak[i] != 0xFF) {
				return true;
			}
		}
	}
	return false;
}

static bool openDisksHere(const struct retro_game_info* game) {
	uint8_t* const blank = blankDisk();
	struct DisksGame how = {
		.extensions = isBeta ? "trd|scl" : "dsk|ipf|trd|scl", .cylinders = isBeta ? spec.betaDrives.cylinders : SMALL_CYLINDERS,
		.heads = isBeta ? 2 : 1, .turns = !isBeta, .insert = insertDisk,
		.blank = blank, .blankSize = !blank ? 0 : isBeta ? TRD_SIZE : BLANK_SIZE,
	};
	fitDrive(false, false);
	wideMore = 0;
	bool good = disksOpen(environ_cb, log_cb, game, &how);
	if (good && !isBeta && diskIn && isWide(diskIn, 0)) {
		bool const both = isWide(diskIn, 1);
		size_t const small = disksStateSize();
		disksForget();
		fitDrive(true, both);
		how.cylinders = WIDE_CYLINDERS;
		how.heads = both ? 2 : 1;
		how.turns = !both;
		good = disksOpen(environ_cb, log_cb, game, &how);
		wideMore = good && disksStateSize() > small ? disksStateSize() - small : 0;
	}
	free(blank);
	return good;
}

// The game's disks, on the computer they're for
static bool openDisks(const struct retro_game_info* game) {
	static const struct OptionChoice computers[] = { { "auto", COMPUTER_UNKNOWN }, { "spectrum", COMPUTER_SPECTRUM }, { "cpc", COMPUTER_CPC }, { "x1", COMPUTER_X1 }, { "pc88", COMPUTER_PC88 }, { "sam", COMPUTER_SAM } };
	int computer = optionChoice(environ_cb, "arq_z80_computer", computers, 6, COMPUTER_UNKNOWN);
	computer = computer == COMPUTER_UNKNOWN ? (int) computerOfPath(game->path ? game->path : "") : computer;
	isCpc = computer == COMPUTER_CPC;
	isBeta = false;
	if (computer == COMPUTER_X1 || computer == COMPUTER_PC88) {
		return openD88(game);
	}
	if (computer == COMPUTER_SAM) {
		return openSamDisks(game);
	}
	if (!openDisksHere(game)) {
		// (only a SAM Coupé's says nothing of itself)
		return openSamDisks(game) || openD88(game);
	}
	if (computer == COMPUTER_UNKNOWN && diskIn && diskStartsSam(diskIn)) {
		disksForget();
		return openSamDisks(game);
	}
	// (A .2d in a playlist has opened as sectors alone, 80 tracks of 4K, which no other machine here has)
	if (diskIn && (arqDiskKind(diskIn) == ARQ_DISK_D88 || arqDiskKind(diskIn) == ARQ_DISK_MFM || (arqDiskKind(diskIn) == ARQ_DISK_SECTORS && arqDiskHeads(diskIn) * arqDiskCylinders(diskIn) == 80))) {
		disksForget();
		return openD88(game);
	}
	if (diskIn && arqDiskKind(diskIn) == ARQ_DISK_TRD) {
		// Again, for the Beta Disk's drive
		disksForget();
		isCpc = false;
		isBeta = true;
		return openDisksHere(game);
	}
	if (computer == COMPUTER_UNKNOWN && diskIn && computerOfDisk(diskIn, diskSide) == COMPUTER_CPC) {
		// Again, with its own blank disk
		disksForget();
		isCpc = true;
		return openDisksHere(game);
	}
	return true;
}

// --- Tapes ---

static void insertTape(struct ArqTape* tape) {
	if (isSam) {
		samInsertTape(tape);
		return;
	}
	if (isPc88 || (tape && tape->serial)) {
		pc88InsertTape(tape);
		return;
	}
	x1InsertTape(tape);
	if (isX1 || (tape && tape->samples)) {
		return;
	}
	if (isCpc) {
		cpcInsertTape(tape);
		return;
	}
	specInsertTape(tape);
	spec.otherTapes = tapesCount() > 1;
	gameIn48 = tape && specTapeIn48(tape, tapesName(tapesSave()));
}

static void insertBlankTape(struct ArqTapeRecord* record, struct ArqTape* tape, bool grew) {
	if (isX1) {
		if (!grew) {   // (the deck reads what's recorded as it is)
			x1InsertBlank(record);
		}
	} else if (grew) {
		pc88TapeGrew(tape);
	} else {
		pc88InsertBlank(record, tape);
	}
}

// Whether a recording is taken for the X1's: it says nothing of its computer itself
static bool samplesAreX1(const char* path) {
	static const char* const others[] = { "spectrum", "cpc", "zx81", "zx80", "pc88", "sam" };
	for (size_t i = 0; i < sizeof(others) / sizeof(*others); i++) {
		if (optionIs(environ_cb, "arq_z80_computer", others[i])) {
			return false;
		}
	}
	enum Computer const folder = computerOfPath(path ? path : "");
	return optionIs(environ_cb, "arq_z80_computer", "x1") || folder == COMPUTER_UNKNOWN || folder == COMPUTER_X1;
}

static bool openTapes(const struct retro_game_info* game) {
	struct TapesGame const how = { "tap|tzx|cdt|wav|t88|cmt", NULL, insertTape, insertBlankTape, samplesAreX1(game->path) ? X1_RECORD_HZ : 0 };
	return tapesOpen(environ_cb, game, &how);
}

// The model for a tape, and whether it's for the CPC. A .cdt is that one's own, but the same file as a .tzx
static int tapeModel(const struct retro_game_info* game, const struct ArqTape* tape, const char* name) {
	const char* const path = game->path ? game->path : "";
	if (tape && tape->serial) {
		isPc88 = true;
		return PC88_V2;
	}
	if (tape && tape->samples) {
		isX1 = true;
		return X1_PLAIN;
	}
	if (optionIs(environ_cb, "arq_z80_computer", "sam") || (samTapeIs(tape) && !optionIs(environ_cb, "arq_z80_computer", "spectrum") && !optionIs(environ_cb, "arq_z80_computer", "cpc"))) {
		isSam = true;
		return X1_PLAIN;
	}
	isCpc = !optionIs(environ_cb, "arq_z80_computer", "spectrum") && (arqHasExtension(name, "cdt") ||
		optionIs(environ_cb, "arq_z80_computer", "cpc") || computerOfPath(path) == COMPUTER_CPC);
	int const timex = specTimexNamed(path);
	return timex >= 0 ? timex : (int) specTapeModel(tape, name);
}

static bool startCpc(void) {
	startedDisk = diskIn;
	startedSide = diskSide;
	static const struct OptionChoice types[] = { { "0", 0 }, { "1", 1 }, { "2", 2 }, { "4", 4 } };
	cpcPower(model, (unsigned) optionChoice(environ_cb, "arq_z80_cpc_crtc", types, 4, 0));
	if ((diskIn || cpc.tapeFile) && !optionIs(environ_cb, "arq_z80_autostart", "disabled")) {
		cpcStartMedia();
		while (cpc.m.typing) {
			memset(cpc.keys, 0, sizeof(cpc.keys));
			cpcRunFrame();
		}
	}
	return true;
}

static bool startZx81(void) {
	zx81Power(model, optionIs(environ_cb, "arq_z80_zx81_ram", "1k") ? 0x400 : 0x4000);
	if (!optionIs(environ_cb, "arq_z80_autostart", "disabled")) {
		zx81StartTape();
		while (zx81Starts()) {
			memset(zx81.keys, 0, sizeof(zx81.keys));
			zx81RunFrame();
		}
	}
	return true;
}

// The X1's clock and the PC-88's have a battery, and are at the time here when it's switched on
static void setClock(void) {
	time_t const now = time(NULL);
	struct tm const* const t = localtime(&now);
	if (!t || t->tm_year < 80) {
		return;
	}
	unsigned const years = (unsigned) t->tm_year - 80;
	uint32_t const day = years * 365 + (years + 3) / 4 + (uint32_t) t->tm_yday;
	(isPc88 ? pc88SetTime : x1SetTime)(day * 86400 + (uint32_t) (t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec));
}

// The Spectrum's RAM where RetroAchievements' map of it has each bank: 5 and 2 where the Z80 has them,
// 0 at C000, and the others in order past its 64 KB (rcheevos' consoleinfo.c). Without this map an
// achievement would read the banks in number order, and find the screen nowhere near.
static void setSpectrumMap(void) {
	static const uint8_t banks[8] = { 5, 2, 0, 1, 3, 4, 6, 7 };
	static struct retro_memory_descriptor descriptors[8];
	static struct retro_memory_map map = { descriptors, 8 };
	for (int i = 0; i < 8; i++) {
		descriptors[i] = (struct retro_memory_descriptor) { RETRO_MEMDESC_SYSTEM_RAM, spec.m.ram[banks[i]], 0, (size_t) (i + 1) * 0x4000, 0, 0, 0x4000, NULL };
	}
	environ_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);
}

// The machine switched on, and the game in it started
// --- MIDI, the SAM Coupé's sockets ---

static struct retro_midi_interface midi;
static uint64_t midiLast;   // when the last byte was sent
static uint16_t midiUsed;   // the channels something was sent on
static bool midiSent;

static void midiSend(uint8_t byte, uint64_t clock) {
	if (midi.output_enabled && midi.output_enabled()) {
		uint64_t const since = clock > midiLast ? clock - midiLast : 0;
		midi.write(byte, since > SAM_HZ ? 1000000 : (uint32_t) (since * 1000000 / SAM_HZ));
		midiUsed |= byte >= 0x80 && byte < 0xF0 ? (uint16_t) (1u << (byte & 15)) : 0;
		midiSent = true;
	}
	midiLast = clock;
}

static bool midiTake(uint8_t* byte) {
	return midi.input_enabled && midi.input_enabled() && midi.read(byte);
}

static void midiFlush(void) {
	if (midiSent) {
		midi.flush();
	}
	midiSent = false;
}

// The notes that still sound end
static void midiSilence(void) {
	for (unsigned n = 0; n < 16; n++) {
		if (midiUsed >> n & 1 && midi.output_enabled()) {
			midi.write((uint8_t) (0xB0 | n), 0), midi.write(123, 0), midi.write(0, 0);
			midiSent = true;
		}
	}
	midiFlush();
	midiUsed = 0;
}

static bool start(void) {
	quiet = 0;
	midiSilence();
	if (isSam) {
		if (!environ_cb(RETRO_ENVIRONMENT_GET_MIDI_INTERFACE, &midi) || !midi.write || !midi.read || !midi.flush) {
			memset(&midi, 0, sizeof(midi));
		}
		sam.midiSend = midiSend;
		sam.midiTake = midiTake;
		midiLast = 0;
		samPower(model);
		if ((gameIsDisk || gameIsTape) && !optionIs(environ_cb, "arq_z80_autostart", "disabled")) {
			// Its test of the memory isn't waited for
			(gameIsTape ? samStartTape : samStartDisk)();
			while (sam.m.starting) {
				memset(sam.keys, 0, sizeof(sam.keys));
				samRunFrame();
			}
		}
		return true;
	}
	if (isPc88) {
		static const struct OptionChoice modes[] = { { "auto", -1 }, { "v2", PC88_V2 }, { "v1h", PC88_V1H }, { "v1s", PC88_V1S }, { "n", PC88_N }, { "n80", PC88_N80 }, { "n80sr", PC88_N80SR } };
		int const mode = optionChoice(environ_cb, "arq_z80_pc88_mode", modes, 7, -1);
		pc88Auto = mode < 0;
		// (Tapes are from before V2, and say which BASIC they're for)
		enum Pc88Script const script = gameIsTape ? pc88TapeKind(tapesIn()) : PC88_SCRIPT_NONE;
		int const disk = gameIsDisk && !gameDisc && mode < 0 ? pc88DiskWants(diskIn) : -1;
		bool const wantsN = script == PC88_SCRIPT_N_BASIC || script == PC88_SCRIPT_N_MONITOR ||
			(disk == PC88_N && findRom(0x27E1857D, PC88_ROM_SIZE, pc88.nRom));
		bool const mk2 = gameIsTape && mode < 0 && pc88TapeWantsN80(tapesIn()) && findRom(0x03CCE7B6, PC88_ROM_SIZE, pc88.n80Rom);
		model = (unsigned) (gameIsMemory ? PC88_N : mode >= 0 ? mode : pc88Found >= 0 ? pc88Found : mk2 ? PC88_N80 : disk == PC88_N80SR && findSrRoms() ? PC88_N80SR : wantsN ? PC88_N : gameIsTape ? PC88_V1S : PC88_V2);
		if (!findPc88Roms()) {
			return false;
		}
		uint8_t switches[PC88_SWITCHES];
		memcpy(switches, pc88.cd.s.switches, sizeof(switches));
		pc88Power(model, pc88Monitor, !optionIs(environ_cb, "arq_z80_pc88_speed", "4") && (gameDisc || optionIs(environ_cb, "arq_z80_pc88_speed", "8")), pc88Board);
		if (loaded) {
			memcpy(pc88.cd.s.switches, switches, sizeof(switches));   // (a battery keeps them)
		}
		setClock();
		if (gameIsTape && wantsN == (model >= PC88_N) && !optionIs(environ_cb, "arq_z80_autostart", "disabled")) {
			pc88StartTape(script);
		}
		return !gameIsMemory || pc88LoadMemory(gameData, gameSize);
	}
	if (isX1) {
		x1Power(model);
		setClock();
		if (basicDisk) {
			x1StartBasic(tapeBasic);
		}
		return true;
	}
	if (isZx81) {
		return startZx81();
	}
	if (isCpc) {
		return startCpc();
	}
	specPower(model);
	if (spec.tapeFile) {
		specRewindTape();
	}
	if (!gameData && !gameIsDisk && !gameIsTape) {
		return true;
	}
	if (gameIsDock) {
		return true;
	}
	if (gameIsCartridge) {
		memset(spec.rom[0], 0xFF, sizeof(spec.rom[0]));
		memcpy(spec.rom[0], gameData, gameSize < 0x4000 ? gameSize : 0x4000);
		return true;
	}
	if (!gameIsTape && !gameIsDisk) {
		return specSnapshot(gameData, gameSize);
	}
	if (!optionIs(environ_cb, "arq_z80_autostart", "disabled")) {
		// The computer's start and the typing aren't waited for
		specLoadTape(gameIn48);
		while (fastTape && spec.m.typing) {
			memset(spec.keys, 0, sizeof(spec.keys));
			specRunFrame();
		}
	}
	return true;
}

void retro_reset(void) {
	if (loaded) {
		bool const was = pc88Tall();
		// The disk stays where it stopped. A game's check that needs some luck with that would else fail at each restart
		uint32_t* const angle = isCpc ? &cpc.m.disk.angle : &spec.m.disk.angle;
		uint32_t const at = *angle;
		start();
		*angle = at;
		monitorChanged ^= isPc88 && pc88Tall() != was;
	}
}

bool retro_load_game(const struct retro_game_info* game) {
	enum retro_pixel_format format = RETRO_PIXEL_FORMAT_RGB565;
	if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
		return false;
	}
	optionsForget();
	isCpc = isZx81 = isX1 = isPc88 = isSam = false;
	pc88Found = -1;
	monitorChanged = false;
	pc88Monitor = !optionIs(environ_cb, "arq_z80_pc88_monitor", "15");
	static const struct OptionChoice boards[] = { { "ym2203", PC88_BOARD_NONE }, { "ym2608", PC88_BOARD_INSIDE }, { "card", PC88_BOARD_CARD } };
	pc88Board = (enum Pc88Board) optionChoice(environ_cb, "arq_z80_pc88_sound", boards, 3, PC88_BOARD_CARD);
	static const struct OptionChoice cards[] = { { "none", 0 }, { "128", 4 }, { "512", 16 }, { "1024", 32 }, { "2048", 64 } };
	pc88.cardBanks = (unsigned) optionChoice(environ_cb, "arq_z80_pc88_memory", cards, 5, 0);
	pc88Later = false;
	pc88.drives = (struct Upd765Drives) { .heads = { 2, 2 }, .cylinders = PC88_CYLINDERS, .four = true, .clock = 4000000 };
	for (unsigned i = 0; i < 128; i++) {
		// Two bits of each colour, and a third that all of them share
		unsigned const half = i >> 3 & 1, b = (i >> 3 & 2) << 1 | (i & 1) << 1 | half, red = (i >> 5 & 1) << 2 | (i & 2) | half, g = (i >> 6 & 1) << 2 | (i >> 1 & 2) | half;
		sam.palette[i] = (uint16_t) (red * 31 / 7 << 11 | g * 63 / 7 << 5 | b * 31 / 7);
	}
	for (unsigned i = 0; i < 8; i++) {
		x1.palette[i] = (uint16_t) ((i & 2 ? 0xF800 : 0) | (i & 4 ? 0x07E0 : 0) | (i & 1 ? 0x001F : 0));
	}
	x1.drives = (struct Wd179xDrives) { .heads = { 2, 2 }, .cylinders = X1_CYLINDERS, .kind = WD179X_2793 };
	zx81.paper = 0xFFFF;
	zx81.ink = 0;
	for (unsigned i = 0; i < 32; i++) {
		static const uint8_t five[3] = { 0, 16, 31 }, six[3] = { 0, 32, 63 };
		uint8_t c[3];
		cpcColour(i, c);
		cpc.palette[i] = (uint16_t) (five[c[0]] << 11 | six[c[1]] << 5 | five[c[2]]);
	}
	for (int i = 0; i < 16; i++) {
		// The colours' bits are green, red and blue
		unsigned const v = i & 8 ? 0xFF : 0xD7;
		spec.palette[i] = (uint16_t) ((i & 2 ? v >> 3 << 11 : 0) | (i & 4 ? v >> 2 << 5 : 0) | (i & 1 ? v >> 3 : 0));
	}
	static const struct OptionChoice models[] = {
		{ "auto", -1 }, { "16k", SPEC_16K }, { "48k", SPEC_48K }, { "128k", SPEC_128K }, { "plus2", SPEC_PLUS2 },
		{ "plus2a", SPEC_PLUS2A }, { "plus3", SPEC_PLUS3 }, { "tc2048", SPEC_TC2048 }, { "tc2068", SPEC_TC2068 }, { "ts2068", SPEC_TS2068 },
		{ "pentagon", SPEC_PENTAGON },
	};
	int const wanted = optionChoice(environ_cb, "arq_z80_spec_model", models, 11, -1);
	int best = SPEC_128K;
	gameIsTape = gameIsDisk = gameIsMemory = gameIsCartridge = gameIsDock = gameIsPlus = cpcAuto = false;
	specInsertDock(NULL, 0);
	fitDrive(false, false);
	wideMore = 0;
	spec.drives.clock = 4000000;
	spec.betaDrives = (struct Wd179xDrives) { .heads = { 2, 0 }, .cylinders = 84, .kind = WD179X_2793, .alwaysReady = true };
	isBeta = false;
	cpc.drives.clock = 4000000;
	memset(cpc.analogue, 32, sizeof(cpc.analogue));
	char cdError[512] = "";
	bool const isCd = game && game->path && openCd(game->path, cdError, sizeof(cdError));
	if (!isCd && cdError[0]) {
		arqLoadError(environ_cb, log_cb, "arqZ80", "%s", cdError);
		return false;
	}
	if (isCd) {
		pc88Board = PC88_BOARD_INSIDE;
		pc88.cardBanks = pc88.cardBanks ? pc88.cardBanks : 4;
	}
	struct Pc88Disc const inDrive = isCd ? pc88DiscOf(gameDisc) : (struct Pc88Disc) { 0 };
	pc88.cd.fitted = isCd;
	pc88.cd.volume = 100;
	pc88CdInsert(isCd ? &inDrive : NULL);
	bool const isPlaylist = game && arqHasExtension(game->path ? game->path : "", "m3u");
	if (isCd) {
		best = PC88_V2;
		// Floppy disks come with it in a playlist or its archive
		discAlone = !arqHasExtension(game->path, "m3u") && !discArchive;
		struct retro_game_info const files = { .path = game->path };
		gameIsDisk = openPc88Disks(&files);
		if (!gameIsDisk) {
			// (or not)
			discAlone = true;
			gameIsDisk = openPc88Disks(&files);
		}
		isPc88 = true;
	} else if (isPlaylist && (best = openZx81Playlist(game->path)) >= 0) {
		isZx81 = true;
	} else if (isPlaylist && openTapes(game)) {
		gameIsTape = true;
		best = tapeModel(game, tapesIn(), tapesName(0));
	} else if (isPlaylist) {
		gameIsDisk = true;
		gameIn48 = false;
		best = SPEC_PLUS3;
		if (!openDisks(game)) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The playlist has no disks or tapes in it");
			retro_unload_game();
			return false;
		}
		best = isX1 || isPc88 || isSam ? X1_PLAIN : isBeta ? SPEC_PENTAGON : best;
	} else if (game) {
		char name[1024];
		bool with48k;
		gameData = gameFile(game, name, sizeof(name), &with48k, &gameSize);
		if (!gameData) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The game's file couldn't be read");
			return false;
		}
		// A cartridge's bytes alone are a CPC Plus's or a Timex's, which says in its second byte where it goes
		const char* const from = game->path ? game->path : "";
		bool const isTimex = arqHasExtension(name, "bin") && computerOfPath(from) != COMPUTER_CPC &&
			(specTimexNamed(from) >= 0 || (gameSize >= 0x2000 && gameSize <= 0x10000 && gameData[0] <= 2 && (gameData[1] == 1 || gameData[1] == 2)));
		// (Some .cpr files are called .dsk)
		bool const isCpr = gameSize > 12 && !memcmp(gameData, "RIFF", 4) && !memcmp(gameData + 8, "AMS!", 4);
		if (isCpr || ((arqHasExtension(name, "cpr") || arqHasExtension(name, "bin")) && !isTimex)) {
			gameIsPlus = isCpc = cpcInsertCartridge(gameData, gameSize);
			best = gameIsPlus ? CPC_6128PLUS : -1;
		} else if (arqHasExtension(name, "dck") || isTimex) {
			gameIsDock = specInsertDock(gameData, gameSize);
			best = gameIsDock ? SPEC_TS2068 : -1;
		} else if (arqHasExtension(name, "rom")) {
			gameIsCartridge = true;
			best = SPEC_48K;
		} else if (arqHasExtension(name, "z80") || arqHasExtension(name, "sna") || arqHasExtension(name, "szx")) {
			best = specSnapshotModel(gameData, gameSize);
			// Without a Pentagon's ROMs a 128K runs what uses only its memory and sound
			best = best == SPEC_PENTAGON && !(findRom(0x124AD9E0, 0x4000, spec.rom[0]) && findRom(0x10751ABA, 0x4000, spec.rom[2])) ? SPEC_128K : best;
		} else if (arqHasExtension(name, "dsk") || arqHasExtension(name, "mgt") || arqHasExtension(name, "ipf") || arqHasExtension(name, "trd") || arqHasExtension(name, "scl")) {
			gameIsDisk = true;
			gameIn48 = false;
			best = !openDisks(game) ? -1 : isBeta ? SPEC_PENTAGON : SPEC_PLUS3;
		} else if (arqHasExtension(name, "n80")) {
			isPc88 = gameIsMemory = true;
			best = PC88_N;
		} else if (arqHasExtension(name, "d88") || arqHasExtension(name, "mfm") || arqHasExtension(name, "2d")) {
			gameIsDisk = true;
			best = openD88(game) ? X1_PLAIN : -1;
		} else if (!optionIs(environ_cb, "arq_z80_computer", "spectrum") && !optionIs(environ_cb, "arq_z80_computer", "cpc") &&
			!arqHasExtension(name, "tap") && !arqHasExtension(name, "wav") && !arqHasExtension(name, "cdt") && !arqHasExtension(name, "t88") && !arqHasExtension(name, "cmt") && (best = zx81InsertTape(gameData, gameSize, name)) >= 0) {
			isZx81 = true;
		} else {
			struct retro_game_info const file = { .path = name, .data = gameData, .size = gameSize };
			gameIsTape = openTapes(game) || openTapes(&file);
			best = !gameIsTape ? -1 : tapeModel(game, tapesIn(), tapesName(0));
			best = best >= 0 && !isCpc && with48k ? SPEC_48K : best;
		}
		if (best < 0) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "This isn't a file for a computer arqZ80 has");
			retro_unload_game();
			return false;
		}
	}
	// Only a +3 and a Pentagon have a disk drive, each its own kind. A snapshot of a 128K's memory doesn't fit in a 48K, nor the other way round
	model = wanted >= 0 && !gameIsDisk && (gameIsTape || !game || gameIsDock || specHas128((unsigned) wanted) == specHas128((unsigned) best)) ? (unsigned) wanted : (unsigned) best;
	model = gameIsDock && !specHasDock(model) ? SPEC_TS2068 : model;
	static const struct OptionChoice cpcModels[] = { { "auto", CPC_MODELS }, { "464", CPC_464 }, { "664", CPC_664 }, { "6128", CPC_6128 },
		{ "464plus", CPC_464PLUS }, { "6128plus", CPC_6128PLUS }, { "gx4000", CPC_GX4000 } };
	if (!game && optionIs(environ_cb, "arq_z80_computer", "cpc")) {
		isCpc = true;
	}
	if (!game && (optionIs(environ_cb, "arq_z80_computer", "zx81") || optionIs(environ_cb, "arq_z80_computer", "zx80"))) {
		isZx81 = true;
		best = optionIs(environ_cb, "arq_z80_computer", "zx80") ? ZX_80 : ZX_81;
	}
	if (!game && optionIs(environ_cb, "arq_z80_computer", "x1")) {
		isX1 = true;
		best = X1_PLAIN;
	}
	if (!game && optionIs(environ_cb, "arq_z80_computer", "pc88")) {
		isPc88 = true;
		best = PC88_V2;
	}
	isSam |= !game && optionIs(environ_cb, "arq_z80_computer", "sam");
	if (isZx81 || isX1 || isPc88) {
		model = (unsigned) best;
	}
	if (isSam) {
		model = optionIs(environ_cb, "arq_z80_sam_memory", "256k") ? 16 : optionIs(environ_cb, "arq_z80_sam_memory", "1536k") ? SAM_PAGES + SAM_PACK : SAM_PAGES;  // (pages of 16K)
	}
	if (isCpc) {
		model = (unsigned) optionChoice(environ_cb, "arq_z80_cpc_model", cpcModels, 7, CPC_MODELS);
		cpcAuto = model == CPC_MODELS && (gameIsDisk || gameIsTape) && !optionIs(environ_cb, "arq_z80_autostart", "disabled") && findPlusCartridge();
		model = model == CPC_MODELS ? CPC_6128 : model;
		// A disk needs a drive
		model = gameIsDisk && !cpcHasDisk(model) ? (cpcIsPlus(model) ? CPC_6128PLUS : CPC_464DRIVE) : model;
		model = gameIsPlus && !cpcIsPlus(model) ? CPC_6128PLUS : model;
		// A console with no keyboard only plays cartridges
		model = !gameIsPlus && model == CPC_GX4000 ? CPC_6128PLUS : model;
	}
	readOptions();
	specInsertTape(NULL);
	cpcInsertTape(NULL);
	pc88InsertTape(NULL);
	samInsertTape(NULL);
	if (gameIsTape) {
		insertTape(tapesIn());
	}
	if (!findRoms(model) || !start()) {
		retro_unload_game();
		return false;
	}
	loaded = true;
	if (!isCpc && !isZx81 && !isX1 && !isPc88 && !isSam) {
		setSpectrumMap();
	}
	giveInputs();
	showOptions();
	return true;
}

bool retro_load_game_special(unsigned type, const struct retro_game_info* info, size_t num) {
	(void) type;
	(void) info;
	(void) num;
	return false;
}

void retro_unload_game(void) {
	midiSilence();
	cheatsClear();
	tapesClose();
	specInsertTape(NULL);
	cpcInsertTape(NULL);
	pc88InsertTape(NULL);
	samInsertTape(NULL);
	zx81InsertTape(NULL, 0, "");
	disksClose();
	if (gameDisc) {
		pc88CdInsert(NULL);
		pc88.cd.fitted = false;
		discClose(gameDisc);
		gameDisc = NULL;
		archiveClose(discArchive);
		discArchive = NULL;
	}
	diskIn = NULL;
	if (basicDisk) {
		x1InsertDisk(0, NULL);
		arqDiskClose(basicDisk);
		basicDisk = NULL;
	}
	free(gameData);
	gameData = NULL;
	gameSize = 0;
	gameIsTape = gameIsDisk = gameIsMemory = gameIsCartridge = gameIsDock = gameIsPlus = cpcAuto = false;
	specInsertDock(NULL, 0);
	loaded = false;
	oskUse(NULL, 0);
}

unsigned retro_get_region(void) {
	return isPc88 || isX1 || (!isCpc && !isZx81 && model == SPEC_TS2068) ? RETRO_REGION_NTSC : RETRO_REGION_PAL;
}

// The machine's own state, at the start of a save state; all have their model in it
static void* machine(size_t* size) {
	*size = isSam ? samStateSize() : isPc88 ? pc88StateSize(pc88Board) : isX1 ? x1StateSize(model) : isZx81 ? sizeof(zx81.m) : isCpc ? sizeof(cpc.m) : sizeof(spec.m);
	return isSam ? (void*) &sam.m : isPc88 ? (void*) &pc88.m : isX1 ? (void*) &x1.m : isZx81 ? (void*) &zx81.m : isCpc ? (void*) &cpc.m : (void*) &spec.m;
}

// The PC-88's memory card, which isn't in its own state
static size_t cardSize(void) {
	return isPc88 ? pc88.cardBanks * (size_t) PC88_CARD_BANK : 0;
}

// And its CD-ROM drive, for a game on one
static size_t driveSize(void) {
	return isPc88 && pc88.cd.fitted ? sizeof(pc88.cd.s) : 0;
}

static bool severalTapes(void) {
	return tapesCount() > 1 || tapesRecordSize();
}

size_t retro_serialize_size(void) {
	size_t size;
	machine(&size);
	// (and which tape is in, for a game with several)
	return loaded ? size + OSK_STATE_SIZE + disksStateSize() + tapesRecordSize() + cardSize() + driveSize() + severalTapes() : 0;
}

bool retro_serialize(void* data, size_t size) {
	if (!loaded || size < retro_serialize_size()) {
		return false;
	}
	size_t own;
	const void* const m = machine(&own);
	memcpy(data, m, own);
	oskSave((uint8_t*) data + own);
	uint8_t* const after = (uint8_t*) data + own + OSK_STATE_SIZE + disksStateSize();
	tapesRecordSave(after);
	memcpy(after + tapesRecordSize(), pc88.card, cardSize());
	memcpy(after + tapesRecordSize() + cardSize(), &pc88.cd.s, driveSize());
	if (severalTapes()) {
		((uint8_t*) data)[retro_serialize_size() - 1] = tapesSave();
	}
	return disksSave((uint8_t*) data + own + OSK_STATE_SIZE);
}

bool retro_unserialize(const void* data, size_t size) {
	uint32_t from;
	size_t const whole = retro_serialize_size(), less = size < whole ? wideMore : 0;
	if (!loaded || size < whole - less) {
		return false;
	}
	size_t const disksSize = disksStateSize() - less;
	size_t own;
	void* const m = machine(&own);
	if (isPc88) {
		memcpy(&from, (const uint8_t*) data + offsetof(struct Pc88State, board), sizeof(from));
		if (from != pc88Board) {
			return false;
		}
	}
	memcpy(&from, (const uint8_t*) data + (isSam ? offsetof(struct SamState, pages) : isPc88 ? offsetof(struct Pc88State, mode) : isX1 ? offsetof(struct X1State, model) : isZx81 ? offsetof(struct Zx81State, model) : isCpc ? offsetof(struct CpcState, model) : offsetof(struct SpecState, model)), sizeof(from));
	if (isPc88 && pc88Auto && (from == PC88_V2 || from == PC88_V1S)) {
		pc88Found = (int) from;
		model = from;
	}
	if (isCpc && cpcAuto && (from == CPC_6128 || from == CPC_6128PLUS)) {
		model = from;
	}
	if (from != model) {
		return false;
	}
	if (!disksLoad((const uint8_t*) data + own + OSK_STATE_SIZE, disksSize) ||
		!tapesRecordLoad((const uint8_t*) data + own + OSK_STATE_SIZE + disksSize) || (severalTapes() && !tapesLoad(((const uint8_t*) data)[whole - less - 1]))) {
		return false;
	}
	memcpy(m, data, own);
	memcpy(pc88.card, (const uint8_t*) data + own + OSK_STATE_SIZE + disksSize + tapesRecordSize(), cardSize());
	memcpy(&pc88.cd.s, (const uint8_t*) data + own + OSK_STATE_SIZE + disksSize + tapesRecordSize() + cardSize(), driveSize());
	oskLoad((const uint8_t*) data + own, OSK_STATE_SIZE);
	return isSam ? samLoaded(model) : isPc88 ? pc88Loaded(model, pc88Monitor) : isX1 ? x1Loaded(model) : isZx81 ? zx81Loaded(model) : isCpc ? cpcLoaded(model) : specLoaded(model);
}

enum Computer coreComputer(void) {
	return !loaded ? COMPUTER_UNKNOWN : isSam ? COMPUTER_SAM : isPc88 ? COMPUTER_PC88 : isX1 ? COMPUTER_X1 : isZx81 ? COMPUTER_ZX81 : isCpc ? COMPUTER_CPC : COMPUTER_SPECTRUM;
}

void* retro_get_memory_data(unsigned id) {
	// (the memory switches that a CD-ROM's computer keeps with a battery)
	if (loaded && id == RETRO_MEMORY_SAVE_RAM) {
		return isPc88 && pc88.cd.fitted ? pc88.cd.s.switches : NULL;
	}
	// (the PC-88's text has 4 KB of its own, which RetroAchievements has after the 64)
	if (loaded && id == RETRO_MEMORY_VIDEO_RAM) {
		return isPc88 ? pc88.m.fast : NULL;
	}
	return !loaded || id != RETRO_MEMORY_SYSTEM_RAM ? NULL : isSam ? (void*) sam.m.ram : isPc88 ? (void*) pc88.m.ram : isX1 ? (void*) x1.m.ram : isZx81 ? (void*) zx81.m.ram : isCpc ? (void*) cpc.m.ram : (void*) spec.m.ram;
}

size_t retro_get_memory_size(unsigned id) {
	if (loaded && id == RETRO_MEMORY_SAVE_RAM) {
		return isPc88 && pc88.cd.fitted ? PC88_SWITCHES : 0;
	}
	if (loaded && id == RETRO_MEMORY_VIDEO_RAM) {
		return isPc88 ? sizeof(pc88.m.fast) : 0;
	}
	return !loaded || id != RETRO_MEMORY_SYSTEM_RAM ? 0 : isSam ? model * (size_t) SAM_PAGE : isPc88 ? sizeof(pc88.m.ram) : isX1 ? sizeof(x1.m.ram) : isZx81 ? zx81.m.ramSize : isCpc ? sizeof(cpc.m.ram) : sizeof(spec.m.ram);
}

void retro_cheat_reset(void) {
	cheatsOff();
}

void retro_cheat_set(unsigned index, bool enabled, const char* code) {
	if (!cheatsSet(index, enabled, code)) {
		struct retro_message message = { "arqZ80: a cheat code wasn't understood (POKE 35136,0 or 8940:00)", 240 };
		environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &message);
	}
}
