"""Makes assets/: run it with

    blender -b --factory-startup -P examples/lost_island/blender/build_assets.py -- [island] [bodies]

Everything by default. The results are in the repository, so this is only needed after
changing something here.
"""

from __future__ import annotations

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import numpy as np

import beatriz
import creatures
import island
import jaguar
import pack
import props

ASSETS = os.path.join(HERE, "..", "assets")
NAMES = os.path.join(HERE, "..", "game", "src", "places.hpp")

#: What stands in one place only: (what, x, y, heading in 16ths, size)
SPECIAL = [
    ("wreck_bow", 30, -199, 1, 0), ("wreck_stern", 30, -199, 1, 0), ("wreck_side", 30, -199, 1, 0), ("wreck_mast", 14, -203, 5, 0), ("crate", 8, -188, 2, 0), ("crate", 20, -191, 5, 1),
    ("barrel", 11, -199, 0, 0), ("barrel", -8, -186, 0, 0), ("crate", 25, -186, 1, 0), ("driftwood", -14, -190, 3, 0), ("driftwood", 44, -186, 7, 2),
    ("stick", -22, -176, 2, 0), ("spring", -76, -144, 0, 0), ("fruit_bush", -66, -146, 0, 0), ("fruit_bush", -10, -112, 0, 0), ("fruit_bush", 76, -78, 0, 0),
    ("fallen_trunk", 36, -87, 0, 0), 
    ("night_flower", -16, -16, 0, 2), ("night_flower", -14.1, -18.3, 3, 0), ("night_flower", -17.9, -13.7, 6, 0), ("night_flower", -12.2, -20.6, 9, 2), ("night_flower", -19.8, -11.4, 12, 2),
    ("spring", 28, -26, 0, 0), ("mushrooms", 12, -40, 0, 0), ("mushrooms", 26, -42, 3, 0), ("mushrooms", 14, -26, 6, 0), ("mushrooms", 90, -78, 2, 0),
    ("mushrooms", 82, -66, 2, 0),
    # Around the arena, 12 m from its middle.
    ("boulder", -51.5, 40.5, 2, 0), ("boulder", -67.7, 41.2, 7, 0), ("boulder", -71.3, 27.9, 11, 0), ("boulder", -63.1, 20.4, 5, 0), ("boulder", -48, 31, 14, 0),
    # To eat during the fight, and to rest after it.
    ("fruit_bush", -43.6, 38, 3, 1), ("fruit_bush", -72.4, 19.6, 9, 1), ("spring", -60.5, 62.5, 4, 0),
]


#: Models that are only needed at some places, and come from the disc together: see engine/packs.hpp.
PACKS = [
    ("wreck", ["wreck_bow", "wreck_stern", "wreck_side", "wreck_mast", "crate", "barrel", "driftwood", "stick"]),
    ("spring", ["spring", "fruit_bush"]),
    ("flowers", ["night_flower", "night_flower_open"]),
    ("trunk", ["fallen_trunk"]),
    ("ship", ["ship_hull", "ship_sails"]),
]


def write(name: str, data: bytes) -> None:
    with open(os.path.join(ASSETS, name), "wb") as file:
        file.write(data)
    print(f"{name}: {len(data)} bytes")


