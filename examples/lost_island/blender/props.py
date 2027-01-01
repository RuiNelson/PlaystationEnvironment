"""What stands on the island. Each function gives a mesh on its own ground, around 0, 0."""

from __future__ import annotations

import math

import numpy as np

from mesh import Mesh, blade, blob, mix, rgb, ring, rotation

BARK, BARK_DARK = rgb("b08a60"), rgb("6d4c36")
LEAF, LEAF_DARK, LEAF_LIGHT = rgb("4c9a3e"), rgb("226040"), rgb("a4cc4a")
WOOD, WOOD_DARK, WOOD_PALE = rgb("a8764a"), rgb("6a4630"), rgb("cbb08c")
STONE, STONE_DARK = rgb("aa9880"), rgb("6c6058")


def trunk(mesh: Mesh, path, radii, sides: int, colors, turn: float = 0.0) -> None:
    rings = [ring(p, r, sides, turn) for p, r in zip(path, radii)]
    mesh.loft(rings, [mix(colors[0], colors[1], k / (len(path) - 1)) for k in range(len(path))])


def palm(far: bool = False) -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(4)
    path = [(0, 0, -0.2), (0.12, 0, 1.6), (0.45, 0.05, 3.4), (1.0, 0.1, 5.2)]
    if far:
        path = [path[0], path[2], path[3]]
    trunk(mesh, path, [0.24, 0.17, 0.14, 0.12][:len(path)], 3 if far else 5, (BARK_DARK, BARK))
    crown = np.array([1.0, 0.1, 5.15])
    count = 5 if far else 8
    for i in range(count):
        a = 2 * math.pi * i / count + dice.uniform(-.2, .2)
        leaf = blade(dice.uniform(2.3, 2.8), 0.95, dice.uniform(0.5, 1.1), 1.0, (LEAF_DARK if i % 2 else LEAF, LEAF_LIGHT), steps=2 if far else 3,
                     fold=0.0 if far else 0.28)
        mesh.add(leaf, crown, a)
    if not far:
        for a in (0.4, 2.4, 4.4):
            mesh.add(blob((0.15, 0.15, 0.17), (rgb("5a3a22"), rgb("8a6034")), dice, 0.05, 4, (0,)), crown + [0.17 * math.cos(a), 0.17 * math.sin(a), -0.2])
    return mesh.baked(strength=0.5)


def tree_broad(far: bool = False) -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(11)
    if far:
        trunk(mesh, [(0, 0, -0.3), (0.1, 0, 3.6)], [0.5, 0.3], 3, (BARK_DARK, BARK_DARK))
        mesh.add(blob((2.7, 2.6, 1.7), (LEAF_DARK, LEAF), dice, 0.12, 5, (-0.55, 0.35), flat=True), (0.1, 0, 5.0))
        return mesh.baked(strength=0.5)
    # Roots like walls.
    base = ring((0, 0, -0.3), [0.95, 0.42, 0.9, 0.4, 1.0, 0.42], 6)
    rings = [base, ring((0, 0, 0.7), 0.42, 6), ring((0.1, 0.05, 2.4), 0.32, 6), ring((0.15, 0.1, 4.0), 0.36, 6)]
    mesh.loft(rings, [BARK_DARK, BARK_DARK, BARK, BARK_DARK])
    for at, size in (((0.2, 0.1, 5.0), (2.3, 2.2, 1.35)), ((1.6, 0.9, 4.3), (1.4, 1.3, 0.9)), ((-1.4, -0.7, 4.5), (1.5, 1.4, 1.0))):
        mesh.add(blob(size, (LEAF_DARK, mix(LEAF, LEAF_LIGHT, 0.35)), dice, 0.16, 6 if size[0] > 2 else 5, (-0.6, 0.3)), at)
    for a in (0.8, 3.7):  # creepers
        mesh.add(blade(0.25, 0.16, 0, 0, (LEAF, LEAF_DARK), 1), (1.7 * math.cos(a), 1.7 * math.sin(a), 4.0), a, tilt=0)
    return mesh.baked(strength=0.5, ground=1.5)


