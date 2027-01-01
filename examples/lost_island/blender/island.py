"""The shape of the island, its colours, and what grows where. North is y."""

from __future__ import annotations

import math

import numpy as np

from mesh import mix, rgb, smooth

SAND, WET, GRASS, EARTH, ROCK, WATER = range(6)

#: Where the game takes place, with the height of the ground there.
PLACES = {
    "Wake": (4, -194, 0.9),
    "Stick": (-22, -176, 1.6),
    "Dunes": (-46, -160, 3.0),
    "Spring": (-72, -140, 3.8),
    "Gate": (-28, -120, 4.2),
    "Fork": (6, -100, 4.8),
    "Trunk": (38, -86, 5.2),
    "Hollow": (86, -72, 1.8),
    "Glade": (20, -34, 7.2),
    "Barrier": (-16, -16, 8.2),
    "Ravine": (-38, 2, 8.6),
    "Arena": (-60, 32, 9.0),
    "Climb": (-56, 60, 12.5),
    "Ridge": (-34, 78, 21.0),
    "Lookout": (-10, 84, 27.0),
}
#: Trodden paths, and how wide the ground is kept free.
TRAILS = [
    (["Wake", "Stick", "Dunes", "Spring"], 2.0),
    (["Dunes", "Gate", "Fork", "Trunk", "Hollow"], 2.6),
    (["Fork", "Glade", "Barrier", "Ravine", "Arena", "Climb", "Ridge", "Lookout"], 3.0),
    (["Trunk", "Glade"], 2.2),
]
STREAM = [(100, -20), (74, -46), (52, -66), (36, -88), (44, -116), (60, -146), (66, -178), (68, -215)]
#: One can go everywhere inside this, and along the corridor.
OPEN = [(-122, -262), (-120, -120), (-106, -50), (-62, -24), (-22, -20), (30, -8), (84, -24), (116, -56), (124, -140), (122, -262)]
CORRIDOR = [("Barrier", "Ravine", 6), ("Ravine", "Arena", 8), ("Arena", "Arena", 23), ("Arena", "Climb", 7), ("Climb", "Climb", 10), ("Climb", "Ridge", 6), ("Ridge", "Lookout", 7),
            ("Lookout", "Lookout", 10)]


def noise(x, y, size: float, seed: int = 0):
    """Smooth, -1 to 1."""
    x, y = np.asarray(x, float) / size, np.asarray(y, float) / size
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)

    def corner(a, b):
        n = (a * 374761393 + b * 668265263 + seed * 1442695041) & 0xFFFFFFFF
        n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
        return ((n ^ (n >> 16)) & 0xFFFF) / 32767.5 - 1

    u, v = smooth(0, 1, x - i), smooth(0, 1, y - j)
    return (corner(i, j) * (1 - u) + corner(i + 1, j) * u) * (1 - v) + (corner(i, j + 1) * (1 - u) + corner(i + 1, j + 1) * u) * v


def to_segment(x, y, a, b):
    """The distance from a line between two points, and how far along it is."""
    a, b = np.asarray(a[:2], float), np.asarray(b[:2], float)
    d = b - a
    t = np.clip(((x - a[0]) * d[0] + (y - a[1]) * d[1]) / max(d @ d, 1e-9), 0, 1)
    return np.hypot(x - a[0] - t * d[0], y - a[1] - t * d[1]), t


def outside(x, y):
    """How far out of where one can go; less than 0 inside."""
    inside = np.zeros(np.shape(x), bool)
    away = np.full(np.shape(x), 1e9)
    for a, b in zip(OPEN, OPEN[1:] + OPEN[:1]):
        away = np.minimum(away, to_segment(x, y, a, b)[0])
        crosses = (a[1] > y) != (b[1] > y)
        with np.errstate(divide="ignore", invalid="ignore"):
            inside ^= crosses & (x < (b[0] - a[0]) * (y - a[1]) / ((b[1] - a[1]) or 1e-9) + a[0])
    away = np.where(inside, -away, away)
    for a, b, wide in CORRIDOR:
        away = np.minimum(away, to_segment(x, y, PLACES[a], PLACES[b])[0] - wide)
    return away


def inland(x, y):
    """Metres from the coast, on the land."""
    angle = np.arctan2(y, x)
    coast = 214 + 14 * np.sin(3 * angle + 0.6) + 9 * np.sin(5 * angle - 1) + 7 * noise(x, y, 40, 5)
    # The bay in the south, between two headlands.
    bay = np.exp(-((x - 0) / 78) ** 2) * (y < 0)
    heads = np.exp(-((np.abs(x) - 118) / 22) ** 2) * (y < -60)
    return coast - 12 * bay + 14 * heads - np.hypot(x, y)


