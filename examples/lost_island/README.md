# Lost Island

Some time in the 17th century a ship from Portugal to Brazil is lost, and Maria Beatriz is washed
up on an island where nobody lives. A game for the PS1 at 320x240 and 30 pictures a second, and an
example of [PlaystationEnvironment](../../README.md).

[GAME.md](GAME.md) says what the game is. **Its first part can be played from beginning to end**: the beach,
the jungle and the ravine, in about a quarter of an hour. The same source is two programs: a native one, and
one for the console on a disc that starts by itself.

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

The controls are in GAME.md, for the pad and for the library's default keys. The game is saved on the memory
card: on a PC that is `lost_island.mcr` next to the program, or `--card FILE`. A card from the console works on the
PC and the other way round. `native/main.cpp` lists the other options, and `game/src/main.cpp` what `--set` can show.

## Four layers

Each layer sees the headers of those below it and no others: anything else does not compile. The
headers explain how to use them.

| Folder | What | In |
|---|---|---|
| `clib/` | memory, text, numbers: only what is needed, under 4 KB | C11 |
| `hw/` | registers, interrupts, DMA, GPU, GTE, SPU, pads, memory card, disc | C++23 |
| `engine/` | light and haze, drawing, the island, bodies, camera, sound, letters | C++23 |
| `game/` | the game: a file for each part, and all numbers for its balance in `tuning.hpp` | C++23 |

There is no standard library, floating point, exception or RTTI above `clib/`, so that the console
can run it. `native/` and `ps1/` are the two machines below `hw/`.

| Header | For |
|---|---|
| `clib/memory.h`, `text.h`, `numbers.h` | arenas; `ec_format()`; sine, angle, root and random numbers |
| `hw/machine.hpp` | registers, allocating memory, DMA, waiting, time |
| `hw/gpu.hpp` | lists of commands, and two pictures that take turns |
| `hw/gte.hpp` | the coprocessor for geometry |
| `hw/spu.hpp` | voices, sound RAM and echo |
| `hw/pads.hpp`, `card.hpp`, `disc.hpp` | the controller, a saved game, files |
| `engine/maths.hpp` | vectors, matrices and angles, and which way the axes go |
| `engine/light.hpp` | the colours of the hour, with 16 levels of haze |
| `engine/draw.hpp` | camera, models, surfaces, shadows, glows |
| `engine/world.hpp` | the island's ground and things: to draw, to stand on, to run into |
| `engine/stream.hpp`, `packs.hpp` | what comes from the disc while the game goes on |
| `engine/body.hpp` | somebody with a skeleton, whose movements blend; some of them can be borrowed from a pack |
| `engine/portrait.hpp` | somebody from very near, with expressions: some 2,200 polygons in the game's own light |
| `engine/image.hpp` | the one texture there is at a time, with several sets of colours |
| `engine/follower.hpp`, `text.hpp`, `sparks.hpp` | the camera behind her; letters and meters; dust, drops and light |
| `engine/audio.hpp` | sounds from places, the island's noises, short phrases of notes, music that repeats itself |
| `engine/assets.hpp` | what `blender/` makes, byte by byte |

## How it keeps up

- The island has 256 colours. The light of the hour and the haze are worked out for those, and not
  for every corner of every polygon.
- The ground is a grid of 128 by 128 cells of 4 m. Near the camera it is drawn cell by
  cell, farther away in cells of 8 m, and the rest of the island in cells of 32 m.
- Trees have a simpler version for farther away, and small plants are left out there. The island has 3,600 things;
  a few sums on the map tell which cannot be in view, before anything else is done for them.
- What is drawn for every polygon is kept together, so that most of it stays in the CPU's 4 KB of cache.
- A body's polygons are sorted among themselves, and take one place in the picture's order.

The meters show how much of a picture's time the CPU and the GPU take. On the console that is
measured. On a PC it is worked out from what was drawn (`native/meter.cpp`).

On Beetle PSX no picture of a whole game was late but for three waits for the disc behind a black one: 10,840 of
them, played by the game itself. The jaguar's fight and scenes take 94% of the CPU's time at most. `tools/survey.py`
tells how to measure it everywhere: from 753 places in eight directions, by day and by night, no picture was late either.
The CPU was busy for 96% of the time at most and the GPU for 62%; in 99 of 100 views it was less than 88% and 52%.
It has not run on a real console. `tools/profiler.py` tells where the time goes.

## What comes from the disc on the way

Only a rough form of the island, the plants that grow everywhere and Maria Beatriz are always in memory. The rest
is read while the game goes on, and makes room again when she is far away:

