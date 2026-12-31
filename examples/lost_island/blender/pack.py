"""Writes what the game reads: see engine/include/engine/assets.hpp."""

from __future__ import annotations

import math
import struct

import numpy as np

from mesh import Mesh

QUAD, BOTH, SHADED = 1, 2, 4


def place(point, scale: float) -> tuple[int, int, int]:
    """In the console's axes: x to the east, y down, z to the north."""
    return round(point[0] * scale), round(-point[2] * scale), round(point[1] * scale)


class Palette:
    """All colours of the island, made into 256. The first is the deep sea's."""

    def __init__(self, sea) -> None:
        self.sea = np.asarray(sea, float)
        self.wanted: list[np.ndarray] = []
        self.colors = np.zeros((256, 3))

    def want(self, color) -> None:
        self.wanted.append(np.asarray(color, float))

    def settle(self) -> None:
        # Bright and dark ones are told apart less well than those between: compare square roots.
        colors = np.sqrt(np.clip(np.array(self.wanted), 0, 1))
        rounded, count = np.unique(np.rint(colors * 48) / 48, axis=0, return_counts=True)
        weight = count ** 0.45
        chosen = [rounded[np.argmax(weight)]]
        away = np.sum((rounded - chosen[0]) ** 2, 1)
        while len(chosen) < min(255, len(rounded)):
            chosen.append(rounded[np.argmax(away * weight ** 0.5)])
            away = np.minimum(away, np.sum((rounded - chosen[-1]) ** 2, 1))
        centres = np.array(chosen)
        for _ in range(12):
            nearest = np.argmin(np.sum((rounded[:, None] - centres[None]) ** 2, 2), 1)
            for i in range(len(centres)):
                mine = nearest == i
                if mine.any():
                    centres[i] = np.average(rounded[mine], axis=0, weights=weight[mine])
        self.colors[0] = self.sea
        self.colors[1:1 + len(centres)] = centres ** 2
        self.used = 1 + len(centres)

    def number(self, color, sea: bool = False) -> int:
        color = np.clip(np.asarray(color, float), 0, 1)
        away = np.sum((np.sqrt(self.colors[:self.used]) - np.sqrt(color)) ** 2, 1)
        if not sea:
            away[0] = 9
        return int(np.argmin(away))

    def pack(self) -> bytes:
        levels = np.clip(np.rint(self.colors * 255), 0, 255).astype(int)
        return b"".join(struct.pack("<BBBB", *level, 0) for level in levels)


def model(mesh: Mesh, palette: Palette, solid: float = 0, top: float = 3, sway: int = 0, far: float = 0, gone: float = 0, name: str = "") -> bytes:
    mesh = mesh.welded()
    points = np.array(mesh.points)
    assert len(points) <= 126, f"{name} has {len(points)} points"
    middle = (points[:, 2].min() + points[:, 2].max()) / 2
    radius = float(np.max(np.linalg.norm(points - [0, 0, middle], axis=1)))
    batches: dict[int, list[bytes]] = {}
    for corners, colors, both in mesh.faces:
        numbers = [palette.number(c) for c in colors]
        # The GPU's order goes across: 0 1 3 2.
        order = [0, 1, 3, 2] if len(corners) == 4 else [0, 1, 2, 2]
        kind = (QUAD if len(corners) == 4 else 0) | (BOTH if both else 0) | (SHADED if len(set(numbers)) > 1 else 0)
        batches.setdefault(kind, []).append(struct.pack("<8B", *(corners[i] for i in order), *(numbers[i] for i in order)))
    out = struct.pack("<hHBBBBHHhH", round(-middle * 256), math.ceil(radius * 256), len(points), len(batches), round(solid * 16), sway,
                      round(far * 16), round(gone * 16), round(-top * 256), 0)
    padded = list(points) + [points[-1]] * (-len(points) % 3)
    out += b"".join(struct.pack("<hhhh", *place(p, 256), 0) for p in padded)
    for kind, faces in sorted(batches.items()):
        out += struct.pack("<BBH", kind, 0, len(faces)) + b"".join(faces)
    return out + b"\0" * (-len(out) % 4)


def island(palette: Palette, heights, colors, kinds, things: list[tuple], models: list[bytes]) -> bytes:
    """things: (x, y, z, model, heading in 16ths, size 0 to 3, solid)"""
    cells, chunks = 128, 16
    ground = b"".join(struct.pack("<hBB", max(-32768, min(32767, round(-heights[j, i] * 256))), int(colors[j, i]), int(kinds[j, i]))
                      for j in range(cells + 1) for i in range(cells + 1))
    sorted_things: list[bytes] = []
    order: list[int] = []
    table = b""
    for cz in range(chunks):
        for cx in range(chunks):
            mine = [n for n, t in enumerate(things) if int((t[0] + 256) // 32) == cx and int((t[1] + 256) // 32) == cz]
            mine.sort(key=lambda n: not things[n][6])
            part = heights[cz * 8:cz * 8 + 9, cx * 8:cx * 8 + 9]
            table += struct.pack("<HHHhhH", len(sorted_things), sum(bool(things[n][6]) for n in mine), len(mine),
                                 round(-part.min() * 256), round(-part.max() * 256), 0)
            for n in mine:
                x, y, z, kind, heading, size, _ = things[n]
                order.append(n)
                sorted_things.append(struct.pack("<HHhBB", round((x + 256) * 128), round((y + 256) * 128), round(-z * 256), kind, heading % 16 | size << 6))
    parts = [palette.pack(), ground, table, b"".join(sorted_things)]
    at, offsets = 32, []
    for part in parts:
        offsets.append(at)
        at += len(part)
    where, table = at + 4 * len(models), b""
    for one in models:
        table += struct.pack("<I", where)
        where += len(one)
    head = struct.pack("<8I", *offsets, at, len(things), len(models), 0)
    return head + b"".join(parts) + table + b"".join(models), order
