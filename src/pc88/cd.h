/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <stdbool.h>
#include <stdint.h>

// The CD-ROM of the PC-8801MC, which a PC-8801-31 gives other models: a drive that is a SCSI device, and its interface at ports 90 to
// 9F. The drive takes the PC Engine's commands, and is arqPCE's. Times are in T-states of 4 MHz since the frame began.

// The disc in the drive. The caller reads it from its image; Arqulators' disc.h fits
struct Pc88Disc {
	void* image;
	// 2352 bytes of sector lba, then 96 of its subchannels, one bit of each a byte (P in bit 7)
	void (*read)(void* image, int32_t lba, uint8_t* raw);
	uint8_t first, last;
	struct Pc88Track {
		int32_t lba;
		uint8_t control;     // subchannel Q's control bits: 4 for data
	} tracks[100];           // by number
	int32_t end;             // where the lead-out starts
};

enum { PC88_CD_SECTOR = 2048, PC88_CD_RAW = 2340, PC88_CD_ROM_SIZE = 0x10000, PC88_SWITCHES = 0x80 };

struct Pc88CdState {
	// The interface
	uint8_t enabled, dma;    // port 9F
	uint8_t rom;             // port 99: the BIOS is at 0000
	uint8_t beat;            // port 98's bit 7
	uint8_t fade;            // port 98
	int32_t faded, fadeAt;   // how far, 0 to 65536
	uint8_t switchesShown;   // port F2: the memory switches are at E000
	uint8_t switches[PC88_SWITCHES];
	// The SCSI bus, as the drive drives it
	uint8_t phase, step;
	uint8_t request;
	uint8_t bus, out;        // what the drive puts there, and the program
	int32_t requestAt;       // when the request next rises
	int32_t stepAt;          // when the drive goes on by itself
	// The command being taken, and what it came to
	uint8_t command[12], length;
	uint8_t reply[12], replyLength;
	uint16_t at, expected;
	uint8_t status, sense;
	// The motor and the head
	uint8_t motor;
	int32_t motorAt;         // when the disc is up to speed
	int32_t head;            // the sector it's at
	int32_t headAt;          // when it has read that one, while it reads data
	// Reading data. The drive reads on past what it was asked for until its buffer is full
	uint8_t reading;
	int32_t start, wanted, left, ahead;   // where the head last landed, the sector the program gets next, how many it still gets, and the first one not read yet
	uint8_t whole;           // sectors come with all but their sync bytes (mode select)
	uint8_t sector[PC88_CD_RAW];
	// Playing music
	uint8_t audio, playMode, playAfter, audioWait;
	int32_t playFrom, playTo;
	int32_t endsAt;          // when the sector it plays ends
	uint8_t q[12];           // subchannel Q of that one
};

struct Pc88Cd {
	struct Pc88CdState s;
	bool fitted;             // the machine has one
	uint8_t bios[PC88_CD_ROM_SIZE];
	struct Pc88Disc disc;
	bool noDisc;
	int volume;              // percent
	void (*log)(const struct Pc88CdState* s, bool failed);   // told each command as the drive starts it, and again when it fails
	// Made from the state
	int32_t next;            // when something happens
	int32_t rawAt;           // the sector in raw (-1 for none)
	uint8_t raw[2352 + 96];
};

void pc88CdPower(void);
void pc88CdReset(void);
void pc88CdTo(uint32_t clock);
void pc88CdFrame(uint32_t clocks);
void pc88CdLoaded(void);
uint8_t pc88CdRead(unsigned port, uint32_t clock);
void pc88CdWrite(unsigned port, uint8_t value, uint32_t clock);
void pc88CdInsert(const struct Pc88Disc* disc);       // NULL for none
void pc88CdSound(uint32_t clock, int32_t* out);       // adds what the drive plays then
