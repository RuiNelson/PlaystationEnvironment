# PlaystationEnvironment

Runs PS1 game code as a normal desktop program: a C++23 library with the console's
hardware behind its real addresses.

![A shaded triangle](docs/triangle.png)

The CPU is not emulated. A game is a C++ class whose `run()` is the program on the disc,
so the debugger, the profiler and the sanitizers work on it as on any other program. It
can be written by hand or come out of a recompiler. What it reads and writes at
`1F801810h` is a GPU, at `1F801C00h` a sound processor, and so on, checked against the
[Beetle PSX](https://github.com/libretro/beetle-psx-libretro) emulator. No BIOS image is
needed.

It is the PS1 counterpart of
[`MegaDriveEnvironment`](https://github.com/RuiNelson/MegaDriveEnvironment), and works
the same way.

## State

| Part | What there is |
| --- | --- |
| Memory | 2 MiB of RAM with its mirrors and segments, scratchpad, DMA, timers, interrupts |
| GPU | All drawing commands and display modes, pixel for pixel, at the console's resolution |
| GTE | Every register and command, exact to the bit |
| SPU | 24 voices, envelopes, noise, pitch modulation, reverb, the interrupt |
| CD-ROM | CUE, BIN and ISO images, data, audio tracks and XA sound |
| MDEC | 4, 8, 15 and 24-bit pictures |
| Pads | Two players with digital pads or DualShocks, vibration, a screen to set them up |
| Memory cards | Raw images of 128 KiB |
| BIOS | The kernel's functions, written natively, for recompiled programs |
| Remote access | A TCP server and a [Python client](python/README.md) to watch and drive a game |

Nine example programs of the PS1 SDK PSn00bSDK, one of them a video player, give the same
picture as Beetle PSX in every pixel, run by an interpreter that belongs to the tests. **No
commercial game has been tried, and it has only run on macOS**; the code compiles for
Linux, and is meant for Windows too.

Not there: the texture cache, the time the GPU takes to draw, multitap, link cable, light
guns, and discs with several sessions or LibCrypt. Native code does not take the time a
PS1 would, so a game that counts on the speed of the CPU needs care.
[`PROGRESS.md`](PROGRESS.md) has the details.

## Build

Needs CMake 3.24, a C++23 compiler, and a network connection the first time: CMake
downloads yaml-cpp, zlib and libpng, and SDL3 when it is not installed.

```bash
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Then there is something to look at:

```bash
build/playstation_environment_window_demo
```

And a real PS1 program, or the CUE sheet of a disc, can be run without a window by the
tests' interpreter:

```bash
build/playstation_environment_run_program PROGRAM.exe --frames 300 --picture out.png
```

| CMake option | Default | |
| --- | --- | --- |
| `PLAYSTATION_ENVIRONMENT_BUILD_SHARED` | on, off with MinGW | a shared library, or else a static one |
| `PLAYSTATION_ENVIRONMENT_SHARED_DEPS` | off | yaml-cpp, zlib and libpng as shared libraries too |

## A first game

This is [`examples/triangle`](examples/triangle), the picture above.

```cmake
add_subdirectory(PlaystationEnvironment)
add_executable(triangle main.cpp)
target_link_libraries(triangle PRIVATE PlaystationEnvironment::PlaystationEnvironment)
```

```cpp
#include "system/PlaystationEnvironment.hpp"

class Triangle final : public PlaystationEnvironment {
    void gp0(p_word word) {
        memory().writeWord(0x1F801810, word);
    }
    void gp1(p_word word) {
        memory().writeWord(0x1F801814, word);
    }

    void run() override {
        gp1(0x00000000); // reset the GPU
        gp1(0x08000001); // 320 by 240, NTSC
        gp1(0x06C60260); // where the picture lies on the television
        gp1(0x07040010);
        gp1(0x03000000); // display on

        p_word x = 160, y = 120;
        for (p_word top = 240; !shouldQuit(); top ^= 240) { // two pictures, one under the other
            const PadState pad = controllers().state(0);
            x += pad.held(PadButton::Right) - pad.held(PadButton::Left);
            y += pad.held(PadButton::Down) - pad.held(PadButton::Up);

            gp0(0xE3000000 | top << 10); // draw only inside this one,
            gp0(0xE4000000 | (top + 239) << 10 | 319);
            gp0(0xE5000000 | top << 11); // from its corner on

            const auto position = [&](int across, int down) { return ((y + down) & 0xFFFF) << 16 | ((x + across) & 0xFFFF); };
            gp0(0x02401010); // clear it
            gp0(top << 16);
            gp0(240 << 16 | 320);
            gp0(0x300000FF); // red, green and blue corners
            gp0(position(0, -50));
            gp0(0x0000FF00);
            gp0(position(-60, 50));
            gp0(0x00FF0000);
            gp0(position(60, 50));

            waitForInterrupt();      // until VBlank
            gp1(0x05000000 | top << 10); // show it
        }
    }
};

int main() {
    Triangle game;
    game.setWindowTitle("Triangle");
    game.boot();
}
```

What to know to go on:

- **Names:** a `p_word` has 32 bits, a `p_half` 16 and a `p_byte` 8. Memory is
  little-endian. Pointers of the host mean nothing to the hardware: DMA reads what was
  written with `memory()`.
- **Threads:** `boot()` belongs to the main thread and returns when `run()` does. `run()`,
  `vSync()` and `onInterrupt()` are called on a thread of their own, and the console's
  clock runs on a third one.
- **Interrupts** are handled inside `waitForInterrupt()` and `pace()`. A loop that waits
  for something in RAM has to call `pace()`. Only VBlank is let through at first; the
  others are turned on in I_MASK, `1F801074h`.
- **Breakpoints** stop the console as well: its clock waits at the next VBlank.
- **Locks:** memory and registers can be used from any thread. The functions of `gpu()`,
  `spu()`, `cdrom()` and the like need `scheduler().lock()`.
- **Discs and cards:** `loadDisc()` before `boot()`, `insertMemoryCard()` at any time.
  `disc()->readFile()` reads a file directly, without the drive.

`controllers().state()` is a short cut. On the console a program talks to the pads
through the serial port at `1F801040h`, which works here too.

The comments in
[`PlaystationEnvironment.hpp`](include/PlaystationEnvironment/system/PlaystationEnvironment.hpp)
say the rest.

[`examples/pelican`](examples/pelican) is a large one, which uses all of the hardware: film,
music from the disc, memory card, and a town in 3D at 640x480 and 60 fields a second. The same
source also makes a program for the console.

![A pelican on a bicycle in a town](docs/pelican.png)

[`examples/lost_island`](examples/lost_island) is an action adventure on an open island, at 320x240
and 30 pictures a second, in four layers from a small C library up to the game. Its first part can
be played.

## Recompiled programs

Derive from
[`RecompiledEnvironment`](include/PlaystationEnvironment/system/RecompiledEnvironment.hpp)
instead. It adds the CPU's registers, the BIOS functions, a register of the overlays that
are in RAM, and reports of jumps to addresses without code. The generated code calls
`pace()` at backward branches and sends calls to `A0h`, `B0h` and `C0h` and syscalls to
`bios()`. The recompiler itself is not part of this project.

## Keys

| Key | |
| --- | --- |
| Ctrl+F | fullscreen |
| Ctrl+Q | quit |
| Ctrl+R | restart |
| Ctrl+P | save the picture as `screenshot_NNN.png` |
| Ctrl+S | save all of VRAM as `vram_NNN.png` |
| Alt/Option+key | whatever the game does in `handleOptionHotkey()` |

`setDebugUtilities(false)` turns off all but the first two.

| Pad 1 | Key | Pad 1 | Key |
| --- | --- | --- | --- |
| Up, Left, Down, Right | W, A, S, D | L2, L1, R1, R2 | Y, U, I, O |
| Square, Cross, Circle, Triangle | H, J, K, L | L3, R3 | 1, 3 |
| Select, Start | N, M | Analog | B |

Gamepads work as they come. `runControlsConfig()` opens a screen to change all this, which
is kept in `controls.yaml` in the working directory; the demo has it as
`--config-controls`.

## The picture

`display()` has these settings, which can be changed at any time. The constructor takes the
synchronization too, and the window's first size.

- **Synchronization:** `InternalTimer` follows the console's own clock; `VSync`, `VSync2`
  and `VSync3` show a frame for every one, two or three refreshes of the monitor.
- **Scaling filter:** `Hybrid`, `Nearest`, `Bilinear`, or `MetalFX` on a Mac.
- **Integer scaling** draws only whole multiples of the picture's lines.

`setTurboMultiplier()` makes the console faster.

## Remote access

While a game runs, it listens on TCP port 6970 **on all network interfaces, without asking
who connects**. Whoever can reach the port can read and change the console.
`setRemotePort(0)` before `boot()` turns it off.

```python
from playstation_remote import Buttons, PlaystationClient

with PlaystationClient() as console:
    console.press_buttons(Buttons.RIGHT, frames=30)
    console.read_framebuffer().save_ppm("picture.ppm")
```

The [client's README](python/README.md) and the
[protocol](docs/remote-access-protocol.md) have the details.

## How it is checked

[`tests/vectors`](tests/vectors) has what Beetle PSX answers to register accesses,
drawing commands, sounds, pictures and disc commands, and `ctest` compares the library
with that. Neither the emulator nor a PS1 compiler is needed for it.
[`tools/beetle`](tools/beetle/README.md) makes such recordings and compares whole
programs. Where Beetle and the [psx-spx](https://psx-spx.consoledev.net/) documentation
disagree, the library follows the documentation; `PROGRESS.md` lists where.

## Licence

[MIT](LICENSE). Parts by others are listed in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). Beetle PSX is under the GPL; none of
its code is in here.