| What | In pieces of | In memory |
|---|---|---|
| `REGIONS.BIN`: the ground, and what stands on it | 64 regions of 64 by 64 m, 4 KB at most | the 25 around her, and room for 2 more |
| `PROPS.BIN`: wreck, spring, night flowers, trunk, ship | a pack for each | what is near |
| `ANIMALS.BIN`: crab, snake, bat, jaguar | a pack for each; the jaguar's is 52 KB, with its texture | those that live within 95 m |
| and the movements of the jaguar's two scenes | a pack of 8 KB | before the first scene, and from the last part of the fight on |
| `PORTRAIT.BIN`: her head as she wakes, and the texture of its hair | one pack of 134 KB | only then, in the place that is the jaguar's later |
| `SOUND.BIN`: coast, day, night, storm, jaguar | a set for each, up to 34 KB | two sets, in sound memory |

- **It never decides what happens.** How soon something comes is different each time. The nine regions around her
  and the animals that may appear have to be there for the game to go on; they are asked for 64 m or more ahead,
  and should one be missing the game waits. So a game takes the same course on every machine. Sounds alone may
  come too late, and then are not heard.
- **The drive goes to another place as seldom as possible.** What is needed first is read first, and neighbours on the
  disc come in one go. That is why the regions lie there in rows.
- **It keeps up.** On Beetle PSX she crossed the whole island in all directions at the speed of her roll, 6.2 m/s, by day
  and by night (`--set 15=12`): nothing was missing, no picture was late, and only the first load was waited for.

A new game, a rest far away and the title wait for the disc, behind a black picture.

This is made for an island that grows: regions need no more memory however many there are. The one there is now
would fit into memory as a whole. The grid can become 1 km wide before the numbers for the far view run out.

## Her awakening

`game/src/awakening.cpp` has three shots. While she lies on the sand, seen from above, the detailed model of her head comes
from the disc, and the texture of its hair goes to VRAM a few lines with each picture. Then her face is shown, and nothing
else is drawn: so it can have more polygons than a whole view of the island. When she gets up its memory is free again.

It is made and lit like everybody in the game: polygons with colours, and the sun of the hour. Only her hair has a texture,
of 16 colours, whose first one is nothing, so that the locks end in single strands. Lids, brows, mouth, head and eyes move.

`blender/portrait.py` makes the model and paints the hair; `blender/awakening.py` has the shape of her head and its
expressions. The head is from Blender's Human Base Meshes (CC0), see `blender/head/`. To make the file again:

```bash
blender -b --factory-startup -P blender/portrait.py
```

## Sound

`tools/make_sounds.cpp` works out all 51 sounds while the disc is made: nothing is recorded. `game/src/sounds.def`
names them. To listen to them, or look at them:

```bash
build-island/lost_island_make_disc --listen sounds
```

The surf, the wind and the like repeat themselves in up to 7 voices, and the game says how loud each is for the
place and the hour. Phrases and music have 4 voices, and effects 12.

## The jaguar

`game/src/jaguar.cpp` is the fight, `ravine.cpp` its two scenes, and `tuning.hpp` has the numbers of its three parts.
`blender/jaguar.py` makes the model, the coat with its four sets of colours (its own, the shadow's, the light that
breaks out, struck) and the movements; its paws stay on the ground because the legs are worked out from where they stand.
This machine has no depth buffer, so what is still in the ground is moved up to it on the picture: `Body::bury()`.

## Tests

- `lost_island_clib` and `lost_island_engine` try the lower layers by themselves, the second one also with a disc whose
  speed the test sets.
- `lost_island` starts the game with `--set 11=1`: it then plays itself, from the title to the end of the first part
  (`game/src/robot.cpp`), and fails when it does not get there. `--set 10=5` begins at the ravine and leaves the
  saved game alone, `--set 13=N` throws other dice there, and `--set 12=1` leaves out the jaguar's scenes.

There is no floating point and no clock in the game's steps, so both machines come to the same end. To
check that, make a disc from a copy of `assets/` with a file `SETTINGS.BIN` in it: 16 words, the 11th after the first
being 1. The checksum is then at 801FFF8Ch when 801FFF88h is 454E4421h, and the PC's program prints its own:

```bash
beetle_run --frames 26000 --until 0x801FFF88=0x454E4421 lost_island.cue
```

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
| `beatriz.py`, `creatures.py` | Maria Beatriz and the animals, and how they move |
| `awakening.py`, `portrait.py`, `head/` | her detailed face, and the head that it was made from |
| `mesh.py`, `skin.py`, `pack.py` | shapes, skeletons, and the files' formats |

The letters are font8x8, which is in the public domain.
