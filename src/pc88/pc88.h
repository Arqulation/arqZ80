/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cd.h"

#include "ay8910.h"
#include "opn.h"
#include "opna.h"
#include "resample.h"
#include "record.h"
#include "tape.h"
#include "upd765.h"
#include "z80.h"

// NEC's PC-8801mkIISR: a Z80 with three planes of graphics, a uPD3301 for text that an 8257 brings, a YM2203, and
// a disk unit that is a computer of its own (sub.c), with another Z80 and a uPD765.

enum {
	PC88_HZ = 3993600,
	PC88_WIDTH = 640, PC88_HEIGHT = 200, PC88_HEIGHT_MOST = 400,
	PC88_SOUND_MOST = 4096,
	PC88_CYLINDERS = 42,
	PC88_ROM_SIZE = 0x8000, PC88_SR_ROM_SIZE = 0xA000, PC88_FONT_SIZE = 0x800, PC88_DICTIONARY_SIZE = 0x80000, PC88_KANJI_SIZE = 0x20000, PC88_SUB_ROM_SIZE = 0x800, PC88_LATER_ROM_SIZE = 0x2000, PC88_CYLINDERS_LATER = 84,
};

// The switch on its front. The last two are other computers. The PC-8001mkII in its N80 mode has that one's ROM, one plane of
// graphics at 8000 and other meanings for port 31, and the rest as in N. The PC-8001mkIISR in its N80SR mode has three planes there
// and a palette, and port 33 for what a PC-8801 has in port 32. It can leave the mode for the mkII's
enum Pc88Mode { PC88_V2, PC88_V1H, PC88_V1S, PC88_N, PC88_N80, PC88_N80SR };

// A key: 1 + its row * 8 + its bit
#define PC88_AT(row, bit) (1 + (row) * 8 + (bit))
enum Pc88Key {
	PC88_PAD0 = PC88_AT(0, 0), PC88_PAD8 = PC88_AT(1, 0), PC88_PAD9, PC88_PAD_TIMES, PC88_PAD_PLUS, PC88_PAD_EQUALS, PC88_PAD_COMMA,
	PC88_PAD_DOT, PC88_RETURN, PC88_AT_SIGN, PC88_A, PC88_Z = PC88_A + 25, PC88_BRACKET, PC88_YEN, PC88_BRACKET_CLOSE, PC88_CARET, PC88_MINUS,
	PC88_0, PC88_9 = PC88_0 + 9, PC88_COLON, PC88_SEMICOLON, PC88_COMMA, PC88_DOT, PC88_SLASH, PC88_UNDERLINE,
	PC88_HOME, PC88_UP, PC88_RIGHT, PC88_DEL, PC88_GRAPH, PC88_KANA, PC88_SHIFT, PC88_CONTROL,
	PC88_STOP, PC88_F1, PC88_F5 = PC88_F1 + 4, PC88_SPACE, PC88_ESC,
	PC88_TAB, PC88_DOWN, PC88_LEFT, PC88_HELP, PC88_COPY, PC88_PAD_MINUS, PC88_PAD_DIVIDE, PC88_CAPS,
	PC88_ROLL_UP, PC88_ROLL_DOWN,
	// Only on the keyboards from the FH on
	PC88_XFER = PC88_AT(13, 0), PC88_DECIDE, PC88_PC, PC88_WIDE,
	PC88_KEYS = PC88_AT(14, 0),
};

// The joystick, active high here
enum { PC88_JOY_UP = 1, PC88_JOY_DOWN = 2, PC88_JOY_LEFT = 4, PC88_JOY_RIGHT = 8, PC88_JOY_A = 0x10, PC88_JOY_B = 0x20 };

// What's in the socket on the front. Auto is a joystick until a program reads a mouse there
enum { PC88_SOCKET_AUTO, PC88_SOCKET_JOYSTICK, PC88_SOCKET_MOUSE };

struct Pc88Port {  // an 8255
	uint8_t a, b, c, control;
};

// The sound: a YM2203 alone, a YM2608 in its place as in the models of 1986 and after, or one beside it on a Sound Board II
enum Pc88Board { PC88_BOARD_NONE, PC88_BOARD_INSIDE, PC88_BOARD_CARD };
enum { PC88_SAMPLES_SIZE = 0x40000 };
enum { PC88_CARD_BANK = 0x8000, PC88_CARD_MOST = 64 };

