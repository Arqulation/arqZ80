# arqZ80's roadmap

One emulator for the home computers built on the Z80, apart from MSX (arqMSX). Each machine has its own folder
under `src/`. Arqulators holds what other emulators can use too.

## 1. ZX Spectrum 48K and 128K

- [x] The 16K, 48K, 128K and +2: memory delays, the ULA's picture as the beam draws it, the border, the floating
  bus, beeper and AY sound
- [x] .tap tapes, loaded at once through the ROM's loader; .z80 and .sna snapshots
- [x] Kempston, Sinclair and Cursor joysticks, the player's keyboard, an on-screen keyboard, keys on the pad's buttons
- [x] Games start by themselves, on the model they are for
- [x] The whole set (2,616 files) starts, but for five tapes that hold a 48K game and look for a 128K: they crash there, and
  need the 48K chosen in the options
- [ ] The whole set played, each game with the keys it wants
- [x] Tapes in real time, with loaders of games' own
- [x] More than one tape for a game: a zip, an .m3u or the files beside a "Side A", changed from the disk menu
- [x] Cheats: POKEs, .pok lines and the other arq emulators' form

## 2. Disks, and the Amstrad CPC

- [x] The uPD765 (Arqulators), on the disk images arqAMI makes there (`floppy/`: .dsk, .ipf)
- [x] The Spectrum +2A and +3: their paging, memory delays and disk drive
- [x] Disks that don't start by themselves: their program's name is typed
- [x] Turning a disk over and changing it, playlists, and keeping what a game writes (Arqulators' `libretro/disks.h`)
- [x] The CPC 464, 664 and 6128 start: the 6845 (Arqulators), the gate array and its waits, the keyboard and AY sound
- [x] CPC games from disk, started by themselves
- [x] Which machine a .dsk is for: its folder's name, then its boot sector and its files' headers, or the player's choice
- [x] The 6845's type 0: how it ends its lines, rows and frames, as SHAKER's tests on real ones have it (C's R and E's 6, all of their cases)
- [x] Its type 1: the lines added to a frame, and their start addresses, by the same tests (C's E and E's 1 and 2, all of their cases)
- [x] Its type 2: how it decides a frame's last line, and what it misses during a horizontal sync, by the same tests (E's 7 and 1, C's E and
      Return, all of their cases that say what's right)
- [x] Types 3 and 4, Amstrad's own: counts that can't pass their registers, and lines added in the last row, by the same tests (E's 4 and 1,
      C's E, all of their cases)
- [x] Interlace on all five types: the half line, which frame is which, and the lines each counts, by the same tests (C's P, S, O, Y and 5,
      all of their cases that say what's right)
- [ ] What else SHAKER tests: it follows what is documented, not checked against its results yet
- [x] A protection that reads a sector's gap with interrupts on: it passes from nine places in ten in the disk's turn, the
      one a disk starts from included

## 3. Tapes with their own loaders, and the timing tests

- [x] The CPC's tapes (.cdt), its motor worked by the machine; loaders run faster than real time
- [x] .tzx's CSW and generalized data blocks
- [x] For arqMSX: .cas images and .tsx's Kansas City blocks (Arqulators, `tape/`; no real .tsx tried yet)
- [x] The Spectrum's timing tests: the 48K suite (72 of 72) and Fuse's on the 48K, 128K, +2, +2A and +3; four Z80 suites
- [x] The Spectrum's refresh address in slow memory, and the border: neither suite tests them, so test tapes of our own
      compare them with Fuse on the 48K, 128K and +3, the same on every line
- [x] The CPC's instruction timing, and an interrupt's after each instruction
- [x] The CPC Plus suite's timing tests on a 6128 Plus, interrupts in mode 0 included

## 4. More machines

- [x] Timex TC2048, TC2068 and TS2068: their screen modes, cartridges and joysticks
- [x] CPC Plus and GX4000: cartridges, colours, sprites, soft scroll, split screen, raster interrupt and DMA sound
- [x] The Plus's analogue joysticks
- [x] The time the Plus's DMA takes from the CPU: only at the 8255, while a list writes to the sound chip
- [x] What starts a disk or tape typed on a French or Spanish cartridge too, by its own firmware's keyboard table
- [x] The Pentagon 128: its timing, TR-DOS, and the Beta Disk's .trd and .scl disks, started by themselves
- [x] The Pentagon's border in steps of 2 dots (the Sinclair machines' are 8)
- The Pentagon has one drive and 128K. Of the 98 disks tried none chooses another drive, and the five listed for a
  Pentagon of 1024K start on this one, so a second drive and the later models wait for a program that needs them.
- [x] ZX81 and ZX80: the picture as the CPU draws it, and tapes loaded at once
- [x] ZX81: high resolution through the refresh address, seen in two games and a picture program
- [x] ZX81: a ZON X-81's sound, tested with a game's music
- [x] ZX81: Quicksilva's character and sound boards, and a program's several tapes in one zip
- [x] ZX81: the 8K of RAM many boards put between the ROM and the usual RAM, for a program's own characters
- [x] ZX81: several tapes in a playlist
- [x] Sharp X1: the machine, its two drives and .d88 and .2d disks
- [x] Sharp X1: its clock, at the time here when it is switched on
- [x] Sharp X1: tapes, with the deck's winding and its search for the next program, and those in BASIC started by themselves
- [x] Sharp X1: recording on a tape
- [x] Sharp X1: tapes for dB-BASIC
- [ ] Sharp X1: waits on its video memory, once there's a figure for them
- [x] Sharp X1 turbo: its timers and DMA, kanji, 400 lines, twice the video memory, and the FM sound board
- [x] Sharp X1 turbo: high-density disks, and the mouse on its serial chip
- [x] Sharp X1 turbo: the game that stayed black after its maker's logo (it does in MAME)
- [x] Sharp X1 turbo Z: its 4,096 colours and the turbo Z II's bank memory. It has no picture from a video camera, mosaics or chroma key
- [x] PC-88: the PC-8801mkIISR in V2, V1H, V1S and N modes, its disk unit with a CPU of its own, the FM sound chip, 24 and 15 kHz monitors
- [x] PC-88: .d88 disks in two drives, with those that an 80-track drive made of a 40-track disk, and protected tracks longer than a turn
- [x] PC-88: V1 by itself for a game made before the mkIISR. It goes by the palette, so one that sets it from BASIC isn't known
- [x] PC-88: tapes (.t88, .cmt), started by typing what they need, and .n80 programs
- [x] PC-88: the mouse in the joystick's socket, there by itself once a program looks for it
- [x] PC-88: saving to tape, on a blank one that's kept in the save folder (Arqulators)
- [x] PC-88: memory cards of 128 KB to 2 MB
- [x] PC-88: the serial mouse
- [x] PC-88: the waits on its memory, by mode, by whether the picture is being drawn, and with quick access to the graphics
- [x] PC-88: the later models' 8 MHz, with its own waits. The disk unit stays at 4 MHz
- [x] PC-88: the YM2608 (Arqulators), built in as in the later models, or as a Sound Board II
- [x] PC-88: the later models' disk drives, for high-density and 80-track disks
- [x] PC-88: the PC-8801MC's CD-ROM drive, with its music and faders, and floppy disks beside it
- [x] PC-88: the PC-8001mkII's N80 mode, and the PC-8001's disks in the N mode by themselves
- [x] PC-88: the PC-8001mkIISR's N80SR mode, by itself for disks made with its system disk
- [x] PC-88: the PC-8801MA's and later ones' dictionary ROM
- [x] SAM Coupé: the four screen modes, 256 and 512 KB, both disk drives and the SAA1099
- [x] SAM Coupé: tapes and the mouse
- [x] SAM Coupé: MIDI and the 1 MB memory pack

## Open questions about the hardware

- What the uPD765 does after a byte is missed. The data sheet says the command ends, not when; here it ends with the sector,
  its other bytes still coming, as that protection needs.
- Which dot of a Pentagon's border an `OUT` first changes. Here it's the one drawn as the write's I/O cycle begins its
  second T-state; no test on a real one has checked it.
- How far a television follows a ZX81 program's own display. Here a frame may have 200 to 380 lines; one game has 354.
- Whether the refresh address on the bus delays the CPU as any other does. The reference pages leave it out; here it
  does. A hardware test decides.
- When a CPC Plus's upper ROM first shows after a reset. Two cartridges only both start if it waits for the first write to
  either ROM register, which is what this does.
- The Plus's sprites with the wider border on: whether their left edge moves with it. Here it does.
- The AY's levels: GI's data sheet gives steps of 3 dB, which this uses. Measured chips are said to differ.
- `EX (SP),HL`: the shared Z80 writes the low byte first. The order can matter only where the two bytes are delayed
  differently.
- The clock of the sound chip on Quicksilva's board for the ZX81. Here it's the ZON X-81's, half the CPU's.
- How long a PC-8801's processor waits for its graphics in V1S while they're shown. Another emulator's notes say 42 clocks, as here, and its
  code has 30, with 3 and not 1 once the picture is over. No real PC-8801 has been compared.
- How long an X1's processor waits for its video memory. x1center's notes say that it takes turns with the picture. Here each has half
  of a character's time, and the waits that gives are on average those that another X1 emulator's tables have. No real X1 has been compared.
- How long an X1's drive turns once its motor is let go, which its ROM relies on. Here 1.2 seconds, as MAME has it.
- How long Western Digital's controllers are busy with a RESTORE at the first track. The data sheet ends it at once, but two
  X1 games wait to see it busy: here 32 microseconds.
- How an X1 turbo's two sets of graphics make 400 lines. Here they take turns, a line each, as x1center's notes on the computer have it.
- What an X1 turbo's switches read as. Here they ask for the kind of disk that's in the first drive.
- Whether an X1's ROM is slower than its RAM. Here each read of it takes a T-state more: the ROM's tape routine and the copies
  of it that run in RAM count differently for the same wait, and recordings of real tapes only load with it. The turbo's own
  routine counts as the copies in RAM do, so its ROM is taken to be as fast as its RAM. x1center's notes have a wait of one
  T-state in instruction fetches alone, from Sharp's diagram, but with that about eight tapes no longer load.
- What an X1 turbo Z shows with the text's place set to 3 and two screens of graphics. Here it's as with 0, in front.
- Which lines of a kanji of normal height an X1 turbo shows in rows of 8 lines. Here it's every second one, which fits what tall
  ones show there.
- When a PC-88's interrupt from the sound chip counts. Here once each time the chip starts to ask, and not if it stops before it's
  taken: two games crash if it's asked for again at once.
- Whether a PC-88's disk controller tells of a drive that becomes ready. Here it doesn't: the disk unit's ROM would then find
  the first drive faulty at every start, and one game stops at a black screen after its opening.
- What the Z80 CTC does with an interrupt that comes while the channel's last is being served. Here it's lost, inferred from one X1
  turbo game whose routine takes longer than its timer. Zilog's data sheet doesn't say, and MAME keeps it.
- Where an X1's deck stops when it searches for a program. Here it's after 4 seconds with nothing on the tape, as MAME's notes say.
- The PC-88's waits are mostly M88's figures, measured by others: nothing here has been compared with the real computer. In V1S its
  notes give 42 T-states for each access to the graphics while the picture is drawn, and its table 30 for every access
  anywhere; here it's 42, for the graphics alone. M88 has V1S wait for every access to the RAM as well, 1 or 2 T-states; here it's 1
  for each instruction's first bytes alone, as several loaders of 1984 give the disk unit a command's bytes too late otherwise. The
  time that bringing the text takes from the processor is counted by itself.
- Whether a PC-88's disk unit waits for its memory. Here it's 1 T-state for each of an instruction's first bytes, which no document
  or other emulator has: it's inferred from two loaders that otherwise lose a race with the disk unit and stop.
- What a PC-88's text controller reverses when the whole screen is to be. Here it's M88's: what is given a decoration, and not what
  has a colour alone, as one game's picture is behind such text. MAME reverses everything.
- A few PC-88 disks stay black in every mode. One checks for a protection that its image doesn't have, and one meets a fault in the
  BASIC of the SR and later: WHILE and TIME$ are in different extension ROMs, and only Disk BASIC changes between them.
- The PC-8001mkII's four colours. Here they're M88's: black, red, green, or blue, magenta, cyan, and the one that's chosen. MAME
  has red, green and magenta, and marks that as unfinished.
- How loud a PC-88's YM2608 is beside its PSG. Here one of its FM channels is as loud as one of the YM2203's, so that music
  written for either has the same balance. MAME has the YM2608's FM half as loud again beside the PSG, and says that's unconfirmed.
- The SAM Coupé's interrupts: an interrupt is asked for during 128 T-states, where its manual says about 20 microseconds (120).
  The waits for memory and ports are Simon Owen's, from tests on a real one: every instruction takes the time in his table (but for
  the last pass of a repeated one, which has the time of the single one here), and the bars of his mode 1 test come out where his did.
- What a SAM Coupé does with a MIDI byte sent while another is going out. Here the new one goes, and the time starts again.
