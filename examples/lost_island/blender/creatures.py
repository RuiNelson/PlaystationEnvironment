"""The island's smaller animals. Each has body() and motions(), as beatriz.py does. The jaguar is in jaguar.py."""

from __future__ import annotations

import math

import numpy as np

from mesh import mix, rgb
from skin import Skin


def tube_along(skin: Skin, spots, sides: int, painted: int = 0, bottom: bool = True, top: bool = True) -> None:
    """A body along y, from back to front: (joint, y, z, half its width, half its height, colour above, colour below)."""
    rings = []
    for joint, y, z, wide, high, above, below in spots:
        points, colors = [], []
        for i in range(sides):
            a = math.pi / 2 + 2 * math.pi * i / sides
            points.append(np.array([math.cos(a) * wide, y, z + math.sin(a) * high]))
            colors.append(mix(below, above, smoothstep(math.sin(a) * 0.5 + 0.5)))
        rings.append((joint, points, colors))
    skin.tube(rings, bottom=bottom, top=top, painted=painted)


def smoothstep(t: float) -> float:
    t = min(max(t, 0.0), 1.0)
    return t * t * (3 - 2 * t)


class Snake:
    JOINTS = [("mid", None, (0, 0, 0.05)), ("neck1", "mid", (0, 0.16, 0.05)), ("neck2", "neck1", (0, 0.34, 0.05)), ("head", "neck2", (0, 0.52, 0.05)),
              ("tail1", "mid", (0, -0.16, 0.05)), ("tail2", "tail1", (0, -0.36, 0.05)), ("tail3", "tail2", (0, -0.56, 0.05))]

    @staticmethod
    def body() -> Skin:
        skin = Skin(Snake.JOINTS, sharp=70)
        light, dark, belly = rgb("e8a038"), rgb("7a2a1c"), rgb("f4e0a8")
        spots = [("tail3", -0.80, 0.03, 0.008, 0.008, dark, dark), ("tail3", -0.62, 0.04, 0.026, 0.026, light, belly), ("tail2", -0.46, 0.05, 0.040, 0.038, dark, belly),
                 ("tail1", -0.30, 0.05, 0.050, 0.046, light, belly), ("tail1", -0.18, 0.05, 0.055, 0.050, dark, belly), ("mid", 0.0, 0.05, 0.058, 0.052, light, belly),
                 ("neck1", 0.18, 0.05, 0.055, 0.050, dark, belly), ("neck2", 0.36, 0.05, 0.046, 0.044, light, belly), ("neck2", 0.50, 0.05, 0.038, 0.036, dark, belly)]
        tube_along(skin, spots, 5)
        # The head: broad, with yellow eyes.
        head = [("head", 0.51, 0.055, 0.040, 0.036, light, belly), ("head", 0.57, 0.06, 0.066, 0.042, light, belly), ("head", 0.66, 0.052, 0.034, 0.026, light, belly)]
        tube_along(skin, head, 6, painted=1)
        skin.part()
        for s in (-1, 1):
            eye = [skin.point("head", p) for p in ((s * 0.052, 0.605, 0.082), (s * 0.044, 0.635, 0.076), (s * 0.058, 0.62, 0.062))]
            skin.both(eye, rgb("fff060"), 4)
        tongue = [skin.point("head", p) for p in ((-0.006, 0.65, 0.045), (0.006, 0.65, 0.045), (0.0, 0.75, 0.035))]
        skin.both(tongue, rgb("e03040"))
        return skin

    @staticmethod
    def motions() -> list[tuple]:
        def wave(phase, size=26):
            names = ["neck2", "neck1", "mid", "tail1", "tail2", "tail3"]
            turns = {n: (0, size * math.sin(2 * math.pi * (phase - i * 0.17)) * (0.5 if n == "mid" else 1), 0) for i, n in enumerate(names)}
            turns["head"] = (0, -size * 0.8 * math.sin(2 * math.pi * phase), 0)
            return turns

        # Turned about x by a positive angle, what lies ahead goes up.
        coil = {"tail1": (0, 95, 0), "tail2": (0, 105, 0), "tail3": (0, 100, 0), "neck1": (6, 60, 0), "neck2": (14, 70, 0), "head": (-14, 30, 0)}
        rear = {"tail1": (0, 95, 0), "tail2": (0, 105, 0), "tail3": (28, 100, 0), "mid": (0, 0, 0), "neck1": (52, 0, 0), "neck2": (26, 0, 0), "head": (-76, 0, 0)}
        rattle = {**rear, "tail3": (40, 92, 0), "neck1": (56, 6, 0), "head": (-80, -6, 0)}
        lunge = {"tail1": (0, 30, 0), "tail2": (0, 40, 0), "tail3": (0, 20, 0), "neck1": (22, 0, 0), "neck2": (-4, 0, 0), "head": (-10, 0, 0)}
        limp = {"tail1": (0, 40, 0), "tail2": (0, -50, 0), "tail3": (0, 40, 0), "neck1": (0, -30, 0), "neck2": (0, 50, 0), "head": (0, 10, 160), "mid": (0, 0, 0)}
        return [("Coil", True, [(30, (0, 0, 0), coil), (30, (0, 0, 0.004), {**coil, "head": (-10, 26, 0)})]),
                ("Slither", True, [(3, (0, 0, 0), wave(k / 6)) for k in range(6)]),
                ("Rear", True, [(2, (0, 0, 0), rear), (2, (0, 0, 0), rattle)]),
                ("Lunge", False, [(4, (0, -0.06, 0), {**rear, "neck1": (64, 0, 0), "neck2": (36, 0, 0), "head": (-92, 0, 0)}), (3, (0, 0.55, 0.02), lunge), (6, (0, 0.62, 0), lunge), (0, (0, 0.1, 0), wave(0))]),
                ("Hurt", False, [(3, (0, 0, 0.06), {**limp, "neck1": (40, -30, 0)}), (6, (0, 0, 0.02), wave(0.3, 50)), (0, (0, 0, 0), rear)]),
                ("Die", False, [(4, (0, 0, 0.14), {**limp, "neck1": (50, 30, 0), "tail1": (30, 50, 0)}), (6, (0, 0, 0.0), limp), (0, (0, 0, -0.01), limp)])]


