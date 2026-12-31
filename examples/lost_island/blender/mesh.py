"""Shapes with coloured corners, in metres: x to the east, y to the north, z up."""

from __future__ import annotations

import math

import numpy as np

UP = np.array([0.0, 0.0, 1.0])


def rgb(text: str) -> np.ndarray:
    """A colour written as on the web, "c8a060"."""
    return np.array([int(text[i:i + 2], 16) / 255 for i in (0, 2, 4)])


def mix(a, b, part) -> np.ndarray:
    return np.asarray(a, float) * (1 - part) + np.asarray(b, float) * part


def smooth(low, high, x):
    t = np.clip((np.asarray(x, float) - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


class Mesh:
    """Faces have three or four corners, seen from outside against the clock, and a colour for each."""

    def __init__(self) -> None:
        self.points: list[np.ndarray] = []
        self.faces: list[tuple[list[int], list[np.ndarray], bool]] = []

    def point(self, *at) -> int:
        self.points.append(np.array(at[0] if len(at) == 1 else at, float))
        return len(self.points) - 1

    def face(self, corners, color, both: bool = False) -> None:
        colors = [np.asarray(c, float) for c in color] if np.ndim(color[0]) else [np.asarray(color, float)] * len(corners)
        self.faces.append((list(corners), colors, both))

    def add(self, other: "Mesh", at=(0, 0, 0), turn: float = 0.0, size=1.0, tilt: float = 0.0, roll: float = 0.0) -> "Mesh":
        """Another one in here: rolled about y, tilted about x, turned about z, and moved."""
        base = len(self.points)
        matrix = rotation(tilt, roll, turn) * np.asarray(size)
        self.points += [matrix @ p + np.asarray(at, float) for p in other.points]
        self.faces += [([base + c for c in corners], list(colors), both) for corners, colors, both in other.faces]
        return self

    def loft(self, rings, colors, closed: bool = True, bottom: bool = False, top: bool = False) -> list[list[int]]:
        """Skin around rings of points, each of the same number, from below to above."""
        numbers = [[self.point(p) for p in ring] for ring in rings]
        count = len(rings[0])
        for k in range(len(rings) - 1):
            for i in range(count if closed else count - 1):
                j = (i + 1) % count
                self.face([numbers[k][i], numbers[k][j], numbers[k + 1][j], numbers[k + 1][i]],
                          [colors[k], colors[k], colors[k + 1], colors[k + 1]])
        if bottom:
            self.fan(numbers[0][::-1], colors[0])
        if top:
            self.fan(numbers[-1], colors[-1])
        return numbers

    def fan(self, ring: list[int], color) -> None:
        """Closes a ring with as few faces as possible."""
        ring = list(ring)
        while len(ring) > 4:
            self.face(ring[:4], color)
            ring = [ring[0]] + ring[3:]
        self.face(ring, color)

    def normals(self) -> list[np.ndarray]:
        out = []
        for corners, _, _ in self.faces:
            p = [self.points[c] for c in corners]
            n = np.cross(p[2] - p[0], p[3] - p[1]) if len(p) == 4 else np.cross(p[1] - p[0], p[2] - p[0])
            length = np.linalg.norm(n)
            out.append(n / length if length > 1e-12 else UP)
        return out

    def baked(self, sun=(-0.45, -0.35, 0.82), strength: float = 0.42, ground: float = 0.0) -> "Mesh":
        """Light into the colours: brighter from above and from one side, darker near the ground."""
        sun = np.asarray(sun, float) / np.linalg.norm(sun)
        lit = Mesh()
        lit.points = self.points
        low = min(p[2] for p in self.points)
        for (corners, colors, both), normal in zip(self.faces, self.normals()):
            facing = abs(normal @ sun) if both else normal @ sun
            light = 1 - strength + strength * (0.5 + 0.5 * facing) * 1.35
            warm = np.array([1.03, 1.0, 0.94]) if facing > 0.3 else np.array([0.94, 0.98, 1.06])
            out = []
            for corner, color in zip(corners, colors):
                near = 1.0 if ground == 0 else 1 - 0.38 * (1 - smooth(0, ground, self.points[corner][2] - low))
                out.append(np.clip(color * light * warm * near, 0, 1))
            lit.faces.append((corners, out, both))
        return lit

    def welded(self) -> "Mesh":
        """With points that are in the same place made one."""
        seen: dict[tuple, int] = {}
        out = Mesh()
        number = []
        for p in self.points:
            key = tuple(np.rint(p * 512).astype(int))
            if key not in seen:
                seen[key] = out.point(p)
            number.append(seen[key])
        for corners, colors, both in self.faces:
            corners = [number[c] for c in corners]
            keep = [i for i in range(len(corners)) if corners[i] != corners[i - 1]]
            if len(keep) >= 3 and len({corners[i] for i in keep}) == len(keep):
                out.faces.append(([corners[i] for i in keep], [colors[i] for i in keep], both))
        return out


def rotation(x: float, y: float, z: float) -> np.ndarray:
    """About x, then y, then z; in radians."""
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    return (np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
            @ np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]]))