def trail(x, y):
    """Distance from the nearest path, its height there, and its width."""
    away, height, width = np.full(np.shape(x), 1e9), np.zeros(np.shape(x)), np.zeros(np.shape(x))
    for names, wide in TRAILS:
        for a, b in zip(names, names[1:]):
            p, q = PLACES[a], PLACES[b]
            d, t = to_segment(x + 2.2 * noise(x, y, 17, 9), y + 2.2 * noise(x, y, 17, 8), p, q)
            nearer = d < away
            away, height, width = np.where(nearer, d, away), np.where(nearer, p[2] + (q[2] - p[2]) * t, height), np.where(nearer, wide, width)
    return away, height, width


def stream(x, y):
    away = np.full(np.shape(x), 1e9)
    for a, b in zip(STREAM, STREAM[1:]):
        away = np.minimum(away, to_segment(x + 2 * noise(x, y, 14, 3), y, a, b)[0])
    return away


def height(x, y):
    s = inland(x, y)
    # The beach, dunes behind it, and the land.
    beach = np.where(s < 0, np.maximum(s * 0.11, -7), 0.065 * np.minimum(s, 26))
    dunes = smooth(16, 32, s) * (1.1 + 0.9 * noise(x, y, 16, 1))
    land = smooth(40, 90, s) * 2.4 + smooth(90, 200, s) * 3.0 + smooth(34, 60, s) * 0.6 * noise(x, y, 22, 2)
    z = beach + dunes + land
    # Up to the mountain in the north.
    r = np.hypot(x - 46, (y - 118) * 1.05)
    ridges = 1 + 0.26 * np.sin(5 * np.arctan2(y - 118, x - 46) + 1.5 * noise(x, y, 60, 7)) * smooth(5, 50, r)
    z = z + (82 * np.exp(-(r / 50) ** 1.7) - 16 * np.exp(-(r / 13) ** 2)) * ridges + 7 * smooth(60, 120, s) * smooth(-20, 60, y) * (1 + 0.6 * noise(x, y, 34, 4))
    # Rock walls around where one can go; at the coast they are cliffs.
    out = outside(x, y)
    wall = smooth(0, 9, out) * (15 + 4 * noise(x, y, 26, 6)) * smooth(-2, 14, s)
    z = np.where(out > 0, np.maximum(z, np.minimum(z + wall, np.maximum(z, 24 + 3 * noise(x, y, 30, 12)))), z)
    # The paths, and wide open places.
    away, level, wide = trail(x, y)
    part = 1 - smooth(wide, wide + 9, away)
    z = z * (1 - part) + (level + 0.12 * noise(x, y, 9, 11)) * part
    for name, radius in (("Arena", 21), ("Climb", 5), ("Glade", 13), ("Hollow", 12), ("Lookout", 7), ("Spring", 8)):
        px, py, pz = PLACES[name]
        part = 1 - smooth(radius, radius + 8, np.hypot(x - px, y - py))
        z = z * (1 - part) + (pz + 0.15 * noise(x, y, 8, 13)) * part
    # The stream has cut itself in.
    d = stream(x, y)
    bed = np.minimum(z - 1.5, np.maximum(-1.0, 0.03 * (s - 8)))
    part = (1 - smooth(1.5, 6.5, d)) * smooth(-6, 6, s)
    return z * (1 - part) + bed * part


def grid():
    """Heights, colours and kinds of all corners, a row to the north after the other."""
    axis = np.arange(129) * 4.0 - 256
    x, y = np.meshgrid(axis, axis)
    z = height(x, y)
    s, out, d = inland(x, y), outside(x, y), stream(x, y)
    away, _, wide = trail(x, y)
    dx, dy = np.gradient(z, 4.0)[::-1]
    steep = np.hypot(dx, dy)
    normal = np.stack([-dx, -dy, np.ones_like(z)], -1) / np.sqrt(1 + dx ** 2 + dy ** 2)[..., None]
    sun = np.array([-0.55, -0.42, 0.72])
    light = 0.62 + 0.5 * np.clip(normal @ (sun / np.linalg.norm(sun)), 0, 1)
    colors, kinds = np.zeros((129, 129, 3)), np.zeros((129, 129), int)
    sand, wet = rgb("f0d59a"), rgb("cfa66c")
    grass, dry, jungle, moss = rgb("8fb048"), rgb("c3bf62"), rgb("4c8a3c"), rgb("2f6a3a")
    earth, rock, dark, sea, shallow = rgb("a87848"), rgb("a08468"), rgb("6f5d54"), rgb("1a6f96"), rgb("58c4be")
    brook, leaves, clover = rgb("4aa8b8"), rgb("8a7a3c"), rgb("7cb04a")
    for j in range(129):
        for i in range(129):
            here, a, b = z[j, i], float(noise(x[j, i], y[j, i], 11, 21)), float(noise(x[j, i], y[j, i], 5, 22))
            green = smooth(28, 46, s[j, i] + 5 * a)
            deep = smooth(48, 72, s[j, i] + 6 * a) * (1 if y[j, i] < 100 else 1)
            color, kind = mix(sand, sand * 0.94, 0.5 + 0.5 * b), SAND
            color = mix(color, mix(dry, grass, 0.5 + 0.5 * a), green)
            floor = mix(mix(moss, jungle, 0.5 + 0.5 * a), mix(leaves, clover, 0.5 + 0.5 * a), smooth(0.05, 0.75, b))
            color = mix(color, floor, deep)
            if green > 0.5:
                kind = GRASS
            path = 1 - smooth(wide[j, i] * 0.6, wide[j, i] + 2.4, away[j, i])
            if out[j, i] < 1:
                color = mix(color, mix(earth, sand, 1 - green), 0.85 * path)
                if path > 0.5 and green > 0.5:
                    kind = EARTH
            cliff = smooth(0.75, 1.25, steep[j, i])
            layers = 0.5 + 0.5 * math.sin(here * 1.7 + 2 * a)
            color = mix(color, mix(mix(rock, dark, layers), moss, 0.35 * max(0.0, b)), cliff)
            if cliff > 0.5:
                kind = ROCK
            if here > 40:
                color = mix(color, mix(rock, rgb("8a9a62"), 0.5 + 0.5 * b), smooth(40, 60, here))
            color = color * light[j, i] * (1 + 0.05 * b)
            if s[j, i] < 40 and here < 0.55:
                part = smooth(0.55, 0.15, here) if here > 0.15 else 1.0
                color, kind = mix(color, wet, part), WET
            if d[j, i] < 3.4 and s[j, i] > 4 and here < 12:
                color, kind = brook * (1 + 0.08 * b), WATER
            if here < 0:
                color = mix(mix(wet, shallow, smooth(0, -0.35, here)), sea, smooth(-0.5, -2.4, here))
                kind = WATER
            colors[j, i], kinds[j, i] = np.clip(color, 0, 1), kind
    return z, colors, kinds, sea