// Everything a save state holds: nothing in it points outside.
struct Pc88State {
	uint32_t mode;
	uint32_t board;          // enum Pc88Board
	struct Z80 cpu;
	uint32_t clock;          // T-states since the frame began
	uint32_t frames;
	// Memory
	uint8_t control;         // port 31
	uint8_t width;           // port 30
	uint8_t misc;            // port 32
	uint8_t window, extension;   // ports 70 and 71
	uint8_t plane;           // which graphics are at C000: 0 to 2, or 3 for the RAM
	uint8_t alu[2];          // ports 34 and 35
	uint8_t latch[3];
	uint8_t cardMode, cardBank;  // ports E2 and E3, the memory card's
	// Interrupts
	uint8_t pending;         // a bit for each level
	uint8_t threshold, armed, mask;   // ports E4 and E6
	uint8_t soundLine;       // the YM2203 is asking for one: only when it starts to is it a request
	uint8_t sr;              // port 33, the PC-8001mkIISR's
	uint8_t dictionary;      // ports F0 and F1: which 16 KB of the dictionary, and 80 when it's there to read at C000
	uint32_t ticks;          // of the 600 Hz clock: T-states times 600
	// Video
	uint8_t line24;          // a 24 kHz monitor
	uint8_t strobe;          // port 40
	uint8_t background, layers;       // ports 52 and 53
	uint8_t palette[8][3];   // blue, red and green, three bits each
	uint8_t digital, analogue;   // which of them a program gave a digital value while they were analogue, and whether it gave any an analogue one
	uint8_t digitalFor;      // the frames that has been so for, the first alone, or half those that a lost program has been: up to 255
	uint32_t videoClock;     // when the line that's under way ends
	uint32_t videoRest;
	uint16_t line;
	uint8_t blank;
	struct Pc88Text {
		uint8_t columns, rows, height, blanks, gap, skip, cursorMode, blink;
		uint8_t attributes, kind;          // how many pairs a row has, and what they mean
		uint8_t command, given;
		uint8_t status, reverse;
		uint8_t cursor, x, y;
		uint8_t fetching;                  // the DMA was on when the picture began
		uint8_t frame, cursorOff, attributeOff;
		uint8_t colour, decoration;        // the last ones, which go on from row to row
		uint8_t characters[256];
		uint8_t styles[2][256];
	} text;
	struct Pc88Dma {
		uint16_t address[4], count[4];
		uint8_t mode, high, status;
	} dma;
	// The rest
	uint8_t portData;        // port 10
	uint8_t clockCommand;
	uint8_t eight;           // the CPU runs at 8 MHz. All the clocks here go on counting T-states of 4 MHz,
	uint8_t half;            // and this is the half of one that it's past that
	uint8_t clockShift[5];
	uint32_t time, timeRest; // the clock's, in seconds since 1980 began, and the T-states since the last
	uint16_t kanji[2];
	struct Pc88Port port;    // to the disk unit
	struct Pc88Deck {        // the cassette deck, and the 8251
		uint32_t block, byte, at;   // where the tape is: at is the clocks into the block, or into its byte
		uint32_t clock, rest;
		uint8_t data, status, command, wantsMode;
		uint8_t heard;       // it has given a byte since the last key was typed
		uint8_t typing, key, shift;   // typing is where it is in text, from 1
		uint8_t seven;       // the 8251 is set for bytes of 7 bits
		uint16_t wait;       // frames until the next key
		uint16_t stuck;      // frames in which the tape gave nothing while a key waited for it
		uint16_t starting;   // clocks until the motor has the tape up to its speed
		char text[32];
		// Recording: where the tape was when the motor started or it last gave a byte, which is where a recording starts; the clocks
		// without a byte sent since; the clocks left of the byte that's going out, and the next one, when full
		uint32_t fromBlock, fromByte, idle;
		uint16_t sending;
		uint8_t next, full;
		uint32_t records;
	} deck;
	struct Pc88Mouse {
		int32_t changed;     // the clock at pin 8's last turn
		int16_t moveX, moveY;   // still to be told
		uint8_t x, y, step;  // what's being told, and which half byte of it
		uint8_t looked, reads;   // which of them the program has seen, and how often it has seen all
		// The other kind, on the serial port: the bytes of a report still to go, their clocks, and the buttons last told
		uint8_t left, wait, report[3], told;
		uint8_t listened;    // a program has set the port up for it
		uint8_t modeRead;    // the program, not the ROM, has read the switches the mode is one of (here for the room)
		uint8_t spare;
	} mouse;
	struct Pc88Sound {
		struct Opn fm;
		struct Ay8910 ay;
		struct Resample out;
		uint32_t clock;      // where the next slot ends
		uint32_t fm_;        // T-states until the next FM sample
		uint32_t busy;       // and those it's still busy for
		int32_t heard;
		uint32_t beep;
		uint8_t address, divider, spare[2];
	} sound;
	struct Pc88Sub {
		struct Z80 cpu;
		uint32_t clock;
		uint32_t diskClock, diskRest;
		struct Pc88Port port;
		uint8_t motor;
		uint8_t later;           // the disk unit of the later models
		uint8_t density;         // port F4 (sub.c)
		uint8_t since;           // half the frames since the computer's own processor last began at 0, to 255 (here for the room)
		struct Upd765 disk;
		uint8_t ram[0x4000];
	} sub;
	uint8_t ram[0x10000];
	uint8_t fast[0x1000];    // the text's own RAM, in place of the RAM's last 4 KB
	uint8_t graphics[3][0x4000];
	// The rest is there only with a YM2608 (pc88StateSize)
	struct Pc88Opna {
		struct Opna chip;
		struct Ay8910 ay;    // the card's. The one built in has the YM2203's place, and sound.ay
		uint32_t rest;       // T-states until the next sample
		uint32_t busy;
		int32_t heard[2];
		uint8_t masked;      // port AA: the card doesn't interrupt
		uint8_t used;        // a program has written to it. It's still until then
		uint8_t spare[2];
		uint8_t ram[PC88_SAMPLES_SIZE];
	} opna;
};