def tree_tall(far: bool = False) -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(23)
    if far:
        trunk(mesh, [(0, 0, -0.3), (0.2, 0, 6.4)], [0.28, 0.16], 3, (BARK_DARK, BARK))
        mesh.add(blob((2.0, 1.9, 0.9), (LEAF_DARK, LEAF_LIGHT), dice, 0.12, 5, (-0.2,), flat=True), (0.2, 0, 6.9))
        return mesh.baked(strength=0.5)
    trunk(mesh, [(0, 0, -0.3), (0.05, 0, 1.0), (0.15, 0, 4.0), (0.2, 0, 6.6)], [0.46, 0.26, 0.2, 0.16], 5, (BARK_DARK, BARK))
    mesh.add(blob((2.1, 2.0, 0.85), (LEAF_DARK, LEAF_LIGHT), dice, 0.18, 7, (-0.35, 0.35)), (0.2, 0, 7.0))
    mesh.add(blob((1.2, 1.1, 0.55), (LEAF_DARK, LEAF), dice, 0.15, 5, (0.0,)), (-0.7, 0.8, 5.5))
    return mesh.baked(strength=0.5, ground=1.2)


def tree_far() -> Mesh:
    """For where nobody gets: hardly more than a hump of leaves."""
    mesh, dice = Mesh(), np.random.default_rng(31)
    mesh.add(blob((3.6, 3.5, 2.6), (LEAF_DARK * 0.9, LEAF), dice, 0.2, 5, (-0.35, 0.45), flat=True), (0, 0, 2.6))
    return mesh.baked(strength=0.55)


def bush() -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(41)
    mesh.add(blob((0.85, 0.8, 0.62), (LEAF_DARK, LEAF), dice, 0.2, 6, (-0.3, 0.4), flat=True), (0, 0, 0.35))
    mesh.add(blob((0.5, 0.5, 0.42), (LEAF_DARK, LEAF_LIGHT), dice, 0.2, 5, (0.0,), flat=True), (0.65, 0.35, 0.28))
    return mesh.baked(strength=0.5, ground=0.5)


def fern() -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(43)
    for i in range(7):
        a = 2 * math.pi * i / 7 + dice.uniform(-.2, .2)
        mesh.add(blade(dice.uniform(0.85, 1.15), 0.3, dice.uniform(0.95, 1.35), 1.0, (LEAF_DARK, mix(LEAF, LEAF_LIGHT, 0.5)), 2), (0, 0, 0), a)
    return mesh.baked(strength=0.5)


def banana() -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(47)
    trunk(mesh, [(0, 0, -0.1), (0.05, 0, 1.3)], [0.16, 0.1], 4, (rgb("6f8a3c"), rgb("9ab04c")))
    for i in range(6):
        a = 2 * math.pi * i / 6 + dice.uniform(-.3, .3)
        mesh.add(blade(dice.uniform(1.5, 2.0), 0.6, dice.uniform(0.9, 1.6), 0.9, (LEAF, LEAF_LIGHT), 3, fold=0.2), (0.05, 0, 1.2), a)
    return mesh.baked(strength=0.5)


def tuft() -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(53)
    low, high = rgb("7f9a40"), rgb("d8cf78")
    for i in range(6):
        a = 2 * math.pi * i / 6 + dice.uniform(-.4, .4)
        r, h = dice.uniform(0.2, 0.42), dice.uniform(0.5, 0.85)
        side = np.array([-math.sin(a), math.cos(a), 0]) * 0.07
        root = np.array([math.cos(a), math.sin(a), 0]) * 0.08
        p = [mesh.point(root - side), mesh.point(root + side), mesh.point(np.array([math.cos(a) * r, math.sin(a) * r, h]))]
        mesh.face(p, [low, low, high], True)
    return mesh


