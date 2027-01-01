"""Maria Beatriz: a young woman, a little plump, with a round face, golden braided hair and green
eyes, in a plain linen dress with ochre trim, a laced belt, a short cape and leather shoes."""

from __future__ import annotations

import math

import numpy as np

from mesh import mix, rgb
from skin import Skin, oval

SKIN, BLUSH, LIP = rgb("f2c4a0"), rgb("eda288"), rgb("c8605a")
HAIR, HAIR_DARK, HAIR_LIGHT = rgb("d8a03a"), rgb("a8702a"), rgb("f0c860")
LINEN, LINEN_DARK = rgb("efe6d2"), rgb("cbbb9c")
TRIM, LEATHER, LEATHER_DARK = rgb("c08a34"), rgb("85532e"), rgb("553422")
WOOD, WOOD_PALE = rgb("7a5232"), rgb("a87c50")

JOINTS = [
    ("hips", None, (0, 0, 0.93)),
    ("chest", "hips", (0, 0, 1.08)),
    ("head", "chest", (0, 0.0, 1.47)),
    ("arm_l", "chest", (-0.184, -0.005, 1.385)),
    ("fore_l", "arm_l", (-0.224, -0.005, 1.13)),
    ("arm_r", "chest", (0.184, -0.005, 1.385)),
    ("fore_r", "arm_r", (0.224, -0.005, 1.13)),
    ("stick", "fore_r", (0.232, 0.01, 0.845)),
    ("leg_l", "hips", (-0.085, 0, 0.90)),
    ("shin_l", "leg_l", (-0.085, 0, 0.47)),
    ("leg_r", "hips", (0.085, 0, 0.90)),
    ("shin_r", "leg_r", (0.085, 0, 0.47)),
    ("hair", "head", (0, -0.095, 1.60)),
    ("cape", "chest", (0, -0.09, 1.42)),
]


