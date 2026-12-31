"""The city: a street that goes round a square with a church, a canal on one side.

The same axes as pelican.py. Its light is worked out here once, for every corner: sun with
shadows, sky, and what is hidden from it.
"""

from __future__ import annotations

import math
import random

import numpy as np

from pelican import Part, Vector, unit, v

# The middle of the street: a rectangle with round corners. The game has these too.
HALF_X, HALF_Y, RADIUS = 30.0, 17.0, 9.0
ROAD, INSIDE, OUTSIDE = 3.2, 5.2, 5.6  #: from the middle to the kerb, to the square, to the houses
KERB = 0.12
SUN = unit(v(-0.80, -0.30, 0.95))  #: along the long streets, or they would lie in the shade

FLAT_X, FLAT_Y = HALF_X - RADIUS, HALF_Y - RADIUS
LENGTH = 4 * FLAT_X + 4 * FLAT_Y + 2 * math.pi * RADIUS


def street(s: float) -> tuple[Vector, Vector]:
    """Where the street is after s metres, and which way it goes: against the clock."""
    s %= LENGTH
    quarter = math.pi / 2 * RADIUS
    for length, start, heading in ((2 * FLAT_X, v(-FLAT_X, -HALF_Y, 0), 0.0), (quarter, v(FLAT_X, -FLAT_Y, 0), 0.0),
                                   (2 * FLAT_Y, v(HALF_X, -FLAT_Y, 0), 90.0), (quarter, v(FLAT_X, FLAT_Y, 0), 90.0),
                                   (2 * FLAT_X, v(FLAT_X, HALF_Y, 0), 180.0), (quarter, v(-FLAT_X, FLAT_Y, 0), 180.0),
                                   (2 * FLAT_Y, v(-HALF_X, FLAT_Y, 0), 270.0), (quarter, v(-FLAT_X, -FLAT_Y, 0), 270.0)):
        if s < length:
            a = math.radians(heading)
            if length != quarter:
                ahead = v(math.cos(a), math.sin(a), 0)
                return start + ahead * s, ahead
            a += s / RADIUS
            return start + RADIUS * v(math.sin(a), -math.cos(a), 0), v(math.cos(a), math.sin(a), 0)
        s -= length
    raise AssertionError


def beside(s: float, out: float, z: float = 0.0) -> Vector:
    """A place `out` metres to the right of the street's middle, which is away from the square."""
    at, ahead = street(s)
    return at + v(ahead[1], -ahead[0], 0) * out + v(0, 0, z)


SQUARE = [(0, 0), (1, 0), (1, 1), (0, 1)]


