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

It writes `picture.png` (the last one), `ram.bin`, `scratchpad.bin`, `sound.wav` and
`card.bin`, the memory card in slot 0. `--help` lists the rest. Beetle's built-in OpenBIOS is used, so no
BIOS file is needed.

Two things to know:

- PSn00bSDK leaves the stack pointer in the EXE header at 0, for "keep the
  BIOS's". Beetle's EXE loader takes the 0 literally and the program crashes at
  once, so `beetle_run` loads a copy with the usual stack address filled in.
- Beetle's EXE loader sits in the expansion region, so what an empty
  expansion port reads as cannot be learnt here.

## Compare whole programs

`compare.py` runs PS1 programs on Beetle and on this library, whose tests have an
interpreter for that, and looks for one of Beetle's pictures among ours. It has
to be the same in every pixel. `build_examples.sh` builds the PSn00bSDK examples
that the library can run so far.

```bash
tools/beetle/build_examples.sh programs
python3 tools/beetle/compare.py --beetle build-beetle/beetle_run \
    --ours build/playstation_environment_run_program programs/*.exe
```

`--pad cross+up` holds buttons down on both, and `--analog` plugs in a DualShock.
`--sound` compares what is heard instead, sample by sample. A program can also be the
CUE sheet of a disc; Beetle's BIOS needs some seconds to start one, so add
`--frame 700`. `build_examples.sh programs SDK build/playstation_environment_test_disc`
makes one of the CD-XA example and one of the video example, for which it is
`--frame 560` to `690`.

To have them among the tests, configure the library with
`-DPLAYSTATION_ENVIRONMENT_BEETLE_RUN=.../beetle_run` and
`-DPLAYSTATION_ENVIRONMENT_TEST_PROGRAMS=.../programs`, both as full paths.

`programs/cards` is one of our own: it tries the kernel's memory card functions and shows
what they answer. It takes a while: compare it with `--frame 800`.

## Record register behaviour

`record.py` runs the register scripts in `tests/vectors/*.regs` on Beetle and
writes what each read returned into the same file. The library's tests replay
the files on its own hardware and compare. Needs `mipsel-none-elf-gcc`, on PATH
or in `~/.local/mipsel-none-elf/bin`.

```bash
python3 tools/beetle/record.py --runner build-beetle/beetle_run tests/vectors/*.regs
```

The `cd*.regs` scripts need the tests' disc: add
`--disc build/playstation_environment_test_disc`, which makes it
(`tests/support/TestDisc.hpp`).

The drawing scripts, `gpu_*.regs`, are written by `generate_gpu.py`: random
primitives, the same ones every time. `generate_spu.py` does the same with random
voices, for `spu_*.regs`, and `generate_mdec.py` with compressed blocks, for
`mdec_*.regs`. To check more than the tests keep, give one of them a seed and a temporary folder, record the result, and pass the files to the
registers test:

```bash
mkdir -p /tmp/fuzz
python3 tools/beetle/generate_gpu.py /tmp/fuzz 42
python3 tools/beetle/record.py --runner build-beetle/beetle_run /tmp/fuzz/*.regs
build/playstation_environment_registers_test /tmp/fuzz/*.regs
```

`record.py --dump DIR` writes Beetle's pictures and sound out, and the test writes its own
to `$IMAGE_DUMP_DIR`.

The format is described at the top of `record.py`. `--check` compares without
writing. Reads that depend on exact timing carry a tolerance (`within`): the
player on the PS1 side spends some 40 cycles on each operation.
