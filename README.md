# arqZ80

An emulator of home computers built on the Z80, for ARM and x86 handhelds, as a libretro core and an app of its own.
It runs the Sinclair ZX Spectrum 16K, 48K, 128K, +2, +2A and +3, their Timex relatives the TC2048, TC2068 and TS2068, the Russian Pentagon with its Beta Disk drive, and the Amstrad CPC 464, 664 and 6128, the 464 Plus and 6128 Plus and the GX4000 console, the ZX81 and ZX80, the Sharp X1, X1 turbo and X1 turbo Z, the NEC PC-8801mkIISR, and the SAM Coupé; [docs/ROADMAP.md](docs/ROADMAP.md) has what comes next.

## Games

`.tap`, `.tzx` and `.cdt` tapes, `.dsk` and `.ipf` disks and the Pentagon's `.trd` and `.scl` ones (and `.m3u` lists of either), `.z80`, `.sna` and `.szx` snapshots, 16K `.rom` cartridges and the Timex 2068s' `.dck` ones, and the CPC Plus's and GX4000's `.cpr` (or their bare `.bin`), and the ZX81's `.p`, `.p81` and `.81` and the ZX80's `.o` and `.80` programs, also in a `.zip` or `.7z`. A tape
starts by itself, on the model its name or its code asks for. A disk starts on the +3 or the CPC, whichever its folder's
name or its contents say it's for, and a `.cdt` on the CPC; a folder or a name with Timex, TC2048, TC2068 or TS2068 in it picks that machine; Computer in the options settles it by hand.

A game on several tapes, or both sides of one, is changed from the frontend's disk menu: put them in a zip or an `.m3u`, or start the file named "Side A", "Part 1" or "Tape 1" with the others beside it. A zip of X1 or PC-88 disks starts with the first that can start, by name, so a disk to save on may come before it; the next one is in the second drive. In the app's Load Game, left or right on a zip or `.7z` with several files lists them, to start with another.

A Spectrum or CPC tape can be a `.wav` recording too. Keep it in a folder named for its machine, such as `zxspectrum` or `amstradcpc`, or choose the machine in Computer: elsewhere a `.wav` is taken for an X1's.

ZX81 and ZX80 tapes, `.tzx` ones too, are known by what's on them, and load at once. One that doesn't start itself is given RUN. The `.tzx` files of a zip play one after another, for a game whose characters are on a tape of their own, and so do the tapes in an `.m3u`. Quicksilva's character and sound boards are there for the games that use them. So is the 8K of RAM that many add-ons put at 2000, once a program shows its own characters from it.

A Sharp X1's disks are `.d88`, `.mfm` and `.2d` ones, started by its own ROM. It has two drives, and many games want a disk in each: the second has the game's second disk by itself, and Second Disk Drive in the options puts another there. A few disks
only hold programs for Sharp's BASIC, and stop at the ROM's menu with "File mode error". With the X1 turbo's files in the system folder they run on a turbo, as games for it need, and plain X1 games too; Sharp X1 Model in the options chooses. The turbo Z there has 4,096 colours and 64 KB more memory, for the few programs made for it. The turbo also reads and writes high-density `.d88` disks, with a blank one
to save on beside them, and has
Sharp's mouse: yours moves it, or the right stick, with R2 and L2 as its left and right buttons once a program uses it.

Its tapes are Sharp's `.tap` ones and `.wav` recordings. The ROM starts those in machine code. One in BASIC needs Sharp's BASIC in the system folder, or dB-BASIC if it was made for that, and is given LOAD and RUN by itself.

NEC PC-88 disks are `.d88` and `.mfm` ones too. Which of the two computers one is for goes by its folder's name (one with PC88 or PC-88 in it, or X1), then by how the disk starts, and Computer in the options settles it by hand. It has two drives like the X1, with an option of
their own, and a blank disk to save on. When several disks of a game can start, one called the system or program disk goes before one called the data or user disk. The computer has a switch for the kind of BASIC: V2 for games of 1985 and after, V1 for older ones. Auto, in PC-88 Mode in the options, starts in V2 and again in V1 when a game sets its colours the old way, or shows nothing at all for about ten seconds. An older game that
still stops or has odd colours may need V1S picked by hand, and one that says it wants V2 needs V2.

PC-88 tapes are `.t88` and `.cmt` ones. arqZ80 picks V1 or the older N mode by what's on the tape, and types the commands that load and start it; a few tapes want more typed, as their instructions said, for which there's the on-screen keyboard. Tape Loading on Fast plays
them four times as fast. A `.n80`, a PC-8001 program's memory, starts at once. N-mode tapes and `.n80` files need `n80.rom`.

