"""Bodies with a skeleton. They stand in their first pose at 0, 0, z up, and look to the north (y);
their right hand is to the east. A turn about x swings what hangs down forwards, about y turns it to
the right, and about z swings it to the left; in degrees."""

from __future__ import annotations

import math
import struct

import numpy as np

from pack import place


class Skin:
    def __init__(self, joints: list[tuple[str, str | None, tuple[float, float, float]]], sharp: float = 50) -> None:
        """joints: (name, the one it hangs from, where it turns)"""
        self.names = [j[0] for j in joints]
        self.parents = [self.names.index(j[1]) if j[1] else i for i, j in enumerate(joints)]
        self.pivots = [np.array(j[2], float) for j in joints]
        self.points: list[np.ndarray] = []
        self.owners: list[int] = []
        self.faces: list[tuple[list[int], list[np.ndarray], int, int]] = []
        self.group = 0
        self.sharp = math.cos(math.radians(sharp))

    def point(self, joint: str, at) -> int:
        self.points.append(np.array(at, float))
        self.owners.append(self.names.index(joint))
        return len(self.points) - 1

    def face(self, corners, color, painted: int = 0) -> None:
        """Seen from outside against the clock. One colour, or one for each corner. What is painted on
        something else has a number up to 7: the higher ones cover the lower ones."""
        colors = [np.asarray(c, float) for c in color] if np.ndim(color[0]) else [np.asarray(color, float)] * len(corners)
        keep = [i for i in range(len(corners)) if corners[i] != corners[i - 1]]
        if len(keep) > 2:
            self.faces.append(([corners[i] for i in keep], [colors[i] for i in keep], painted, self.group))

    def both(self, corners, color, painted: int = 0) -> None:
        self.face(corners, color, painted)
        self.face(list(corners)[::-1], color if not np.ndim(color[0]) else list(color)[::-1], painted)

    def part(self) -> None:
        """What follows is not rounded off with what came before."""
        self.group += 1

    def tube(self, rings: list[tuple], closed: bool = True, bottom: bool = False, top: bool = False, first: list[int] | None = None,
             skip=lambda ring, column: False, painted: int = 0) -> list[list[int]]:
        """rings: (joint or one for each point, points, colour or one for each), from below to above; or
        from above to below, which is found out. @p first is a ring that is there already.
        What @p skip says is left out."""
        self.part()
        numbers = [] if first is None else [first]
        shades = []
        for joint, points, color in rings:
            owners = [joint] * len(points) if isinstance(joint, str) else joint
            if not (first is not None and len(shades) == 0):
                numbers.append([self.point(o, p) for o, p in zip(owners, points)])
            shades.append(list(color) if np.ndim(color[0]) else [color] * len(points))
        count = len(numbers[0])
        ends = [np.mean([self.points[n] for n in numbers[k]], 0) for k in (0, -1)]
        a, b = self.points[numbers[0][0]] - ends[0], self.points[numbers[0][1]] - ends[0]
        up = np.cross(a, b) @ (ends[1] - ends[0]) > 0
        for k in range(len(numbers) - 1):
            for i in range(count if closed else count - 1):
                j = (i + 1) % count
                if skip(k, i):
                    continue
                corners = [numbers[k][i], numbers[k][j], numbers[k + 1][j], numbers[k + 1][i]]
                colors = [shades[k][i], shades[k][j], shades[k + 1][j], shades[k + 1][i]]
                self.face(corners if up else corners[::-1], colors if up else colors[::-1], painted)
        for wanted, ring_, shade, turned in ((bottom, numbers[0], shades[0], up), (top, numbers[-1], shades[-1], not up)):
            if wanted:
                order = list(range(count))[::-1] if turned else list(range(count))
                while len(order) > 4:
                    self.face([ring_[i] for i in order[:4]], [shade[i] for i in order[:4]])
                    order = [order[0]] + order[3:]
                self.face([ring_[i] for i in order], [shade[i] for i in order])
        return numbers

    def normals(self) -> list[list[np.ndarray]]:
        flat = []
        for corners, _, _, _ in self.faces:
            p = [self.points[c] for c in corners]
            n = np.cross(p[2] - p[0], p[3] - p[1]) if len(p) == 4 else np.cross(p[1] - p[0], p[2] - p[0])
            flat.append((n / max(np.linalg.norm(n), 1e-12), np.linalg.norm(n)))
        around: dict[tuple, list[int]] = {}
        key = lambda c, group: (group, *np.rint(self.points[c] * 2048).astype(int))
        for f, (corners, _, _, group) in enumerate(self.faces):
            for c in corners:
                around.setdefault(key(c, group), []).append(f)
        out = []
        for f, (corners, _, _, group) in enumerate(self.faces):
            mine = []
            for c in corners:
                n = sum(flat[g][0] * flat[g][1] for g in around[key(c, group)] if flat[g][0] @ flat[f][0] > self.sharp)
                mine.append(n / max(np.linalg.norm(n), 1e-12) if np.ndim(n) else flat[f][0])
            out.append(mine)
        return out

    def pack(self, motions: list[tuple[str, bool, list[tuple]]], scale: float = 1024) -> bytes:
        """motions: (name, whether it repeats, keys of (ticks until the next, (x, y, z) of the first piece, {joint: (x, y, z)}))"""
        used = sorted({c for corners, *_ in self.faces for c in corners}, key=lambda c: (self.owners[c], c))
        number: dict[int, int] = {}
        points, table, shades = b"", b"", b""
        normals = self.normals()
        shade_number: dict[tuple, int] = {}
        counts = []
        at = 0
        # The same point twice in a piece is one.
        for joint in range(len(self.names)):
            seen: dict[tuple, int] = {}
            count = 0
            for c in used:
                if self.owners[c] != joint:
                    continue
                here = place(self.points[c] - self.pivots[joint], scale)
                if here not in seen:
                    seen[here] = at + count
                    points += struct.pack("<hhhh", *here, 0)
                    count += 1
                number[c] = seen[here]
            while count % 3:
                points += points[-8:]
                count += 1
            at += count
            mine = 0
            for (corners, colors, _, _), around in zip(self.faces, normals):
                for c, color, normal in zip(corners, colors, around):
                    if self.owners[c] != joint:
                        continue
                    level = tuple(np.clip(np.rint(np.asarray(color) * 255), 0, 255).astype(int))
                    way = tuple(int(v) for v in np.rint(np.array([normal[0], -normal[2], normal[1]]) * 24))
                    if (joint, level, way) not in shade_number:
                        shade_number[joint, level, way] = len(shade_number)
                        n = np.array(way) / max(np.linalg.norm(way), 1e-9) * 4095
                        shades += struct.pack("<BBBBhhhh", *level, 0, *(int(v) for v in np.rint(n)), 0)
                        mine += 1
            assert count < 256 and mine < 256
            counts.append((count, mine))
        for joint, (count, mine) in enumerate(counts):
            parent = self.parents[joint]
            pivot = place(self.pivots[joint] - (self.pivots[parent] if parent != joint else 0), scale)
            table += struct.pack("<hhhBBBBBB", *pivot, parent, count, mine, 0, 0, 0)
        faces: tuple[list, list] = ([], [])
        for (corners, colors, painted, _), around in zip(self.faces, normals):
            mine = []
            for c, color, normal in zip(corners, colors, around):
                level = tuple(np.clip(np.rint(np.asarray(color) * 255), 0, 255).astype(int))
                way = tuple(int(v) for v in np.rint(np.array([normal[0], -normal[2], normal[1]]) * 24))
                mine.append(shade_number[self.owners[c], level, way])
            order = [0, 1, 3, 2] if len(corners) == 4 else [0, 1, 2, 2]
            own = [mine[i] for i in order]
            faces[len(corners) == 3].append(struct.pack("<8H", *(number[corners[i]] for i in order), own[0] | painted << 13, *own[1:]))
        keys, heads = b"", []
        for _, repeats, poses in motions:
            heads.append((len(poses), repeats, len(keys)))
            for ticks, root, turns in poses:
                base = self.pivots[0] + np.asarray(root, float)
                keys += struct.pack("<hhhh", ticks, *place(base, scale))
                unknown = set(turns) - set(self.names)
                assert not unknown, unknown
                for name in self.names:
                    angle = turns.get(name, (0, 0, 0))
                    keys += struct.pack("<hhh", *(round(v * 4096 / 360) for v in angle))
        assert at <= 720 and len(shade_number) <= 900, (at, len(shade_number))
        sections, offsets, end = [table, points, shades, b"".join(faces[0] + faces[1])], [], 40
        for one in sections:
            one += b"\0" * (-len(one) % 4)
            offsets.append(end)
            end += len(one)
        offsets.append(end)
        base = end + 8 * len(heads)
        everything = np.array([self.points[c] for c in used])
        middle = (everything[:, 2].min() + everything[:, 2].max()) / 2
        radius = float(np.max(np.linalg.norm(everything - [0, 0, middle], axis=1))) * 1.1
        out = struct.pack("<6HHh5I4x", len(self.names), at, len(shade_number), len(faces[0]), len(faces[1]), len(motions), round(radius * scale),
                          round(-middle * scale), *offsets)
        for one in sections:
            out += one + b"\0" * (-len(one) % 4)
        for count, repeats, where in heads:
            out += struct.pack("<HHI", count, repeats, base + where)
        out += keys
        print(f"  {at} points, {len(shade_number)} shades, {len(faces[0])} quads, {len(faces[1])} triangles, {len(motions)} motions")
        return out + b"\0" * (-len(out) % 4)


def oval(centre, wide: float, deep: float, count: int, turn: float = 0.0, front: float = 1.0, back: float = 1.0) -> list[np.ndarray]:
    """A ring that lies flat: against the clock from above, the first point to the east for turn 0."""
    out = []
    for i in range(count):
        a = turn + 2 * math.pi * i / count
        y = math.sin(a) * deep
        out.append(np.asarray(centre, float) + [math.cos(a) * wide, y * (front if y > 0 else back), 0])
    return out