def flowers() -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(59)
    for i in range(5):
        a, r = dice.uniform(0, 6.28), dice.uniform(0.05, 0.4)
        at, h = np.array([math.cos(a) * r, math.sin(a) * r, 0]), dice.uniform(0.3, 0.55)
        mesh.add(blade(0.28, 0.1, 0.25, 0.6, (LEAF_DARK, LEAF), 1), at, dice.uniform(0, 6.28))
        color = [rgb("f06a8a"), rgb("f8c040"), rgb("f0f0e8")][i % 3]
        top = mesh.point(at + [0, 0, h - 0.06])
        petals = [mesh.point(p) for p in ring(at + [0, 0, h], 0.12, 4, dice.uniform(0, 1.5))]
        for k in range(4):
            mesh.face([petals[k], petals[(k + 1) % 4], top], [color, color, color * 0.8], True)
    return mesh


def rock(size=(1.5, 1.3, 1.1), seed: int = 61, sides: int = 7) -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(seed)
    mesh.add(blob(size, (STONE_DARK, STONE), dice, 0.24, sides, (-0.3, 0.45), flat=True), (0, 0, size[2] * 0.3))
    return mesh.baked(strength=0.62)


def boulder() -> Mesh:
    """Taller than a person, for hiding behind; and for whoever runs into it."""
    mesh, dice = Mesh(), np.random.default_rng(127)
    mesh.add(blob((1.45, 1.3, 1.6), (STONE_DARK, STONE), dice, 0.16, 7, (-0.35, 0.25, 0.7), flat=True), (0, 0, 0.75))
    mesh.add(blob((0.7, 0.6, 0.55), (STONE_DARK, mix(STONE, LEAF, 0.35)), dice, 0.2, 5, (-0.2, 0.4), flat=True), (1.15, 0.5, 0.15))
    return mesh.baked(strength=0.62)


