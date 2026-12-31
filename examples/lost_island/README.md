# Lost Island

Some time in the 17th century a ship from Portugal to Brazil is lost, and Maria Beatriz is washed
up on an island where nobody lives. A game for the PS1 at 320x240 and 30 pictures a second, and an
example of [PlaystationEnvironment](../../README.md).

**It is being made.** So far she can walk about on the island. The same source is two programs: a
native one, and one for the console on a disc that starts by itself.

## Building and playing

It is built with the library's tests, or by itself:

```bash
cmake -S examples/lost_island -B build-island && cmake --build build-island --parallel
```

```bash
build-island/lost_island
```

From the library's own build it is `build/examples/lost_island/lost_island`. The disc is next to it,
`lost-island-disc/lost_island.cue`, with the console's program on it when `mipsel-none-elf-g++` is in
the path or in `~/.local/mipsel-none-elf/bin`.

| Pad | |
|---|---|
| D-pad, left stick | run; with Cross, or the stick a little, walk |
| L1, R1, right stick | turn the camera |
| L2 | camera behind her |
| Select | meters |

The keys are in the library's README. `native/main.cpp` lists the options, and `game/src/main.cpp`
what `--set` can show.

## Four layers

Each layer sees the headers of those below it and no others: anything else does not compile. The
headers explain how to use them.

| Folder | What | In |
|---|---|---|
| `clib/` | memory, text, numbers: only what is needed, under 4 KB | C11 |
| `hw/` | registers, interrupts, DMA, GPU, GTE, pads, memory card, disc | C++23 |
| `engine/` | light and haze, drawing, the island, bodies, camera, letters | C++23 |
| `game/` | the game | C++23 |

There is no standard library, floating point, exception or RTTI above `clib/`, so that the console
can run it. `native/` and `ps1/` are the two machines below `hw/`.

| Header | For |
|---|---|
| `clib/memory.h`, `text.h`, `numbers.h` | arenas; `ec_format()`; sine, angle, root and random numbers |
| `hw/machine.hpp` | registers, allocating memory, DMA, waiting, time |
| `hw/gpu.hpp` | lists of commands, and two pictures that take turns |
| `hw/gte.hpp` | the coprocessor for geometry |
| `hw/pads.hpp`, `card.hpp`, `disc.hpp` | the controller, a saved game, files |
| `engine/maths.hpp` | vectors, matrices and angles, and which way the axes go |
| `engine/light.hpp` | the colours of the hour, with 16 levels of haze |
| `engine/draw.hpp` | camera, models, surfaces, shadows, glows |
| `engine/world.hpp` | the island's ground and things: to draw, to stand on, to run into |
| `engine/body.hpp` | somebody with a skeleton, whose movements blend |
| `engine/follower.hpp`, `text.hpp` | the camera behind her; letters and meters |
| `engine/assets.hpp` | what `blender/` makes, byte by byte |

## How it keeps up

- The island has 256 colours. The light of the hour and the haze are worked out for those, and not
  for every corner of every polygon.
- The ground is a grid of 128 by 128 cells of 4 m, in 64 KB. Near the camera it is drawn cell by
  cell, farther away in cells of 8 m, and the rest of the island in cells of 32 m.
- Trees have a simpler version for farther away, and small plants are left out there.
- A body's polygons are sorted among themselves, and take one place in the picture's order.

The meters show how much of a picture's time the CPU and the GPU take. On the console that is
measured. On a PC it is worked out from what was drawn (`native/meter.cpp`).

## Changing how it looks

`blender/` makes `assets/`, and two headers in `game/src`. The results are kept, so that Blender is not
needed to build.

```bash
blender -b --factory-startup -P examples/lost_island/blender/build_assets.py -- island bodies
```

| Script | |
|---|---|
| `island.py` | the island's shape, its colours, places, and what grows where |
| `props.py` | trees, plants, rocks, the wreck |
| `beatriz.py` | Maria Beatriz and how she moves |
| `mesh.py`, `skin.py`, `pack.py` | shapes, skeletons, and the files' formats |

The letters are font8x8, which is in the public domain.
