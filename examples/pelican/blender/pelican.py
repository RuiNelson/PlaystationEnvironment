"""The pelican and its bicycle: few polygons, in parts that the game moves.

Metres; x is forward, y left, z up, and the ground is z = 0. Every part has a pivot, which
is where it turns, and its own coordinates start there.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

Vector = np.ndarray

#: How round things are: 1 for films, less for the game.
DETAIL = 1.0


def rounded(sides: int) -> int:
    return sides if DETAIL == 1 else max(3, round(sides * DETAIL))


def v(*xyz: float) -> Vector:
    return np.array(xyz, float)


def unit(a: Vector) -> Vector:
    return a / max(float(np.linalg.norm(a)), 1e-9)


@dataclass
class Face:
    corners: list[int]
    colors: list[tuple[float, float, float]]
    uvs: list[tuple[float, float]] | None = None  #: 0 to 1 across the texture, v down
    texture: str = ""
    both: bool = False  #: seen from behind too
    flat: bool = False


@dataclass
class Part:
    name: str
    pivot: Vector
    parent: str = ""
    points: list[Vector] = field(default_factory=list)
    faces: list[Face] = field(default_factory=list)

    def point(self, at: Vector) -> int:
        self.points.append(np.asarray(at, float) - self.pivot)
        return len(self.points) - 1

    def face(self, corners, color, **more) -> None:
        colors = color if isinstance(color, list) else [color] * len(corners)
        self.faces.append(Face(list(corners), colors, **more))

    def loft(self, rings, sides: int, caps=(True, True), texture="", per=(1, 1)) -> None:
        """Rings of (centre, axis across, axis up, half width, half height, colour above, colour below).
        A texture covers `per` faces around and along, and then starts again."""
        centre, across, up = rings[0][:3]
        if np.cross(across, up) @ (rings[-1][0] - centre) < 0:  # or it would be inside out
            rings = [(ring[0], ring[2], ring[1], ring[4], ring[3], *ring[5:]) for ring in rings]
        rows = []
        tints = []
        sides = rounded(sides)
        per = (min(per[0], sides), per[1])
        for centre, across, up, wide, tall, top, bottom in rings:
            row, tint = [], []
            for side in range(sides):
                angle = 2 * math.pi * side / sides
                c, s = math.cos(angle), math.sin(angle)
                row.append(self.point(centre + across * wide * c + up * tall * s))
                part = 0.5 + 0.5 * s
                tint.append(tuple(np.array(bottom) * (1 - part) + np.array(top) * part))
            rows.append(row)
            tints.append(tint)
        for i in range(len(rows) - 1):
            for side in range(sides):
                other = (side + 1) % sides
                corners = [rows[i][side], rows[i][other], rows[i + 1][other], rows[i + 1][side]]
                colors = [tints[i][side], tints[i][other], tints[i + 1][other], tints[i + 1][side]]
                uvs = None
                if texture:
                    u0, u1 = side % per[0] / per[0], (side % per[0] + 1) / per[0]
                    v0, v1 = i % per[1] / per[1], (i % per[1] + 1) / per[1]
                    uvs = [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]
                self.face(corners, colors, uvs=uvs, texture=texture)
        for wanted, row, tint, turn in ((caps[0], rows[0], tints[0], -1), (caps[1], rows[-1], tints[-1], 1)):
            if wanted:
                order = list(range(sides))[::turn]
                for i in range(1, sides - 1, 2):
                    picked = [order[0], order[i], order[i + 1]] + ([order[i + 2]] if i + 2 < sides else [])
                    self.face([row[j] for j in picked], [tint[j] for j in picked])

    def along(self, path, sides: int, sizes, colors, up=(0, 0, 1), below=None, caps=(True, True), **more) -> None:
        """A loft that follows a path; sizes are half widths and heights."""
        path = [np.asarray(p, float) for p in path]
        rings = []
        for i, at in enumerate(path):
            ahead = unit(path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)])
            across = unit(np.cross(np.asarray(up, float), ahead))
            over = np.cross(ahead, across)
            size = sizes[i] if isinstance(sizes, list) else sizes
            wide, tall = size if isinstance(size, tuple) else (size, size)
            top = colors[i] if isinstance(colors, list) else colors
            bottom = (below[i] if isinstance(below, list) else below) if below else top
            rings.append((at, across, over, wide, tall, top, bottom))
        self.loft(rings, sides, caps, **more)

    def tube(self, a, b, radius, color, sides=5, end=None, caps=(False, False)) -> None:
        a, b = np.asarray(a, float), np.asarray(b, float)
        up = (0, 0, 1) if abs(unit(b - a)[2]) < 0.9 else (1, 0, 0)
        self.along([a, b], sides, [radius, end or radius], color, up=up, caps=caps)

    def box(self, low, high, color, texture="", top=None) -> None:
        x0, y0, z0 = low
        x1, y1, z1 = high
        p = [self.point(v(x, y, z)) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
        square = [(0, 1), (1, 1), (1, 0), (0, 0)]
        for corners in ((0, 4, 5, 1), (6, 2, 3, 7), (2, 0, 1, 3), (4, 6, 7, 5), (1, 5, 7, 3), (0, 2, 6, 4)):
            tint = top if top and corners == (1, 5, 7, 3) else color
            self.face([p[i] for i in corners], tint, uvs=square if texture else None, texture=texture, flat=True)

    def normals(self) -> np.ndarray:
        """For each corner of each face: rounded, but for flat faces and sharp edges."""
        points = np.array(self.points)
        normals = []
        for face in self.faces:
            p = points[face.corners]
            normals.append(unit(np.cross(p[2] - p[0], p[-1] - p[1]) if len(p) == 4 else np.cross(p[1] - p[0], p[2] - p[0])))
        at: dict[tuple, list[int]] = {}
        for index, face in enumerate(self.faces):
            for corner in face.corners:
                at.setdefault(tuple(np.round(points[corner], 4)), []).append(index)
        result = []
        for index, face in enumerate(self.faces):
            for corner in face.corners:
                near = [i for i in at[tuple(np.round(points[corner], 4))]
                        if not face.flat and not self.faces[i].flat and normals[i] @ normals[index] > 0.3]
                result.append(unit(sum((normals[i] for i in near), np.zeros(3))) if near else normals[index])
        return np.array(result)


# ── Measures the game needs too ──────────────────────────────────────────────

WHEEL = 0.34
REAR, FRONT = v(-0.54, 0, WHEEL), v(0.58, 0, WHEEL)
CRANK = v(-0.05, 0, 0.30)
CRANK_LENGTH, PEDAL_OUT = 0.15, 0.13
HIP = v(-0.10, 0.105, 0.98)
THIGH, SHIN = 0.40, 0.42
STEER_TOP, STEER_BOTTOM = v(0.37, 0, 0.93), v(0.45, 0, 0.66)
SHOULDER = v(0.05, 0.19, 1.43)
GRIP = v(0.17, 0.27, 1.04)
NECK = v(0.05, 0, 1.52)
HEAD = v(0.10, 0, 2.00)
JAW = v(0.17, 0, 1.955)

WHITE, SHADE, CREAM = (0.97, 0.96, 0.93), (0.78, 0.78, 0.80), (0.96, 0.90, 0.72)
BLACK, GREY = (0.10, 0.10, 0.12), (0.34, 0.34, 0.37)
ORANGE, YELLOW, PINK = (0.93, 0.45, 0.10), (0.98, 0.70, 0.20), (0.95, 0.66, 0.55)
RED, TEAL, DARKTEAL = (0.80, 0.09, 0.10), (0.05, 0.48, 0.47), (0.03, 0.30, 0.31)
CHROME, RUBBER, LEATHER = (0.72, 0.75, 0.80), (0.09, 0.09, 0.10), (0.42, 0.22, 0.10)


def bicycle() -> list[Part]:
    frame = Part("frame", v(0, 0, 0))
    seat = v(-0.24, 0, 0.84)
    for a, b, radius in ((CRANK, STEER_BOTTOM + v(-0.01, 0, 0.02), 0.020), (v(-0.19, 0, 0.70), STEER_TOP + v(0.02, 0, -0.08), 0.017),
                         (CRANK, seat, 0.019)):
        frame.tube(a, b, radius, TEAL, 6)
    frame.tube(STEER_BOTTOM + v(0.01, 0, -0.03), STEER_TOP + v(0, 0, -0.03), 0.026, TEAL, 6, caps=(True, True))
    for side in (-1, 1):
        off = v(0, 0.055 * side, 0)
        frame.tube(CRANK + off * 0.4, REAR + off, 0.011, TEAL, 4)
        frame.tube(v(-0.20, 0.02 * side, 0.70), REAR + off, 0.010, TEAL, 4)
        frame.tube(REAR + off, v(-0.62, 0.075 * side, 0.74), 0.006, CHROME, 3)
    # Saddle, rack, chain guard, mudguard, lamp
    frame.along([seat + v(-0.13, 0, 0.035), seat + v(-0.08, 0, 0.045), seat + v(0.02, 0, 0.04), seat + v(0.13, 0, 0.03)], 6,
                [(0.07, 0.018), (0.095, 0.030), (0.055, 0.028), (0.018, 0.014)], LEATHER)
    frame.box((-0.80, -0.085, 0.735), (-0.38, 0.085, 0.750), CHROME)
    frame.along([CRANK + v(0.085, -0.05, 0), CRANK + v(0, -0.05, 0.005), REAR + v(0, -0.05, 0)], 6,
                [(0.008, 0.055), (0.008, 0.075), (0.008, 0.045)], DARKTEAL)
    arc = [REAR + (WHEEL + 0.03) * v(math.cos(a), 0, math.sin(a)) for a in np.radians((25, 60, 95, 130, 165))]
    for a, b in zip(arc, arc[1:]):
        p = [frame.point(q + v(0, y, 0)) for q, y in ((a, -0.032), (a, 0.032), (b, 0.032), (b, -0.032))]
        frame.face(p, TEAL, both=True)
    frame.box((-0.835, -0.03, 0.66), (-0.80, 0.03, 0.72), RED)

    steering = Part("steering", STEER_BOTTOM)
    for side in (-1, 1):
        steering.tube(STEER_BOTTOM + v(0.012, 0.045 * side, -0.02), FRONT + v(0, 0.05 * side, 0), 0.012, TEAL, 4)
        bar = [STEER_TOP + v(0.02, 0, 0.09), STEER_TOP + v(0.05, 0.14 * side, 0.12), GRIP * v(1, side, 1) + v(0.12, 0, 0.015),
               GRIP * v(1, side, 1)]
        steering.along(bar, 5, 0.011, CHROME, caps=(False, False))
        steering.tube(GRIP * v(1, side, 1) + v(0.10, 0, 0.012), GRIP * v(1, side, 1) + v(-0.035, 0, -0.004), 0.019, LEATHER, 6, caps=(True, True))
    steering.box((0.43, -0.055, 0.655), (0.475, 0.055, 0.685), TEAL)
    steering.tube(STEER_TOP + v(-0.004, 0, -0.03), STEER_TOP + v(0.02, 0, 0.09), 0.014, CHROME, 5)
    steering.along([v(0.50, 0, 0.735), v(0.54, 0, 0.735), v(0.57, 0, 0.735)], 6, [0.022, 0.042, 0.046], [CHROME, CHROME, YELLOW])
    arc = [FRONT + (WHEEL + 0.03) * v(math.cos(a), 0, math.sin(a)) for a in np.radians((20, 55, 90, 125, 160))]
    for a, b in zip(arc, arc[1:]):
        p = [steering.point(q + v(0, y, 0)) for q, y in ((a, -0.032), (a, 0.032), (b, 0.032), (b, -0.032))]
        steering.face(p, TEAL, both=True)
    # A basket with bread and flowers
    low, high = [], []
    for x, y in ((0.52, 0.12), (0.52, -0.12), (0.76, -0.12), (0.76, 0.12)):
        low.append(steering.point(v(x + 0.02 * (x < 0.6) - 0.02 * (x > 0.6), y * 0.85, 0.80)))
        high.append(steering.point(v(x, y * 1.15, 1.00)))
    for i in range(4):
        j = (i + 1) % 4
        steering.face([low[i], low[j], high[j], high[i]], (1, 1, 1), uvs=[(0, 1), (1, 1), (1, 0), (0, 0)], texture="wicker", both=True, flat=True)
    steering.face(low, (0.35, 0.22, 0.10), both=True, flat=True)
    crust, crumb = (0.80, 0.50, 0.20), (0.93, 0.74, 0.42)
    for x, y, lean, tall in ((0.60, 0.05, -0.10, 0.34), (0.66, 0.02, 0.08, 0.30)):
        start = v(x, y, 0.84)
        end = start + v(lean, 0.10, tall)
        steering.along([start, start * 0.5 + end * 0.5, end * 0.85 + start * 0.15, end], 6, [0.034, 0.038, 0.032, 0.012],
                       [crust, crumb, crust, crumb], up=(1, 0, 0))
    for x, y, z, color in ((0.70, -0.07, 1.06, RED), (0.62, -0.09, 1.09, YELLOW), (0.68, -0.01, 1.08, (0.95, 0.55, 0.75)), (0.58, -0.03, 1.05, (0.55, 0.40, 0.85))):
        at = v(x, y, z)
        if DETAIL > 0.6:
            steering.tube(v(x, y, 0.86), at, 0.005, (0.15, 0.40, 0.12), 3)
        petals = 6 if DETAIL == 1 else 4
        ring = [steering.point(at + 0.040 * v(math.cos(a), math.sin(a), 0.25)) for a in np.arange(petals) * 2 * math.pi / petals]
        top, under = steering.point(at + v(0, 0, 0.022)), steering.point(at + v(0, 0, -0.018))
        for i in range(petals):
            steering.face([ring[i], ring[(i + 1) % petals], top], [color, color, YELLOW], both=DETAIL < 1)
            if DETAIL == 1:
                steering.face([ring[(i + 1) % petals], ring[i], under], color)

    wheels = []
    for name, hub, parent in (("wheel_rear", REAR, ""), ("wheel_front", FRONT, "steering")):
        wheel = Part(name, hub, parent)
        wheels.append(wheel)
        if DETAIL < 1:  # a picture of a wheel, and its edge for whoever looks from before or behind
            r = WHEEL
            p = [wheel.point(hub + v(x, 0, z)) for x, z in ((-r, r), (r, r), (r, -r), (-r, -r))]
            wheel.face(p, (1.15, 1.15, 1.15), uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], texture="wheel", both=True, flat=True)
            holder = steering if parent else frame
            holder.face([holder.point(hub + v(0, y, z)) for y, z in ((-0.02, -0.62 * r), (0.02, -0.62 * r), (0.02, -r), (-0.02, -r))], RUBBER, both=True, flat=True)
            continue
        steps = rounded(16)
        profile = ((-0.004, -0.022), (0.026, 0.0), (-0.004, 0.022))
        rows = []
        for i in range(steps):
            a = 2 * math.pi * i / steps
            out = v(math.cos(a), 0, math.sin(a))
            rows.append([wheel.point(hub + out * (WHEEL - 0.026 + r) + v(0, y, 0)) for r, y in profile])
        tints = ((0.16, 0.16, 0.17), RUBBER, (0.16, 0.16, 0.17))
        for i in range(steps):
            a, b = rows[i], rows[(i + 1) % steps]
            for j in range(2):
                wheel.face([a[j], a[j + 1], b[j + 1], b[j]], [tints[j], tints[j + 1], tints[j + 1], tints[j]], both=True)
        r = WHEEL - 0.035
        p = [wheel.point(hub + v(x, 0, z)) for x, z in ((-r, r), (r, r), (r, -r), (-r, -r))]
        wheel.face(p, (1, 1, 1), uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], texture="spokes", both=True, flat=True)
        wheel.tube(hub + v(0, -0.055, 0), hub + v(0, 0.055, 0), 0.018, CHROME, 5, caps=(True, True))

    crank = Part("crank", CRANK)
    for side in (-1, 1):
        end = CRANK + v(-CRANK_LENGTH * side, 0.075 * side, 0)
        crank.tube(CRANK + v(0, 0.075 * side, 0), end, 0.012, CHROME, 4, caps=(True, True))
    crank.tube(CRANK + v(0, -0.08, 0), CRANK + v(0, 0.08, 0), 0.017, CHROME, 5, caps=(True, True))
    pedal = Part("pedal", v(0, 0, 0))
    pedal.box((-0.05, -0.045, -0.012), (0.05, 0.045, 0.012), RUBBER, top=(0.25, 0.25, 0.27))
    return [frame, steering, *wheels, crank, pedal]


def bird() -> list[Part]:
    body = Part("body", v(-0.20, 0, 0.92))
    path = [v(-0.60, 0, 0.93), v(-0.53, 0, 0.955), v(-0.42, 0, 1.00), v(-0.29, 0, 1.07), v(-0.16, 0, 1.17), v(-0.05, 0, 1.29),
            v(0.02, 0, 1.41), v(0.05, 0, 1.51), v(0.05, 0, 1.58)]
    sizes = [(0.03, 0.02), (0.10, 0.065), (0.175, 0.13), (0.225, 0.185), (0.240, 0.205), (0.225, 0.195), (0.175, 0.150), (0.115, 0.105), (0.080, 0.080)]
    above = [SHADE, (0.86, 0.86, 0.87), WHITE, WHITE, WHITE, WHITE, WHITE, WHITE, WHITE]
    below = [SHADE, SHADE, (0.86, 0.85, 0.84), WHITE, WHITE, CREAM, CREAM, (0.98, 0.93, 0.80), WHITE]
    body.along(path, 10, sizes, above, up=(-0.6, 0, 1), below=below, texture="feathers", per=(5, 4))
    # Tail feathers
    for i, turn in enumerate((-34, -17, 0, 17, 34)):
        a = math.radians(turn)
        root = v(-0.52, 0.05 * math.sin(a) * 2, 0.965 + 0.004 * (i % 2))
        out, side = v(-math.cos(a), math.sin(a), -0.16), v(math.sin(a), math.cos(a), 0)
        p = [body.point(root + side * 0.03), body.point(root - side * 0.03), body.point(root + out * 0.22 - side * 0.045), body.point(root + out * 0.22 + side * 0.045)]
        body.face(p, [WHITE, WHITE, SHADE, SHADE], both=True)
    # White thighs, which stay with the body
    for side in (-1, 1):
        hip = HIP * v(1, side, 1)
        body.along([hip + v(-0.03, -0.01 * side, 0.09), hip + v(0.02, 0.02 * side, 0.02), hip + v(0.09, 0.02 * side, -0.05)], 7,
                   [(0.075, 0.085), (0.080, 0.085), (0.045, 0.050)], WHITE, below=SHADE)

    scarf = Part("scarf", NECK, "body")
    rings = []
    for z, r in ((1.505, 0.112), (1.525, 0.135), (1.565, 0.130), (1.590, 0.098)):
        rings.append((v(0.05, 0, z), v(0, 1, 0), v(-1, 0, 0.12), r, r, RED, RED))
    scarf.loft(rings, 10, (False, False))
    tail = Part("scarf_tail", v(-0.06, 0.05, 1.555), "body")
    stripes = [RED, WHITE, RED, WHITE, RED]
    for index, (rise, spread, out) in enumerate(((0.03, 0.02, 1.0), (-0.05, -0.05, 0.85))):
        spots = []
        for i in range(6):
            t = i / 5
            centre = tail.pivot + v(-0.42 * t * out, spread * t * 2, rise * t + 0.035 * math.sin(t * 5 + index))
            spots.append([tail.point(centre + v(0, 0, 0.045)), tail.point(centre + v(0, 0.012, -0.045))])
        for i in range(5):
            tail.face([spots[i][0], spots[i][1], spots[i + 1][1], spots[i + 1][0]], stripes[i], both=True)

    neck = Part("neck", NECK, "body")
    path = [v(0.05, 0, 1.50), v(0.005, 0, 1.60), v(-0.035, 0, 1.70), v(-0.035, 0, 1.80), v(0.00, 0, 1.89), v(0.055, 0, 1.96), v(0.10, 0, 1.99)]
    neck.along(path, 8, [(0.090, 0.095), (0.074, 0.080), (0.062, 0.068), (0.057, 0.062), (0.060, 0.064), (0.068, 0.070), (0.060, 0.064)],
               [WHITE] * 7, up=(-1, 0, 0), below=[WHITE, WHITE, WHITE, WHITE, (0.98, 0.94, 0.82), (0.98, 0.93, 0.78), CREAM])

    head = Part("head", HEAD, "neck")
    path = [v(0.005, 0, 2.005), v(0.035, 0, 2.02), v(0.09, 0, 2.03), v(0.15, 0, 2.02), v(0.205, 0, 1.995)]
    head.along(path, 8, [(0.030, 0.035), (0.070, 0.072), (0.086, 0.084), (0.070, 0.066), (0.044, 0.036)],
               [WHITE, WHITE, WHITE, (0.97, 0.88, 0.80), PINK], below=[WHITE, WHITE, CREAM, PINK, PINK])
    # The upper bill: long, flat, with a hook
    path = [v(0.185, 0, 1.995), v(0.27, 0, 1.975), v(0.40, 0, 1.935), v(0.54, 0, 1.888), v(0.66, 0, 1.845), v(0.705, 0, 1.815)]
    head.along(path, 6, [(0.044, 0.030), (0.036, 0.021), (0.032, 0.015), (0.034, 0.013), (0.030, 0.012), (0.010, 0.012)],
               [YELLOW, YELLOW, (0.98, 0.76, 0.32), (0.97, 0.72, 0.32), ORANGE, (0.80, 0.26, 0.10)],
               below=[ORANGE, ORANGE, ORANGE, ORANGE, ORANGE, (0.70, 0.20, 0.08)])
    for side in (-1, 1):  # the eyes
        centre, out = v(0.125, 0.0755 * side, 2.040), unit(v(0.30, side, 0.12))
        across = unit(np.cross(v(0, 0, 1), out))
        over = np.cross(out, across)
        p = [head.point(centre + out * 0.010 + 0.031 * (across * a + over * b)) for a, b in ((-1, 1), (1, 1), (1, -1), (-1, -1))]
        head.face(p, (1, 1, 1), uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], texture="eye", both=True, flat=True)
    for i, (dy, dz) in enumerate(((-0.02, 0.0), (0.0, 0.015), (0.02, 0.0))):  # a tuft
        p = [head.point(v(0.03, dy - 0.012, 2.05)), head.point(v(0.03, dy + 0.012, 2.05)), head.point(v(-0.085, dy * 2.2, 2.045 + dz))]
        head.face(p, [WHITE, WHITE, CREAM], both=True)
    # The beret, worn at an angle
    tilt = unit(v(-0.10, 0.34, 1))
    across, ahead = unit(np.cross(v(1, 0, 0), tilt)), unit(np.cross(tilt, unit(np.cross(v(1, 0, 0), tilt))))
    base = v(0.070, 0.008, 2.085)
    blue, light = (0.10, 0.13, 0.34), (0.16, 0.21, 0.48)
    head.loft([(base, ahead, across, 0.072, 0.072, blue, blue), (base + tilt * 0.018, ahead, across, 0.120, 0.118, light, blue),
               (base + tilt * 0.046, ahead, across, 0.112, 0.110, light, light), (base + tilt * 0.064, ahead, across, 0.050, 0.050, light, light)], 10)
    head.tube(base + tilt * 0.062, base + tilt * 0.092, 0.008, blue, 4, caps=(False, True))

    jaw = Part("jaw", JAW, "head")
    # Pouch: deep behind, running out towards the tip
    path = [v(0.135, 0, 1.940), v(0.19, 0, 1.915), v(0.28, 0, 1.880), v(0.39, 0, 1.862), v(0.52, 0, 1.850), v(0.655, 0, 1.828)]
    jaw.along(path, 8, [(0.040, 0.030), (0.050, 0.062), (0.047, 0.078), (0.038, 0.062), (0.030, 0.034), (0.014, 0.010)],
              [PINK, YELLOW, YELLOW, YELLOW, ORANGE, ORANGE], up=(0.32, 0, 1), below=[PINK, ORANGE, ORANGE, ORANGE, ORANGE, ORANGE])

    parts = [body, scarf, tail, neck, head, jaw]
    for name, side in (("wing_left", 1), ("wing_right", -1)):
        flip = v(1, side, 1)
        wing = Part(name, SHOULDER * flip, "body")
        elbow, wrist = v(-0.115, 0.330, 1.185), v(0.115, 0.285, 1.075)
        # The upper wing lies along the body like a shield; the arm comes out from under it.
        path = [p * flip for p in (v(0.085, 0.120, 1.485), v(0.055, 0.195, 1.440), v(0.005, 0.255, 1.365), v(-0.055, 0.298, 1.275), v(-0.110, 0.322, 1.190),
                                   v(-0.150, 0.328, 1.130))]
        wing.along(path, 8, [(0.022, 0.050), (0.040, 0.110), (0.046, 0.140), (0.043, 0.135), (0.034, 0.095), (0.012, 0.030)],
                   [WHITE, WHITE, WHITE, WHITE, (0.90, 0.90, 0.91), SHADE], up=(-0.80, 0, 0.60), below=[WHITE, WHITE, WHITE, (0.92, 0.92, 0.93), SHADE, SHADE],
                   texture="feathers", per=(4, 5))
        wing.along([(elbow + v(0.0, -0.012, 0.02)) * flip, (elbow * 0.45 + wrist * 0.55 + v(0, 0.010, -0.008)) * flip, wrist * flip], 6,
                   [(0.034, 0.052), (0.028, 0.042), (0.020, 0.028)], WHITE, below=[SHADE, SHADE, WHITE])
        # Long feathers behind, black at their ends
        for i in range(7):
            t = i / 6
            root = (elbow * (1 - t) + v(-0.035, 0.262, 1.385) * t + v(-0.075 + 0.035 * t, 0.010 + 0.005 * (i % 2), -0.015)) * flip
            out = unit(v(-1, 0.05, -0.62 - 0.30 * (1 - t))) * flip
            wide = unit(v(-0.50, 0, 0.87))
            long = 0.30 - 0.12 * t
            spots = [root + wide * 0.040, root - wide * 0.040, root + out * long * 0.55 - wide * 0.042, root + out * long * 0.55 + wide * 0.042,
                     root + out * long - wide * 0.016, root + out * long + wide * 0.022]
            p = [wing.point(s) for s in spots]
            middle = GREY if t < 0.8 else SHADE
            wing.face([p[0], p[1], p[2], p[3]], [WHITE, WHITE, middle, middle], both=True)
            wing.face([p[3], p[2], p[4], p[5]], [middle, middle, BLACK, BLACK], both=True)
        # Three of them hold the handlebar
        for i in range(3):
            root = (wrist + v(-0.030 + 0.030 * i, 0, 0.012)) * flip
            knuckle = root + v(0.040, 0.030 * side, 0.004)
            tip = knuckle + v(0.012, 0.004 * side, -0.062)
            wide = v(0.015, 0, 0)
            p = [wing.point(q) for q in (root - wide, root + wide, knuckle + wide, knuckle - wide, tip + wide * 0.7, tip - wide * 0.7)]
            wing.face([p[0], p[1], p[2], p[3]], [WHITE, WHITE, GREY, GREY], both=True)
            wing.face([p[3], p[2], p[4], p[5]], [GREY, GREY, BLACK, BLACK], both=True)
        parts.append(wing)

    # The legs hang straight down from their pivots; the game bends them to the pedals.
    thigh = Part("thigh", v(0, 0, 0))
    thigh.along([v(0, 0, 0.02), v(0, 0, -0.12), v(0, 0, -THIGH)], 6, [0.055, 0.032, 0.020], [WHITE, CREAM, ORANGE], up=(1, 0, 0))
    shin = Part("shin", v(0, 0, 0))
    shin.along([v(0, 0, 0.012), v(0, 0, -0.02), v(0, 0, -SHIN)], 6, [0.020, 0.026, 0.017], ORANGE, up=(1, 0, 0))
    foot = Part("foot", v(0, 0, 0))
    heel, ankle = foot.point(v(-0.055, 0, 0.012)), foot.point(v(0.005, 0, 0.045))
    toes = [foot.point(p) for p in (v(0.150, 0.075, 0.004), v(0.180, 0, 0.008), v(0.150, -0.075, 0.004))]
    webs = [foot.point(p) for p in (v(0.120, 0.036, 0.004), v(0.120, -0.036, 0.004))]
    dark = (0.85, 0.36, 0.07)
    foot.face([ankle, toes[0], webs[0]], [ORANGE, dark, ORANGE], both=True)
    foot.face([ankle, webs[0], toes[1]], [ORANGE, ORANGE, dark], both=True)
    foot.face([ankle, toes[1], webs[1]], [ORANGE, dark, ORANGE], both=True)
    foot.face([ankle, webs[1], toes[2]], [ORANGE, ORANGE, dark], both=True)
    foot.face([heel, toes[0], ankle], [ORANGE, dark, ORANGE], both=True)
    foot.face([heel, ankle, toes[2]], [ORANGE, ORANGE, dark], both=True)
    return parts + [thigh, shin, foot]


# ── Movement, as in the game ─────────────────────────────────────────────────


def turn(axis: str, angle: float) -> np.ndarray:
    c, s = math.cos(angle), math.sin(angle)
    return {"x": np.array([[1, 0, 0], [0, c, -s], [0, s, c]]), "y": np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]]),
            "z": np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])}[axis]


def pose(time: float, speed: float = 4.2, steer: float = 0.0, beak: float = 0.0,
         loop: float | None = None) -> list[tuple[str, np.ndarray, Vector]]:
    """Which part goes where: name, rotation, position of its pivot. With loop, all of it repeats after so many seconds."""

    def beat(rate: float) -> float:
        return time * (rate if loop is None else round(rate * loop / (2 * math.pi)) * 2 * math.pi / loop)

    roll = speed * time / WHEEL
    cadence = roll / 2.4
    bob = 0.010 * math.sin(2 * cadence)
    placed: dict[str, tuple[np.ndarray, Vector]] = {}
    out = []

    def put(name: str, rotation: np.ndarray, at: Vector) -> None:
        placed[name] = (rotation, at)
        out.append((name, rotation, at))

    straight = np.eye(3)
    put("frame", straight, v(0, 0, 0))
    lean = unit(STEER_TOP - STEER_BOTTOM)
    cross = np.array([[0, -lean[2], lean[1]], [lean[2], 0, -lean[0]], [-lean[1], lean[0], 0]])
    fork = np.eye(3) + math.sin(steer) * cross + (1 - math.cos(steer)) * cross @ cross
    put("steering", fork, STEER_BOTTOM)
    put("wheel_rear", turn("y", roll), REAR)
    put("wheel_front", fork @ turn("y", roll), STEER_BOTTOM + fork @ (FRONT - STEER_BOTTOM))
    put("crank", turn("y", cadence), CRANK)

    sway = turn("x", 0.025 * math.sin(cadence))
    body_at = v(-0.20, 0, 0.92 + bob)
    put("body", sway, body_at)

    def child(name: str, parent: str, parent_pivot: Vector, pivot: Vector, rotation: np.ndarray) -> None:
        r, at = placed[parent]
        put(name, r @ rotation, at + r @ (pivot - parent_pivot))

    root = v(-0.20, 0, 0.92)
    child("scarf", "body", root, NECK, straight)
    child("scarf_tail", "body", root, v(-0.06, 0.05, 1.555), turn("z", 0.18 * math.sin(beat(7))) @ turn("y", 0.14 * math.sin(beat(9) + 1)))
    child("neck", "body", root, NECK, turn("y", 0.045 * math.sin(2 * cadence + 0.6)))
    child("head", "neck", NECK, HEAD, turn("y", -0.055 * math.sin(2 * cadence + 0.3)) @ turn("z", 0.10 * math.sin(beat(0.9))))
    child("jaw", "head", HEAD, JAW, turn("y", 0.05 + beak))
    for name, side in (("wing_left", 1), ("wing_right", -1)):
        child(name, "body", root, SHOULDER * v(1, side, 1), turn("y", -bob * 1.5))
    for side in (1, -1):
        angle = cadence + (math.pi if side > 0 else 0)
        pedal = CRANK + v(CRANK_LENGTH * math.cos(angle), PEDAL_OUT * side, -CRANK_LENGTH * math.sin(angle))
        put("pedal", straight, pedal)
        tip = 0.16 + 0.16 * math.sin(angle)  # the heel comes up on the way back
        sole = turn("y", tip)
        ankle = pedal + v(0, 0, 0.012) + sole @ v(-0.045, 0, 0.045)
        hip = body_at + sway @ (HIP * v(1, side, 1) - root)
        away = ankle - hip
        far = min(float(np.linalg.norm(away)), THIGH + SHIN - 0.002)
        bend = math.acos(max(-1, min(1, (THIGH ** 2 + far ** 2 - SHIN ** 2) / (2 * THIGH * far))))
        aim = math.atan2(-away[0], -away[2])
        upper = turn("y", aim - bend)
        spread = turn("x", math.atan2(away[1], -away[2]))
        put("thigh", spread @ upper, hip)
        knee = hip + spread @ upper @ v(0, 0, -THIGH)
        down = ankle - knee
        lower = turn("x", math.atan2(down[1], math.hypot(down[0], down[2]))) @ turn("y", math.atan2(-down[0], -down[2]))
        put("shin", lower, knee)
        put("foot", sole, ankle - sole @ v(0.005, 0, 0.045))
    return out


def parts(detail: float = 1.0) -> dict[str, Part]:
    global DETAIL
    DETAIL = detail
    made = {part.name: part for part in bicycle() + bird()}
    DETAIL = 1.0
    return made
