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
	if (clock <= S.diskClock) {
		return;
	}
	uint64_t const time = (uint64_t) (clock - S.diskClock) * 312500 + S.diskRest;   // (1,248 to a nanosecond)
	S.diskClock = clock;
	S.diskRest = (uint32_t) (time % 1248);
	upd765Run(&S.disk, &pc88.drives, (uint32_t) (time / 1248));
}

static inline uint8_t memoryRead(uint16_t address) {
	return address < 0x2000 ? (address < PC88_SUB_ROM_SIZE ? pc88.subRom[address] : 0xFF) : address >= 0x4000 && address < 0x8000 ? S.ram[address & 0x3FFF] : 0xFF;
}

static inline void memoryWrite(uint16_t address, uint8_t value) {
	if (address >= 0x4000 && address < 0x8000) {
		S.ram[address & 0x3FFF] = value;
	}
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

static void portOut(uint16_t port, uint8_t value) {
	port &= 0xFF;
	switch (port) {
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
#define Z80_FETCH(address) memoryRead((address))
#define Z80_WRITE(address, data) memoryWrite((address), (data))
#define Z80_IN(address) portIn((address))
#define Z80_OUT(address, data) portOut((address), (data))
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "z80.inc"
#pragma GCC diagnostic pop
#undef z80

enum { DISK_STEP = 16 };

void pc88SubTo(uint32_t clock) {
	while (S.clock < clock) {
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
}

void pc88SubPower(void) {
	z80Power(MOSFET_NMOS);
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
	S.clock = S.clock > 64 ? 0 : S.clock;
	S.diskClock = S.clock;
	S.diskRest %= 1248;
	upd765Loaded(&S.disk, &pc88.drives);
}