def body() -> Skin:
    skin = Skin(JOINTS)
    count = 8
    start = math.pi / 8

    # ── The dress, from the hem up ──
    def hem(z, wide, deep, color, legs: bool):
        points = oval((0, -0.005, z), wide, deep, 10, math.pi / 10)
        # Left and right the hem goes with the legs; in the middle it stays.
        owners = ["leg_r" if p[0] > 0.09 else "leg_l" if p[0] < -0.09 else "hips" for p in points] if legs else "hips"
        return owners, points, color

    skin.tube([hem(0.335, 0.325, 0.30, TRIM, True), hem(0.385, 0.312, 0.285, TRIM * 0.95, True)], painted=2)
    skin.tube([hem(0.385, 0.312, 0.285, LINEN_DARK, True), hem(0.62, 0.286, 0.254, LINEN, True), hem(0.87, 0.250, 0.208, LINEN, False),
                       hem(1.045, 0.188, 0.158, LINEN_DARK, False)], painted=2)
    skin.part()  # dark below it, where nothing else would be
    under = [skin.point("hips", p) for p in oval((0, 0, 0.43), 0.29, 0.265, 6)]
    skin.face(under[:4][::-1], LINEN_DARK * 0.35)
    skin.face([under[0], under[5], under[4], under[3]], LINEN_DARK * 0.35)

    # Belt, with a lace in front.
    skin.tube([("hips", oval((0, -0.002, 1.035), 0.200, 0.170, count, start), LEATHER_DARK), ("hips", oval((0, 0, 1.065), 0.196, 0.166, count, start), LEATHER),
               ("chest", oval((0, 0.002, 1.115), 0.190, 0.160, count, start), LEATHER)])
    skin.part()
    lace = [skin.point("hips", p) for p in ((-0.022, 0.176, 1.05), (0.022, 0.176, 1.05), (0.03, 0.222, 0.80), (-0.004, 0.226, 0.79))]
    skin.face(lace, [LEATHER, LEATHER, LEATHER_DARK, LEATHER_DARK], 4)

    # The bodice. Below the neckline all is linen.
    def torso(z, wide, deep, y, color, front=1.0):
        return "chest", oval((0, y, z), wide, deep, count, start, front), color

    neck = [TRIM] * count
    skin.tube([torso(1.115, 0.182, 0.152, 0.0, LINEN_DARK), torso(1.20, 0.190, 0.150, 0.004, LINEN, 1.14), torso(1.285, 0.205, 0.152, 0.006, LINEN, 1.28),
               torso(1.365, 0.200, 0.132, 0.0, LINEN, 1.10), torso(1.428, 0.156, 0.098, -0.004, neck)])
    # Shoulders and neck.
    skin.tube([torso(1.428, 0.156, 0.098, -0.004, SKIN * 0.93), torso(1.462, 0.074, 0.064, -0.004, SKIN * 0.96), ("head", oval((0, 0.002, 1.565), 0.052, 0.052, count, start), SKIN * 0.86)])
    # Lacing on the bodice.
    skin.part()
    for low, high in ((1.14, 1.20), (1.21, 1.27)):
        y = 0.176 if low < 1.2 else 0.200
        a, b, c, d = (skin.point("chest", p) for p in ((-0.028, y - 0.012, low), (-0.018, y - 0.012, low - 0.008), (0.028, y + 0.004, high), (0.018, y + 0.004, high + 0.008)))
        skin.face([d, c, b, a], TRIM * 0.8, 2)
        a, b, c, d = (skin.point("chest", p) for p in ((0.018, y - 0.012, low - 0.008), (0.028, y - 0.012, low), (-0.018, y + 0.004, high + 0.008), (-0.028, y + 0.004, high)))
        skin.face([d, c, b, a], TRIM * 0.8, 2)

    # ── Arms ──
    for side, arm, fore in ((-1, "arm_l", "fore_l"), (1, "arm_r", "fore_r")):
        def cuff(joint, z, x, wide, deep, color, y=-0.005):
            return joint, oval((side * x, y, z), wide, deep, 6, 0), color

        skin.tube([cuff(arm, 1.425, 0.168, 0.054, 0.058, LINEN), cuff(arm, 1.385, 0.208, 0.076, 0.084, LINEN), cuff(arm, 1.28, 0.226, 0.080, 0.086, LINEN),
                           cuff(arm, 1.175, 0.234, 0.062, 0.067, LINEN_DARK)], bottom=True)
        skin.tube([cuff(arm, 1.185, 0.234, 0.067, 0.072, TRIM), cuff(arm, 1.150, 0.235, 0.065, 0.069, TRIM)])
        skin.tube([cuff(arm, 1.165, 0.236, 0.050, 0.053, SKIN * 0.88), cuff(fore, 1.07, 0.241, 0.049, 0.051, SKIN), cuff(fore, 0.915, 0.247, 0.032, 0.034, SKIN)])
        # The hand: a fist that is not quite closed, and a thumb.
        skin.tube([cuff(fore, 0.915, 0.247, 0.031, 0.034, SKIN), cuff(fore, 0.865, 0.247, 0.028, 0.046, SKIN, 0.004), cuff(fore, 0.80, 0.244, 0.022, 0.036, SKIN * 0.94, 0.012)], top=True)
        skin.part()
        thumb = [skin.point(fore, (side * x, y, z)) for x, y, z in ((0.230, 0.035, 0.885), (0.230, 0.03, 0.85), (0.222, 0.062, 0.835))]
        skin.both(thumb, SKIN)

    figure(skin)

    # ── Legs ──
    for side, leg, shin in ((-1, "leg_l", "shin_l"), (1, "leg_r", "shin_r")):
        def calf(joint, z, wide, deep, color, y=0.0):
            return joint, oval((side * 0.085, y, z), wide, deep, 5, math.pi / 2), color

        skin.tube([calf(leg, 0.52, 0.063, 0.067, LINEN_DARK), calf(shin, 0.38, 0.054, 0.060, LINEN, -0.01), calf(shin, 0.16, 0.038, 0.042, LINEN, -0.01),
                   calf(shin, 0.10, 0.038, 0.045, LEATHER, -0.005)])
        # Shoes.
        x = side * 0.085
        skin.part()
        sole = [skin.point(shin, (x + a, b, 0.0)) for a, b in ((-0.036, -0.075), (0.036, -0.075), (0.050, 0.09), (0.0, 0.175), (-0.050, 0.09))]
        top = [skin.point(shin, (x + a, b, c)) for a, b, c in ((-0.033, -0.07, 0.115), (0.033, -0.07, 0.115), (0.040, 0.065, 0.085), (0.0, 0.15, 0.045), (-0.040, 0.065, 0.085))]
        for i in range(5):
            j = (i + 1) % 5
            skin.face([sole[i], sole[j], top[j], top[i]], [LEATHER_DARK, LEATHER_DARK, LEATHER, LEATHER])
        skin.face([top[0], top[1], top[2], top[4]], LEATHER)
        skin.face([top[4], top[2], top[3]], LEATHER * 1.1)
        skin.face([sole[4], sole[2], sole[1], sole[0]], LEATHER_DARK * 0.7)
        skin.face([sole[4], sole[3], sole[2]], LEATHER_DARK * 0.7)

    before = len(skin.points)
    head(skin)
    # A little larger than life.
    for i in range(before, len(skin.points)):
        skin.points[i] = (skin.points[i] - [0, 0, 1.50]) * [1.14, 1.11, 1.10] + [0, 0.003, 1.480]

    # ── The cape, over the shoulders and down to the waist ──
    skin.part()
    rows = []
    for z, wide, y, joint, color in ((1.445, 0.102, -0.074, "chest", TRIM), (1.405, 0.198, -0.098, "chest", LINEN), (1.20, 0.226, -0.165, "cape", LINEN_DARK),
                                     (0.99, 0.246, -0.200, "cape", LINEN_DARK), (0.955, 0.249, -0.203, "cape", TRIM)):
        bend = 0.055 if z > 1.3 else 0.05
        rows.append(([skin.point(joint, (wide * t, y + bend * t * t * (1.6 if z > 1.3 else 1.0), z - 0.03 * abs(t) * (z > 1.4))) for t in (-1, -0.45, 0.45, 1)], color))
    for (low, a), (high, b) in zip(rows[1:], rows):
        for i in range(3):
            # From behind, against the clock: the east is on the right there.
            skin.both([low[i], low[i + 1], high[i + 1], high[i]], [a, a, b, b])

    # ── The stick, along the way she looks ──
    line = [(-0.36, 0.0, 0.017), (0.25, 0.01, 0.019), (0.93, -0.005, 0.030)]
    skin.part()
    pivot = np.array(JOINTS[7][2])
    ends = [[skin.point("stick", pivot + [math.cos(a) * r, y, z + math.sin(a) * r]) for a in (0.8, 2.4, 3.9, 5.5)] for y, z, r in line]
    for near, far, color in ((ends[0], ends[1], (WOOD, WOOD)), (ends[1], ends[2], (WOOD, WOOD_PALE))):
        for i in range(4):
            j = (i + 1) % 4
            skin.face([near[i], far[i], far[j], near[j]], [color[0], color[1], color[1], color[0]])
    skin.face(ends[2][::-1], WOOD_PALE)
    return skin