def plank(mesh: Mesh, a, b, width: float, thick: float, color, flat=(0, 0, 1)) -> None:
    """A board from one place to another."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    along = (b - a) / np.linalg.norm(b - a)
    side = np.cross(along, np.asarray(flat, float))
    side = side / np.linalg.norm(side) * width / 2
    up = np.cross(side, along)
    up = up / np.linalg.norm(up) * thick / 2
    p = [mesh.point(e + s * side + u * up) for e in (a, b) for s, u in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    for face in ([0, 1, 2, 3], [5, 4, 7, 6], [1, 5, 6, 2], [4, 0, 3, 7], [3, 2, 6, 7], [4, 5, 1, 0]):
        mesh.face([p[i] for i in face[::-1]], color)


def crate() -> Mesh:
    mesh = Mesh()
    s, h = 0.42, 0.8
    lower, upper = [mesh.point(x * s, y * s, 0) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))], \
                   [mesh.point(x * s, y * s, h) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    for i in range(4):
        j = (i + 1) % 4
        mesh.face([lower[i], lower[j], upper[j], upper[i]], [WOOD_DARK, WOOD_DARK, WOOD, WOOD])
        a, b = mesh.points[lower[i]] * 1.03, mesh.points[upper[j]] * 1.03
        plank(mesh, a + [0, 0, .04], b - [0, 0, .06], 0.12, 0.02, WOOD_PALE * 0.9, flat=(a + b) * [1, 1, 0])
    mesh.face(upper, WOOD)
    return mesh.baked(strength=0.5)


def barrel() -> Mesh:
    mesh = Mesh()
    iron = rgb("4c4a50")
    levels = [(0, .3, WOOD_DARK), (.16, .36, WOOD), (.24, .37, iron), (.32, .385, WOOD), (.6, .385, WOOD), (.68, .37, iron), (.76, .36, WOOD), (.92, .3, WOOD)]
    mesh.loft([ring((0, 0, z), r, 8) for z, r, _ in levels], [c for _, _, c in levels], top=True)
    return mesh.baked(strength=0.5)


def driftwood() -> Mesh:
    mesh = Mesh()
    trunk_pale = (WOOD_PALE, WOOD_PALE * 0.8)
    line = Mesh()
    trunk(line, [(0, 0, 0), (0.05, 0.02, 0.9), (-0.04, 0.05, 1.8), (0.1, 0, 2.5)], [0.17, 0.14, 0.1, 0.04], 5, trunk_pale)
    branch = Mesh()
    trunk(branch, [(0, 0, 0), (0.25, 0, 0.5)], [0.07, 0.03], 4, trunk_pale)
    line.add(branch, (0, 0, 1.1))
    mesh.add(line, (-1.2, 0, 0.12), 0, tilt=0, roll=math.pi / 2)
    return mesh.baked(strength=0.55)


def stick() -> Mesh:
    mesh, line = Mesh(), Mesh()
    trunk(line, [(0, 0, 0), (0.02, 0, 0.7), (-0.01, 0, 1.35)], [0.03, 0.028, 0.045], 4, (WOOD_DARK, WOOD))
    mesh.add(line, (-0.6, 0, 0.1), 0, roll=math.pi / 2 - 0.1)
    return mesh.baked(strength=0.4)


def fallen_trunk() -> Mesh:
    """Lies across the stream, to the east and the west; 11 m long, 0.55 m thick."""
    mesh, line, dice = Mesh(), Mesh(), np.random.default_rng(71)
    path = [(0.05 * math.sin(k * 2.1), 0.06 * math.cos(k), k * 1.85) for k in range(7)]
    rings = [ring(p, 0.62 - 0.03 * k + 0.03 * (k % 2), 7) for k, p in enumerate(path)]
    line.loft(rings, [mix(BARK_DARK, BARK, 0.3 + 0.4 * (k % 2)) for k in range(7)], bottom=True, top=True)
    mesh.add(line, (-5.55, 0, -0.1), 0, roll=math.pi / 2)
    for k in range(5):
        mesh.add(blade(0.5, 0.35, 0.12, 0.8, (rgb("5c9a40"), rgb("90b850")), 1), (dice.uniform(-4, 4), 0.1, 0.48), dice.choice([1.5, -1.5]))
    return mesh.baked(strength=0.55)


def wreck_ribs(ribs) -> Mesh:
    """What is left of a carrack, on its side: some of its six ribs."""
    mesh = Mesh()
    for k in ribs:
        x, wide = -4.2 + 1.7 * k, 1.9 + 0.5 * math.sin(k * 0.6 + 0.4)
        rib = [(x, -wide * 0.55, -0.4), (x, -wide * 1.15, 1.0), (x, -wide * 1.2, 2.3 + 0.35 * math.sin(k * 1.9))]
        other = [(x, wide * 0.5, -0.4), (x, wide * 0.95, 0.7), (x, wide * 0.9, 1.5 - 0.5 * (k % 2))]
        for side in (rib, other):
            for a, b in zip(side, side[1:]):
                plank(mesh, a, b, 0.22, 0.2, WOOD_DARK, flat=(1, 0, 0))
    return mesh.baked(strength=0.55)


def wreck_side() -> Mesh:
    """The planks of the side that still holds."""
    mesh = Mesh()
    for row in range(4):
        t = row / 3
        for k in range(5):
            if (row, k) in ((3, 0), (3, 3), (2, 4), (3, 4)):
                continue
            def at(m):
                wide = 1.9 + 0.5 * math.sin(m * 0.6 + 0.4)
                return np.array([-4.2 + 1.7 * m, -wide * (0.62 + 0.62 * t ** 0.6), -0.1 + 2.1 * t])
            plank(mesh, at(k), at(k + 1), 0.52, 0.09, mix(WOOD, WOOD_DARK, 0.25 + 0.5 * ((row * 3 + k * 2) % 5) / 4), flat=(0, -1, 0.25))
    return mesh.baked(strength=0.55)


def wreck_mast() -> Mesh:
    mesh, line = Mesh(), Mesh()
    trunk(line, [(0, 0, 0), (0, 0, 3.4), (0, 0, 7.4)], [0.24, 0.2, 0.14], 6, (WOOD_DARK, WOOD))
    mesh.add(line, (0, 0, -0.3), 0.0, roll=1.12)
    cloth, shade = rgb("efe4c8"), rgb("c8b48c")
    top = np.array([5.8, 0, 2.4])
    plank(mesh, top + [0, -2.4, 0.2], top + [0.3, 2.2, 0.5], 0.13, 0.13, WOOD_DARK)
    rows = []
    for k in range(3):
        rows.append([mesh.point(top + np.array([-0.2 - 0.9 * k + 0.25 * math.sin(i * 1.7 + k), -2.2 + 1.1 * i, 0.3 - 0.95 * k + 0.1 * math.sin(i * 2.3)])) for i in range(5)])
    for k in range(2):
        for i in range(4):
            if (k, i) != (1, 2):
                mesh.face([rows[k][i], rows[k + 1][i], rows[k + 1][i + 1], rows[k][i + 1]], [cloth, shade, cloth, cloth] if i % 2 else [cloth, cloth, shade, cloth], True)
    return mesh.baked(strength=0.45)


def spring() -> Mesh:
    """A pool between stones."""
    mesh, dice = Mesh(), np.random.default_rng(83)
    water, light = rgb("3aa6c4"), rgb("a8f0e8")
    edge = [mesh.point(p) for p in ring((0, 0, 0.16), 1.35, 8)]
    centre = mesh.point(0, 0, 0.16)
    for i in range(8):
        mesh.face([centre, edge[i], edge[(i + 1) % 8]], [light, water, water])
    for i in range(9):
        a = 2 * math.pi * i / 9
        size = dice.uniform(0.28, 0.5)
        mesh.add(blob((size, size, size * 0.75), (STONE_DARK, STONE), dice, 0.2, 5, (0.1,), flat=True), (1.55 * math.cos(a), 1.55 * math.sin(a), 0.1))
    return mesh.baked(strength=0.45)


def fruit_bush() -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(89)
    mesh.add(blob((0.8, 0.75, 0.75), (LEAF_DARK, LEAF), dice, 0.2, 6, (-0.3, 0.4), flat=True), (0, 0, 0.5))
    for i in range(6):
        a, z = i * 1.13, 0.45 + 0.14 * (i % 4)
        mesh.add(blob((0.12, 0.12, 0.13), (rgb("c83a28"), rgb("f89040")), dice, 0.02, 4, (0,)), (0.74 * math.cos(a), 0.7 * math.sin(a), z))
    return mesh.baked(strength=0.45)


def night_flower(opened: bool = False) -> Mesh:
    """A thicket with a bud that is as tall as a person. In the light it folds away."""
    mesh, dice = Mesh(), np.random.default_rng(97)
    vine, tip = rgb("4a3a6c"), rgb("7c5aa0")
    for i in range(6):
        a = 2 * math.pi * i / 6
        reach, high = (1.5, 0.25) if opened else (1.25, 1.9)
        curl = Mesh()
        trunk(curl, [(0, 0, -0.1), (reach * 0.6, 0, high * 0.7), (reach, 0, high * 0.9), (reach * 0.8, 0, high * 1.15)], [0.17, 0.14, 0.1, 0.03], 4, (vine, tip))
        mesh.add(curl, (0, 0, 0), a + dice.uniform(-.2, .2))
    petals = (rgb("b04890"), rgb("ffd0e0")) if opened else (rgb("5a2f78"), rgb("a868b8"))
    for i in range(6):
        a = 2 * math.pi * (i + 0.5) / 6
        mesh.add(blade(0.95, 0.55, 0.45 if opened else 1.5, 0.5 if opened else 0.15, petals, 2, start=0.05) if opened else
                 blade(0.35, 0.5, 1.5, -0.4, petals, 2, start=0.12), (0, 0, 0.1 if opened else 0.25), a)
    return mesh.baked(strength=0.35)


def mushrooms() -> Mesh:
    mesh, dice = Mesh(), np.random.default_rng(101)
    for i in range(4):
        a, r, h = i * 1.7, 0.12 + 0.1 * i, 0.16 + 0.09 * (i % 3)
        at = np.array([math.cos(a) * r, math.sin(a) * r, 0])
        trunk(mesh, [at, at + [0, 0, h]], [0.035, 0.03], 3, (rgb("d8d0c0"), rgb("f0e8d8")))
        cap = [mesh.point(p) for p in ring(at + [0, 0, h], 0.13, 5)]
        top = mesh.point(at + [0, 0, h + 0.09])
        for k in range(5):
            mesh.face([cap[k], cap[(k + 1) % 5], top], [rgb("58c8c0"), rgb("58c8c0"), rgb("c8fff0")])
    return mesh


def amber() -> Mesh:
    """Resin that has become stone, with light in it."""
    mesh, dice = Mesh(), np.random.default_rng(107)
    mesh.add(blob((0.16, 0.14, 0.22), (rgb("c06010"), rgb("ffd060")), dice, 0.12, 5, (-0.3, 0.4)), (0, 0, 0.3))
    return mesh.baked(strength=0.3)


def ship_hull() -> Mesh:
    """A carrack of 30 m, to the north: what is above the water, for the sea hides nothing."""
    mesh = Mesh()
    rows = []
    for y, wide, keel, deck in ((-14, 2.6, 0, 7.2), (-9, 3.8, 0, 6.0), (-2, 4.3, 0, 4.0), (6, 3.9, 0, 4.0), (11, 2.4, 0, 5.6), (15, 0.3, 0.6, 6.4)):
        rows.append([mesh.point(p) for p in ((-wide, y, deck), (-wide * 1.02, y, (deck + keel) / 2 + 0.6), (-wide * 0.75, y, keel), (wide * 0.75, y, keel), (wide * 1.02, y, (deck + keel) / 2 + 0.6), (wide, y, deck))])
    shades = [WOOD, WOOD_DARK * 1.1, WOOD_DARK * 0.7, WOOD_DARK * 0.7, WOOD_DARK * 1.1, WOOD]
    for a, b in zip(rows, rows[1:]):
        for i in range(5):
            mesh.face([a[i], a[i + 1], b[i + 1], b[i]][::-1], [shades[i], shades[i + 1], shades[i + 1], shades[i]][::-1])
        mesh.face([a[0], a[5], b[5], b[0]], WOOD_PALE * 0.75)
    # The stern is one surface, and its two lit windows are parts of it. If they lay on it, even a little before it,
    # they would blink: the console sorts whole faces by their distance, and does not know which of two is in front.
    heights, columns = [0, 4.2, 4.5, 5.5, 7.2], [-1.7, -0.7, 0.7, 1.7]
    grid = []
    for z in heights:
        edge = np.interp(z, [0, 4.2, 7.2], [1.95, 2.652, 2.6])
        grid.append([mesh.point(x, -14, z) for x in (-edge, *columns, edge)])
    for k, (low, high) in enumerate(zip(grid, grid[1:])):
        for i in range(5):
            lit = k == 2 and i in (1, 3)
            shade = [mix(WOOD_DARK, WOOD, z / 7.2) for z in (heights[k], heights[k], heights[k + 1], heights[k + 1])]
            mesh.face([low[i], low[i + 1], high[i + 1], high[i]], rgb("ffc860") if lit else shade)
    return mesh.baked(strength=0.4)


def ship_sails() -> Mesh:
    mesh = Mesh()
    cloth, shade = rgb("e8dcc0"), rgb("b8a888")
    for y, high, wide in ((-9, 17, 2.8), (-1, 24, 4.8), (9, 19, 3.8)):
        mast = Mesh()
        trunk(mast, [(0, 0, 3), (0, 0, high)], [0.35, 0.18], 4, (WOOD_DARK, WOOD))
        mesh.add(mast, (0, y, 0))
        for low, up, w in ((0.30, 0.62, wide), (0.66, 0.92, wide * 0.72)):
            z0, z1 = high * low + 1, high * up + 1
            top = [mesh.point(x * w, y + 0.5, z1) for x in (-0.85, 0, 0.85)]
            mid = [mesh.point(x * w, y + 0.5 + (1.6 if x == 0 else 0.9), (z0 + z1) / 2) for x in (-1, 0, 1)]
            bottom = [mesh.point(x * w, y + 0.5, z0) for x in (-1, 0, 1)]
            for a, b in ((top, mid), (mid, bottom)):
                for i in range(2):
                    mesh.face([a[i], b[i], b[i + 1], a[i + 1]], [cloth, shade, cloth, cloth], True)
    return mesh.baked(strength=0.3)


#: name: (mesh, radius of what is solid, its height, sway, from where on the simpler one, from where on nothing); in metres
def catalogue() -> list[tuple]:
    return [
        ("palm", palm(), 0.3, 5, 90, 28, 0), ("palm_far", palm(True), 0.3, 5, 90, 0, 100),
        ("tree_broad", tree_broad(), 0.62, 5, 0, 24, 0), ("tree_broad_far", tree_broad(True), 0.62, 5, 0, 0, 80),
        ("tree_tall", tree_tall(), 0.36, 6, 40, 24, 0), ("tree_tall_far", tree_tall(True), 0.36, 6, 40, 0, 80),
        ("tree_far", tree_far(), 0, 0, 0, 0, 125),
        ("bush", bush(), 0, 0, 60, 0, 36), ("fern", fern(), 0, 0, 120, 0, 24), ("banana", banana(), 0.2, 2, 120, 0, 30),
        ("tuft", tuft(), 0, 0, 200, 0, 28), ("flowers", flowers(), 0, 0, 120, 0, 24), ("rock", rock(), 1.25, 1.3, 0, 0, 70),
        ("rock_small", rock((0.5, 0.45, 0.36), 67, 5), 0.42, 0.4, 0, 0, 34), ("crate", crate(), 0.55, 0.8, 0, 0, 44), ("barrel", barrel(), 0.42, 0.9, 0, 0, 44),
        ("driftwood", driftwood(), 0, 0, 0, 0, 44), ("stick", stick(), 0, 0, 0, 0, 50), ("fallen_trunk", fallen_trunk(), 0, 0, 0, 0, 80),
        ("wreck_bow", wreck_ribs(range(3)), 0, 0, 0, 0, 100), ("wreck_stern", wreck_ribs(range(3, 6)), 0, 0, 0, 0, 100), ("wreck_side", wreck_side(), 0, 0, 0, 0, 100), ("wreck_mast", wreck_mast(), 0, 0, 0, 0, 100),
        ("spring", spring(), 1.4, 0.5, 0, 0, 60), ("fruit_bush", fruit_bush(), 0.5, 1, 40, 0, 50),
        ("night_flower", night_flower(), 1.35, 3, 40, 0, 60), ("night_flower_open", night_flower(True), 0, 0, 40, 0, 60), ("mushrooms", mushrooms(), 0, 0, 0, 0, 24),
        ("amber", amber(), 0, 0, 0, 0, 0), ("boulder", boulder(), 1.4, 2.2, 0, 0, 90), ("ship_hull", ship_hull(), 0, 0, 0, 0, 0), ("ship_sails", ship_sails(), 0, 0, 0, 0, 0),
    ]