class Crab:
    JOINTS = [("shell", None, (0, 0, 0.12)), ("claw_l", "shell", (-0.13, 0.08, 0.12)), ("claw_r", "shell", (0.13, 0.08, 0.12)), ("legs_l", "shell", (-0.13, 0, 0.12)), ("legs_r", "shell", (0.13, 0, 0.12))]

    @staticmethod
    def body() -> Skin:
        skin = Skin(Crab.JOINTS, sharp=60)
        red, dark, pale = rgb("e0502c"), rgb("93281c"), rgb("f4b080")
        tube_along(skin, [("shell", -0.11, 0.12, 0.10, 0.045, red, dark), ("shell", 0.0, 0.13, 0.17, 0.065, red, pale), ("shell", 0.10, 0.12, 0.12, 0.045, red, pale)], 6)
        skin.part()
        for s, claw, legs in ((-1, "claw_l", "legs_l"), (1, "claw_r", "legs_r")):
            a = [skin.point(claw, p) for p in ((s * 0.12, 0.08, 0.13), (s * 0.22, 0.16, 0.16), (s * 0.12, 0.27, 0.15), (s * 0.10, 0.15, 0.10))]
            skin.both([a[0], a[1], a[2]], [dark, red, pale])
            skin.both([a[0], a[2], a[3]], [dark, pale, red])
            skin.both([a[1], a[2], a[3]], [red, pale, red])
            for y in (-0.08, -0.01, 0.06):
                b = [skin.point(legs, p) for p in ((s * 0.13, y - 0.012, 0.12), (s * 0.13, y + 0.012, 0.12), (s * 0.24, y * 1.5, 0.17), (s * 0.31, y * 1.9, 0.0))]
                skin.both([b[0], b[1], b[2]], [dark, dark, red])
                skin.both([b[1], b[2], b[3]], [dark, red, dark])
            stalk = [skin.point("shell", p) for p in ((s * 0.04, 0.09, 0.15), (s * 0.06, 0.09, 0.15), (s * 0.055, 0.10, 0.22), (s * 0.035, 0.10, 0.22))]
            skin.both(stalk, [red, red, rgb("201818"), rgb("201818")])
        return skin

    @staticmethod
    def motions() -> list[tuple]:
        return [("Idle", True, [(20, (0, 0, 0), {}), (14, (0, 0, 0.01), {"claw_l": (12, 0, 10), "claw_r": (4, 0, 0)}), (16, (0, 0, 0), {"claw_r": (14, 0, -10)})]),
                ("Scuttle", True, [(2, (0, 0, 0.02), {"legs_l": (0, 0, 16), "legs_r": (0, 0, 10), "shell": (0, 0, 4), "claw_l": (30, 0, 0), "claw_r": (30, 0, 0)}),
                                   (2, (0, 0, 0.0), {"legs_l": (0, 0, -10), "legs_r": (0, 0, -16), "shell": (0, 0, -4), "claw_l": (30, 0, 0), "claw_r": (30, 0, 0)})]),
                ("Die", False, [(5, (0, 0, 0.2), {"shell": (0, 0, 90)}), (5, (0, 0, -0.02), {"shell": (0, 0, 178), "legs_l": (0, 0, 30), "legs_r": (0, 0, -30)}),
                                (0, (0, 0, -0.04), {"shell": (0, 0, 178), "legs_l": (0, 0, 40), "legs_r": (0, 0, -40)})])]