def build_island() -> None:
    heights, colors, kinds, sea = island.grid()

    def ground(x: float, y: float) -> float:
        gx, gy = (x + 256) / 4, (y + 256) / 4
        i, j = min(max(int(gx), 0), 127), min(max(int(gy), 0), 127)
        fx, fy = gx - i, gy - j
        a, b = heights[j, i], heights[j + 1, i + 1]
        if fx > fy:
            return a + (heights[j, i + 1] - a) * fx + (b - heights[j, i + 1]) * fy
        return a + (heights[j + 1, i] - a) * fy + (b - heights[j + 1, i]) * fx

    catalogue = props.catalogue()
    number = {entry[0]: i for i, entry in enumerate(catalogue)}
    dice = np.random.default_rng(1640)
    things = [(name, x, y, ground(x, y), heading, size) for name, x, y, heading, size in SPECIAL]
    # The trunk lies on both banks.
    things = [(n, x, y, max(ground(x - 5, y), ground(x + 5, y)) - 0.1 if n == "fallen_trunk" else z, h, s) for n, x, y, z, h, s in things]
    grown = [t for t in island.scatter(ground, dice) if all((t[1] - s[1]) ** 2 + (t[2] - s[2]) ** 2 > 14 for s in things)]
    things += grown
    # Under trees the ground is darker.
    axis = np.arange(129) * 4.0 - 256
    for name, x, y, *_ in things:
        if name.startswith("tree"):
            i, j = np.meshgrid(axis, axis)
            colors *= (1 - 0.10 * np.exp(-((i - x) ** 2 + (j - y) ** 2) / 14))[..., None] ** (kinds != island.WATER)[..., None]

    palette = pack.Palette(sea)
    for color in colors.reshape(-1, 3):
        palette.want(color)
    for entry in catalogue:
        for _, own, _ in entry[1].faces:
            for color in own:
                palette.want(color)
    palette.settle()
    numbers = np.array([[palette.number(colors[j, i], sea=heights[j, i] < -2) for i in range(129)] for j in range(129)])
    models = [pack.model(mesh, palette, solid, top, sway, far, gone, name) for name, mesh, solid, top, sway, far, gone in catalogue]
    packed = [(x, y, z, number[name], heading, size, catalogue[number[name]][2] > 0) for name, x, y, z, heading, size in things]
    homes = [None] * len(catalogue)
    for n, (_, names) in enumerate(PACKS):
        for k, name in enumerate(names):
            homes[number[name]] = (n, k)
    data, regions, order, largest = pack.island(palette, heights, numbers, kinds, packed, models, homes)
    write("ISLAND.BIN", data)
    write("REGIONS.BIN", regions)
    write("PROPS.BIN", pack.packs([[models[number[name]] for name in names] for _, names in PACKS]))
    print(f"  the largest region has {largest} sectors; packs: " + ", ".join(f"{n} {sum(len(models[number[k]]) for k in names)}" for n, names in PACKS))
    print(f"  {len(things)} things, {palette.used} colours, {sum(len(m) for m in models)} bytes of models")
    for (name, mesh, *_) in catalogue:
        print(f"  {name}: {len(mesh.welded().points)} points, {len(mesh.faces)} faces")

    where = {n: i for i, n in enumerate(order)}
    words = lambda name: "".join(part.capitalize() for part in name.split("_"))
    lines = ["#pragma once", "", "// Made by blender/build_assets.py: do not change it here.", "", '#include "engine/maths.hpp"', "",
             "/// Numbers of the island's models.", "enum Prop : u32 {"]
    lines += [f"    k{words(entry[0])}," for entry in catalogue]
    lines += ["    kProps,", "};", "", "/// And of the packs with those that are not always there.", "enum PropPack : u32 {"]
    lines += [f"    k{words(name)}Pack," for name, _ in PACKS]
    lines += ["    kPropPacks,", "};", "", "/// Where something happens; in metres.", "namespace places {", "struct Place {", "    s16 x, z;",
              "    constexpr Vector at() const { return {x * kMetre, 0, z * kMetre}; }", "};"]
    lines += [f"inline constexpr Place k{name} = {{{round(x)}, {round(y)}}};" for name, (x, y, _) in island.PLACES.items()]
    lines += ["} // namespace places", "", "/// Things that are only in one place: their numbers on the island.", "namespace single {"]
    counts: dict[str, int] = {}
    for n, (name, *_) in enumerate(SPECIAL):
        counts[name] = counts.get(name, 0) + 1
        lines.append(f"constexpr u32 k{words(name)}{counts[name]} = {where[n]};")
        if name == "fallen_trunk":
            x, y, z = things[n][1:4]
            lines.append(f"inline constexpr Vector k{words(name)}{counts[name]}At = {{{round(x * 4096)}, {round(-z * 4096)}, {round(y * 4096)}}};")
    lines += ["} // namespace single", ""]
    with open(NAMES, "w") as file:
        file.write("\n".join(lines))


#: Everybody with a skeleton: name in the game, and the module that makes them. The first is always there, and
#: each of the others is a pack.
BODIES = [("beatriz", beatriz), ("crab", creatures.Crab), ("snake", creatures.Snake), ("bat", creatures.Bat), ("jaguar", jaguar)]


def build_bodies() -> None:
    lines = ["#pragma once", "", "// Made by blender/build_assets.py: do not change it here.", ""]
    animals, banks = [], []
    for name, module in BODIES:
        print(f"  {name}:")
        skin, motions = module.body(), module.motions()
        data = skin.pack(motions)
        if name == "beatriz":
            write("BEATRIZ.BIN", data)
            where = 'inline constexpr char kFile[] = "BEATRIZ.BIN";'
        else:
            where = f"constexpr unsigned kPack = {len(animals)}; ///< among those of ANIMALS.BIN"
            animals.append([data, module.texture()] if name == "jaguar" else [data])
        if name in ("beatriz", "jaguar"):
            banks.append(skin.bank(module.scene_motions()))
        words = lambda text: "".join(part.capitalize() for part in text.split("_"))
        lines += [f"namespace {name} {{", where,
                  "enum Joint : unsigned { " + ", ".join(f"k{words(n)}" for n in skin.names) + " };",
                  "enum Motion : unsigned { " + ", ".join(f"k{motion[0]}" for motion in motions) + " };"]
        if name in ("beatriz", "jaguar"):
            lines += ["/// Those of the scenes with the jaguar, from Body::kBorrowed on.",
                      "enum Scene : unsigned { " + ", ".join(f"k{motion[0]}" + (" = 64" if i == 0 else "") for i, motion in enumerate(module.scene_motions())) + " };"]
        lines += [f"}} // namespace {name}", ""]
    # Last the movements of the scenes, which are only there while they are shown.
    animals.append(banks)
    waking = beatriz.wake_motions()
    animals.append([beatriz.body().bank(waking)])
    write("ANIMALS.BIN", pack.packs(animals))
    lines += [f"constexpr unsigned kScenePack = {len(animals) - 2}; ///< a MotionBank for her, and one for the jaguar",
              "/// How she wakes on the beach, from Body::kBorrowed on; also a pack.", "enum Waking : unsigned { " + ", ".join(f"k{motion[0]}" + (" = 64" if i == 0 else "") for i, motion in enumerate(waking)) + " };",
              f"constexpr unsigned kWakePack = {len(animals) - 1};", f"constexpr unsigned kAnimalPacks = {len(animals)};", ""]
    with open(os.path.join(HERE, "..", "game", "src", "bodies.hpp"), "w") as file:
        file.write("\n".join(lines))


if __name__ == "__main__":
    wanted = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if not wanted or "island" in wanted:
        build_island()
    if not wanted or "bodies" in wanted:
        build_bodies()