def ring(centre, radius, count: int, turn: float = 0.0, tilt=None, squash: float = 1.0) -> list[np.ndarray]:
    """Points around a centre, against the clock from above; radius may be one for each."""
    radii = np.broadcast_to(np.asarray(radius, float), count)
    out = []
    for i in range(count):
        a = turn + 2 * math.pi * i / count
        p = np.array([math.cos(a) * radii[i], math.sin(a) * radii[i] * squash, 0.0])
        out.append(np.asarray(centre, float) + (p if tilt is None else tilt @ p))
    return out


def blob(size, colors, dice: np.random.Generator, rough: float = 0.18, sides: int = 6, levels=(-0.75, -0.1, 0.62), flat: bool = False) -> Mesh:
    """A lump: rings between two points. Colours from below to above."""
    mesh = Mesh()
    size = np.asarray(size, float)
    low, high = np.asarray(colors[0], float), np.asarray(colors[1], float)
    rings, shades = [], []
    for k, z in enumerate(levels):
        radius = math.sqrt(max(1 - z * z, 0.02))
        rings.append([p * size for p in ring((0, 0, z), radius * dice.uniform(1 - rough, 1 + rough, sides), sides, k * math.pi / sides)])
        shades.append(mix(low, high, (z + 1) / 2))
    numbers = mesh.loft(rings, shades)
    top = mesh.point(np.array([dice.uniform(-.15, .15), dice.uniform(-.15, .15), 1.0]) * size)
    for i in range(sides):
        mesh.face([numbers[-1][i], numbers[-1][(i + 1) % sides], top], [shades[-1], shades[-1], high])
    if not flat:
        bottom = mesh.point(np.array([0, 0, -1.0]) * size)
        for i in range(sides):
            mesh.face([numbers[0][(i + 1) % sides], numbers[0][i], bottom], [shades[0], shades[0], low])
    return mesh


def blade(length: float, width: float, rise: float, droop: float, colors, steps: int = 3, fold: float = 0.0, start: float = 0.0) -> Mesh:
    """A leaf to the east: it rises, bends over and hangs. With a fold it has two halves."""
    mesh = Mesh()
    base, tip = np.asarray(colors[0], float), np.asarray(colors[1], float)
    rows = []
    for k in range(steps + 1):
        t = k / steps
        wide = width * (math.sin(math.pi * min(0.14 + 0.86 * t, 1.0)) if k < steps else 0.0)
        middle = np.array([start + length * t * (1 - 0.18 * t * droop), 0, rise * t - droop * t * t * length * 0.5])
        color = mix(base, tip, t)
        if k == steps:
            rows.append(([mesh.point(middle)], color))
        elif fold:
            rows.append(([mesh.point(middle + [0, -wide / 2, -fold * wide]), mesh.point(middle), mesh.point(middle + [0, wide / 2, -fold * wide])], color))
        else:
            rows.append(([mesh.point(middle + [0, -wide / 2, 0]), mesh.point(middle + [0, wide / 2, 0])], color))
    for (a, ca), (b, cb) in zip(rows, rows[1:]):
        for i in range(len(a) - 1):
            if len(b) == 1:
                mesh.face([a[i], b[0], a[i + 1]], [ca, cb, ca], True)
            else:
                mesh.face([a[i], b[i], b[i + 1], a[i + 1]], [ca, cb, cb, ca], True)
    return mesh