class City:
    def __init__(self) -> None:
        self.parts: list[Part] = []
        self.dice = random.Random(8)

    def part(self, name: str) -> Part:
        self.parts.append(Part(name, v(0, 0, 0)))
        return self.parts[-1]

    @staticmethod
    def quad(part: Part, corners, texture: str, color=(1, 1, 1), uvs=SQUARE, **more) -> None:
        """Corners go round from the texture's upper left, seen from the front."""
        part.face([part.point(p) for p in corners][::-1], color if isinstance(color, tuple) else color[::-1],
                  uvs=list(uvs)[::-1] if texture else None, texture=texture, flat=True, **more)

    def coarse(self, part: Part, far: float) -> Part:
        """What takes the place of a part from so many metres on."""
        part.far, part.coarse = far, Part(part.name, part.pivot)
        return part.coarse

    def ground(self) -> None:
        steps = 72
        shade = (0.62, 0.60, 0.56)
        for i in range(0, steps, 4):
            part = self.part("ground")
            at = [LENGTH * (i + k) / steps for k in range(5)]
            quay = beside(at[0], 0)[1] > HALF_Y - 0.01 and beside(at[4], 0)[1] > HALF_Y - 0.01
            strips = ((-INSIDE, -ROAD, 1), (ROAD, OUTSIDE + (0 if quay else 1.2), -1))
            for a, b in zip(at, at[1:]):
                for out in (-ROAD, 0.0):
                    self.quad(part, [beside(a, out), beside(b, out), beside(b, out + ROAD), beside(a, out + ROAD)], "cobbles")
                for low, high, side in strips:
                    self.quad(part, [beside(a, low, KERB), beside(b, low, KERB), beside(b, high, KERB), beside(a, high, KERB)], "paving")
                    edge = high if side > 0 else low
                    rim = [beside(a, edge, KERB), beside(b, edge, KERB), beside(b, edge), beside(a, edge)]
                    self.quad(part, rim if side > 0 else [rim[1], rim[0], rim[3], rim[2]], "", shade)
            simple = self.coarse(part, 9)
            half = [(0, 0), (0.5, 0), (0.5, 1), (0, 1)]
            for a, b in ((at[0], at[2]), (at[2], at[4])):
                self.quad(simple, [beside(a, -ROAD), beside(b, -ROAD), beside(b, ROAD), beside(a, ROAD)], "cobbles_far", uvs=half)
                for low, high, _ in strips:
                    self.quad(simple, [beside(a, low, KERB), beside(b, low, KERB), beside(b, high, KERB), beside(a, high, KERB)], "paving_far",
                              uvs=[(0, 0), (0.5, 0), (0.5, 0.5), (0, 0.5)])
        # The square: paving, and grass at its ends
        x0, x1, y0, y1 = -(HALF_X - INSIDE), HALF_X - INSIDE, -(HALF_Y - INSIDE), HALF_Y - INSIDE
        columns, rows = 12, 6

        def cell(part: Part, i: int, j: int, size: int) -> None:
            grass = i // 2 in (0, 5) or (i // 2 == 3 and j // 2 != 1)
            xs = [x0 + (x1 - x0) * k / columns for k in (i, i + size)]
            ys = [y0 + (y1 - y0) * k / rows for k in (j, j + size)]
            corners = [v(xs[0], ys[1], KERB), v(xs[1], ys[1], KERB), v(xs[1], ys[0], KERB), v(xs[0], ys[0], KERB)]
            for corner in corners:  # the pavement round it is rounded
                if abs(corner[0]) > x1 - 0.01 and abs(corner[1]) > y1 - 0.01:
                    corner[:2] *= 1 - 1.05 / np.abs(corner[:2])
            far = size == 2 and not grass
            self.quad(part, corners, "grass" if grass else "paving_far" if far else "paving", uvs=[(0, 0), (0.5, 0), (0.5, 1), (0, 1)] if far else SQUARE)

        for left in range(0, columns, 4):
            for low in range(0, rows, 2):
                part = self.part("ground")
                for i in range(4):
                    for j in range(2):
                        cell(part, left + i, low + j, 1)
                simple = self.coarse(part, 9)
                for i in range(0, 4, 2):
                    cell(simple, left + i, low, 2)

    def house(self, s: float, wide: float, style: int, out: float = OUTSIDE) -> None:
        """Front towards the street, with s in the middle of it."""
        part = self.part("house")
        self.shape(part, self.dice.choice((-0.6, 0.0, 0.9, 1.6)), self.dice.uniform(2.6, 3.4), s, wide, style, out, 2)
        self.shape(self.coarse(part, 15), 0, 0, s, wide, style, out, 1)

    def shape(self, part: Part, more: float, high: float, s: float, wide: float, style: int, out: float, cuts: int) -> None:
        if cuts == 2:
            self.last = more, high
        more, high = self.last
        at, ahead = street(s)
        away = v(ahead[1], -ahead[0], 0)
        middle, along = at + away * out, ahead
        tall = 9.0 + more
        deep = 6.5
        left, right = middle + along * wide / 2, middle - along * wide / 2
        base = v(0, 0, KERB if out < 8 else 0.0)

        def spot(a: float, z: float, back: float = 0.0) -> Vector:
            return left * (1 - a) + right * a + v(0, 0, z) + base + away * back

        for i in range(cuts):
            for j in range(cuts):
                a0, a1, z0, z1 = i / cuts, (i + 1) / cuts, tall * (cuts - j) / cuts, tall * (cuts - 1 - j) / cuts
                self.quad(part, [spot(a0, z0), spot(a1, z0), spot(a1, z1), spot(a0, z1)], f"front{style}",
                          uvs=[(a0, j / cuts), (a1, j / cuts), (a1, (j + 1) / cuts), (a0, (j + 1) / cuts)])
        walls = [(0.93, 0.76, 0.52), (0.68, 0.42, 0.34), (0.87, 0.85, 0.80), (0.85, 0.56, 0.48), (0.62, 0.72, 0.75), (0.74, 0.55, 0.42),
                 (0.94, 0.87, 0.72), (0.90, 0.74, 0.72)][style]
        roof = "slate" if style in (2, 4, 5) else "tiles"
        if style % 2 == 0:  # the ridge along the street
            for a0, a1 in ((0.0, 0.5), (0.5, 1.0)) if cuts == 2 else ((0.0, 1.0),):
                self.quad(part, [spot(a0, tall + high, deep / 2), spot(a1, tall + high, deep / 2), spot(a1, tall - 0.1, -0.25), spot(a0, tall - 0.1, -0.25)], roof)
            for a, turn in ((0.0, 1), (1.0, -1)):
                side = [spot(a, tall + high, deep / 2), spot(a, tall), spot(a, tall, deep)]
                part.face([part.point(p) for p in side][::turn], walls, flat=True, both=True)
        else:  # a stepped gable towards it
            steps = [(0.0, 0.0), (0.0, 0.9), (0.2, 0.9), (0.2, 1.8), (0.36, 1.8), (0.36, 2.7), (0.64, 2.7), (0.64, 1.8), (0.8, 1.8), (0.8, 0.9), (1.0, 0.9), (1.0, 0.0)]
            for low, up, a0, a1 in ((0.0, 0.9, 0.0, 1.0), (0.9, 1.8, 0.2, 0.8), (1.8, 2.7, 0.36, 0.64)):
                self.quad(part, [spot(a0, tall + up, -0.02), spot(a1, tall + up, -0.02), spot(a1, tall + low, -0.02), spot(a0, tall + low, -0.02)], "plaster", walls)
            for a, b, order in ((0.0, 0.5, 1), (1.0, 0.5, -1)):
                slope = [spot(b, tall + 2.3, 0.2), spot(b, tall + 2.3, deep), spot(a, tall, deep), spot(a, tall, 0.2)]
                self.quad(part, slope if order > 0 else [slope[1], slope[0], slope[3], slope[2]], roof)
        for a, order in ((0.0, 1), (1.0, -1)):  # what shows above a lower neighbour
            wall = [spot(a, tall, deep), spot(a, tall), spot(a, tall - 2.6), spot(a, tall - 2.6, deep)]
            self.quad(part, wall if order > 0 else [wall[1], wall[0], wall[3], wall[2]], "plaster", walls)
        if style in (0, 3, 6) and cuts == 2:
            x = 0.25
            chimney = [spot(x, tall + high * 0.4, 1.6), spot(x + 0.1, tall + high * 0.4, 1.6), spot(x + 0.1, tall + high + 0.7, 1.6), spot(x, tall + high + 0.7, 1.6)]
            self.quad(part, [chimney[3], chimney[2], chimney[1], chimney[0]], "plaster", (0.66, 0.40, 0.32), both=True)

    def houses(self) -> None:
        # South, east and west stand at the street; those in the north behind the canal.
        def row(start: float, end: float, out: float) -> None:
            count = max(1, round((end - start) / 6.6))
            for i in range(count):
                wide = (end - start) / count
                self.house(start + wide * (i + 0.5), wide, self.next, out)
                self.next = (self.next * 5 + 3) % 8 if self.next % 2 else (self.next + 3) % 8

        self.next = 1
        quarter = math.pi / 2 * RADIUS
        south, east = 2 * FLAT_X, 2 * FLAT_Y
        row(0, south, OUTSIDE)
        row(south + quarter, south + quarter + east, OUTSIDE)
        north = south + quarter + east + quarter
        row(north, north + south, OUTSIDE + 8.2)
        row(north + south + quarter, north + south + quarter + east, OUTSIDE)
        # Round the corners: three houses each, as wide as the bend is outside
        for start in (south, north - quarter, north + south, LENGTH - quarter):
            for i in range(3):
                s = start + quarter * (i + 0.5) / 3
                wide = 2 * (RADIUS + OUTSIDE) * math.tan(math.pi / 12) + 0.05
                if start in (north - quarter, north + south) and i == (2 if start < north else 0):
                    continue  # open towards the canal
                self.house(s, wide, self.next)
                self.next = (self.next + 3) % 8

    def canal(self) -> None:
        x0, x1 = -FLAT_X - 6.0, FLAT_X + 6.0
        y0, y1, low = HALF_Y + OUTSIDE, HALF_Y + OUTSIDE + 7.0, -1.3
        count = 8
        for i in range(count):
            if i % 4 == 0:
                part = self.part("canal")
                water = self.part("water")
            a, b = x0 + (x1 - x0) * i / count, x0 + (x1 - x0) * (i + 1) / count
            self.quad(part, [v(a, y1, KERB), v(b, y1, KERB), v(b, y1, low), v(a, y1, low)], "stone")
            self.quad(part, [v(a, y1 + 1.4, KERB), v(b, y1 + 1.4, KERB), v(b, y1, KERB), v(a, y1, KERB)], "paving")
            self.quad(part, [v(b, y0, 0.65), v(a, y0, 0.65), v(a, y0, KERB), v(b, y0, KERB)], "", (0.70, 0.65, 0.56), both=True)
            self.quad(water, [v(a, y1, low + 0.3), v(b, y1, low + 0.3), v(b, y0, low + 0.3), v(a, y0, low + 0.3)], "water")
        for x, other in ((x0, 1), (x1, -1)):
            wall = [v(x, y0, KERB), v(x, y1, KERB), v(x, y1, low), v(x, y0, low)]
            self.quad(part, wall if other > 0 else [wall[1], wall[0], wall[3], wall[2]], "stone")
        for x, color in ((-9.0, (0.72, 0.16, 0.12)), (8.0, (0.12, 0.34, 0.52))):  # two boats
            boat = self.part("boat")
            z, y = low + 0.3, y1 - 1.6
            deck = [v(x - 2.6, y, z + 0.75), v(x - 1.8, y - 0.8, z + 0.62), v(x + 2.2, y - 0.8, z + 0.62), v(x + 2.2, y + 0.8, z + 0.62), v(x - 1.8, y + 0.8, z + 0.62)]
            keel = [p * v(1, 1, 0) + v(0.25 if i == 0 else 0, 0, z - 0.1) for i, p in enumerate(deck)]
            for i in range(5):
                j = (i + 1) % 5
                self.quad(boat, [deck[i], deck[j], keel[j], keel[i]], "", color, both=True)
            boat.face([boat.point(p) for p in (deck[0], deck[1], deck[4])], (0.72, 0.52, 0.30), flat=True)
            boat.face([boat.point(p) for p in deck[1:]], (0.72, 0.52, 0.30), flat=True)
            boat.box((x - 0.6, y - 0.55, z + 0.62), (x + 1.7, y + 0.55, z + 1.35), (0.93, 0.90, 0.82), top=color)

    def church(self) -> None:
        nave = self.part("church")
        x0, x1, y0, y1, tall, ridge = -20.0, -4.0, -3.6, 3.6, 7.0, 11.5
        bays = 4
        for i in range(bays):
            a, b = x0 + (x1 - x0) * i / bays, x0 + (x1 - x0) * (i + 1) / bays
            self.quad(nave, [v(a, y0, tall), v(b, y0, tall), v(b, y0, KERB), v(a, y0, KERB)], "gothic")
            self.quad(nave, [v(b, y1, tall), v(a, y1, tall), v(a, y1, KERB), v(b, y1, KERB)], "gothic")
            self.quad(nave, [v(a, 0, ridge), v(b, 0, ridge), v(b, y0 - 0.3, tall - 0.2), v(a, y0 - 0.3, tall - 0.2)], "slate")
            self.quad(nave, [v(b, 0, ridge), v(a, 0, ridge), v(a, y1 + 0.3, tall - 0.2), v(b, y1 + 0.3, tall - 0.2)], "slate")
        self.quad(nave, [v(x0, y1, tall), v(x0, y0, tall), v(x0, y0, KERB), v(x0, y1, KERB)], "stone")
        nave.face([nave.point(p) for p in (v(x0, y1, tall), v(x0, y0, tall), v(x0, 0, ridge))], (0.76, 0.70, 0.58), flat=True)
        tower = self.part("tower")
        cx, half = -1.6, 2.4
        ring = [v(cx - half, -half, 0), v(cx + half, -half, 0), v(cx + half, half, 0), v(cx - half, half, 0)]
        levels = (KERB, 5.0, 10.0, 14.5)
        for i in range(4):
            a, b = ring[i], ring[(i + 1) % 4]
            for low, high in zip(levels, levels[1:]):
                up, down = v(0, 0, high), v(0, 0, low)
                self.quad(tower, [a + up, b + up, b + down, a + down], "gothic" if low == 5.0 else "stone")
            out = unit(v((a[1] + b[1]) / 2 * 0 + (a + b)[0] / 2 - cx, (a + b)[1] / 2, 0))
            mid = (a + b) / 2 + out * 0.08 + v(0, 0, 12.3)
            along = unit(b - a) * 1.45
            self.quad(tower, [mid - along + v(0, 0, 1.45), mid + along + v(0, 0, 1.45), mid + along - v(0, 0, 1.45), mid - along - v(0, 0, 1.45)], "clock")
            tip = v(cx, 0, 23.0)
            wide = 1.12
            low_a, low_b = v(cx, 0, 14.4) + (a - v(cx, 0, 0)) * wide, v(cx, 0, 14.4) + (b - v(cx, 0, 0)) * wide
            mid_a, mid_b = low_a * 0.5 + tip * 0.5, low_b * 0.5 + tip * 0.5
            self.quad(tower, [mid_a, mid_b, low_b, low_a], "slate")
            tower.face([tower.point(p) for p in (mid_a, mid_b, tip)][::-1], (0.44, 0.48, 0.56), flat=True)

    def furniture(self) -> None:
        fountain = self.part("fountain")
        at, sides = v(11.5, -6.0, KERB), 8

        def ring(radius: float, z: float) -> list[Vector]:
            return [at + v(radius * math.cos(2 * math.pi * i / sides), radius * math.sin(2 * math.pi * i / sides), z) for i in range(sides)]

        stone = (0.80, 0.75, 0.66)
        outer, rim, inner = ring(2.3, 0), ring(2.3, 0.55), ring(2.0, 0.55)
        for i in range(sides):
            j = (i + 1) % sides
            self.quad(fountain, [rim[i], rim[j], outer[j], outer[i]], "stone")
            self.quad(fountain, [inner[i], inner[j], rim[j], rim[i]], "", stone)
        pool = ring(2.0, 0.42)
        for i in range(0, sides, 2):
            fountain.face([fountain.point(p) for p in (at + v(0, 0, 0.42), pool[i], pool[i + 1], pool[(i + 2) % sides])], (0.45, 0.68, 0.74), flat=True)
        fountain.tube(at + v(0, 0, 0.3), at + v(0, 0, 1.5), 0.22, stone, 5, end=0.14)
        fountain.along([at + v(0, 0, 1.45), at + v(0, 0, 1.7)], 7, [0.15, 0.85], stone, up=(1, 0, 0), below=(0.6, 0.56, 0.5), caps=(False, True))

        # The frame of the big screen; the game draws its picture between.
        screen = self.part("screen")
        x0, x1, y, z0, z1 = 9.0, 16.0, 3.2, 1.6, 6.85
        for a, b, low, high in ((x0 - 0.3, x0, z0 - 0.3, z1 + 0.3), (x1, x1 + 0.3, z0 - 0.3, z1 + 0.3), (x0, x1, z1, z1 + 0.3), (x0, x1, z0 - 0.3, z0)):
            screen.box((a, y - 0.2, low), (b, y + 0.2, high), (0.20, 0.21, 0.24))
        for x in (x0 + 0.6, x1 - 0.9):
            screen.box((x, y - 0.15, KERB), (x + 0.3, y + 0.15, z0 - 0.3), (0.26, 0.27, 0.30))

        cafe = self.part("cafe")
        for x, y, color in ((19.0, -7.6, (0.80, 0.14, 0.12)), (21.6, -5.0, (0.95, 0.72, 0.20)), (18.4, -3.9, (0.10, 0.42, 0.30))):
            centre = v(x, y, KERB)
            top = cafe.point(centre + v(0, 0, 2.65))
            edge = [cafe.point(centre + v(1.35 * math.cos(a), 1.35 * math.sin(a), 2.15)) for a in np.arange(6) * math.pi / 3]
            for i in range(6):
                cafe.face([edge[i], edge[(i + 1) % 6], top], color if i % 2 else (0.95, 0.92, 0.85), both=True, flat=True)
            cafe.tube(centre, centre + v(0, 0, 2.6), 0.035, (0.85, 0.82, 0.76), 3)
            disc = [cafe.point(centre + v(0.55 * math.cos(a), 0.55 * math.sin(a), 0.75)) for a in np.arange(4) * math.pi / 2]
            cafe.face(disc, (0.92, 0.90, 0.85), both=True, flat=True)

    #: things that stand upright and look the same from everywhere: the game turns them to the camera
    TREES = [(-23.0, -7.0), (-23.0, 0.5), (-22.5, 7.5), (4.5, -9.3), (7.2, 8.8), (20.5, 8.6), (22.8, 2.0), (14.4, 9.6), (-10.0, 8.6), (-15.5, -8.8)]
    LAMPS = [LENGTH * (i + 0.35) / 12 for i in range(12)]

    def lamps(self) -> None:
        for s in self.LAMPS:
            lamp = self.part("lamp")
            at = beside(s, -ROAD - 0.45, KERB)
            iron = (0.13, 0.17, 0.16)
            lamp.tube(at, at + v(0, 0, 3.1), 0.055, iron, 3, end=0.035)
            low = [at + v(0.13 * x, 0.13 * y, 3.1) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
            high = [at + v(0.21 * x, 0.21 * y, 3.55) for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
            top = lamp.point(at + v(0, 0, 3.80))
            for i in range(4):
                j = (i + 1) % 4
                self.quad(lamp, [high[i], high[j], low[j], low[i]], "lamp")
                lamp.face([lamp.point(high[i] * 1.0), lamp.point(high[j] * 1.0), top], iron, flat=True)

    def bunting(self) -> None:
        """Flags from lamp to lamp round the square."""
        colors = [(0.86, 0.16, 0.14), (0.96, 0.94, 0.88), (0.14, 0.34, 0.66), (0.98, 0.76, 0.16), (0.16, 0.52, 0.34)]
        for k, s in enumerate(self.LAMPS):
            flags = self.part("bunting")
            flags.far = 24
            a, b = (beside(at, -ROAD - 0.45, KERB + 3.3) for at in (s, self.LAMPS[(k + 1) % len(self.LAMPS)]))
            count = 9
            spots = [a + (b - a) * i / count - v(0, 0, 0.9 * (1 - (2 * i / count - 1) ** 2)) for i in range(count + 1)]
            for i in range(count):
                p, q = spots[i] * 0.86 + spots[i + 1] * 0.14, spots[i] * 0.14 + spots[i + 1] * 0.86
                tip = (p + q) / 2 - v(0, 0, 0.62)
                flags.face([flags.point(x) for x in (p, q, tip)], colors[(i + k) % 5], both=True, flat=True)

    def build(self, lit: bool = True) -> list[Part]:
        self.ground()
        self.houses()
        self.canal()
        self.church()
        self.furniture()
        self.lamps()
        self.bunting()
        if lit:
            light(self.parts)
        return self.parts


def light(parts: list[Part]) -> None:
    """Multiplies the colours by the light that falls on each corner."""
    from mathutils import Vector as V
    from mathutils.bvhtree import BVHTree

    points, polygons = [], []
    for part in parts:
        if part.name in ("water", "lamp"):
            continue
        base = len(points)
        points += [V(p) for p in part.points]
        polygons += [[base + c for c in face.corners] for face in part.faces]
    tree = BVHTree.FromPolygons(points, polygons)
    dice = np.random.default_rng(3)
    rays = dice.normal(size=(40, 3))
    rays /= np.linalg.norm(rays, axis=1, keepdims=True)
    for part in parts + [part.coarse for part in parts if hasattr(part, "coarse")]:
        for face in part.faces:
            p = [part.points[c] for c in face.corners]
            normal = unit(np.cross(p[2] - p[0], p[-1] - p[1]) if len(p) == 4 else np.cross(p[1] - p[0], p[2] - p[0]))
            centre = sum(p) / len(p)
            baked = "front" in face.texture or face.texture in ("gothic", "clock")  # their light is in the texture
            colors = []
            for corner, color in zip(p, face.colors):
                start = corner * 0.90 + centre * 0.10 + normal * 0.06
                facing = max(0.0, float(normal @ SUN)) if not face.both else abs(float(normal @ SUN))
                if facing > 0 and tree.ray_cast(V(start), V(SUN), 60)[0] is not None:
                    facing *= 0.10
                open_sky = weight = 0.0
                for ray in rays:
                    ray = ray if ray @ normal > 0 else -ray
                    w = float(ray @ normal)
                    weight += w
                    if ray[2] > -0.2 and tree.ray_cast(V(start), V(ray), 9)[0] is None:
                        open_sky += w * (0.6 + 0.4 * max(0.0, ray[2]))
                sky = open_sky / weight
                if baked:
                    amount = np.array((1.0, 0.98, 0.95)) * (0.50 + 0.30 * sky + 0.42 * facing) + np.array((0.0, 0.01, 0.04))
                else:
                    amount = np.array((0.80, 0.75, 0.64)) * facing + np.array((0.46, 0.52, 0.62)) * (0.22 + 0.85 * sky)
                colors.append(tuple(np.array(color) * np.clip(amount, 0.12, 1.45)))
            face.colors = colors