def figure(skin: Skin) -> None:
    """Shapes what has been made so far: a waist, though not a narrow one, and soft arms."""
    heights = [0.33, 0.62, 0.87, 1.04, 1.12, 1.21, 1.29, 1.37, 1.43, 1.47]
    for i, (p, owner) in enumerate(zip(skin.points, skin.owners)):
        name = skin.names[owner]
        if name.startswith(("arm", "fore")):
            side = -1 if name.endswith("l") else 1
            middle = np.interp(p[2], [0.80, 0.915, 1.07, 1.175, 1.28, 1.385, 1.425], [0.244, 0.247, 0.241, 0.234, 0.226, 0.208, 0.168])
            skin.points[i] = np.array([side * (middle - 0.014 + (side * p[0] - middle) * 0.98), p[1] * 0.99, p[2]])
        else:
            wide = np.interp(p[2], heights, [0.95, 0.95, 0.965, 0.935, 0.93, 0.94, 0.94, 0.925, 0.91, 0.94])
            deep = np.interp(p[2], heights, [0.95, 0.95, 0.98, 0.96, 0.96, 0.98, 0.97, 0.97, 0.95, 0.96])
            skin.points[i] = p * [wide, deep, 1]


def head(skin: Skin) -> None:
    # Eight columns: the first two to the front right, so that the middle of the face is between columns 2 and 1.
    columns = 10
    turn = math.pi / 2 - math.pi / 10 * 2  # one column in the middle of the face
    face, side = SKIN, SKIN * 0.97

    def level(z, wide, deep, y, color=None, front=1.0):
        return "head", oval((0, y, z), wide, deep, columns, turn, front), color if color is not None else SKIN

    # Column i is at turn + 36 degrees each: the second one (i = 1) looks ahead.
    cheeks = [BLUSH if i in (0, 2) else face for i in range(columns)]
    cheeks = [mix(c, face, 0.35) for c in cheeks]
    skin.tube([level(1.548, 0.040, 0.050, 0.030, SKIN * 0.88), level(1.570, 0.076, 0.085, 0.013, SKIN * 0.95), level(1.618, 0.097, 0.100, 0.004, cheeks),
                       level(1.668, 0.098, 0.102, 0.0, face), level(1.715, 0.097, 0.101, 0.0, side), level(1.765, 0.085, 0.09, -0.004, side)], bottom=True,
                      # Under the hair there is nothing.
                      skip=lambda ring, i: 4 <= i <= 7 or (i in (3, 8) and ring >= 3))
    # The nose: a small wedge.
    skin.part()
    a, b, c, d = (skin.point("head", p) for p in ((0, 0.104, 1.678), (-0.015, 0.101, 1.636), (0.015, 0.101, 1.636), (0, 0.117, 1.641)))
    skin.face([a, d, b], SKIN * 0.96, 2)
    skin.face([a, c, d], SKIN * 1.03, 2)
    skin.face([b, d, c], SKIN * 0.78, 2)

    def paint(points, color, layer):
        skin.face([skin.point("head", p) for p in points], color, layer)

    # Eyes: white, blue, a dark line above, and brows. The face is flat between its columns, at 36 degrees.
    white, green, dark = rgb("fbf8f0"), rgb("3c9450"), rgb("4a2c20")
    for s in (-1, 1):
        def at(x, z, out=0.0):
            # On the face between the middle column and the next one.
            return (s * x, 0.1035 - 0.325 * x + out, z)

        def patch(points, color, out, layer):
            # From in front, the east is on the left.
            points = [at(x, z, out) for x, z in points]
            paint(points if s < 0 else points[::-1], color, layer)

        patch([(0.018, 1.671), (0.050, 1.669), (0.056, 1.685), (0.022, 1.690)], white, 0.002, 3)
        patch([(0.026, 1.669), (0.045, 1.668), (0.046, 1.688), (0.026, 1.690)], green, 0.003, 4)
        patch([(0.031, 1.673), (0.040, 1.673), (0.040, 1.686), (0.031, 1.686)], dark * 0.4, 0.004, 5)
        patch([(0.039, 1.682), (0.043, 1.682), (0.043, 1.687), (0.039, 1.687)], white, 0.005, 6)
        patch([(0.017, 1.688), (0.057, 1.684), (0.063, 1.688), (0.020, 1.695)], dark, 0.004, 6)
        patch([(0.017, 1.713), (0.056, 1.709), (0.058, 1.714), (0.019, 1.719)], HAIR_DARK * 0.85, 0.003, 3)
    paint([(0.024, 0.0985, 1.606), (0, 0.106, 1.594), (-0.024, 0.0985, 1.606), (0, 0.107, 1.606)], LIP, 3)

    # Ears: small and round, close to the head.
    for s in (-1, 1):
        skin.part()
        rim = [skin.point("head", (s * (0.099 + o), y, z)) for o, y, z in ((0, 0.018, 1.690), (0.012, -0.004, 1.697), (0.014, -0.016, 1.680), (0.010, -0.010, 1.655), (0, 0.010, 1.640))]
        skin.both(rim[:4] if s > 0 else rim[:4][::-1], SKIN * 0.95, 3)
        skin.both([rim[0], rim[3], rim[4]] if s > 0 else [rim[4], rim[3], rim[0]], SKIN * 0.85, 3)

    # ── Hair: a cap, open at the face; a braid around it; long hair down the back ──
    skin.part()
    top = skin.point("head", (0, -0.012, 1.812))
    levels = []
    for z, wide, deep, y in ((1.645, 0.106, 0.112, -0.012), (1.715, 0.113, 0.118, -0.008), (1.772, 0.095, 0.103, -0.008)):
        points = oval((0, y, z), wide, deep, columns, turn)
        # Forehead: the hairline goes back from its middle.
        for i in (0, 1, 2):
            if z < 1.70:
                points[i] = None
            elif z < 1.75:
                points[i] = np.array([points[i][0] * 0.98, points[i][1] - 0.004, 1.735 if i == 1 else 1.722])
        levels.append([None if p is None else skin.point("head", p) for p in points])
    shade = lambda k, i: [mix(HAIR_DARK, HAIR, 0.6), HAIR, HAIR_LIGHT][k] * (0.94 if i % 2 else 1.04)
    for k in (0, 1):
        for i in range(columns):
            j = (i + 1) % columns
            corners = [levels[k][i], levels[k][j], levels[k + 1][j], levels[k + 1][i]]
            colors = [shade(k, i), shade(k, j), shade(k + 1, j), shade(k + 1, i)]
            keep = [n for n in range(4) if corners[n] is not None]
            if len(keep) > 2:
                skin.face([corners[n] for n in keep], [colors[n] for n in keep])
    for i in range(columns):
        skin.face([levels[2][i], levels[2][(i + 1) % columns], top], [shade(2, i), shade(2, i + 1), HAIR])

    # The braid: twelve strands across a ring that is higher in front.
    around = []
    for i in range(12):
        a = 2 * math.pi * i / 12
        x, y = math.cos(a), math.sin(a)
        centre = np.array([x * 0.112, y * 0.112 - 0.008, 1.738 + 0.018 * y])
        out, up = np.array([x, y, 0.0]), np.array([0, 0, 1.0])
        thick = 0.021 if i % 2 else 0.013
        around.append([skin.point("head", p) for p in (centre + out * thick - up * 0.004, centre + up * (0.008 + thick), centre - up * (0.006 + thick))])
    skin.part()
    for i in range(12):
        j = (i + 1) % 12
        color = HAIR_LIGHT if i % 2 else HAIR
        a, b = around[i], around[j]
        skin.face([a[2], b[2], b[0], a[0]], [HAIR_DARK, HAIR_DARK, color, color])
        skin.face([a[0], b[0], b[1], a[1]], [color, color, HAIR_LIGHT, HAIR_LIGHT])

    # Down the back.
    def lock(z, wide, deep, y, joint, color):
        return joint, oval((0, y, z), wide, deep, 6, 0), color

    skin.tube([lock(1.70, 0.098, 0.050, -0.072, "head", HAIR), lock(1.56, 0.108, 0.050, -0.092, "hair", HAIR), lock(1.38, 0.104, 0.045, -0.145, "hair", HAIR_LIGHT * 0.97),
               lock(1.18, 0.076, 0.036, -0.208, "hair", HAIR), lock(1.05, 0.026, 0.018, -0.226, "hair", HAIR_DARK)], top=True, painted=2)
    # And a strand on either side of the face.
    for s in (-1, 1):
        skin.part()
        path = [("head", (0.090, 0.056, 1.725), 0.018), ("head", (0.108, 0.040, 1.645), 0.022), ("head", (0.102, 0.046, 1.565), 0.018), ("head", (0.088, 0.060, 1.50), 0.004)]
        strips = [[skin.point(j, (s * (x + o), y - q, z)) for o, q in ((-w * 0.4, -w), (w * 0.8, 0), (-w * 0.4, w))] for j, (x, y, z), w in path]
        for k, (above, below) in enumerate(zip(strips, strips[1:])):
            for i in range(3):
                j = (i + 1) % 3
                corners = [above[i], above[j], below[j], below[i]]
                skin.face(corners if s > 0 else corners[::-1], [HAIR_LIGHT if k < 2 else HAIR] * 4)


