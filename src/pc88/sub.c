/* Copyright (c) 2026 Magnominus
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */

// The PC-8801's disk unit: a Z80 with 2 KB of ROM, 16 KB of RAM and a uPD765, which talks to the computer through two
// 8255s wired to each other. It only runs when the computer looks at or writes to them, up to that moment, and at the
// end of a frame, so each always has what the other had said by then.

#include "pc88.h"

#include <string.h>

#define S pc88.m.sub

void pc88PortWrite(struct Pc88Port* p, unsigned n, uint8_t value) {
	switch (n & 3) {
	case 0: p->a = value; break;
	case 1: p->b = value; break;
	case 2: p->c = value; break;
	case 3:
		if (value & 0x80) {
			p->control = value;
			p->a = p->b = p->c = 0;
		} else {
			uint8_t const bit = (uint8_t) (1u << (value >> 1 & 7));
			p->c = (uint8_t) (value & 1 ? p->c | bit : p->c & ~bit);
		}
	}
}

// Each one's A goes to the other's B, and the upper half of C to the lower half.
uint8_t pc88PortRead(const struct Pc88Port* p, const struct Pc88Port* other, unsigned n) {
	switch (n & 3) {
	case 0: return p->control & 0x10 ? other->b : p->a;
	case 1: return p->control & 0x02 ? other->a : p->b;
	case 2: return (uint8_t) ((p->control & 0x08 ? other->c << 4 : p->c & 0xF0) | (p->control & 0x01 ? other->c >> 4 : p->c & 0x0F));
	}
	return 0xFF;
}

static void diskTo(uint32_t clock) {
	if ((int32_t) (clock - S.diskClock) <= 0) {
		return;
	}
	uint64_t const time = (uint64_t) (clock - S.diskClock) * 312500 + S.diskRest;   // (1,248 to a nanosecond)
	S.diskClock = clock;
	S.diskRest = (uint32_t) (time % 1248);
	upd765Run(&S.disk, &pc88.drives, (uint32_t) (time / 1248));
}

static inline uint8_t memoryRead(uint16_t address) {
	return address < 0x2000 ? (address < PC88_SUB_ROM_SIZE || S.later ? pc88.subRom[address] : 0xFF) : address >= 0x4000 && address < 0x8000 ? S.ram[address & 0x3FFF] : 0xFF;
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	if (address >= 0x4000 && address < 0x8000) {
		S.ram[address & 0x3FFF] = value;
	}
}

// The later unit's port F4: bits 0 and 1 have a drive turn 360 times a minute and not 300, bits 2 and 3 have its head go one of its 80
// tracks for each step and not two, bit 5 is the data's rate. Its ROM finds out what a disk is with them: it tries to read an ID in
// each way. Here the rate alone decides on the speed too, as nothing sets one without the other but on the way from one to the other.
enum { DENSITY_FINE = 0x04, DENSITY_HIGH = 0x20 };

void pc88SubDrives(void) {
	for (unsigned n = 0; n < 2; n++) {
		struct ArqDisk* const disk = pc88.drives.disk[n];
		bool const fine = S.density & DENSITY_FINE << n, eighty = disk && (pc88.apart[n] || (S.later && (arqDiskHigh(disk) || arqDiskCylinders(disk) > PC88_CYLINDERS)));
		pc88.drives.apart[n] = eighty && !fine ? 2 : 1;
		pc88.drives.between[n] = !eighty && fine ? 2 : 1;
	}
	pc88.drives.cylinders = S.later ? PC88_CYLINDERS_LATER : PC88_CYLINDERS;
	upd765Density(&S.disk, S.density & DENSITY_HIGH);
}

static void density(uint8_t value) {
	for (unsigned n = 0; n < 2; n++) {
		if ((S.density ^ value) & DENSITY_FINE << n) {
			// (the head stays where it is)
			struct Upd765Drive* const drive = &S.disk.drives[n];
			drive->cylinder = (uint8_t) (value & DENSITY_FINE << n ? drive->cylinder * 2 : drive->cylinder / 2);
			drive->cylinder = drive->cylinder < PC88_CYLINDERS_LATER ? drive->cylinder : PC88_CYLINDERS_LATER - 1;
		}
	}
	S.density = value;
	pc88SubDrives();
	upd765Changed(&S.disk, &pc88.drives);
}