struct Pc88 {
	struct Pc88State m;
	// What isn't the machine's own state
	uint8_t rom[PC88_ROM_SIZE], extensions[4][0x2000], nRom[PC88_ROM_SIZE];
	uint8_t n80Rom[PC88_ROM_SIZE], srRom[PC88_SR_ROM_SIZE];   // (the PC-8001mkIISR's first is a later one than the mkII's)
	uint8_t hiragana[PC88_FONT_SIZE];   // its other characters, 8 by 8
	uint8_t dictionary[PC88_DICTIONARY_SIZE];   // the PC-8801MA's and later ones', for typing in Japanese
	bool hasDictionary;
	uint8_t kanji[2][PC88_KANJI_SIZE], subRom[PC88_LATER_ROM_SIZE];   // (the mkIISR's disk unit has 2 KB)
	bool later;             // the next pc88Power puts in the later models' disk unit, for high density and 80 tracks; subRom is its own
	struct Upd765Drives drives;
	const struct ArqTape* tape;
	// A memory card in 32K banks, which are in the state beside m; 0 for none
	unsigned cardBanks;
	uint8_t card[PC88_CARD_MOST * PC88_CARD_BANK];
	struct Pc88Cd cd;       // the CD-ROM drive, whose state is beside m too
	struct ArqTapeRecord* record;   // the tape can be recorded on
	uint8_t keys[PC88_KEYS];  // 1 held
	uint8_t stick;
	uint8_t socket;
	uint8_t drums[OPNA_DRUMS];   // the YM2608's own ROM
	bool hasDrums;
	bool apart[2];          // a disk's image is an 80-track drive's of one with 40
	uint8_t mouseButtons;    // 1 the left one, 2 the right
	int mouseX, mouseY;      // how far it moves in this frame, right and down
	uint8_t muted;           // bits 0 to 2 the PSG's channels, 3 the FM and the YM2608's drums and samples
	bool skipVideo;
	uint16_t picture[PC88_WIDTH * PC88_HEIGHT_MOST];
	int height;
	int16_t samples[PC88_SOUND_MOST * 2];
	int soundFrames;
};
extern struct Pc88 pc88;

