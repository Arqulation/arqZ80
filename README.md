# arqZ80

An emulator of home computers built on the Z80, for ARM and x86 handhelds, as a libretro core and an app of its own.
It runs the Sinclair ZX Spectrum 16K, 48K, 128K, +2, +2A and +3 so far; [docs/ROADMAP.md](docs/ROADMAP.md) has what comes next.

## Games

`.tap` and `.tzx` tapes, `.dsk` and `.ipf` disks (and `.m3u` lists of them), `.z80` and `.sna` snapshots and 16K `.rom` cartridges, also in a `.zip` or `.7z`. A tape
starts by itself, on the model its name or its code asks for, and a disk on the +3.

## System ROMs

They go in the system folder, and are known by their contents, whatever they're called.

| Model | Files |
| --- | --- |
| 16K, 48K | `48.rom` |
| 128K | `128-0.rom`, `128-1.rom` |
| +2 | `plus2-0.rom`, `plus2-1.rom` |
| +2A, +3 | `plus3-0.rom` to `plus3-3.rom` |

## Controls

Pad 1 is a Kempston joystick: the D-pad and B. Its other buttons press keys, which the options change. Select opens the
on-screen keyboard: B presses a key, Y holds it down, and L and R turn to the tape's buttons.

## Building

```sh
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target arq_z80_libretro
```

`-DARQ_Z80_APP=ON` builds the app too (`arq_z80-app`). `specrun` runs games with no frontend, and `coretest` drives the
core as a frontend does.

## License

GPL-2.0-or-later. The parts from Arqulators keep their own notices (its README lists them).
