/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "libretro.h"
#include "disks.h"
#include "files.h"
#include "keys.h"
#include "options.h"
#include "osk.h"
#include "spectrum/spectrum.h"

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

// arqZ80 as a libretro core. The machine here so far is the ZX Spectrum (src/spectrum).

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_log_printf_t log_cb;

static bool loaded;
static unsigned model;
static uint8_t* gameData;      // the game's file, kept to start it again
static size_t gameSize;
static bool gameIsTape, gameIsDisk, gameIsCartridge, gameIn48;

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

// The pad's buttons that press keys: their option, and the key they have until the player picks another. The
// numbers are what menus ask for most ("1 keyboard, 2 Kempston, 0 start").
static const struct {
	unsigned id;
	const char* option;
	const char* label;
	int key;
} keyButtons[] = {
	{ RETRO_DEVICE_ID_JOYPAD_A, "arq_z80_spec_key_a", "A", SPEC_SPACE },
	{ RETRO_DEVICE_ID_JOYPAD_X, "arq_z80_spec_key_x", "X", SPEC_0 },
	{ RETRO_DEVICE_ID_JOYPAD_Y, "arq_z80_spec_key_y", "Y", SPEC_S },
	{ RETRO_DEVICE_ID_JOYPAD_START, "arq_z80_spec_key_start", "Start", SPEC_ENTER },
	{ RETRO_DEVICE_ID_JOYPAD_L, "arq_z80_spec_key_l", "L", SPEC_1 },
	{ RETRO_DEVICE_ID_JOYPAD_R, "arq_z80_spec_key_r", "R", SPEC_2 },
	{ RETRO_DEVICE_ID_JOYPAD_L2, "arq_z80_spec_key_l2", "L2", SPEC_3 },
	{ RETRO_DEVICE_ID_JOYPAD_R2, "arq_z80_spec_key_r2", "R2", SPEC_4 },
	{ RETRO_DEVICE_ID_JOYPAD_L3, "arq_z80_spec_key_l3", "L3", SPEC_5 },
	{ RETRO_DEVICE_ID_JOYPAD_R3, "arq_z80_spec_key_r3", "R3", SPEC_P },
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
#define KEY_OPTION(button, name, key) { "arq_z80_spec_key_" button, name " Button's Key", name " Button", \
	"The Spectrum key this button of pad 1 presses.", NULL, "input_keys", { { NULL, NULL } }, key }