static uint8_t portIn(uint16_t port) {
	port &= 0xFF;
	if (port == 0xF8 || port == 0xFA || port == 0xFB) {
		diskTo(S.clock);
	}
	switch (port) {
	case 0xF8: upd765Tc(&S.disk); return 0xFF;
	case 0xFA: return upd765Status(&S.disk);
	case 0xFB: return upd765Read(&S.disk);
	case 0xFC: case 0xFD: case 0xFE: case 0xFF: return pc88PortRead(&S.port, &pc88.m.port, port);
	}
	return 0xFF;
}

// One wait for each of an instruction's first bytes. It's inferred, from a loader that begins a command while the last one's bytes are
// still being asked for: without it that's a race which is lost nearly half the time
enum { CODE_WAIT = 1 };

static uint8_t codeRead(uint16_t address) {
	S.clock += CODE_WAIT;
	return memoryRead(address);
}

static void portOut(uint16_t port, uint8_t value) {
	port &= 0xFF;
	switch (port) {
	case 0xF4:
		if (S.later) {
			diskTo(S.clock);
			density(value);
		}
		break;
	case 0xF8:
		diskTo(S.clock);
		S.motor = value;
		upd765Motor(&S.disk, value & 3);
		break;
	case 0xFB:
		diskTo(S.clock);
		upd765Write(&S.disk, &pc88.drives, value);
		break;
	case 0xFC: case 0xFD: case 0xFE: case 0xFF: pc88PortWrite(&S.port, port, value); break;
	}
}

#define z80 S.cpu
#define Z80_STEP(n) (S.clock += (n))
#define Z80_READ(address) memoryRead((address))
#define Z80_FETCH(address) codeRead((address))
#define Z80_WRITE(address, data) memoryWrite((address), (data))
#define Z80_IN(address) portIn((address))
#define Z80_OUT(address, data) portOut((address), (data))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "z80.inc"
#pragma GCC diagnostic pop
#undef z80

enum { DISK_STEP = 16, LONGEST_TO_PORT = 16 + 2 * CODE_WAIT };

// How many T-states into the next instruction it reads or writes a port, 0 for one that doesn't
static uint32_t toPort(void) {
	uint8_t const code = memoryRead(S.cpu.pc);
	if (code == 0xDB || code == 0xD3) {
		return 11 + CODE_WAIT;
	}
	uint8_t const more = code == 0xED ? memoryRead((uint16_t) (S.cpu.pc + 1)) : 0;
	uint32_t const states = (more & 0xC6) == 0x40 ? 12 : (more & 0xE6) == 0xA2 ? (more & 1 ? 16 : 13) : 0;
	return states ? states + 2 * CODE_WAIT : 0;
}

// Up to the main CPU's time, and no port is reached after it: what that one writes now would come too late for it
void pc88SubTo(uint32_t clock) {
	while ((int32_t) (S.clock - clock) < 0) {
		if (S.cpu.iff1) {
			if (S.clock - S.diskClock >= DISK_STEP || S.cpu.halt) {
				diskTo(S.clock);
			}
			if (upd765Interrupt(&S.disk)) {
				z80Irq(0);
			}
		}
		if (S.cpu.halt) {
			S.clock += clock - S.clock < DISK_STEP ? 4 : DISK_STEP;
			continue;
		}
		uint32_t const port = (int32_t) (S.clock + LONGEST_TO_PORT - clock) > 0 ? toPort() : 0;
		if (port && (int32_t) (S.clock + port - clock) > 0) {
			break;
		}
		z80Instruction();
	}
}

void pc88SubReset(void) {
	z80Reset();
	memset(&S.port, 0, sizeof(S.port));
	S.port.control = 0x9B;
	S.motor = 0;
	upd765Reset(&S.disk);
	upd765Motor(&S.disk, false);
	density(0);
}

void pc88SubPower(void) {
	z80Power(MOSFET_NMOS);
	S.later = pc88.later;
	pc88SubReset();
}

void pc88SubFrame(uint32_t clocks) {
	pc88SubTo(clocks);
	diskTo(S.clock);
	S.clock -= clocks;
	S.diskClock -= clocks;
}

void pc88SubLoaded(void) {
	z80Loaded();
	S.clock = S.clock + LONGEST_TO_PORT > 64 ? 0 : S.clock;
	S.diskClock = S.clock;
	S.diskRest %= 1248;
	pc88SubDrives();
	upd765Loaded(&S.disk, &pc88.drives);
}