def motions() -> list[tuple]:
    out = []
    rest = {"arm_l": (0, 0, 6), "arm_r": (4, 0, -7), "fore_l": (14, 0, 0), "fore_r": (26, 0, 0), "stick": (-14, 0, 0), "cape": (4, 0, 0)}

    def pose(**turns):
        return {**rest, **turns}

    out.append(("Idle", True, [
        (26, (0, 0, 0), pose(chest=(-1, 0, 0), head=(1, 0, 0), leg_l=(1, 0, 2), leg_r=(-1, 0, -2), hair=(0, 0, 0))),
        (30, (0, 0, -0.006), pose(chest=(1.5, 0, 0), head=(-1, 3, 0), leg_l=(3, 0, 2), shin_l=(-3, 0, 0), leg_r=(1, 0, -2), shin_r=(-3, 0, 0), arm_l=(2, 0, 7), arm_r=(6, 0, -8),
                                  hair=(-1, 0, 0), cape=(5, 0, 0)))]))

    def stride(leg, knee, arm, lean, bounce, twist, ticks, elbow, sway):
        """Half a cycle, and the same on the other side."""
        def key(phase):
            """leg_l is ahead at phase 0."""
            keys = {}
            for name, half in (("l", 0.0), ("r", 0.5)):
                p = 2 * math.pi * (phase + half)
                swing = math.cos(p)
                keys[f"leg_{name}"] = (leg * swing + 4, 0, 2 if name == "l" else -2)
                bend = max(0.0, math.sin(p + math.pi)) ** 1.2 * knee + 5  # while it comes forwards
                keys[f"shin_{name}"] = (-bend, 0, 0)
                s = -1 if name == "r" else 1
                reach = arm if name == "l" else arm * 0.7
                keys[f"arm_{name}"] = (-reach * swing + 2, 0, 9 * s)
                keys[f"fore_{name}"] = (elbow + 0.35 * reach * max(0.0, -swing), 0, 0)
            turn = twist * math.cos(2 * math.pi * phase)
            keys["hips"] = (-lean * 0.35, turn * 0.5, 1.5 * math.sin(2 * math.pi * phase))
            keys["chest"] = (-lean * 0.65, -turn * 1.4, 0)
            keys["head"] = (lean * 0.75, turn * 0.8, 0)
            keys["hair"] = (-sway * (0.8 + 0.3 * math.cos(4 * math.pi * phase)), 0, 2.5 * math.sin(2 * math.pi * phase))
            keys["cape"] = (-sway * (1.0 + 0.3 * math.cos(4 * math.pi * phase + 1)), 0, 0)
            keys["stick"] = (-14 - elbow * 0.4, 0, 0)
            # The foot that reaches lowest is on the ground; whoever runs leaves it for a moment.
            reaches = []
            for name in "lr":
                thigh, shin = math.radians(keys[f"leg_{name}"][0]), math.radians(keys[f"leg_{name}"][0] + keys[f"shin_{name}"][0])
                reaches.append(0.43 * math.cos(thigh) + 0.47 * math.cos(shin) + 0.09 * max(0.0, -math.sin(shin)))
            return ticks, (0, 0, max(reaches) - 0.90 + bounce * (1 + math.cos(4 * math.pi * phase))), keys
        return [key(k / 8) for k in range(8)]

    out.append(("Walk", True, stride(24, 40, 20, 4, 0.0, 7, 4, 18, 6)))
    out.append(("Run", True, stride(42, 82, 42, 13, 0.035, 11, 2, 62, 24)))

    # ── Fighting. The stick points along the arm at about -80. ──
    stand = {"leg_l": (22, 0, 4), "shin_l": (-26, 0, 0), "leg_r": (-14, 0, -4), "shin_r": (-20, 0, 0), "arm_l": (14, 0, 22), "fore_l": (48, 0, 0)}

    def fight(**turns):
        return {**rest, **stand, **turns}

    low = (0, 0.05, -0.055)
    # From the right to the left, back again, and from above.
    out.append(("Strike1", False, [
        (4, low, fight(hips=(-4, 16, 0), chest=(-4, 38, 0), head=(0, -34, 0), arm_r=(72, 72, 0), fore_r=(38, 0, 0), stick=(-60, 0, 0))),
        (3, low, fight(hips=(-8, 0, 0), chest=(-10, 0, 0), head=(6, 0, 0), arm_r=(80, 14, 0), fore_r=(12, 0, 0), stick=(-88, 0, 0), hair=(-10, 0, 6))),
        (7, low, fight(hips=(-8, -16, 0), chest=(-8, -40, 0), head=(4, 34, 0), arm_r=(76, -46, 0), fore_r=(26, 0, 0), stick=(-88, 0, 0), hair=(-6, 0, 10))),
        (0, low, fight(hips=(-6, -12, 0), chest=(-6, -30, 0), head=(2, 26, 0), arm_r=(66, -36, 0), fore_r=(36, 0, 0), stick=(-78, 0, 0)))]))
    out.append(("Strike2", False, [
        (3, low, fight(hips=(-6, -18, 0), chest=(-6, -42, 0), head=(2, 36, 0), arm_r=(84, -58, 0), fore_r=(46, 0, 0), stick=(-70, 0, 0))),
        (3, low, fight(hips=(-8, 0, 0), chest=(-10, 0, 0), head=(6, 0, 0), arm_r=(82, 6, 0), fore_r=(14, 0, 0), stick=(-90, 0, 0), hair=(-10, 0, -6))),
        (7, low, fight(hips=(-6, 16, 0), chest=(-6, 38, 0), head=(2, -32, 0), arm_r=(78, 58, 0), fore_r=(16, 0, 0), stick=(-90, 0, 0), hair=(-6, 0, -10))),
        (0, low, fight(hips=(-4, 12, 0), chest=(-4, 28, 0), head=(0, -24, 0), arm_r=(64, 44, 0), fore_r=(30, 0, 0), stick=(-76, 0, 0)))]))
    out.append(("Strike3", False, [
        (5, (0, 0, 0.0), fight(hips=(6, 0, 0), chest=(16, 10, 0), head=(-6, -6, 0), arm_r=(168, 0, 0), fore_r=(38, 0, 0), stick=(-40, 0, 0), arm_l=(120, 0, 10), fore_l=(60, 0, 0),
                                 hair=(14, 0, 0))),
        (3, (0, 0.08, -0.03), fight(hips=(-10, 0, 0), chest=(-10, 0, 0), head=(8, 0, 0), arm_r=(104, 0, 0), fore_r=(16, 0, 0), stick=(-82, 0, 0), arm_l=(80, 0, 10))),
        (10, (0, 0.10, -0.11), fight(hips=(-20, 0, 0), chest=(-24, 0, 0), head=(26, 0, 0), arm_r=(48, 0, 0), fore_r=(12, 0, 0), stick=(-84, 0, 0), leg_l=(44, 0, 4), shin_l=(-44, 0, 0),
                                   leg_r=(-6, 0, -4), shin_r=(-34, 0, 0), hair=(-26, 0, 0), cape=(-20, 0, 0))),
        (0, (0, 0.06, -0.06), fight(hips=(-10, 0, 0), chest=(-14, 0, 0), head=(16, 0, 0), arm_r=(40, 0, 0), fore_r=(24, 0, 0), stick=(-70, 0, 0)))]))

    # A roll ahead, in steps that are less than half a turn.
    ball = {"leg_l": (112, 0, 4), "shin_l": (-124, 0, 0), "leg_r": (106, 0, -4), "shin_r": (-120, 0, 0), "chest": (-46, 0, 0), "head": (-40, 0, 0), "arm_l": (70, 0, 12),
            "fore_l": (80, 0, 0), "arm_r": (60, 0, -14), "fore_r": (70, 0, 0), "stick": (-30, 0, 0), "hair": (-20, 0, 0), "cape": (6, 0, 0)}
    out.append(("Roll", False, [
        (3, (0, 0, -0.12), pose(chest=(-26, 0, 0), leg_l=(48, 0, 2), shin_l=(-60, 0, 0), leg_r=(6, 0, -2), shin_r=(-46, 0, 0), arm_l=(80, 0, 6), arm_r=(80, 0, -6))),
        (4, (0, 0, -0.50), {**ball, "hips": (-100, 0, 0)}), (4, (0, 0, -0.56), {**ball, "hips": (-200, 0, 0)}), (4, (0, 0, -0.52), {**ball, "hips": (-300, 0, 0)}),
        (3, (0, 0, -0.30), {**ball, "hips": (-350, 0, 0), "chest": (-34, 0, 0), "head": (24, 0, 0)}),
        (0, (0, 0, -0.03), pose(chest=(-10, 0, 0), leg_l=(16, 0, 2), shin_l=(-24, 0, 0), leg_r=(-8, 0, -2), shin_r=(-16, 0, 0)))]))

    out.append(("Hurt", False, [
        (4, (0, -0.03, -0.03), pose(hips=(8, 0, 0), chest=(16, -18, 0), head=(14, 10, 0), arm_l=(34, 0, 40), arm_r=(30, 0, -44), fore_l=(60, 0, 0), fore_r=(60, 0, 0),
                                   leg_l=(-16, 0, 4), shin_l=(-18, 0, 0), leg_r=(20, 0, -4), shin_r=(-26, 0, 0), hair=(14, 0, 0))),
        (8, (0, -0.02, -0.05), pose(hips=(-6, 0, 0), chest=(-18, 0, 0), head=(-8, 0, 0), arm_l=(30, 0, 20), arm_r=(30, 0, -20), leg_l=(20, 0, 4), shin_l=(-30, 0, 0), shin_r=(-24, 0, 0))),
        (0, (0, 0, 0), pose())]))

    lying = {"hips": (-88, 0, 0), "chest": (4, 0, 0), "head": (24, 40, 0), "arm_l": (150, 0, 20), "fore_l": (40, 0, 0), "arm_r": (20, 0, -46), "fore_r": (30, 0, 0), "stick": (-60, 0, 0),
             "leg_l": (6, 0, 6), "shin_l": (-14, 0, 0), "leg_r": (0, 0, -8), "shin_r": (-4, 0, 0), "hair": (6, 0, 0), "cape": (2, 0, 0)}
    kneeling = {"hips": (-14, 0, 0), "chest": (-20, 0, 0), "head": (4, 0, 0), "leg_l": (92, 0, 4), "shin_l": (-88, 0, 0), "leg_r": (4, 0, -4), "shin_r": (-96, 0, 0), "arm_l": (40, 0, 8),
                "fore_l": (40, 0, 0), "arm_r": (36, 0, -8), "fore_r": (30, 0, 0), "stick": (-50, 0, 0), "hair": (-10, 0, 0), "cape": (2, 0, 0)}
    out.append(("Fall", False, [
        (8, (0, 0, -0.02), pose(chest=(14, 0, 0), head=(16, 0, 0), arm_l=(30, 0, 30), arm_r=(30, 0, -30))), (10, (0, 0.04, -0.42), kneeling), (0, (0, 0.10, -0.80), lying)]))
    out.append(("Lie", True, [(40, (0, 0, -0.80), lying), (40, (0, 0, -0.795), {**lying, "chest": (6, 0, 0)})]))
    out.append(("Rise", False, [
        (22, (0, 0, -0.80), lying), (20, (0, 0, -0.70), {**lying, "hips": (-70, 0, 0), "chest": (20, 0, 0), "head": (30, 10, 0), "arm_l": (74, 0, 14), "arm_r": (74, 0, -14), "fore_l": (10, 0, 0)}),
        (18, (0, 0, -0.42), kneeling), (0, (0, 0, 0), pose())]))
    out.append(("Take", False, [
        (9, (0, 0, 0), pose()), (8, (0, 0.03, -0.40), {**kneeling, "chest": (-34, 0, 0), "arm_l": (70, 0, 2), "fore_l": (10, 0, 0)}), (10, (0, 0.03, -0.38), {**kneeling, "chest": (-28, 0, 0), "arm_l": (76, 0, 2)}),
        (0, (0, 0, 0), pose())]))
    out.append(("Rest", True, [(45, (0, 0.03, -0.42), kneeling), (45, (0, 0.03, -0.425), {**kneeling, "chest": (-23, 0, 0), "head": (-4, 0, 0)})]))
    out.append(("Cast", False, [
        (7, (0, 0, -0.05), fight(chest=(-14, 0, 0), arm_r=(50, 0, 0), fore_r=(60, 0, 0), stick=(-20, 0, 0), head=(-8, 0, 0))),
        (14, (0, 0, 0.0), fight(hips=(2, 0, 0), chest=(12, 0, 0), head=(14, 0, 0), arm_r=(166, 0, -6), fore_r=(8, 0, 0), stick=(-86, 0, 0), arm_l=(20, 0, 40), fore_l=(24, 0, 0), hair=(10, 0, 0), cape=(-14, 0, 0))),
        (0, (0, 0, 0), pose())]))
    out.append(("Guard", True, [
        (18, (0, 0, -0.05), fight(chest=(-8, 12, 0), head=(4, -10, 0), arm_r=(40, 0, -8), fore_r=(54, 0, 0), stick=(-50, 0, 0))),
        (18, (0, 0, -0.065), fight(chest=(-10, 12, 0), head=(6, -10, 0), arm_r=(42, 0, -8), fore_r=(56, 0, 0), stick=(-50, 0, 0)))]))
    return out


