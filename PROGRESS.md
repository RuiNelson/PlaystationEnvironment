# Progress

Working notes for picking this project up again. Update the status and the
checklist as work goes on.

## Status

Last updated: 2026-12-31.

**All ten stages are done.** The library opens a window and draws, plays sound, has
the GTE, takes input from keyboards and gamepads as digital pads or DualShocks,
reads discs, decodes pictures, saves on memory cards, can be driven over TCP from Python,
and runs real PS1 programs through a test interpreter:
nine PSn00bSDK examples, two of them started from a disc, give the same picture as
Beetle PSX in every pixel, and the three with sound the same sound in every sample. One of
them plays a video with sound. All tests pass in the shared and static variants and under
the address and thread sanitizers. Only this Mac has been tried, no real gamepad (the
tests use virtual ones), and no game: the discs are made up. For Linux everything
compiles, with clang and libstdc++, but it has not been linked or run; Windows is untried.

- [x] 1. Base, and the Beetle PSX tool
- [x] 2. GPU
- [x] 3. GTE, CPU state and BIOS core
- [x] 4. Pads
- [x] 5. SPU
- [x] 6. CD-ROM
- [x] 7. MDEC
- [x] 8. Memory cards
- [x] 9. Remote access and Python client
- [x] 10. Docs

**The pelican example** (`examples/pelican`) uses all of the hardware in one game: 640x480
interlaced at 60 fields a second. Its source also builds as a PS1 program, which keeps that
rate on Beetle PSX, so it is the first program written for both. Its README tells how.
A CTest test loads its disc, plays its film and looks at the ride.

**Lost Island** (`examples/lost_island`) is a game that is being made with the library: a
young woman alone on an island, at 320x240 and 30 pictures a second, native and as a PS1
program. Its GAME.md says what it is. The first part, from the wreck to the lookout, is there with
its animals, magic, sounds, scenes and saved games. It plays itself as a test, and comes to the
same state on the PC and on Beetle PSX, where no picture is late, in its own game or in a survey of
the whole area. The owner has played it on the PC, and finds its sounds and difficulty right. All eight
stages are done. Since then regions of the island, animals, some models and sounds come from the
disc while the game goes on, without ever deciding what happens in it. The owner has played that on an
emulator, and asked for a better jaguar: it is now larger, has a painted coat, 22 movements, a fight in
three parts with music, and two scenes, and no other animal comes while it is there. She wakes in a scene of her own, with a
detailed face that comes from the disc while the shot before it is shown. The rest of the island, which
its GAME.md has under "Later", is the owner's to decide.

### Where to resume

The plan is finished; what comes next is the owner's to say. What has never been tried,
and would show the most:

- a commercial game, from a disc image or recompiled. `run_program` in the tests runs
  one without a window, and logs the kernel functions it misses;
- a real gamepad, listening to the sound, running it on Linux, and Windows.

Known limits of what is there:

- The GPU never reports being busy drawing, and the texture cache is not
  modelled.
- The kernel does a sector of a memory card every second VBlank, as psx-spx describes
  the real one. It reads the card directly, not through the serial port. There is no
  multitap, so ports 01h-03h and 11h-13h have no card, and its functions `dev_card_*`
  and `testdevice` are not there.
- Remote access listens on all interfaces without asking who connects, on port 6970,
  unless `setRemotePort(0)` turns it off. In lockstep, a program that waits in a loop of
  its own gets 10 ms to finish a frame's work, because it cannot be seen that it waits.
- Card images are raw, 128 KiB. Formats with a header are refused.
- The MDEC takes 512 cycles for every block, a console's average.
- The disc drive accepts any disc, never makes a read error, and knows only one
  session. LibCrypt data (SBI files), Video CD commands and playing XA from memory
  are not there. Seek times are rough guesses: psx-spx has none.
- Pausing during a seek works, where a console sometimes refuses.
- `CDROM::setFastLoading()` shortens reading and seeking, never sound.
- The SPU works in batches, so its interrupt can come up to 0.7 ms late. The
  registers are exact whenever they are read.