void pc88Power(unsigned mode, bool line24, bool eight, enum Pc88Board board);
size_t pc88StateSize(enum Pc88Board board);
void pc88Reset(void);
void pc88RunFrame(void);
// The program is made for V1, and the machine is in V2: it gives the palette the values of before the mkIISR (an analogue
// colour takes two writes, and one of those always has bit 6), or it has come to nothing, as one does that calls what's
// elsewhere in V2's ROM, or it says so
bool pc88WantsV1(void);
void pc88InsertDisk(unsigned drive, struct ArqDisk* disk);
bool pc88MouseUsed(void);
void pc88InsertTape(const struct ArqTape* tape);
// One that can be recorded on, with what's on it (NULL for nothing); and that again, when something has been, with the deck at its end
void pc88InsertBlank(struct ArqTapeRecord* record, const struct ArqTape* tape);
void pc88TapeGrew(const struct ArqTape* tape);
bool pc88TapeRuns(void);        // it's loading, or being started
// How a tape is started, by the machine it was recorded for (the two of N are for PC88_N or PC88_N80), and that done after pc88Power
enum Pc88Script { PC88_SCRIPT_NONE, PC88_SCRIPT_BASIC, PC88_SCRIPT_BASIC_600, PC88_SCRIPT_N_BASIC, PC88_SCRIPT_MONITOR, PC88_SCRIPT_N_MONITOR };
enum Pc88Script pc88TapeKind(const struct ArqTape* tape);
int pc88DiskWants(struct ArqDisk* disk);   // PC88_N or PC88_N80SR, when it only starts there and doesn't change to it by itself; or -1
bool pc88TapeWantsN80(const struct ArqTape* tape);   // it's in N80-BASIC, for PC88_N80
void pc88StartTape(enum Pc88Script script);
// A .n80, the PC-8001's memory from 8000 to FF3F with a program in it. After pc88Power in PC88_N
bool pc88LoadMemory(const uint8_t* file, size_t size);
bool pc88Is24(unsigned mode, bool line24);   // the monitor there really is: the PC-8001s have a 15 kHz one
void pc88SetTime(uint32_t seconds);  // since 1 January 1980
double pc88FramesPerSecond(bool line24);
// After a save state is put back into m: false when it's another machine's
bool pc88Loaded(unsigned mode, bool line24);

// Between its parts
enum { PC88_SR_ON = 0x80, PC88_SR_ALU = 0x40, PC88_SR_HIRAGANA = 0x10, PC88_SR_OVER = 8, PC88_SR_SECOND = 4, PC88_SR_SILENT = 2 };   // port 33
void pc88SubPower(void);
void pc88SubReset(void);
void pc88SubTo(uint32_t clock);
void pc88SubFrame(uint32_t clocks);
void pc88SubLoaded(void);
void pc88SubDrives(void);                // after a disk is changed

void pc88PortWrite(struct Pc88Port* p, unsigned n, uint8_t value);
uint8_t pc88PortRead(const struct Pc88Port* p, const struct Pc88Port* other, unsigned n);

enum { PC88_WITH_SHIFT = 1, PC88_WITH_CONTROL };   // the deck's shift, beside its key
void pc88MousePower(void);
void pc88MouseFrame(uint32_t clocks);
void pc88MouseLoaded(void);
void pc88MouseMoves(void);
void pc88MouseTurns(void);
uint8_t pc88Socket(unsigned n);

void pc88SerialReset(void);
uint8_t pc88SerialRead(unsigned port);
void pc88SerialWrite(unsigned port, uint8_t value);
void pc88SerialAsks(bool ready);   // for its interrupt, or no more
void pc88TapeTo(uint32_t clock);
void pc88TapeFrame(uint32_t clocks);
void pc88TapeTypes(void);
void pc88TapeMotor(bool on);
void pc88TapeAtOnce(void);
bool pc88TapeCarrier(void);
bool pc88SerialMouse(void);          // whether the port is set as a mouse needs it
void pc88SerialHears(uint8_t byte);  // from the RS-232C's side
void pc88MouseListened(void);
void pc88MouseTick(void);            // the serial mouse goes on by one of the tape's clocks
void pc88TapeLoaded(void);

void pc88SoundPower(void);
void pc88SoundReset(void);
void pc88SoundTo(uint32_t clock);
void pc88SoundFrame(uint32_t clocks);
void pc88SoundLoaded(void);
void pc88SoundWrite(unsigned port, uint8_t value);
uint8_t pc88SoundRead(unsigned port);
bool pc88SoundInterrupt(bool silent);   // silent: port 32 keeps the one built in from interrupting

void pc88VideoReset(void);
void pc88VideoLine(void);       // draws the line that starts now, and brings its text
bool pc88VideoAsksV1(void);     // the text says to use V1 mode, and nothing of V2
bool pc88VideoIsBlank(void);    // there's no text but the function keys' names, and the graphics show one colour alone
uint32_t pc88VideoDots(void);   // how many a line has
unsigned pc88VideoLines(void);
void pc88VideoLoaded(void);
void pc88TextWrite(unsigned port, uint8_t value);
uint8_t pc88TextRead(unsigned port);
void pc88DmaWrite(unsigned port, uint8_t value);
uint8_t pc88DmaRead(unsigned port);
bool pc88TextShared(void);      // it's being brought from RAM where the CPU waits a little for that
bool pc88FastText(void);        // the text has RAM of its own