static struct retro_core_option_v2_definition optionDefinitions[] = {
	{ "arq_z80_spec_model", "Spectrum Model", "Model",
		"Auto: the model a game's name or its code asks for, or its snapshot was made on; a disk is for the +3. Each needs its ROMs in the "
		"system folder. Applies on Restart.",
		NULL, "system",
		{ { "auto", "Auto" }, { "16k", "16K" }, { "48k", "48K" }, { "128k", "128K" }, { "plus2", "+2" }, { "plus2a", "+2A" }, { "plus3", "+3" }, { NULL, NULL } }, "auto" },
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
	{ "arq_z80_spec_tape_sound", "Tape Sound", NULL, "Hear the tape while it plays.", NULL, "audio", SWITCH, "disabled" },
	{ "arq_z80_spec_joystick1", "Pad 1 Joystick", NULL,
		"The joystick pad 1 is. Most games ask which one you have when they start.",
		NULL, "input", JOYSTICKS, "kempston" },
	{ "arq_z80_spec_joystick2", "Pad 2 Joystick", NULL, "The joystick pad 2 is.", NULL, "input", JOYSTICKS, "sinclair2" },
	{ "arq_z80_osk", "On-Screen Keyboard", NULL,
		"Select opens a keyboard over the picture. The D-pad moves, B presses a key, Y holds it down (for the shifts), "
		"and L and R turn to the tape's buttons.",
		NULL, "input", SWITCH, "enabled" },
	KEY_OPTION("a", "A", "Space"), KEY_OPTION("x", "X", "0"), KEY_OPTION("y", "Y", "S"), KEY_OPTION("start", "Start", "Enter"),
	KEY_OPTION("l", "L", "1"), KEY_OPTION("r", "R", "2"), KEY_OPTION("l2", "L2", "3"), KEY_OPTION("r2", "R2", "4"),
	KEY_OPTION("l3", "L3", "5"), KEY_OPTION("r3", "R3", "P"),
	{ "arq_z80_autostart", "Start Tapes and Disks", NULL,
		"Load a tape or disk as soon as the computer starts. Off: type the command yourself. Applies on Restart.",
		NULL, "media", SWITCH, "enabled" },
	{ "arq_z80_tape_loading", "Tape Loading", NULL,
		"Fast: blocks for the computer's own loader load at once, and the rest play several times faster. Real Time: as "
		"long as the tape took.",
		NULL, "media", { { "fast", "Fast" }, { "real", "Real Time" }, { NULL, NULL } }, "fast" },
	{ "arq_z80_channel_selection", "Channel Selection", NULL, "Show a switch for each sound channel.", NULL, "advanced", SWITCH, "disabled" },
	{ "arq_z80_channel_spec_beeper", "Beeper", NULL, "The Spectrum's speaker.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_spec_a", "AY Channel A", NULL, "The 128K's first music channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_spec_b", "AY Channel B", NULL, "The 128K's second music channel.", NULL, "advanced", SWITCH, "enabled" },
	{ "arq_z80_channel_spec_c", "AY Channel C", NULL, "The 128K's third music channel.", NULL, "advanced", SWITCH, "enabled" },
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
	bool const has128 = !loaded || specHas128(model);
	for (const struct retro_core_option_v2_definition* d = optionDefinitions; d->key; d++) {
		bool show = strncmp(d->key, "arq_z80_channel_spec_", 21) || channels;
		if (!has128 && (!strcmp(d->key, "arq_z80_spec_stereo") || !strcmp(d->key, "arq_z80_channel_spec_a") ||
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
static int joystick[2];
static int buttonKey[KEY_BUTTONS];
static bool oskWanted, fastTape;

static unsigned borderRows(void) {
	return borderShown == 32 ? 24 : borderShown;
}

static void geometry(struct retro_game_geometry* g) {
	g->base_width = SPEC_SCREEN_WIDTH + 2 * borderShown;
	g->base_height = SPEC_SCREEN_HEIGHT + 2 * borderRows();
	g->max_width = SPEC_WIDTH;
	g->max_height = SPEC_HEIGHT;
	// The ULA's pixels come at 7 MHz; a PAL picture's would be square at 7.375 MHz
	g->aspect_ratio = (float) g->base_width / (float) g->base_height * 7.375f / 7.0f;
}

static void giveInputs(void);

static void readOptions(void) {
	static const struct OptionChoice borders[] = { { "full", 48 }, { "small", 32 }, { "none", 0 } };
	unsigned const border = (unsigned) optionChoice(environ_cb, "arq_z80_spec_border", borders, 3, 32);
	if (border != borderShown) {
		borderShown = border;
		struct retro_game_geometry g;
		geometry(&g);
		if (loaded) {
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
	for (int i = 0; i < KEY_BUTTONS; i++) {
		buttonKey[i] = keysOption(environ_cb, keyButtons[i].option, keyNames, keyButtons[i].key);
	}
	oskWanted = !optionIs(environ_cb, "arq_z80_osk", "disabled");
	static const char* const channels[4] = { "a", "b", "c", "beeper" };
	spec.muted = 0;
	for (int i = 0; i < 4; i++) {
		char key[40];
		snprintf(key, sizeof(key), "arq_z80_channel_spec_%s", channels[i]);
		if (optionIs(environ_cb, "arq_z80_channel_selection", "enabled") && optionIs(environ_cb, key, "disabled")) {
			spec.muted |= (uint8_t) (1u << i);
		}
	}
	if (loaded) {
		giveInputs();
	}
}

void retro_set_environment(retro_environment_t cb) {
	environ_cb = cb;
	arqVfsSetup(cb);
	bool noGame = true;
	cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &noGame);
	static const struct retro_controller_description pads[] = { { "Joystick", RETRO_DEVICE_JOYPAD } };
	static const struct retro_controller_info info[] = { { pads, 1 }, { pads, 1 }, { NULL, 0 } };
	cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, (void*) info);
	keysOptions(optionDefinitions, "arq_z80_spec_key_", keyNames);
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
	info->library_version = "0.1";
	info->valid_extensions = "tap|tzx|z80|sna|dsk|ipf|m3u|rom";
	info->need_fullpath = false;
	info->block_extract = false;
}

void retro_get_system_av_info(struct retro_system_av_info* info) {
	memset(info, 0, sizeof(*info));
	geometry(&info->geometry);
	info->timing.fps = (double) specHz(model) / specFrameClocks(model);
	info->timing.sample_rate = SPEC_RATE;
}

void retro_set_controller_port_device(unsigned port, unsigned device) {
	(void) port;
	(void) device;
}

// --- Input ---

// The rubber keyboard's four rows of ten; its key's legends in BASIC aren't on it
enum { TARGET_KEY, TARGET_TAPE };
enum { TAPE_PLAY, TAPE_STOP, TAPE_REWIND };
#define K(label, row, x, width, key) { label, row, x, width, TARGET_KEY, key }
static const struct OskKey keyboardKeys[] = {
	K("1", 0, 0, 2, SPEC_1), K("2", 0, 2, 2, SPEC_2), K("3", 0, 4, 2, SPEC_3), K("4", 0, 6, 2, SPEC_4), K("5", 0, 8, 2, SPEC_5),
	K("6", 0, 10, 2, SPEC_6), K("7", 0, 12, 2, SPEC_7), K("8", 0, 14, 2, SPEC_8), K("9", 0, 16, 2, SPEC_9), K("0", 0, 18, 2, SPEC_0),
	K("Q", 1, 1, 2, SPEC_Q), K("W", 1, 3, 2, SPEC_W), K("E", 1, 5, 2, SPEC_E), K("R", 1, 7, 2, SPEC_R), K("T", 1, 9, 2, SPEC_T),
	K("Y", 1, 11, 2, SPEC_Y), K("U", 1, 13, 2, SPEC_U), K("I", 1, 15, 2, SPEC_I), K("O", 1, 17, 2, SPEC_O), K("P", 1, 19, 2, SPEC_P),
	K("A", 2, 1, 2, SPEC_A), K("S", 2, 3, 2, SPEC_S), K("D", 2, 5, 2, SPEC_D), K("F", 2, 7, 2, SPEC_F), K("G", 2, 9, 2, SPEC_G),
	K("H", 2, 11, 2, SPEC_H), K("J", 2, 13, 2, SPEC_J), K("K", 2, 15, 2, SPEC_K), K("L", 2, 17, 2, SPEC_L), K("ENTER", 2, 19, 3, SPEC_ENTER),
	K("CAPS", 3, 0, 3, SPEC_CAPS), K("Z", 3, 3, 2, SPEC_Z), K("X", 3, 5, 2, SPEC_X), K("C", 3, 7, 2, SPEC_C), K("V", 3, 9, 2, SPEC_V),
	K("B", 3, 11, 2, SPEC_B), K("N", 3, 13, 2, SPEC_N), K("M", 3, 15, 2, SPEC_M), K("SYM", 3, 17, 2, SPEC_SYMBOL),
	K("SPACE", 3, 19, 3, SPEC_SPACE),
};
static const struct OskKey tapeKeys[] = {
	{ "PLAY", 0, 0, 4, TARGET_TAPE, TAPE_PLAY }, { "STOP", 0, 4, 4, TARGET_TAPE, TAPE_STOP },
	{ "REWIND", 0, 8, 4, TARGET_TAPE, TAPE_REWIND },
};
static const struct OskPage keyboardPage = { "KEYBOARD", keyboardKeys, sizeof(keyboardKeys) / sizeof(*keyboardKeys) };
static const struct OskPage tapePage = { "TAPE", tapeKeys, sizeof(tapeKeys) / sizeof(*tapeKeys) };

static void giveInputs(void) {
	const struct OskPage* const pages[2] = { &keyboardPage, &tapePage };
	oskUse(pages, !loaded || !oskWanted ? 0 : spec.tapeFile ? 2 : 1);
	static const struct {
		unsigned id;
		const char* name;
	} stick[] = {
		{ RETRO_DEVICE_ID_JOYPAD_UP, "Joystick Up" }, { RETRO_DEVICE_ID_JOYPAD_DOWN, "Joystick Down" },
		{ RETRO_DEVICE_ID_JOYPAD_LEFT, "Joystick Left" }, { RETRO_DEVICE_ID_JOYPAD_RIGHT, "Joystick Right" },
		{ RETRO_DEVICE_ID_JOYPAD_B, "Joystick Fire" },
	};
	static struct retro_input_descriptor list[2 * 5 + KEY_BUTTONS + 4];
	static char names[KEY_BUTTONS][24];
	unsigned n = 0;
	for (unsigned port = 0; port < 2; port++) {
		for (unsigned i = 0; i < 5; i++) {
			list[n++] = (struct retro_input_descriptor) { port, RETRO_DEVICE_JOYPAD, 0, stick[i].id, stick[i].name };
		}
	}
	for (int i = 0; i < KEY_BUTTONS; i++) {
		for (const struct KeysName* k = keyNames; k->name; k++) {
			if (k->key == buttonKey[i]) {
				snprintf(names[i], sizeof(names[i]), "Key: %s", k->name);
				list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_JOYPAD, 0, keyButtons[i].id, names[i] };
			}
		}
	}
	if (oskHas()) {
		list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "On-Screen Keyboard" };
	}
	list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Joystick" };
	list[n++] = (struct retro_input_descriptor) { 0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Joystick" };
	list[n] = (struct retro_input_descriptor) { 0, 0, 0, 0, NULL };
	environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, list);
}

static void pressKey(int key) {
	specKey((unsigned) key);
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

static bool button(unsigned port, unsigned id) {
	return input_state_cb(port, RETRO_DEVICE_JOYPAD, 0, id) != 0;
}

// A pad's directions and fire, as the Kempston's bits
static unsigned stickBits(unsigned port) {
	int const x = input_state_cb(port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X);
	int const y = input_state_cb(port, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y);
	return (button(port, RETRO_DEVICE_ID_JOYPAD_RIGHT) || x > 0x4000 ? SPEC_KEMPSTON_RIGHT : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_LEFT) || x < -0x4000 ? SPEC_KEMPSTON_LEFT : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_DOWN) || y > 0x4000 ? SPEC_KEMPSTON_DOWN : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_UP) || y < -0x4000 ? SPEC_KEMPSTON_UP : 0u) |
		(button(port, RETRO_DEVICE_ID_JOYPAD_B) ? SPEC_KEMPSTON_FIRE : 0u);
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
		specKey(k->code);
	} else if (k->code == TAPE_PLAY) {
		specPlayTape(true);
		spec.m.tapeByHand = spec.m.tapePlaying;
	} else if (k->code == TAPE_STOP) {
		specPlayTape(false);
	} else {
		specRewindTape();
	}
}