- The expansion port's sound input is not there: nothing can be plugged in.
- Changing threads (B(10h)) works for hosts that can go on at any address, such
  as the interpreter. Recompiled code would need a stack for each thread.
- A DualShock does not go back to digital mode when a game stops reading it for a
  second, as psx-spx says it does after a configuration command.
- To look at the window and try a gamepad:
  `build/playstation_environment_window_demo` (its options are at the top of
  `tests/manual/window_demo.cpp`; `--config-controls` opens the controls screen).
  To run a PS1 program:
  `build/playstation_environment_run_program PROGRAM.exe --picture out.png`.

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

**Beetle PSX** is pinned at commit `bbd539021cb31ae4dacd02788d1c45e9732583c7`
and builds unmodified on this Mac in a few seconds:

- the licence is GPL-2.0;
- it has a built-in OpenBIOS, chosen with the `override_bios` core option set to
  `openbios`, so no Sony BIOS file is needed;
- it loads PS-X EXE files directly, and `skip_bios` is a core option;
- it exposes main RAM and the scratchpad to a libretro frontend, but not VRAM;
- its EXE loader takes a stack pointer of 0 in the header literally, which
  crashes every PSn00bSDK program. `beetle_run` loads a corrected copy;
- its EXE loader sits in expansion region 1, which therefore reads as zero.

**PSn00bSDK examples:** all nine that the plan relies on build.
`beginner/hello`, `graphics/gte`, `graphics/balls`, `demos/n00bdemo`, `io/pads`,
`mdec/mdecimage` and `sound/vagsample` give Beetle's picture exactly, and the last one its sound too.
`system/timer` shows
counter values, which are close but not the same.
`cdrom/cdxa` and `mdec/strvideo` give Beetle's picture and sound, from discs that
`build_examples.sh` makes for them, and `cdrom/cdbrowse` lists the tests' disc.

**OpenBIOS**, the BIOS that Beetle has built in, does have the kernel's memory card
functions, made after those of a real one. `tools/beetle/programs/cards` uses them, and
gives the same answers and the same contents of the card on this library. It does not
have `_get_errno`, `_get_error`, `undelete`, `_card_clear` and the find mode; those follow
psx-spx, and so does refusing a length that is not whole sectors.

**Playing a video** was the first thing to use the disc, the MDEC, DMA and XA sound at
once, and showed two mistakes that nothing before had: a DMA transfer started while the
one before was over for its device, but not yet for its time, was lost; and Pause cut off
sound that had been read already. `tests/support/TestVideo.hpp` draws and compresses the
video, and ffmpeg can decode it too. At its very end Beetle plays seven samples of
something else, so only the first 4.2 of its 4.27 seconds of sound are compared.

**Hardware details that Beetle settled** are in the comments of
`tests/vectors/*.regs`. The less obvious ones:

- a DMA channel started while DPCR has it off waits, and runs once it is on;
- DICR keeps bits 0-5, 15 and 16-23, and raises the interrupt only when its
  master flag goes up;
- a root counter that resets at its target has a period of exactly the target;
- a counter sets its "reached" flag, and interrupts, also when a register write
  makes it equal to its target. Writing the value arms a one-shot again.

- **not settled:** counter 1 in its mode 1, "reset at VBlank". Here it goes back to 0 when
  VBlank begins, in Beetle when it ends. psx-spx does not say which. The pelican sets it to 0
  by itself for that reason.

- a triangle's colours and texture coordinates are worked out from its leftmost
  corner. If the first and third share that column it is the first; if two
  neighbours do, the later one;
- a rectangle is drawn in pairs of pixels. The second takes the texel after the
  first one's, or the same one at the end of a texture cache line, which shows
  when the first texel is odd.

- in 480-line interlace the field on screen is not drawn, and during VBlank that
  is always the first one. GPUSTAT bit 31 is the parity of the line of VRAM being
  shown. Sony-style `VSync` waits for it, so getting it wrong breaks such programs.