class Bat:
    JOINTS = [("body", None, (0, 0, 0)), ("wing_l", "body", (-0.06, 0.02, 0.03)), ("tip_l", "wing_l", (-0.30, 0.04, 0.03)), ("wing_r", "body", (0.06, 0.02, 0.03)), ("tip_r", "wing_r", (0.30, 0.04, 0.03))]

    @staticmethod
    def body() -> Skin:
        skin = Skin(Bat.JOINTS, sharp=60)
        fur, dark, web = rgb("8a5a78"), rgb("4a2c48"), rgb("b0688c")
        tube_along(skin, [("body", -0.18, 0.0, 0.03, 0.03, dark, dark), ("body", -0.06, 0.0, 0.085, 0.075, fur, dark), ("body", 0.07, 0.02, 0.080, 0.075, fur, rgb("c89aa8")),
                          ("body", 0.17, 0.03, 0.055, 0.055, fur, rgb("c89aa8")), ("body", 0.22, 0.02, 0.022, 0.022, rgb("e0b0b8"), dark)], 5)
        skin.part()
        for s, wing, tip in ((-1, "wing_l", "tip_l"), (1, "wing_r", "tip_r")):
            ear = [skin.point("body", p) for p in ((s * 0.02, 0.13, 0.07), (s * 0.06, 0.12, 0.06), (s * 0.07, 0.11, 0.19))]
            skin.both(ear, [fur, fur, rgb("e0a0b0")])
            eye = [skin.point("body", p) for p in ((s * 0.020, 0.200, 0.062), (s * 0.045, 0.185, 0.058), (s * 0.034, 0.200, 0.038))]
            skin.both(eye, rgb("ffd040"), 4)
            a = [skin.point(wing, p) for p in ((s * 0.06, 0.08, 0.03), (s * 0.06, -0.12, 0.02))]
            b = [skin.point(tip, p) for p in ((s * 0.30, 0.12, 0.04), (s * 0.28, -0.14, 0.02))]
            c = [skin.point(tip, p) for p in ((s * 0.60, 0.02, 0.03), (s * 0.46, -0.16, 0.01))]
            skin.both([a[0], a[1], b[1], b[0]], [dark, dark, web, web])
            skin.both([b[0], b[1], c[1]], [web, web, dark])
            skin.both([b[0], c[1], c[0]], [web, dark, dark])
        return skin

    @staticmethod
    def motions() -> list[tuple]:
        # About z: positive goes to the left below; so the left wing is raised by a positive angle... of what points left.
        def flap(a, b):
            return {"wing_l": (0, 0, a), "tip_l": (0, 0, b), "wing_r": (0, 0, -a), "tip_r": (0, 0, -b)}

        return [("Fly", True, [(2, (0, 0, -0.03), flap(38, 10)), (2, (0, 0, 0.0), flap(6, 26)), (2, (0, 0, 0.05), flap(-34, -6)), (2, (0, 0, 0.01), flap(-4, -34))]),
                ("Swoop", True, [(6, (0, 0, 0), {**flap(22, -26), "body": (-18, 0, 0)}), (6, (0, 0, 0), {**flap(16, -20), "body": (-18, 0, 0)})]),
                ("Stunned", True, [(8, (0, 0, 0.07), {**flap(-10, -10), "body": (0, 0, 172)}), (8, (0, 0, 0.09), {**flap(-24, 14), "body": (0, 8, 184)})]),
                ("Die", False, [(4, (0, 0, 0.0), {**flap(60, 40), "body": (30, 0, 60)}), (6, (0, 0, 0.05), {**flap(-10, -20), "body": (0, 0, 175)}), (0, (0, 0, 0.05), {**flap(-14, -24), "body": (0, 0, 178)})])]