static void readInput(void) {
	memset(spec.keys, 0, sizeof(spec.keys));
	spec.kempston = 0;
	keysRead(input_state_cb, heldKeys, pressKey);
	if (oskHas()) {
		unsigned buttons = button(0, RETRO_DEVICE_ID_JOYPAD_SELECT) ? OSK_TOGGLE | OSK_HOLDING : 0u;
		if (oskTakesPad()) {
			unsigned const bits = stickBits(0);
			buttons |= (bits & SPEC_KEMPSTON_UP ? OSK_UP : 0u) | (bits & SPEC_KEMPSTON_DOWN ? OSK_DOWN : 0u) |
				(bits & SPEC_KEMPSTON_LEFT ? OSK_LEFT : 0u) | (bits & SPEC_KEMPSTON_RIGHT ? OSK_RIGHT : 0u) |
				(bits & SPEC_KEMPSTON_FIRE || button(0, RETRO_DEVICE_ID_JOYPAD_A) ? OSK_PRESS : 0u) |
				(button(0, RETRO_DEVICE_ID_JOYPAD_Y) ? OSK_LATCH : 0u) |
				(button(0, RETRO_DEVICE_ID_JOYPAD_L) ? OSK_PREVIOUS : 0u) | (button(0, RETRO_DEVICE_ID_JOYPAD_R) ? OSK_NEXT : 0u);
		}
		oskUpdate(buttons);
		oskForEachDown(pressOsk);
	}
	if (!oskTakesPad()) {
		pressStick(joystick[0], stickBits(0));
		for (int i = 0; i < KEY_BUTTONS; i++) {
			if (buttonKey[i] >= 0 && button(0, keyButtons[i].id)) {
				specKey((unsigned) buttonKey[i]);
			}
		}
	}
	pressStick(joystick[1], stickBits(1));
}

