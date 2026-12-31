# Agent guide

For automated contributors to `PlaystationEnvironment`, a C++23 library that runs PS1 game
code as a native desktop program. [`README.md`](README.md) says what it does and how it is
used, and [`PROGRESS.md`](PROGRESS.md) where the work stands, what was decided and why, and
what was found out about the hardware. Read both first, and keep them true.

## Working rules

- Work on the branch that is checked out. Never create, choose or switch branches.
- The owner decides when to commit, push, open a pull request, tag or release. Do none of
  it unasked, and do not propose it.
- `git status` first, and leave changes that are not yours alone.
- `../StreetsOfRageProject/MegaDriveEnvironment`, where parts of this come from, is
  read-only from here.
- Beetle PSX is GPL-2.0 and this library is MIT. Read Beetle to learn how the hardware
  behaves; never copy or translate its code.
- Do not add Sony's code, BIOS images, or anything from a game.

## Layout

| Path | What |
| --- | --- |
| `include/PlaystationEnvironment/` | public headers, included as `"system/graphics/GPU.hpp"` |
| `src/` | the implementation, in the same folders; `Presenter*.` is internal |
| `tests/` | one `NAME_test.cpp` for each CTest test; `support/` has the shared parts |
| `tests/vectors/` | register scripts with Beetle's answers |
| `tests/programs/` | the interpreter's command line, the test disc, the game the Python tests play |
| `tests/manual/` | the window demo |
| `examples/triangle/` | the README's example, also a CMake project of its own |
| `examples/pelican/` | the large example, native and as a PS1 program; its README explains it |
| `examples/lost_island/` | a game in four layers, native and as a PS1 program; its README explains them |
| `tools/beetle/` | the reference emulator: a separate project, never part of the library's build |
| `python/`, `docs/` | the remote client and the protocol |

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Before calling something done, also run the tests in a static build
(`-DPLAYSTATION_ENVIRONMENT_BUILD_SHARED=OFF`), and with
`-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined"` and `-fsanitize=thread` when threads or
memory are involved. There should be no warnings with `-Wall -Wextra`. Build folders are
`build*/`, which git ignores.

A few tests watch the real clock, so a very busy host can fail them. Repeat a failure
alone before believing it, and make a test independent of load where that is possible.

## Architecture

- **One clock.** `Scheduler` counts CPU cycles (33.8688 MHz) and carries out events. Every
  timed thing is a `Scheduler::Event`. Due events run on its thread or, when a program
  touches a register, on the CPU thread first.
- **One lock.** The scheduler's lock covers all hardware. `SystemMemory` takes it around
  register accesses; RAM and the scratchpad are relaxed atomics without one. Event
  handlers and `IODevice` and `DMADevice` functions run with it taken, so they must be
  quick: no files, no sockets, no waiting.
- **Lock order.** SDL's joystick lock, `Controllers`' own, never after the scheduler's;
  `cardFilesMutex_` before the scheduler's; `remoteMutex_` last.
- **Three threads.** Main: window, SDL events, card files. CPU: `run()` and interrupts; the
  GTE and `CpuState` belong to it alone. Hardware: the clock. Remote access adds one.
- **Two bases.** `PlaystationEnvironment` for hand-written games, `RecompiledEnvironment`
  with registers and the kernel on top. Do not put what only recompiled code needs in the
  first.
- **Hosts and hardware.** SDL, files and sockets stay out of what a program can see through
  the console's addresses.
- Tests drive the clock by hand with `HeadlessConsole` and `advance()`. Those that call
  `boot()` derive from `Offline<>`, which leaves the remote port alone, and run with SDL's
  dummy drivers.

## Changing how the hardware behaves

1. Look it up in [psx-spx](https://psx-spx.consoledev.net/), and see what Beetle does.
2. Write a register script, or extend a `tools/beetle/generate_*.py`, and record Beetle's
   answers with `record.py`. `tools/beetle/README.md` explains both. Try random data
   beyond what the tests keep.
3. Where the two disagree, follow psx-spx, and say so in the script and in `PROGRESS.md`.
   Where psx-spx is unsure, follow Beetle.
4. Do not change recorded answers by hand.

The protocol, `python/`, `docs/remote-access-protocol.md` and their tests change together.
So do `examples/triangle/main.cpp` and its copy in the README.

`examples/pelican/src` is compiled for the console too: no standard library there, no
floating point, and `flush()`/`refresh()` around DMA. Its time per field is measured on Beetle.

## Style

- Follow the code around: four spaces, about 120 columns, comments that say why, in plain words.
- Names are the PS1's (`p_byte`, `p_half`, `p_word`; a word has 32 bits), and addresses are
  written as in psx-spx.
- Public headers explain what a user has to know. Limits belong there and in
  `PROGRESS.md`, not in excuses at the place of the bug.