N80 in PC-88 Mode is a PC-8001mkII, for the disks and tapes in its N80-BASIC. It needs `n80_2.rom`, or MAME's `pc8001mk2.zip`, in the system folder. Auto picks it for a tape that uses that BASIC's own commands; for a disk pick it by hand. N80SR is a PC-8001mkIISR, with `n80_3.rom` and `n80_2sr.rom`, or MAME's `pc8001mk2sr.zip`; Auto picks it for disks made with that computer's system disk. The PC-8001's own disks and tapes run in the N mode, which Auto finds too; if a disk of its doesn't start, pick N by hand.

The later PC-8801s could type in Japanese, with a dictionary in ROM (`n88jisho.rom`). Their Japanese BASIC wants PC-88 Memory Card at 128 KB or more. The keys for it are F6 (convert), F7 (decide), F8 (full width, which turns it on) and F9 (PC), and on the on-screen keyboard's second page.

To save on a PC-88 or X1 tape, choose the blank tape in the frontend's disk menu before the game records, and the game's own again after. It's kept in the save folder as `<game>.saved.t88`, or `.saved.tap` for the X1, both formats that other emulators use too. An X1's holds nearly three minutes. Choosing it again winds it back to its start: to load what was saved, and before saving again, which goes over what was there.

The PC-88 runs at 4 MHz. PC-88 Speed in the options makes it 8 MHz, as on the models of 1986 and after: some late programs need it or are smoother with it, and many older games run too fast or don't start.

High-density disks run in the later models' drives, which need `ma_disk.rom`, or MAME's `pc80s31k.zip`, in the system folder. PC-88 Disk Drives in the options has those drives for other games too, such as ones on 80-track disks.

PC-88 Memory Card in the options adds 128 KB to 2 MB, which a few programs use.

PC-88 CD-ROM games are `.cue`, `.chd`, `.ccd`, `.iso`, `.mds` or `.ecm` ones, in a `.zip` or `.7z` too, and need `cdbios.rom`, or MAME's `pc8801mc.zip`, in the system folder. They run as on a PC-8801MC: at 8 MHz, with the YM2608 built in and 128 KB more memory. Each has two blank disks, one in each drive, for the games that save on them or copy themselves there. For a game that came with floppy disks as well, make an `.m3u` playlist with the CD on the first line and the disks after it. Hold Stop as it starts to get to BASIC instead of the CD.

The PC-88 has a Sound Board II, with a YM2608, beside its own sound chip; PC-88 Sound Chip in the options takes it out, or builds the YM2608 in as in the later models: six FM channels in stereo, drums and samples, for the games and music disks that look for one. Its drums need `ym2608_adpcm_rom.bin`, which may be in MAME's `ym2608.zip`.

A PC-88 mouse goes in the joystick's socket, and Joystick Socket in the options says which is there. On Auto it's a joystick until a program looks for a mouse. Yours moves it, or the right stick, with R2 and L2 as its left and right buttons then. For the few games that ask for a serial (RS-232C) mouse, one is always there as well: choose it in the game, and leave PC-88 Speed at 4 MHz if it says so.

SAM Coupé disks are `.dsk` and `.mgt` ones, known by what they start with. For one that doesn't start by itself, a folder called SAM Coupé says so, or Computer in the options. The disk starts without the computer's test of its memory being waited for. The computer has 512 KB, or with Memory in the options 256 KB, or the 1 MB pack as well, and a second drive, which has the game's second disk or the one that Second Disk Drive picks. A blank disk to save on is in the frontend's disk menu.

SAM Coupé tapes are `.tzx` ones, known by their first header, and start by themselves. They play while the program listens, and four times as fast unless Tape Loading is on Real Time. The SAM's mouse is always there: yours moves it, or the right stick, with R2 and L2 as its left and right buttons once a program uses it. Its MIDI sockets are the frontend's MIDI input and output.

## Cheats

A cheat is a byte of RAM kept at a value, and put back as it was when it's turned off. These are understood, and several can be joined with `+`:

- `POKE 35136,0`, as magazines printed them (hexadecimal after `&`, `#` or `$`)
- `8940:00`, in hexadecimal, and `3/C000:00` for a bank of a 128K's or a 6128's
- `Z 8 35136 0 195`, the lines of `.pok` files, which RetroArch's own Spectrum cheats use

They wait until the tape or the disk has been still for five seconds, as many games unpack themselves once they've loaded.

