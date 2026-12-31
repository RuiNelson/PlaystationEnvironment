# Progress

Working notes for picking this project up again. Update the status and the
checklist as work goes on.

## Status

Last updated: 2026-12-31.

**Planning is finished. No code has been written, and nothing has been built or
tested.** The repository holds only `README.md`, `.gitignore` and this file.

- [ ] 1. Base, and the Beetle PSX tool
- [ ] 2. GPU
- [ ] 3. GTE, CPU state and BIOS core
- [ ] 4. Pads
- [ ] 5. SPU
- [ ] 6. CD-ROM
- [ ] 7. MDEC
- [ ] 8. Memory cards
- [ ] 9. Remote access and Python client
- [ ] 10. Docs

### Where to resume

Stage 1. Start with the two things that have not been tried yet, because every
later stage relies on them:

1. build Beetle PSX, unmodified, on this Mac;
2. build the PSn00bSDK examples.

If either fails, settle that before writing the library.

## Goal

A PS1 counterpart of
[`MegaDriveEnvironment`](https://github.com/RuiNelson/MegaDriveEnvironment)
(MDE below). MDE runs Mega Drive game code as a native C++23 desktop program,
with the console's hardware modelled behind its real addresses. The CPU is not
emulated: a game subclasses the environment and implements `run()`.

This library does the same for the PS1. It owns memory, GPU, GTE, SPU, pads,
CD-ROM, MDEC, memory cards and remote access.

## Decisions

- **Consumers:** both hand-written C++ games and recompiled PS1 games.
- **Scope:** the whole console, built in stages.
- **GPU:** software rasteriser at PS1 resolution.
- **Interface:** hardware registers, as in MDE. No PSn00bSDK-compatible layer.
- **Reference emulator:** Beetle PSX.

Working rules:

- Work on the branch that is checked out. Never create or switch branches.
- The owner decides when to commit, push, open a pull request or release. Do
  not do any of these, or propose them, unasked.

## What was found out

**MegaDriveEnvironment** was read at commit `956d9fe`. A local copy is at
`../StreetsOfRageProject/MegaDriveEnvironment`: read it, do not change it.

**Tools on this Mac:** CMake 4.5.2, Ninja, Apple clang 21, SDL3 (Homebrew),
`mipsel-none-elf-gcc` 15.2.0 in `~/.local/mipsel-none-elf`, and PSn00bSDK with
its examples in `~/.local/psn00bsdk`.

**Beetle PSX** was looked at online, at commit
`bbd539021cb31ae4dacd02788d1c45e9732583c7`:

- the licence is GPL-2.0;
- it has a built-in OpenBIOS, chosen with the `override_bios` core option set to
  `openbios`, so no Sony BIOS file is needed;
- it loads PS-X EXE files directly, and `skip_bios` is a core option;
- it exposes main RAM and the scratchpad to a libretro frontend, but not VRAM.

## Source to reuse

Copy and adapt from MDE (same MIT licence).

| From MDE | Use here |
| --- | --- |
| `src/util/` (Logger, Font, Image) | Nearly as is |
| `CMakeLists.txt` | Same dependencies, options, MinGW and shared/static handling, renamed `PLAYSTATION_ENVIRONMENT_*` |
| `src/system/MegaDriveEnvironment.cpp` | `boot()`, restart, hotkeys, `waitForInterrupt()`, unknown-dispatch reporting. Drop the Streets of Rage RAM probes in `logFrame` and `reportUnhandledDispatch` |
| `VDP.cpp` window, async present, live settings, lockstep; `VDPPresenter{SDL,Metal}` | GPU window and presenters, for 8-bit colour and a 4:3 picture |
| `Controllers`, `ControlsConfigStore`, `config/controls/` | 14 buttons, L3/R3, two sticks |
| `RemoteAccess.cpp`, `python/`, `docs/remote-access-protocol.md` | Same framing, PS1 commands |

Not carried over: tile art, Mode 48, sprite limits, and frame generation (its
motion vectors come from VDP layers). MetalFX upscaling stays.

## Reference emulator: Beetle PSX

[`libretro/beetle-psx-libretro`](https://github.com/libretro/beetle-psx-libretro)
plays the part Genesis Plus GX plays for the Mega Drive, set up like
`../StreetsOfRageProject/StreetsOfRageRecompilation/tools/soundtrack`.

- `tools/beetle/` is a separate CMake project that fetches Beetle at the pinned
  commit above and builds it unmodified. The library's own build never fetches
  or links it.
- `beetle_run`, a small headless libretro frontend, loads the core, runs a
  `.exe` or `.cue` for a number of frames with scripted pad input, and writes
  out the picture, RAM, scratchpad and audio.
- It uses the software renderer at native size and the built-in OpenBIOS.
- Beetle is GPL-2.0 and this library is MIT. Beetle can be read to settle how
  the hardware behaves, but none of its code is copied or translated.

**Recorded results.** Small PS1 programs, built with PSn00bSDK, run fixed inputs
on Beetle (GPU command lists, GTE operations, SPU and MDEC data) and leave the
results in RAM, with VRAM read back through the GPU. Inputs and results are
stored in `tests/vectors/`, so the normal test run needs neither Beetle nor the
SDK.

## Design

**Layout** mirrors MDE: `include/PlaystationEnvironment/{system,config,util}`,
`src/`, `tests/`, `python/`, `docs/`. Under `system/`: `memory`, `timing`,
`cpu`, `graphics`, `gte`, `sound`, `controllers`, `cdrom`, `mdec`, `bios`,
`remote`.

**Root class** `PlaystationEnvironment`: `run()`, `vSync()`,
`onInterrupt(source)`, `pace()`, `waitForInterrupt()`, `onPowerOn()`,
`onReset()`, `loadExecutable(path)` (PS-X EXE), `loadDisc(path)`.

**Names follow the PS1:** `p_byte` / `p_half` / `p_word` and `readByte` /
`readHalf` / `readWord`. A word is 32 bits here, not 16 as in MDE.

**Memory:** little-endian; 2 MiB RAM with its mirrors, KUSEG/KSEG0/KSEG1, 1 KiB
scratchpad, I/O registers. Relaxed atomics, so remote reads are safe without
locks.

**Time** is the main departure from MDE. PS1 timers, DMA, CD and pads all raise
interrupts at set moments, so one `Scheduler` thread runs a 33.8688 MHz clock
and an event queue.

- The clock follows host time, turbo and the 50/60 Hz region.
- It waits at VBlank until the CPU thread has taken an enabled interrupt, so a
  breakpoint freezes the console.
- Tests drive it by hand (`advance(cycles)`), with no thread or display.

**GPU:** GP0 commands draw immediately into 1024×512 VRAM on the thread that
sends them. DMA-complete interrupts arrive later, through the scheduler. At
VBlank the display area is copied out and presented.

**GTE:** all 64 registers and every command, bit-exact, including saturation
flags and the hardware division.

**SPU:** 24 voices, ADSR, noise, pitch modulation, reverb, SPU interrupt, CD/XA
input. It advances on the scheduler clock and feeds a lock-free ring to SDL,
because games read voice state back. MDE renders in the audio callback instead.

**Recompiler support**

- `CpuState` (registers, HI/LO, COP0). MDE leaves registers to the host, but
  BIOS calls take their arguments in them.
- `Bios`: native versions of the A0/B0/C0 calls and syscalls. Unknown calls are
  logged by name and return 0. No BIOS image is needed or shipped.
- Overlays: PS1 games load code from disc into RAM, so one address can hold
  different functions at different times. A registry of address, size and hash
  is re-checked on `FlushCache`, and unknown-dispatch reports name the overlay
  as well as the address.

**Remote access** defaults to port 6970, so MDE (6969) and this can run
together. As in MDE, it listens on all interfaces without authentication; port 0
disables it.

**Left out of the first version:** multitap, link cable, light guns, GPU
texture-cache quirks, widescreen, upscaled rendering.

## Stages

Each stage ends with a clean build and all tests passing.

1. **Base:** CMake, utilities, `SystemMemory`, `Scheduler`, interrupt
   controller, DMA, timers, root class with boot and restart. Also
   `tools/beetle`, so every later stage has a reference.
2. **GPU:** GP0/GP1, rasteriser, VRAM transfers, linked-list DMA, display modes,
   presenters, frame and VRAM captures.
3. **GTE, CPU state and BIOS core:** exceptions, events, threads, heap, strings,
   printf, overlay registry. Adds the test interpreter described below.
4. **Pads:** serial port protocol, digital pad and DualShock with rumble,
   `controls.yaml`, configuration screen.
5. **SPU.**
6. **CD-ROM:** BIN/CUE images, command set, data reads, CD-DA and XA audio,
   ISO 9660, BIOS file calls, optional fast loading.
7. **MDEC:** 4/8/15/24-bit output through DMA.
8. **Memory cards:** 128 KiB raw images, one per slot, plus the BIOS card calls.
9. **Remote access and Python client** (`playstation_remote`): MDE's commands,
   with the VDP ones replaced by GPU, VRAM, GTE and SPU reads.
10. **Docs:** README, protocol, `LICENSE`, `THIRD_PARTY_NOTICES.md`,
    `.gitignore` entries, and `CLAUDE.md` with `AGENTS.md` linked to it. Leave
    out MDE's section telling agents to commit and push automatically.

## Verification

- **Build and unit tests,** in both shared and static variants:

  ```bash
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
  cmake --build build --parallel
  ctest --test-dir build --output-on-failure
  ```

- **Per subsystem:** scheduler-driven tests for timers, DMA and interrupts; GPU,
  GTE, SPU and MDEC results compared with those recorded from Beetle; synthetic
  disc and card images. Python tests run through CTest.
- **Real PS1 programs:** a small R3000A interpreter in `tests/support/`, never
  part of the library, runs programs against the modelled hardware.
  `tools/beetle/compare.py` runs the same program on Beetle and reports
  differences in picture, RAM and audio. PSn00bSDK examples to use:
  `graphics/gte`, `graphics/balls`, `demos/n00bdemo`, `io/pads`,
  `sound/vagsample`, `cdrom/cdxa`, `mdec/mdecimage`, `system/timer`. These tests
  register only when the SDK and `beetle_run` are found.
- **Hardware documentation:** psx-spx. Where it and Beetle disagree, note the
  difference in the test.
- **By hand on macOS:** a small windowed test program checks the Metal
  presenter, sound, a real pad and fullscreen, with `MTL_DEBUG_LAYER=1`.

## Main risks

- **Beetle is not a console.** Matching it can copy its mistakes, and its frames
  will not line up with ours exactly, so programs are compared at marked points
  rather than frame by frame.
- **Recompiled games are only proven indirectly,** through the interpreter,
  until a real recompiler uses the library.
- **Timing is approximate.** Native code has no cycle count, so games that
  depend on exact CPU timing may need per-game care.
- **BIOS coverage** starts with the calls the examples and common game libraries
  use; others show up in the log as they are hit.
