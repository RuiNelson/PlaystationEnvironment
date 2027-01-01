"""The shadow jaguar: its shoulders reach hers, with a painted coat, and claws, teeth and smoke of its own.

It is made as creatures.py's animals are, but its legs find their own angles: a pose says where the paws are, and
how the body lies, so that the paws stay on the ground."""

from __future__ import annotations

import math
import struct

import numpy as np

from mesh import mix, rgb
from skin import Skin

# ── The skeleton ─────────────────────────────────────────────────────────────

JOINTS = [
    ("hips", None, (0, -0.72, 1.06)), ("belly", "hips", (0, -0.20, 1.06)), ("chest", "belly", (0, 0.30, 1.08)), ("neck", "chest", (0, 0.78, 1.20)), ("head", "neck", (0, 1.06, 1.40)),
    ("jaw", "head", (0, 1.15, 1.31)),
    ("fore_l", "chest", (-0.22, 0.58, 0.98)), ("arm_l", "fore_l", (-0.24, 0.50, 0.55)), ("paw_l", "arm_l", (-0.24, 0.55, 0.13)),
    ("fore_r", "chest", (0.22, 0.58, 0.98)), ("arm_r", "fore_r", (0.24, 0.50, 0.55)), ("paw_r", "arm_r", (0.24, 0.55, 0.13)),
    ("hind_l", "hips", (-0.21, -0.78, 0.96)), ("shin_l", "hind_l", (-0.24, -0.60, 0.58)), ("foot_l", "shin_l", (-0.24, -0.92, 0.31)),
    ("hind_r", "hips", (0.21, -0.78, 0.96)), ("shin_r", "hind_r", (0.24, -0.60, 0.58)), ("foot_r", "shin_r", (0.24, -0.92, 0.31)),
    ("tail1", "hips", (0, -1.02, 1.12)), ("tail2", "tail1", (0, -1.44, 0.96)), ("tail3", "tail2", (0, -1.86, 0.84)),
    ("smoke1", "chest", (0, 0.45, 1.36)), ("smoke2", "hips", (0, -0.60, 1.30)),
]
PIVOT = {name: np.array(at) for name, _, at in JOINTS}

# ── The texture: 256 by 128 points, 16 colours ───────────────────────────────

WIDE, HIGH = 256, 128
#: Where the parts of the coat are: left, top, width, height.
COAT, FACE, LEG, TAIL = (0, 0, 168, 96), (168, 0, 88, 64), (168, 64, 88, 64), (0, 96, 96, 32)
RED, PINK, IVORY, DARK = (100, 100), (116, 100), (132, 100), (150, 100)  #: the middles of plain patches

#: The numbers of the colours, and what they are: its own; as a shadow; when the light breaks out of it; struck.
COLORS = [
    ("nothing", "000000", "000000", "000000", "000000"),
    ("ring", "2a1a14", "b050ff", "fffbe0", "ffffff"), ("edge", "553420", "7030c8", "ffd870", "f8f0ff"), ("inside", "a5662c", "3c1870", "f0a040", "e8d8f8"),
    ("gold_dark", "b87630", "180c26", "5a3420", "d8c8f0"), ("gold", "de9840", "21112f", "744428", "e8dcf8"), ("gold_light", "f0b862", "2c1840", "8c5832", "f4ecff"),
    ("cream_dark", "d8ba8c", "1e122e", "6c4c38", "e0d4f4"), ("cream", "f0dcb8", "2a1a40", "8a6a50", "f4f0ff"), ("white", "fbf5e8", "3c2858", "b09070", "ffffff"),
    ("pink", "c07068", "702060", "c07860", "f0d0e8"), ("red", "c04440", "d82890", "ff9060", "ffc0e0"), ("throat", "5c1820", "601048", "a04030", "e0a0c8"),
    ("ivory", "f6ecd0", "e0d0ff", "fff8e0", "ffffff"), ("line", "6c5444", "382050", "806050", "c8b8e0"), ("black", "140e0c", "0c0614", "301c14", "a898c0"),
]
NUMBER = {name: i for i, (name, *_) in enumerate(COLORS)}


