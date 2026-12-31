# Beetle PSX as the reference

Runs PS1 programs on [Beetle PSX](https://github.com/libretro/beetle-psx-libretro),
without a window, to find out how the hardware behaves.

This is a project of its own. The library's build never fetches or links Beetle,
which is GPL-2.0. Read its code to settle a question, but do not copy or
translate any of it into the library.

## Build

Needs macOS or Linux, CMake, make and a network connection the first time. It
fetches Beetle at a pinned commit and builds it unmodified.

```bash
cmake -S tools/beetle -B build-beetle
cmake --build build-beetle
```

## Run a program

```bash
build-beetle/beetle_run --frames 200 --pad 100:cross+up --output beetle-out program.exe
```

It writes `picture.png` (the last one), `ram.bin`, `scratchpad.bin` and
`sound.wav`. `--help` lists the rest. Beetle's built-in OpenBIOS is used, so no
BIOS file is needed.

Two things to know:

- PSn00bSDK leaves the stack pointer in the EXE header at 0, for "keep the
  BIOS's". Beetle's EXE loader takes the 0 literally and the program crashes at
  once, so `beetle_run` loads a copy with the usual stack address filled in.
- Beetle's EXE loader sits in the expansion region, so what an empty
  expansion port reads as cannot be learnt here.

## Record register behaviour

`record.py` runs the register scripts in `tests/vectors/*.regs` on Beetle and
writes what each read returned into the same file. The library's tests replay
the files on its own hardware and compare. Needs `mipsel-none-elf-gcc`, on PATH
or in `~/.local/mipsel-none-elf/bin`.

```bash
python3 tools/beetle/record.py --runner build-beetle/beetle_run tests/vectors/*.regs
```

The format is described at the top of `record.py`. `--check` compares without
writing. Reads that depend on exact timing carry a tolerance (`within`): the
player on the PS1 side spends some 40 cycles on each operation.