// --- Running ---

// Frames run for each one shown while a loader reads the tape, with Tape Loading on Fast
enum { FAST_FRAMES = 12 };

void retro_run(void) {
	input_poll_cb();
	bool updated = false;
	if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
		optionsForget();
		readOptions();
	}
	readInput();
	int av = RETRO_AV_ENABLE_VIDEO;
	bool dupe = false;
	spec.skipVideo = environ_cb(RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE, &av) && !(av & RETRO_AV_ENABLE_VIDEO) &&
		environ_cb(RETRO_ENVIRONMENT_GET_CAN_DUPE, &dupe) && dupe;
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
	uint16_t* const shown = &spec.picture[(SPEC_BORDER - borderRows()) * SPEC_WIDTH + SPEC_BORDER - borderShown];
	oskDraw(shown, SPEC_WIDTH, width, height);
	video_cb(shown, width, height, pitch);
}

// --- Loading ---

static uint32_t crc(const uint8_t* data, size_t size) {
	return (uint32_t) crc32(crc32(0, NULL, 0), data, (uInt) size);
}

// A ROM by its CRC-32 from the system folder: under the names it usually has, then any file there of its size
static bool findRom(uint32_t wanted, uint8_t* out) {
	static const struct {
		uint32_t crc;
		const char* names[4];
	} known[] = {
		{ 0xDDEE531F, { "48.rom", "zx48.rom", "spectrum.rom", NULL } }, { 0xE76799D2, { "128-0.rom", "zx128_0.rom", NULL } },
		{ 0xB96A36BE, { "128-1.rom", "zx128_1.rom", NULL } }, { 0x5D2E8C66, { "plus2-0.rom", "zxp2_0.rom", NULL } },
		{ 0x98B1320B, { "plus2-1.rom", "zxp2_1.rom", NULL } }, { 0x17373DA2, { "plus3-0.rom", NULL } },
		{ 0xF1D1D99E, { "plus3-1.rom", NULL } }, { 0x3DBF351D, { "plus3-2.rom", NULL } }, { 0x04448EAA, { "plus3-3.rom", NULL } },
	};
	for (size_t i = 0; i < sizeof(known) / sizeof(*known); i++) {
		for (int n = 0; known[i].crc == wanted && known[i].names[n]; n++) {
			size_t size = 0;
			uint8_t* const data = arqSystemFile(environ_cb, known[i].names[n], &size);
			bool const good = data && size == 0x4000 && crc(data, size) == wanted;
			if (good) {
				memcpy(out, data, 0x4000);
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
		if (n < 0 || (size_t) n >= sizeof(path) || stat(path, &s) || !S_ISREG(s.st_mode) || (s.st_size != 0x4000 && s.st_size != 0x8000 && s.st_size != 0x10000)) {
			continue;
		}
		size_t size = 0;
		uint8_t* const data = arqReadFile(path, &size);
		// A model's ROMs may be one file
		for (size_t at = 0; data && !found && at + 0x4000 <= size; at += 0x4000) {
			if (crc(data + at, 0x4000) == wanted) {
				memcpy(out, data + at, 0x4000);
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

static bool findRoms(unsigned wanted) {
	static const char* const names[SPEC_MODELS] = { "ZX Spectrum 16K", "ZX Spectrum 48K", "ZX Spectrum 128K", "ZX Spectrum +2",
		"ZX Spectrum +2A", "ZX Spectrum +3" };
	static const char* const files[SPEC_MODELS] = { "48.rom", "48.rom", "128-0.rom and 128-1.rom", "plus2-0.rom and plus2-1.rom",
		"plus3-0.rom to plus3-3.rom", "plus3-0.rom to plus3-3.rom" };
	uint32_t crcs[4];
	unsigned const count = specRoms(wanted, crcs);
	for (unsigned i = 0; i < count; i++) {
		if (!findRom(crcs[i], spec.rom[i])) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The %s needs its ROM in the system folder (%s)", names[wanted], files[wanted]);
			return false;
		}
	}
	return true;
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

// The game's file and its name. A frontend may hand over a whole archive, or a file from one (archive#file).
// Some zips hold a system ROM with a tape: then the game is the tape, and a 48K's ROM says it's for a 48K.
static uint8_t* gameFile(const struct retro_game_info* game, char* name, size_t room, bool* with48k, size_t* size) {
	*with48k = false;
	const char* const path = game->path ? game->path : "";
	const char* const hash = strrchr(path, '#');
	char archive[4096];
	snprintf(archive, sizeof(archive), "%.*s", hash ? (int) (hash - path) : (int) strlen(path), path);
	if (path_is_compressed_file(archive)) {
		struct string_list* const list = file_archive_get_file_list(archive, "tap|tzx|z80|sna|dsk|ipf|rom");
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
		uint8_t* const data = pick ? fromArchive(archive, pick, size) : NULL;
		snprintf(name, room, "%s", pick ? path_basename(pick) : "");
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

// --- Disks ---

static void insertDisk(struct ArqDisk* disk, unsigned side) {
	specInsertDisk(0, disk, side);
}

// A formatted +3 disk with nothing on it, as a .dsk: 40 tracks of nine sectors, all E5
enum { BLANK_TRACKS = 40, BLANK_TRACK = 0x100 + 9 * 512, BLANK_SIZE = 0x100 + BLANK_TRACKS * BLANK_TRACK };

static uint8_t* blankDisk(void) {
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
			id[2] = (uint8_t) (s + 1);
			id[3] = 2;
		}
		memset(track + 0x100, 0xE5, 9 * 512);
	}
	return image;
}

static bool openDisks(const struct retro_game_info* game) {
	uint8_t* const blank = blankDisk();
	struct DisksGame const how = {
		.extensions = "dsk|ipf", .cylinders = spec.drives.cylinders, .heads = 1, .turns = true, .insert = insertDisk,
		.blank = blank, .blankSize = blank ? BLANK_SIZE : 0,
	};
	bool const good = disksOpen(environ_cb, log_cb, game, &how);
	free(blank);
	return good;
}

// The machine switched on, and the game in it started
static bool start(void) {
	specPower(model);
	if (spec.tapeFile) {
		specRewindTape();
	}
	if (!gameData && !gameIsDisk) {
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
		start();
	}
}

bool retro_load_game(const struct retro_game_info* game) {
	enum retro_pixel_format format = RETRO_PIXEL_FORMAT_RGB565;
	if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
		return false;
	}
	optionsForget();
	readOptions();
	for (int i = 0; i < 16; i++) {
		// The colours' bits are green, red and blue
		unsigned const v = i & 8 ? 0xFF : 0xD7;
		spec.palette[i] = (uint16_t) ((i & 2 ? v >> 3 << 11 : 0) | (i & 4 ? v >> 2 << 5 : 0) | (i & 1 ? v >> 3 : 0));
	}
	static const struct OptionChoice models[] = {
		{ "auto", -1 }, { "16k", SPEC_16K }, { "48k", SPEC_48K }, { "128k", SPEC_128K }, { "plus2", SPEC_PLUS2 },
		{ "plus2a", SPEC_PLUS2A }, { "plus3", SPEC_PLUS3 },
	};
	int const wanted = optionChoice(environ_cb, "arq_z80_spec_model", models, 7, -1);
	int best = SPEC_128K;
	struct ArqTape* tape = NULL;
	gameIsTape = gameIsDisk = gameIsCartridge = false;
	spec.drives.heads[0] = 1;
	spec.drives.cylinders = 42;
	spec.drives.clock = 4000000;
	if (game && arqHasExtension(game->path ? game->path : "", "m3u")) {
		gameIsDisk = true;
		gameIn48 = false;
		best = SPEC_PLUS3;
		if (!openDisks(game)) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The playlist has no disks in it");
			retro_unload_game();
			return false;
		}
	} else if (game) {
		char name[1024];
		bool with48k;
		gameData = gameFile(game, name, sizeof(name), &with48k, &gameSize);
		if (!gameData) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "The game's file couldn't be read");
			return false;
		}
		if (arqHasExtension(name, "rom")) {
			gameIsCartridge = true;
			best = SPEC_48K;
		} else if (arqHasExtension(name, "z80") || arqHasExtension(name, "sna")) {
			best = specSnapshotModel(gameData, gameSize);
		} else if (arqHasExtension(name, "dsk") || arqHasExtension(name, "ipf")) {
			gameIsDisk = true;
			gameIn48 = false;
			best = openDisks(game) ? SPEC_PLUS3 : -1;
		} else {
			tape = arqTapeOpen(gameData, gameSize);
			gameIsTape = true;
			gameIn48 = tape && specTapeIn48(tape, name);
			best = !tape ? -1 : with48k ? SPEC_48K : (int) specTapeModel(tape, name);
		}
		if (best < 0) {
			arqLoadError(environ_cb, log_cb, "arqZ80", "This isn't a file for a computer arqZ80 has");
			retro_unload_game();
			return false;
		}
	}
	// Only a +3 has a disk drive. A snapshot of a 128K's memory doesn't fit in a 48K, nor the other way round
	model = wanted >= 0 && !gameIsDisk && (gameIsTape || !game || specHas128((unsigned) wanted) == specHas128((unsigned) best)) ? (unsigned) wanted : (unsigned) best;
	specInsertTape(tape);
	if (!findRoms(model) || !start()) {
		retro_unload_game();
		return false;
	}
	loaded = true;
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
	specInsertTape(NULL);
	disksClose();
	free(gameData);
	gameData = NULL;
	gameSize = 0;
	gameIsTape = gameIsDisk = gameIsCartridge = false;
	loaded = false;
	oskUse(NULL, 0);
}

unsigned retro_get_region(void) {
	return RETRO_REGION_PAL;
}

size_t retro_serialize_size(void) {
	return loaded ? sizeof(spec.m) + OSK_STATE_SIZE + disksStateSize() : 0;
}

bool retro_serialize(void* data, size_t size) {
	if (!loaded || size < retro_serialize_size()) {
		return false;
	}
	memcpy(data, &spec.m, sizeof(spec.m));
	oskSave((uint8_t*) data + sizeof(spec.m));
	return disksSave((uint8_t*) data + sizeof(spec.m) + OSK_STATE_SIZE);
}

bool retro_unserialize(const void* data, size_t size) {
	uint32_t from;
	if (!loaded || size < retro_serialize_size()) {
		return false;
	}
	memcpy(&from, (const uint8_t*) data + offsetof(struct SpecState, model), sizeof(from));
	if (from != model) {
		return false;
	}
	if (!disksLoad((const uint8_t*) data + sizeof(spec.m) + OSK_STATE_SIZE, disksStateSize())) {
		return false;
	}
	memcpy(&spec.m, data, sizeof(spec.m));
	oskLoad((const uint8_t*) data + sizeof(spec.m), OSK_STATE_SIZE);
	return specLoaded(model);
}

void* retro_get_memory_data(unsigned id) {
	return loaded && id == RETRO_MEMORY_SYSTEM_RAM ? spec.m.ram : NULL;
}

size_t retro_get_memory_size(unsigned id) {
	return loaded && id == RETRO_MEMORY_SYSTEM_RAM ? sizeof(spec.m.ram) : 0;
}

void retro_cheat_reset(void) {
}

void retro_cheat_set(unsigned index, bool enabled, const char* code) {
	(void) index;
	(void) enabled;
	(void) code;
}