def paint() -> np.ndarray:
    """The coat: gold above and cream below, with rosettes; numbers of colours."""
    dice = np.random.default_rng(1500)
    out = np.zeros((HIGH, WIDE), int)
    n = NUMBER

    def grain(shape, size):
        """Fur: noise that is longer than it is high."""
        rough = dice.random((shape[0] + 8, shape[1] // size + 4))
        x = np.arange(shape[1]) / size
        i = x.astype(int)
        return rough[:shape[0], i] * (1 - (x - i)) + rough[:shape[0], i + 1] * (x - i)

    def coat(area, dark_top: float, cream_from: float, cream_to: float):
        x0, y0, w, h = area
        down = np.arange(h)[:, None] / (h - 1)
        level = 1.35 * down / max(cream_from, 0.01) - dark_top + (grain((h, w), 6) - 0.5) * 0.9 + (grain((h, w), 3) - 0.5) * 0.5
        part = np.select([level < 0.05, level < 0.85], [n["gold_dark"], n["gold"]], n["gold_light"])
        pale = (down - cream_from) / (cream_to - cream_from) + (grain((h, w), 5) - 0.5) * 0.5
        part = np.where(pale > 0.35, n["cream_dark"], part)
        part = np.where(pale > 0.7, n["cream"], part)
        out[y0:y0 + h, x0:x0 + w] = part

    def blot(cx, cy, rx, ry, color, area, rough=0.25):
        x0, y0, w, h = area
        phase = dice.uniform(0, 6.28, 3)
        for y in range(max(int(cy - ry - 2), y0), min(int(cy + ry + 3), y0 + h)):
            for x in range(max(int(cx - rx - 2), x0), min(int(cx + rx + 3), x0 + w)):
                a = math.atan2((y - cy) / ry, (x - cx) / rx)
                edge = 1 + rough * (math.sin(2 * a + phase[0]) * 0.5 + math.sin(3 * a + phase[1]) * 0.5)
                if math.hypot((x - cx) / rx, (y - cy) / ry) < edge:
                    out[y, x] = n[color]

    def rosette(cx, cy, size, area):
        blot(cx, cy, size * 1.05, size * 0.92, "inside", area, 0.15)
        pieces = int(dice.integers(4, 7))
        turn = dice.uniform(0, 6.28)
        for k in range(pieces):
            a = turn + 2 * math.pi * k / pieces + dice.uniform(-.15, .15)
            px, py = cx + math.cos(a) * size, cy + math.sin(a) * size * 0.88
            blot(px, py, size * 0.46, size * 0.40, "edge", area)
            blot(px, py, size * 0.36, size * 0.30, "ring", area)
        if size > 5 and dice.random() < 0.75:
            blot(cx + dice.uniform(-1, 1), cy + dice.uniform(-1, 1), 1.3, 1.2, "ring", area)

    def scatter(area, apart, what, top=0.0, bottom=1.0, tries=3000):
        x0, y0, w, h = area
        placed = []
        for _ in range(tries):
            x, y = dice.uniform(x0 + 1, x0 + w - 1), dice.uniform(y0 + h * top, y0 + h * bottom)
            if all(math.hypot(x - a, (y - b) * 1.1) > apart(y) for a, b in placed):
                placed.append((x, y))
                what(x, y)

    # The body. Along the spine the spots are long, on the flanks they are rosettes, and small on the belly.
    coat(COAT, 0.45, 0.66, 0.95)
    for x in range(4, 166, 11):
        blot(x + dice.uniform(-1.5, 1.5), 2.0, 4.0, 2.4, "ring", COAT)
    scatter(COAT, lambda y: 20.5, lambda x, y: rosette(x, y, dice.uniform(7.2, 8.8), COAT), 0.14, 0.66, 6000)
    scatter(COAT, lambda y: 21, lambda x, y: blot(x, y, 1.8, 1.4, "ring", COAT), 0.10, 0.66)
    scatter(COAT, lambda y: 9.5, lambda x, y: blot(x, y, 2.6, 2.0, "ring", COAT), 0.74, 0.97)
    # The legs: v is down the leg, u around it from the front to the back.
    coat(LEG, 0.1, 0.55, 1.05)
    scatter(LEG, lambda y: 8.2 - 2.6 * (y - 64) / 64, lambda x, y: blot(x, y, 3.1 - 1.5 * (y - 64) / 64, 2.5 - 1.1 * (y - 64) / 64, "ring", LEG), 0.02, 0.82)
    for x in range(170, 256, 7):  # toes
        out[118:128, x] = n["line"]
        out[124:128, x + 2:x + 5] = n["ivory"]
    # The tail, with rings that close towards its end.
    coat(TAIL, 0.3, 0.7, 1.0)
    for k, x in enumerate((6, 17, 28, 39, 50, 61, 71)):
        w = 3 + k * 0.5
        blot(x, 100, w, 5 + k * 1.2, "ring", TAIL)
        blot(x + 1, 113, w * 0.8, 4 + k, "ring", TAIL)
    out[96:128, 80:96] = n["ring"]
    # The head from the side: u from the neck to the nose, v from the crown to the lips.
    coat(FACE, 0.2, 0.62, 0.86)
    x0, y0, w, h = FACE
    spots = lambda x, y: blot(x, y, 1.9, 1.5, "ring", FACE)
    scatter(FACE, lambda y: 6.2, spots, 0.04, 0.55, 700)
    out[y0:y0 + h, x0 + 58:x0 + w] = np.where(grain((h, w - 58), 4) < 0.45, n["gold"], n["gold_light"])
    out[y0 + 24:y0 + h, x0 + 62:x0 + w] = np.where(grain((h - 24, w - 62), 4) < 0.35, n["cream"], n["white"])  # the muzzle
    for row in range(3):  # whiskers grow from dark points
        for k in range(5):
            out[y0 + 32 + row * 6, x0 + 66 + k * 4 + row] = n["ring"]
    blot(x0 + 52, y0 + 30, 8, 5.0, "cream", FACE, 0.1)  # under the eye
    blot(x0 + 52, y0 + 23, 9, 5.0, "black", FACE, 0.15)  # and around it
    for k in range(18):  # a dark line from the eye towards the mouth
        out[y0 + 28 + k, x0 + 57 + k // 4: x0 + 59 + k // 4] = n["ring"]
    for k in range(4):  # marks on the forehead
        blot(x0 + 22 + k * 7, y0 + 7 + (k % 2) * 4, 3.4, 1.5, "ring", FACE)
    out[y0 + h - 5:y0 + h, x0 + 40:x0 + w] = n["black"]  # the lips
    out[y0:y0 + 20, x0 + w - 7:x0 + w] = n["pink"]  # the nose
    for (u, v), color in ((RED, "red"), (PINK, "pink"), (IVORY, "ivory"), (DARK, "black")):
        out[96:128, u - 6:u + 7] = n[color]
    out[96:128, RED[0] - 4:RED[0] + 3] = np.where(grain((32, 7), 3) < 0.4, n["throat"], n["red"])
    return out


def texture() -> bytes:
    """An Image, see engine/include/engine/image.hpp."""
    points = paint()
    out = struct.pack("<4H", WIDE // 4, HIGH, 4, 0)
    for which in range(1, 5):
        for _, *levels in COLORS:
            r, g, b = (int(round(v * 31)) for v in rgb(levels[which - 1]))
            word = r | g << 5 | b << 10
            out += struct.pack("<H", 0 if levels[which - 1] == "000000" else word or 0x0421)
    packed = points[:, 0::4] | points[:, 1::4] << 4 | points[:, 2::4] << 8 | points[:, 3::4] << 12
    return out + packed.astype("<u2").tobytes()


# ── The body ─────────────────────────────────────────────────────────────────

shining = lambda text: np.append(rgb(text), 1.0)  #: by itself, also at night
PLAIN = np.array([0.5, 0.5, 0.5])  #: 128: the texture's own colours


def body() -> Skin:
    skin = Skin(JOINTS, sharp=75)

    def around(area, along, i, sides):
        """In the texture: how far along, and down from the middle of the back on both sides."""
        x0, y0, w, h = area
        a = (i % sides) / sides
        return x0 + 0.5 + along * (w - 1), y0 + 0.5 + (1 - abs(1 - 2 * a)) * (h - 1)

    def trunk(stations, sides, area, first=None, last=None, bottom=False, top=False, painted=0):
        """A body along y, from back to front: (joint, y, z, half its width, half its height)."""
        low = stations[0][1] if first is None else first
        high = stations[-1][1] if last is None else last
        rings = []
        for joint, y, z, wide, tall in stations:
            points = []
            for i in range(sides):
                a = math.pi / 2 + 2 * math.pi * i / sides
                points.append(np.array([math.cos(a) * wide, y, z + math.sin(a) * tall]))
            rings.append((joint, points, PLAIN))
        skin.tube(rings, bottom=bottom, top=top, painted=painted, uv=lambda k, i: around(area, (stations[k][1] - low) / (high - low), i, sides))

    trunk([("hips", -1.06, 1.12, 0.09, 0.10), ("hips", -0.95, 1.06, 0.20, 0.25), ("hips", -0.72, 1.01, 0.275, 0.325), ("belly", -0.42, 0.985, 0.255, 0.30), ("belly", -0.10, 0.97, 0.255, 0.305),
           ("chest", 0.20, 0.98, 0.285, 0.355), ("chest", 0.50, 1.02, 0.305, 0.385), ("chest", 0.74, 1.11, 0.255, 0.33), ("neck", 0.92, 1.24, 0.205, 0.255), ("head", 1.08, 1.375, 0.18, 0.195)],
          10, COAT, bottom=True)

    # The head: a broad skull, cheeks, and a short heavy muzzle.
    trunk([("head", 1.03, 1.42, 0.175, 0.175), ("head", 1.15, 1.455, 0.215, 0.185), ("head", 1.28, 1.445, 0.215, 0.175), ("head", 1.385, 1.415, 0.160, 0.142), ("head", 1.485, 1.392, 0.138, 0.120),
           ("head", 1.555, 1.385, 0.090, 0.085)], 10, FACE, top=True, painted=1)
    flat = lambda spot, count: [spot] * count
    skin.part()
    # The mouth: a dark red roof, tongue, and the lower jaw.
    roof = [skin.point("head", p) for p in ((-0.11, 1.18, 1.305), (0.11, 1.18, 1.305), (0.095, 1.52, 1.305), (-0.095, 1.52, 1.305))]
    skin.face(roof, PLAIN * 0.8, 0, flat(RED, 4))
    lower = [("jaw", 1.12, 1.255, 0.145, 0.075), ("jaw", 1.32, 1.238, 0.128, 0.066), ("jaw", 1.45, 1.245, 0.104, 0.056), ("jaw", 1.52, 1.262, 0.066, 0.036)]
    rings = []
    for joint, y, z, wide, tall in lower:
        rings.append((joint, [np.array([x * wide, y, z + u * tall]) for x, u in ((1, 0.9), (0.92, -0.2), (0.45, -1), (-0.45, -1), (-0.92, -0.2), (-1, 0.9))], PLAIN))
    x0, y0, w, h = FACE
    skin.tube(rings, closed=False, uv=lambda k, i: (x0 + 58 + k * 9, y0 + 56 - abs(i - 2.5) * 8))
    skin.part()
    floor = [[skin.point("jaw", (s * wide * 0.9, y, z + tall * 0.75)) for s in (-1, 1)] for _, y, z, wide, tall in lower]
    for a, b in zip(floor, floor[1:]):
        skin.face([a[0], a[1], b[1], b[0]], PLAIN * 0.9, 0, flat(RED, 4))
    # Teeth: long ones above and below, and a row between.
    skin.part()
    for s in (-1, 1):
        for joint, x, y, z, high, wide in (("head", 0.076, 1.500, 1.318, -0.092, 0.020), ("jaw", 0.062, 1.490, 1.285, 0.075, 0.017), ("head", 0.034, 1.535, 1.318, -0.030, 0.014), ("head", 0.102, 1.38, 1.310, -0.040, 0.026),
                                             ("jaw", 0.092, 1.36, 1.285, 0.040, 0.022)):
            base = [skin.point(joint, (s * x + a * wide, y + b * wide, z)) for a, b in ((-1, -0.8), (1, -0.8), (0, 1))]
            tip = skin.point(joint, (s * x, y + (0.012 if high < 0 else 0.0), z + high))
            for i in range(3):
                skin.both([base[i], base[(i + 1) % 3], tip], PLAIN * 1.5, 2, flat(IVORY, 3))
    # Eyes that shine by themselves, under a heavy brow; and round ears.
    skin.part()
    for s in (-1, 1):
        turn = lambda c: c if s > 0 else c[::-1]
        eye = [skin.point("head", (s * x, y, z)) for x, y, z in ((0.098, 1.402, 1.500), (0.182, 1.338, 1.512), (0.186, 1.345, 1.462), (0.112, 1.410, 1.456))]
        skin.face(turn(eye), [shining("fff070"), shining("ffc020"), shining("ff8a10"), shining("ffd840")][::1 if s > 0 else -1], 5)
        slit = [skin.point("head", (s * x, y, z)) for x, y, z in ((0.130, 1.388, 1.504), (0.150, 1.374, 1.506), (0.154, 1.382, 1.460), (0.138, 1.394, 1.458))]
        skin.face(turn(slit), shining("180804"), 6)
        brow = [skin.point("head", (s * x, y, z)) for x, y, z in ((0.070, 1.412, 1.500), (0.205, 1.325, 1.530), (0.195, 1.25, 1.575), (0.070, 1.33, 1.568))]
        skin.face(turn(brow), PLAIN * 0.8, 6, turn([(x0 + 52, y0 + 14), (x0 + 42, y0 + 18), (x0 + 34, y0 + 14), (x0 + 42, y0 + 4)]))
        skin.part()
        ear = [skin.point("head", (s * x, y, z)) for x, y, z in ((0.075, 1.14, 1.61), (0.180, 1.12, 1.565), (0.215, 1.10, 1.665), (0.165, 1.09, 1.725), (0.095, 1.10, 1.700))]
        inner = [(x0 + 4, y0 + 8), (x0 + 12, y0 + 10), (x0 + 14, y0 + 4), (x0 + 8, y0 + 2), (x0 + 4, y0 + 3)]
        skin.both(ear[:4], PLAIN * 0.9, 1, inner[:4])
        skin.both([ear[0], ear[3], ear[4]], PLAIN * 0.9, 1, [inner[0], inner[3], inner[4]])

    # ── Legs: v goes down the leg ──
    def leg(stations, sides=7):
        """(joint, y, z, half its width, half its depth, x)"""
        x0, y0, w, h = LEG
        top, low = stations[0][2], 0.0
        rings = [(joint, [np.array([x + math.sin(2 * math.pi * i / sides) * wide * 1.12, y + math.cos(2 * math.pi * i / sides) * deep * 1.08, z]) for i in range(sides)], PLAIN) for joint, y, z, wide, deep, x in stations]
        skin.tube(rings, top=True, uv=lambda k, i: (x0 + 0.5 + (1 - abs(1 - 2 * (i % sides) / sides)) * (w - 1), y0 + 0.5 + (top - stations[k][2]) / (top - low) * (h - 1)))

    for s, side in ((-1, "l"), (1, "r")):
        f, a, p = f"fore_{side}", f"arm_{side}", f"paw_{side}"
        leg([(f, 0.52, 1.20, 0.075, 0.13, s * 0.19), (f, 0.56, 1.02, 0.125, 0.205, s * 0.215), (f, 0.53, 0.78, 0.115, 0.155, s * 0.235), (a, 0.51, 0.55, 0.090, 0.110, s * 0.245), (a, 0.53, 0.30, 0.070, 0.080, s * 0.245),
             (p, 0.55, 0.13, 0.072, 0.082, s * 0.245), (p, 0.60, 0.075, 0.105, 0.145, s * 0.245), (p, 0.62, 0.0, 0.110, 0.155, s * 0.245)])
        t, c, o = f"hind_{side}", f"shin_{side}", f"foot_{side}"
        leg([(t, -0.80, 1.22, 0.075, 0.16, s * 0.17), (t, -0.78, 1.02, 0.130, 0.255, s * 0.205), (t, -0.68, 0.74, 0.120, 0.205, s * 0.235), (c, -0.68, 0.53, 0.090, 0.130, s * 0.245), (c, -0.88, 0.34, 0.062, 0.078, s * 0.245),
             (o, -0.90, 0.19, 0.056, 0.064, s * 0.245), (o, -0.84, 0.075, 0.095, 0.135, s * 0.245), (o, -0.80, 0.0, 0.100, 0.150, s * 0.245)])
        # Claws.
        skin.part()
        for joint, y in ((p, 0.76), (o, -0.665)):
            for x in (-0.060, 0.0, 0.060):
                claw = [skin.point(joint, (s * 0.245 + x + dx, y + dy, z)) for dx, dy, z in ((-0.016, 0, 0.045), (0.016, 0, 0.045), (0, 0.075, 0.005))]
                skin.both(claw, PLAIN * 1.4, 1, flat(IVORY, 3))

    trunk([("tail3", -2.26, 0.86, 0.020, 0.020), ("tail3", -2.16, 0.85, 0.055, 0.055), ("tail3", -1.98, 0.835, 0.052, 0.052), ("tail2", -1.72, 0.875, 0.046, 0.046), ("tail2", -1.46, 0.955, 0.048, 0.048),
           ("tail1", -1.20, 1.055, 0.056, 0.056), ("tail1", -1.00, 1.12, 0.085, 0.085)][::1], 6, TAIL, first=-0.98, last=-2.28)

    # ── Smoke: tongues of shadow along its back, that only the shadow has ──
    skin.part()
    dice = np.random.default_rng(9)
    for k in range(13):
        y = 0.92 - 0.155 * k
        joint = "smoke1" if y > -0.05 else "smoke2"
        base = np.interp(y, [-1.0, -0.72, 0.2, 0.5, 0.92], [1.26, 1.33, 1.33, 1.40, 1.48])
        high, back, side = dice.uniform(0.16, 0.34), dice.uniform(0.10, 0.24), dice.uniform(-0.10, 0.10)
        p = [skin.point(joint, q) for q in ((-0.06, y + 0.07, base - 0.04), (0.06, y - 0.03, base - 0.05), (side, y - back, base + high))]
        skin.both(p, [shining("30104c"), shining("180828"), shining("9a48f0")])
    return skin


# ── Poses ────────────────────────────────────────────────────────────────────

PARENT = {name: parent for name, parent, _ in JOINTS}


def swing(angle: float, v) -> np.ndarray:
    """In the plane of its walk: (ahead, up), turned so that what is ahead goes up."""
    c, s = math.cos(angle), math.sin(angle)
    return np.array([v[0] * c - v[1] * s, v[0] * s + v[1] * c])


def pose(ahead=0.0, up=0.0, hips=0, belly=0, chest=0, neck=0, head=0, jaw=0, tail=(8, -6, -8), sway=(0, 0, 0), look=(0, 0), twist=0, roll=0, bend=0, fl=(0, 0, 0), fr=(0, 0, 0), hl=(0, 0, 0), hr=(0, 0, 0),
         spread=0, free=(), smoke=0) -> tuple:
    """The first piece's place, and all turns. fl to hr are the paws: how far ahead of where they stand at rest, how high,
    and how far the paw is tilted. look is how far the head is turned to the right and tilted; those of the legs in
    @p free have angles instead: thigh, shin and foot."""
    turns = {"hips": (hips, 0, roll), "belly": (belly, bend, 0), "chest": (chest, bend + twist, 0), "neck": (neck, look[0] * 0.5, 0), "head": (head, look[0] * 0.5, look[1]), "jaw": (-jaw, 0, 0),
             "tail1": (tail[0], sway[0], 0), "tail2": (tail[1], sway[1], 0), "tail3": (tail[2], sway[2], 0), "smoke1": (smoke, 0, 0), "smoke2": (smoke, 0, 0)}
    flat = lambda name: np.array([PIVOT[name][1], PIVOT[name][2]])
    pitch = {"hips": math.radians(hips)}
    at = {"hips": flat("hips") + [ahead, up]}
    for name in ("belly", "chest"):
        parent = PARENT[name]
        at[name] = at[parent] + swing(pitch[parent], flat(name) - flat(parent))
        pitch[name] = pitch[parent] + math.radians(turns[name][0])
    for side, paw in (("l", fl), ("r", fr)):
        limb(turns, at, pitch, ("fore_" + side, "arm_" + side, "paw_" + side), "chest", (0.55, 0.0), paw, -1, side, spread, f"f{side}" in free)
    for side, paw in (("l", hl), ("r", hr)):
        limb(turns, at, pitch, ("hind_" + side, "shin_" + side, "foot_" + side), "hips", (-0.86, 0.0), paw, 1, side, spread, f"h{side}" in free)
    return (0, ahead, up), turns


def limb(turns, at, pitch, names, parent, ground, paw, knee, side, spread, free) -> None:
    upper, lower, foot = names
    out = (1 if side == "l" else -1) * spread
    if free:
        turns[upper], turns[lower], turns[foot] = (paw[0], 0, out), (paw[1], 0, 0), (paw[2], 0, 0)
        return
    flat = lambda name: np.array([PIVOT[name][1], PIVOT[name][2]])
    start = at[parent] + swing(pitch[parent], flat(upper) - flat(parent))
    tilt = math.radians(paw[2])
    goal = np.array(ground) + [paw[0], paw[1]] + swing(tilt, flat(foot) - np.array(ground))
    a, b, way = flat(lower) - flat(upper), flat(foot) - flat(lower), goal - start
    la, lb = np.linalg.norm(a), np.linalg.norm(b)
    far = min(max(np.linalg.norm(way), abs(la - lb) + 0.02), la + lb - 0.004)
    inside = math.acos(np.clip((la * la + far * far - lb * lb) / (2 * la * far), -1, 1))
    toward = math.atan2(way[1], way[0]) + knee * inside
    middle = start + la * np.array([math.cos(toward), math.sin(toward)])
    first = toward - math.atan2(a[1], a[0])
    rest = goal - middle
    second = math.atan2(rest[1], rest[0]) - math.atan2(b[1], b[0])
    wrap = lambda v: (math.degrees(v) + 180) % 360 - 180
    turns[upper] = (wrap(first - pitch[parent]), 0, out)
    turns[lower] = (wrap(second - first), 0, 0)
    turns[foot] = (wrap(tilt - second), 0, 0)


def gait(ticks, count, stride, lift, phases, stands, body) -> list[tuple]:
    """phases: when each paw touches the ground, in parts of a round; stands: for how long it stays there."""
    keys = []
    for k in range(count):
        t = k / count
        paws = {}
        for name, phase in phases.items():
            p = (t - phase) % 1.0
            if p < stands:
                paws[name] = (stride * (1 - 2 * p / stands), 0, 0)
            else:
                q = (p - stands) / (1 - stands)
                paws[name] = (-stride + 2 * stride * (q * q * (3 - 2 * q)), lift * math.sin(math.pi * q), -38 * math.sin(math.pi * min(q * 1.5, 1)) if q < 0.67 else 14 * math.sin(math.pi * (q - 0.67) / 0.33))
        keys.append((ticks, *pose(**paws, **body(t))))
    return keys


def motions() -> list[tuple]:
    turn = 2 * math.pi
    s, c = math.sin, math.cos
    low = dict(up=-0.10, chest=-4, neck=-12, head=10)
    crouch = dict(ahead=-0.16, up=-0.36, hips=7, belly=-3, chest=-9, neck=6, head=3, jaw=8, tail=(-10, 8, 14), fl=(0.16, 0, 0), fr=(0.05, 0, 0), hl=(0.12, 0, 0), hr=(0.02, 0, 0))
    leap = dict(ahead=0.1, up=0.12, hips=12, belly=6, chest=4, neck=-4, head=-2, jaw=38, tail=(-22, -8, 6), free=("fl", "fr", "hl", "hr"), fl=(74, -18, 20), fr=(66, -26, 24), hl=(-52, 30, -40), hr=(-46, 24, -36), spread=6)
    land = dict(ahead=0.05, up=-0.30, hips=-13, belly=-4, chest=2, neck=8, head=6, jaw=14, tail=(20, 10, 0), fl=(0.20, 0, 0), fr=(0.08, 0, 0), hl=(0.30, 0, 0), hr=(0.22, 0, 0))
    lie = dict(up=-0.70, hips=0, chest=2, neck=-22, head=-2, tail=(-24, 10, 6), sway=(18, 24, 18), fl=(0.46, 0.04, 4), fr=(0.38, 0.04, 4), hl=(0.44, 0.03, 0), hr=(0.36, 0.03, 0))
    out = []
    out.append(("Idle", True, [
        (20, *pose(up=-0.02, neck=-6, head=4, sway=(-16, -14, -10))), (20, *pose(up=-0.035, belly=1, neck=-8, head=6, jaw=5, sway=(4, 12, 18))), (20, *pose(up=-0.02, neck=-6, head=4, sway=(16, 14, 10))),
        (20, *pose(up=-0.035, belly=1, neck=-8, head=6, jaw=5, sway=(-4, -12, -18)))]))
    # Low and slow, its eyes on her.
    out.append(("Stalk", True, gait(4, 8, 0.30, 0.13, {"hl": 0.0, "fl": 0.22, "hr": 0.5, "fr": 0.72}, 0.64, lambda t: dict(
        up=-0.17 + 0.012 * c(2 * turn * t), hips=2 * s(turn * t), chest=-5 - 2 * s(turn * t), neck=-10, head=12, jaw=6, twist=5 * s(turn * t), sway=(14 * s(turn * t), 18 * s(turn * t - 1), 18 * s(turn * t - 2)), tail=(-6, 0, 10)))))
    out.append(("Run", True, gait(2, 8, 0.62, 0.24, {"hl": 0.0, "hr": 0.10, "fl": 0.50, "fr": 0.60}, 0.36, lambda t: dict(
        up=-0.03 + 0.09 * s(turn * (t + 0.05)), hips=10 * c(turn * (t + 0.1)), belly=-9 * c(turn * (t + 0.1)), chest=-9 * c(turn * (t + 0.1)), neck=-4 + 6 * c(turn * (t + 0.1)), head=4, jaw=16,
        tail=(-14 + 12 * s(turn * t), 6, 8)))))
    out.append(("Crouch", True, [(5, *pose(**crouch, sway=(-10, -22, -30))), (5, *pose(**{**crouch, "hips": 9}, sway=(0, 0, 0), roll=2)), (5, *pose(**crouch, sway=(10, 22, 30))), (5, *pose(**{**crouch, "hips": 9}, roll=-2))]))
    out.append(("Pounce", False, [(3, *pose(**{**crouch, "up": -0.42, "hips": 12})), (4, *pose(**{**leap, "up": 0.0, "hips": 22, "jaw": 20, "hl": (-70, 14, -30), "hr": (-66, 12, -28)})), (9, *pose(**leap)),
                                  (4, *pose(**{**leap, "hips": -8, "chest": -6, "fl": (62, -6, 6), "fr": (56, -10, 8), "hl": (10, 26, -20), "hr": (18, 22, -18), "jaw": 30})), (6, *pose(**land)), (0, *pose(up=-0.08, neck=-6, head=6))]))
    swipe = lambda side: [
        (5, *pose(up=-0.02, hips=9, chest=10, twist=-16 * side, neck=2, look=(12 * side, 0), jaw=26, **({"fr": (66, 34, 20), "fl": (0.05, 0, 0)} if side > 0 else {"fl": (66, 34, 20), "fr": (0.05, 0, 0)}), free=("fr",) if side > 0 else ("fl",),
                  spread=14)),
        (4, *pose(ahead=0.14, up=-0.06, hips=2, chest=-6, twist=22 * side, neck=-4, look=(-14 * side, 0), jaw=34, **({"fr": (58, -8, 10), "fl": (0.05, 0, 0)} if side > 0 else {"fl": (58, -8, 10), "fr": (0.05, 0, 0)}),
                  free=("fr",) if side > 0 else ("fl",), spread=-22)),
        (5, *pose(ahead=0.16, up=-0.10, chest=-6, twist=12 * side, neck=-6, jaw=18, **({"fr": (0.34, 0, 0)} if side > 0 else {"fl": (0.34, 0, 0)}))), (0, *pose(up=-0.10, neck=-8, head=8))]
    out.append(("SwipeR", False, swipe(1)))
    out.append(("SwipeL", False, swipe(-1)))
    # Before it charges it scrapes the ground, twice, with its head down.
    scrape = dict(ahead=-0.06, up=-0.16, hips=6, chest=-10, neck=-20, head=16, jaw=10, tail=(-18, 6, 16))
    out.append(("Scrape", True, [(5, *pose(**scrape, fr=(0.34, 0.12, 20), sway=(-12, -20, -20))), (6, *pose(**scrape, fr=(-0.16, 0.0, 0), sway=(12, 20, 20)))]))
    out.append(("Crash", False, [(4, *pose(ahead=0.14, up=-0.02, hips=-10, chest=-8, neck=26, head=30, jaw=40, fl=(0.2, 0.1, 20), fr=(0.2, 0.05, 10))), (10, *pose(ahead=-0.30, up=-0.40, hips=6, chest=-8, neck=-18, head=-10, roll=7, look=(20, 16),
                                 jaw=20, fl=(0.30, 0, 0), fr=(0.24, 0, 0), hl=(0.1, 0, 0), hr=(-0.1, 0, 0), spread=8)), (0, *pose(ahead=-0.28, up=-0.44, hips=5, chest=-8, neck=-22, head=-6, roll=5, jaw=14, fl=(0.30, 0, 0), fr=(0.24, 0, 0), spread=8))]))
    dizzy = lambda side: dict(ahead=-0.28, up=-0.42 - 0.02 * abs(side), hips=5, chest=-8, neck=-20, head=-4, roll=5 * side, look=(26 * side, 14 * side), jaw=16, fl=(0.30, 0, 0), fr=(0.24, 0, 0), spread=8, tail=(12, 6, 4))
    out.append(("Dizzy", True, [(9, *pose(**dizzy(1))), (9, *pose(**dizzy(0))), (9, *pose(**dizzy(-1))), (9, *pose(**dizzy(0)))]))
    out.append(("Roar", False, [
        (12, *pose(ahead=-0.12, up=-0.14, hips=4, chest=-10, neck=-26, head=-6, jaw=4, tail=(-10, 0, 10), fl=(0.10, 0, 0), fr=(0.10, 0, 0), spread=4)),
        (5, *pose(ahead=0.05, up=0.02, hips=-3, chest=9, neck=24, head=14, jaw=44, tail=(-26, -10, 0), fl=(0.14, 0, 0), fr=(0.14, 0, 0), spread=7)),
        (7, *pose(ahead=0.07, up=0.0, hips=-3, chest=8, neck=20, head=20, jaw=48, look=(7, 0), tail=(-26, -10, 0), sway=(8, 10, 12), fl=(0.14, 0, 0), fr=(0.14, 0, 0), spread=7)),
        (7, *pose(ahead=0.07, up=0.01, hips=-3, chest=9, neck=22, head=18, jaw=46, look=(-7, 0), tail=(-26, -10, 0), sway=(-8, -10, -12), fl=(0.14, 0, 0), fr=(0.14, 0, 0), spread=7)),
        (9, *pose(ahead=0.05, up=0.0, hips=-2, chest=6, neck=16, head=14, jaw=38, tail=(-22, -8, 0), fl=(0.14, 0, 0), fr=(0.14, 0, 0), spread=6)), (0, *pose(up=-0.08, neck=-8, head=8))]))
    out.append(("Hurt", False, [(3, *pose(ahead=-0.10, up=0.02, hips=4, chest=8, twist=20, neck=14, look=(34, 12), jaw=36, fl=(0.08, 0.10, 20))), (5, *pose(ahead=-0.14, up=-0.12, chest=-4, twist=8, neck=-4, look=(10, 0), jaw=16)),
                                (0, *pose(up=-0.08, neck=-8, head=8))]))
    # Thrown over, when a phase of the fight ends.
    out.append(("Stagger", False, [(4, *pose(ahead=-0.16, up=0.10, hips=16, chest=14, neck=20, head=10, jaw=46, look=(-20, -10), free=("fl", "fr"), fl=(50, 30, 10), fr=(40, 44, 10))),
                                   (8, *pose(ahead=-0.40, up=-0.46, hips=10, chest=-6, neck=-10, roll=-14, look=(-24, -20), jaw=24, fl=(0.34, 0, 0), fr=(0.10, 0, 0), hl=(0.2, 0, 0), hr=(0.0, 0, 0), spread=10)),
                                   (14, *pose(ahead=-0.36, up=-0.48, hips=6, chest=-10, neck=-26, roll=-9, look=(-6, -8), jaw=12, fl=(0.34, 0, 0), fr=(0.10, 0, 0), hl=(0.2, 0, 0), hr=(0.0, 0, 0), spread=10)),
                                   (0, *pose(up=-0.10, neck=-8, head=8))]))
    out.append(("Fall", False, [(8, *pose(ahead=-0.05, up=-0.20, chest=-8, neck=14, head=14, jaw=40, fl=(0.25, 0, 0), fr=(0.05, 0, 0))), (14, *pose(**{**lie, "up": -0.52, "roll": 5, "neck": -6})), (0, *pose(**lie))]))
    out.append(("Lie", True, [(30, *pose(**lie)), (30, *pose(**{**lie, "belly": 2, "chest": 0, "neck": -20}))]))
    return out


def scene_motions() -> list[tuple]:
    """Those that are only needed in the two scenes."""
    turn = 2 * math.pi
    s, c = math.sin, math.cos
    lie = dict(up=-0.70, hips=0, chest=2, neck=-22, head=-2, tail=(-24, 10, 6), sway=(18, 24, 18), fl=(0.46, 0.04, 4), fr=(0.38, 0.04, 4), hl=(0.44, 0.03, 0), hr=(0.36, 0.03, 0))
    down = dict(up=-0.66, hips=2, chest=-6, tail=(-20, 6, 8), fl=(0.44, 0.03, 0), fr=(0.36, 0.03, 0), hl=(0.42, 0.03, 0), hr=(0.36, 0.03, 0))
    out = []
    # Out of the ground, one shoulder after the other, as from water.
    out.append(("Emerge", False, [
        (16, *pose(ahead=0, up=-1.75, hips=16, chest=4, neck=-20, head=10, free=("hl", "hr"), hl=(20, 0, 0), hr=(20, 0, 0), fl=(0.1, -1.6, 0), fr=(0.1, -1.6, 0))),
        (18, *pose(ahead=0, up=-1.05, hips=22, chest=6, neck=-34, head=20, twist=10, free=("hl", "hr"), hl=(20, 0, 0), hr=(20, 0, 0), fl=(0.30, 0.0, 0), fr=(0.12, -1.0, 0))),
        (18, *pose(ahead=0.05, up=-0.62, hips=20, chest=2, neck=-30, head=22, twist=-10, fl=(0.26, 0, 0), fr=(0.36, 0, 0), hl=(0.2, -0.7, 0), hr=(0.1, -0.8, 0))),
        (18, *pose(ahead=0.02, up=-0.26, hips=6, chest=-4, neck=-22, head=16, twist=6, fl=(0.16, 0, 0), fr=(0.22, 0, 0), hl=(0.12, 0, 0), hr=(0.1, -0.3, 0))),
        (20, *pose(up=-0.10, chest=-4, neck=-14, head=12, look=(-14, 0))), (0, *pose(up=-0.06, neck=-8, head=8, jaw=6))]))
    # Its lips drawn back, very near.
    out.append(("Snarl", True, [(9, *pose(up=-0.12, chest=-6, neck=-12, head=12, jaw=12, look=(-4, -3), sway=(-10, -10, -10))), (7, *pose(up=-0.12, chest=-6, neck=-14, head=15, jaw=24, look=(4, 3))),
                                (12, *pose(up=-0.13, chest=-7, neck=-13, head=13, jaw=17, look=(2, 5), sway=(10, 10, 10)))]))
    # Awake again, and nobody's shadow: it lifts its head, stands up and shakes itself.
    out.append(("Wake", False, [(18, *pose(**lie)), (22, *pose(**{**down, "neck": -8, "head": 2, "look": (-16, 0)})), (22, *pose(**{**down, "neck": 0, "head": -4, "look": (12, 0)})), (0, *pose(**{**down, "neck": 0, "head": -4}))]))
    out.append(("Watch", True, [(26, *pose(**{**down, "neck": 0, "head": -4, "look": (0, 0)}, sway=(-8, -8, -8))), (30, *pose(**{**down, "neck": -2, "head": -2, "look": (0, 9)}, sway=(8, 8, 8)))]))
    shake = lambda k: pose(up=-0.05, roll=7 * k, twist=6 * k, neck=-10, head=6, look=(10 * k, -26 * k), sway=(20 * k, -20 * k, 20 * k))
    out.append(("Stand", False, [(12, *pose(**{**down, "neck": -2, "head": -2})), (14, *pose(ahead=0.06, up=-0.34, hips=-12, chest=6, neck=-4, fl=(0.36, 0, 0), fr=(0.30, 0, 0), hl=(0.18, 0, 0), hr=(0.14, 0, 0))), (8, *pose(up=-0.02, neck=-4)),
                                 *((3, *shake(k)) for k in (1, -1, 1, -1, 0.6, -0.6)), (0, *pose(neck=-2, head=0))]))
    # Calmly, its head up.
    out.append(("Walk", True, gait(4, 8, 0.33, 0.12, {"hl": 0.0, "fl": 0.22, "hr": 0.5, "fr": 0.72}, 0.62, lambda t: dict(
        up=-0.03 + 0.012 * c(2 * turn * t), hips=2 * s(turn * t), chest=-2 * s(turn * t), neck=-2 + 3 * s(2 * turn * t), head=0, twist=5 * s(turn * t), tail=(6, 14, 20), sway=(12 * s(turn * t), 16 * s(turn * t - 1), 16 * s(turn * t - 2))))))
    out.append(("LookBack", False, [(14, *pose(up=-0.03, neck=-2)), (16, *pose(up=-0.03, chest=2, twist=16, bend=8, neck=6, look=(72, -4), tail=(6, 14, 20))), (30, *pose(up=-0.03, chest=2, twist=16, bend=8, neck=4, look=(74, 4), tail=(6, 14, 20))),
                                    (0, *pose(up=-0.03, neck=-2))]))
    return out