def scene_motions() -> list[tuple]:
    """Those that are only needed in the scenes with the jaguar."""
    hang = {"arm_l": (0, 0, 6), "arm_r": (4, 0, -7), "fore_l": (14, 0, 0), "fore_r": (26, 0, 0), "stick": (-14, 0, 0), "cape": (4, 0, 0)}
    wide = {"leg_l": (24, 0, 5), "shin_l": (-30, 0, 0), "leg_r": (-18, 0, -5), "shin_r": (-22, 0, 0)}
    out = []
    # Startled: she steps back, an arm before her face.
    out.append(("Startle", False, [
        (4, (0, -0.02, 0.0), {**hang, "chest": (14, 0, 0), "head": (12, 0, 0), "arm_l": (70, 0, 20), "fore_l": (80, 0, 0), "arm_r": (30, 0, -24), "fore_r": (50, 0, 0), "hair": (10, 0, 0)}),
        (9, (0, -0.12, -0.05), {**hang, **wide, "chest": (12, 10, 0), "head": (8, -6, 0), "arm_l": (84, -20, 14), "fore_l": (88, 0, 0), "arm_r": (24, 0, -22), "fore_r": (44, 0, 0), "hair": (6, 0, 0)}),
        (0, (0, -0.10, -0.045), {**hang, **wide, "chest": (8, 10, 0), "head": (4, -6, 0), "arm_l": (76, -16, 12), "fore_l": (84, 0, 0), "arm_r": (24, 0, -20), "fore_r": (44, 0, 0)})]))
    # Then she takes the stick in both hands, and stands her ground.
    ready = {**hang, **wide, "chest": (-8, 14, 0), "head": (4, -12, 0), "arm_r": (44, 0, -4), "fore_r": (62, 0, 0), "stick": (-46, 0, 0), "arm_l": (50, 30, 0), "fore_l": (58, 0, 0)}
    out.append(("Dare", False, [(9, (0, -0.06, -0.03), {**hang, **wide, "arm_l": (40, 0, 10), "fore_l": (60, 0, 0)}), (10, (0, 0, -0.07), {**ready, "arm_r": (70, 0, -10)}), (0, (0, 0.02, -0.06), ready)]))
    out.append(("Ready", True, [(16, (0, 0.02, -0.06), ready), (16, (0, 0.02, -0.072), {**ready, "chest": (-10, 14, 0), "arm_r": (46, 0, -4)})]))
    # When it is over: the stick goes down, she breathes, and then she holds out a hand.
    out.append(("Lower", False, [(14, (0, 0.02, -0.06), ready), (18, (0, 0, -0.01), {**hang, "chest": (-6, 0, 0), "head": (-10, 0, 0)}), (0, (0, 0, 0), hang)]))
    reach = {**hang, "chest": (-14, 0, 0), "head": (6, 0, 0), "arm_l": (72, 6, 2), "fore_l": (14, 0, 0), "leg_l": (30, 0, 3), "shin_l": (-40, 0, 0), "leg_r": (-6, 0, -3), "shin_r": (-34, 0, 0)}
    out.append(("Reach", False, [(16, (0, 0, 0), hang), (18, (0, 0.05, -0.13), reach), (0, (0, 0.05, -0.135), {**reach, "chest": (-15, 0, 0)})]))
    return out