def scatter(ground, dice: np.random.Generator):
    """What grows where: (name, x, y, z, heading, size)."""
    out: list[tuple] = []
    taken: list[tuple[float, float, float]] = []

    def put(name, x, y, room, size=None, sink=0.0):
        if any((x - a) ** 2 + (y - b) ** 2 < (room + c) ** 2 for a, b, c in taken if abs(x - a) < 9):
            return False
        taken.append((x, y, room))
        out.append((name, x, y, ground(x, y) - sink, int(dice.integers(16)), int(dice.integers(3)) if size is None else size))
        return True

    for _ in range(60000):
        x, y = dice.uniform(-236, 236, 2)
        s = float(inland(x, y))
        if s < 6:
            continue
        o, d, (away, _, wide) = float(outside(x, y)), float(stream(x, y)), trail(x, y)
        z = ground(x, y)
        steep = math.hypot(ground(x + 2, y) - ground(x - 2, y), ground(x, y + 2) - ground(x, y - 2)) / 4
        glade = min(math.hypot(x - PLACES[n][0], y - PLACES[n][1]) - r for n, r in (("Glade", 12), ("Arena", 21), ("Climb", 7), ("Hollow", 9), ("Lookout", 9), ("Spring", 5)))
        free = away > wide + 1.1 and d > 4.4 and glade > 0
        kind = dice.random()
        if o > 26 and y < 40 or o > 34 or z > 34:
            # Nobody gets there: only what is seen from afar.
            if steep < 1.1 and s > 30 and z < 48 and kind < 0.3:
                put("tree_far", x, y, 3.8, size=int(dice.integers(4)))
            continue
        if steep > 0.8:
            if kind < 0.05 and steep < 1.6:
                put("rock", x, y, 2.5, sink=0.4)
            continue
        if s < 34:  # beach and dunes
            if kind < 0.02 and s > 18 and free:
                put("palm", x, y, 3.2)
            elif kind < 0.12 and s > 20 and free:
                put("tuft", x, y, 1.0)
            elif kind < 0.130:
                put("rock_small", x, y, 2.4)
        elif s < 58:
            if kind < 0.10 and free:
                put("palm", x, y, 2.6)
            elif kind < 0.30 and free:
                put("bush", x, y, 1.5)
            elif kind < 0.60 and away > wide:
                put("tuft", x, y, 0.8)
            elif kind < 0.66 and free:
                put("rock_small", x, y, 1.6)
        elif free:
            if kind < 0.16:
                put("tree_broad", x, y, 2.5, size=int(dice.choice([0, 2, 2, 3])))
            elif kind < 0.32:
                put("tree_tall", x, y, 1.9, size=int(dice.choice([0, 0, 2, 3])))
            elif kind < 0.38:
                put("palm", x, y, 1.9)
            elif kind < 0.48:
                put("banana", x, y, 1.2)
            elif kind < 0.74:
                put("fern", x, y, 0.85)
            elif kind < 0.86:
                put("bush", x, y, 1.1)
            elif kind < 0.875:
                put("rock", x, y, 2.4, sink=0.3)
        elif away > wide + 0.2 and d > 3.4 and glade > -3 and kind < 0.5:
            put("fern" if kind < 0.2 else "flowers" if kind < 0.3 else "tuft", x, y, 0.8)
    return out
