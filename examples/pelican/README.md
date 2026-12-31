# Pelican

![A pelican in a beret on a bicycle, with houses behind it](../../docs/pelican.png)

A pelican rides a bicycle through a European town. The large example of
[PlaystationEnvironment](../../README.md): it uses everything that a PlayStation has, within
what a PlayStation can do.

The same source is two programs:

- **on a PC**, a native program inside the library;
- **on the console**, a PS1 executable of 60 KB, on a disc that starts by itself.

On Beetle PSX the second one keeps 60 fields a second at 640x480, interlaced. That was
measured over a round of the town with each of twelve cameras: 4 to 10 of some 3,300 fields
were late. It has not run on a real console.

## Building and playing

It is built with the library's tests, or by itself:

```bash
cmake -S examples/pelican -B build-pelican && cmake --build build-pelican --parallel
```

```bash
build-pelican/pelican
```

From the library's own build it is `build/examples/pelican/pelican`. The build also makes
the disc, `pelican-disc/pelican.cue` next to the program.

- With `ffmpeg`, or macOS's `afconvert`, the MP3 in `music/` becomes the disc's audio track.
  Without them the disc gets a waltz.
- With `mipsel-none-elf-g++` in the path, or in `~/.local/mipsel-none-elf/bin`, the console's
  program is on the disc as well, and the disc runs in an emulator.

| Pad | |
|---|---|
| D-pad, right stick | turn the camera |
| L1, R1 | field of view |
| L2, R2 | distance; the left stick moves nearer and higher too |
| Cross | bell, and a word from the pelican |
| Square | camera: yours, a tour, or from the square |
| Circle | the first camera again |
| Triangle | meters |
| Select | save the camera on the memory card |
| Start | pause and choose the music; skips the film |

The camera comes back from the card at the next start. On a PC the card is `pelican.mcr`
next to the program, or `--card FILE`. `native/main.cpp` lists the other options.

## What uses what

| Part of the console | Here |
|---|---|
| GPU | textures of 4, 8 and 15 bits, shading, three kinds of transparency, ordering tables, 480 interlaced lines from a single buffer; the film in 24 bits |
| GTE | every point, normal, light and matrix; haze; and polygons cut in four when they come near |
| MDEC | the opening film |
| CD-ROM | files, the film with XA sound, and music from an audio track |
| SPU | a waltz to choose instead, echo, bell, croak, gulls by pitch modulation, noise for the tyres and the fountain |
| Pads | digital and DualShock, with vibration, by interrupts |
| Memory card | the camera, in a proper file with a title and an icon |
| DMA | all channels but the expansion port's |
| Counters | lines of the picture, and the music's time |
| Scratchpad | the points of the part that is being drawn |

The big screen in the square shows the ride itself: the GPU takes its own picture as a texture.

## How it keeps up

At 640x480 there is only room for one picture in VRAM, so there is no second one to draw in.
The GPU can leave out the lines that are on the television, and draws the other field's
meanwhile. That works only if each list is done within a field, and starts after VBlank, when
the GPU knows which lines those are.

A field has 263 lines' time for the CPU and 239 for the GPU. The meters show how much of it
goes. On the console that is measured. On a PC, which is far too fast for that, it is worked
out from what was drawn (`native/meter.cpp`), with Beetle PSX's costs for drawing and a fit
to 24 measurements there for the CPU.

What it took:

- the loop over polygons is small enough to stay in the 4 KB instruction cache, next to
  everything that calls it. Eight specialised loops were slower than this one;
- streets and houses have a simpler version for farther away, and textures come in three sizes;
- faces that nobody can see from anywhere were removed beforehand;
- the pelican's light is worked out for half of it in each field;
- when time gets short, small and hidden things are left out (`scene::budget()`).

## Files

| Path | What |
|---|---|
| `src/` | the game, for both machines; `hardware.hpp` is all that it knows of them |
| `native/` | the PC's side, and the estimated meters |
| `ps1/` | start-up code, interrupts and memory layout for the console |
| `disc/` | makes the disc: file system, film, sounds and music |
| `blender/` | makes `assets/`: models, light, textures, movement and the film |
| `assets/` | the results, so that Blender is not needed to build |
| `music/` | the ride's music |

After changing something in `blender/`:

```bash
blender -b --factory-startup -P examples/pelican/blender/build_assets.py -- textures models
```

Without words at the end it also renders the film again, which takes some minutes.

The music is "La Course aux Jouets", by this repository's owner, made with Suno.