## System ROMs

They go in the system folder, and are known by their contents, whatever they're called; only the Plus's cartridge goes by its name.

| Model | Files |
| --- | --- |
| 16K, 48K | `48.rom` |
| 128K | `128-0.rom`, `128-1.rom` |
| +2 | `plus2-0.rom`, `plus2-1.rom` |
| +2A, +3 | `plus3-0.rom` to `plus3-3.rom` |
| Timex TC2048 | `tc2048.rom` |
| Timex TC2068, TS2068 | `tc2068-0.rom`, `tc2068-1.rom` |
| Pentagon | `128p-0.rom`, `128p-1.rom` (the same as `128-1.rom`), `trdos.rom` (TR-DOS 5.03) |
| CPC 464 | `cpc464.rom`, and for disks, on the drive that was sold for it, `cpc_amsdos.rom` |
| CPC 664 | `cpc664.rom`, `cpc_amsdos.rom` |
| CPC 6128 | `cpc6128.rom`, `cpc_amsdos.rom` |
| ZX81 | `zx81.rom` |
| ZX80 | `zx80.rom` |
| Sharp X1 turbo and turbo Z | `iplrom.x1t`, `fnt0816.x1`, `fnt0808.x1`; for its kanji MAME's `x1turbo.zip`, or `kanji1.rom` to `kanji4.rom` out of it |
| Sharp X1 | `iplrom.x1`, `fnt0808.x1`; for tapes in BASIC `cz8cb01.2d`, a disk with HuBASIC CZ-8CB01, or `db-basic.2d`, the disk with dB-BASIC |
| NEC PC-8801mkIISR | `n88.rom`, `n88_0.rom` to `n88_3.rom`, `n88sub.rom` (the disk drives'), `n88knj1.rom`; for more kanji `n88knj2.rom`, for the dictionary of the later models' Japanese BASIC `n88jisho.rom`, for the N mode `n80.rom`, for N80 `n80_2.rom`, and for N80SR `n80_3.rom`, `n80_2sr.rom` (`n80_2.rom` does too) and, for its hiragana, `fonthira.rom` |
| SAM Coupé | `samcoupe.rom`, version 3.0 or 3.1, or MAME's `samcoupe.zip` |
| CPC 464 Plus, 6128 Plus | the cartridge they came with, as `cpc_plus.cpr`; none is needed for a game on a cartridge. With it there, a disk or tape made for a Plus gets one by itself |

## Controls

Pad 1 is a Kempston joystick on the Spectrum, the first of its own two on a Timex 2068, and the first joystick on the CPC: the D-pad and B. The ZX81 and ZX80 had none, so there they press the arrows' keys, 5 to 8, and 0. On the X1 it's the first joystick, B and A its two triggers. On the PC-88 it's a joystick, and also the keys that most games read instead: the number pad's 8, 2, 4 and 6 with Space, or the cursor keys. The SAM Coupé's joysticks are keys, 6 to 0 for the first and 1 to 5 for the second; Pad 1 Directions has other keys for it. Its other buttons press keys, which the options change. Select opens the
on-screen keyboard. Each stick moves over half of it and L2 and R2 type; the D-pad and A do too. Y holds a key down, and so do two taps on Shift, Control and the like; X deletes, Start enters, and L and R turn to its other pages (the tape's buttons, or the number pad and cursor keys). For a controller without sticks, set Two-Thumb Typing to Buttons; on a touch screen, touch the keys. R3, or a finger on the arrow at the keyboard's corner, moves it to the top of the picture and back; Keyboard Position says where it opens. Keyboard Typing Buttons has L and R type instead of L2 and R2, and Keyboard Opacity sets how much of the picture the keys hide (50% at first). The left stick presses the D-pad too, unless Left Stick as D-Pad is off. On a CPC Plus or a GX4000 it's also the analog joystick in their own socket for one, for a game that has the choice.

## Building

```sh
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target arq_z80_libretro
```

`-DARQ_Z80_APP=ON` builds the app too (`arq_z80-app`). `specrun` runs games with no frontend, and `coretest` drives the
core as a frontend does.

## Credits

How the CPC's video chip behaves is after the ["Amstrad CPC CRTC Compendium"](https://shaker.logonsystem.eu/ACCC1.11-EN.pdf) by Longshot of Logon System (CC BY-NC-ND): technical information sourced from it, and compared with the results of his SHAKER tests, on [their site](https://shaker.logonsystem.eu).

## License

GPL-2.0-or-later. The parts from Arqulators keep their own notices (its README lists them).