The rasteriser matched Beetle pixel for pixel on 1240 pictures of random
primitives, the GTE on 872,000 random register states, and the MDEC on 18,080 random
pictures, besides those the tests keep.

Where Beetle and psx-spx disagree, the library follows psx-spx:

- I_MASK bits 11-15 are always zero;
- GPUSTAT bit 25 follows bit 27 in DMA direction 3, and GP1(10h) indices repeat
  every 16;
- the serial port receives without the data register having been read first, and
  has the "sending finished" bit;
- a pad does not report L3 and R3 in digital mode;
- SPU: a pitch is capped at 4000h, not 3FFFh; a falling volume stops at zero instead
  of passing it for one sample; ADPCM shifts 13-15 count as 9; the interrupt needs
  the SPU turned on; single bytes can be read at odd addresses and not written; and
  the status shows transfer requests and the busy flag;
- MDEC: the status has the number of the current block, and a 0 in a quantisation
  table makes a 0;
- memory card: it knows the command that asks for its size (53h), and takes 31,000
  cycles to find a sector for reading;
- disc drive: with the filter on, real-time sound that is not played is left out;
  command 1Fh does not exist; Forward and Backward fail unless it is playing; and
  XA-ADPCM rounds once for each sample, not for each of the filter's two terms.

`sound/vagsample` needs that last one: it waits for the busy flag between two
uploads. On Beetle, which never sets it, the second starts inside the first and the
wrong data is played, so `build_examples.sh` adds a wait for the DMA.

Where psx-spx leaves the SPU's details open, or is less exact, the library follows
Beetle, which cites tests on a console for some of them: how ADPCM, interpolation and
reverb round, when a voice reads its data, the four samples before a voice starts, and
an exponential rise slowing down at 6000h itself. The noise timer has the rate of
psx-spx but, as in Beetle, a new rate counts at once.

psx-spx is unsure how the MDEC rounds, so that follows Beetle too: coefficients keep 4
bits of fraction and move half a step towards zero, each pass of the transform rounds,
and results wrap at 9 bits before they are limited to 8. Three more things about it:

- a new decoding command drops the pixels that have not been read;
- psx-spx says status bit 30 is also set once the last word has been received, but not
  until when. As in Beetle, it only means that the input is full;
- a picture without colour that ends with less than 32 words is given to DMA all the
  same. Beetle would wait for ever.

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

- The clock follows host time and turbo.
- It waits at VBlank until the CPU thread handles the interrupt, calls `pace()` or
  touches a hardware register, so a breakpoint freezes the console and a program
  with interrupts off does not.
- Due events are carried out by the hardware thread, or by the CPU thread when it
  touches a register first. One lock covers all hardware.
- Tests drive it by hand (`advance(cycles)`), with no thread or display.

**GPU:** GP0 commands draw immediately into 1024×512 VRAM on the thread that
sends them. DMA-complete interrupts arrive later, through the scheduler. At
VBlank the display area is copied out and presented.

**GTE:** all 64 registers and every command, bit-exact, including saturation
flags and the hardware division.

**SPU:** 24 voices, ADSR, noise, pitch modulation, reverb, SPU interrupt, CD/XA
input. It advances on the scheduler clock, because games read voice state back; MDE
renders in the audio callback instead. `SoundOutput` hands the sound to an SDL audio
stream, which has a lock of its own, so the lock-free ring first planned is not
needed. It plays up to 0.5% faster or slower to keep 45 ms waiting.

**Input:** `Controllers` turns SDL's events into what two players hold; `Pad` is
the protocol, and `SerialPort` the console's end of it. SDL sends gamepad events
with a lock of its own taken, so that lock always comes before the scheduler's and
never after it: motors are set from the main thread, and the Analog button is
picked up at VBlank.

**Recompiler support** is in `RecompiledEnvironment`, a subclass, so that
hand-written games do not carry it. The GTE is in the root class, for both.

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
