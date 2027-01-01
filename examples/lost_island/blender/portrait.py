"""Makes PORTRAIT.BIN: Maria Beatriz's detailed face for her awakening, see engine/include/engine/portrait.hpp.

awakening.py has the head and its expressions. Here it becomes polygons with colours, as everybody in the game is made of:
only her hair
has a texture, painted here strand by strand in 16 colours. The sun of the hour shines on all of it when it is drawn."""

from __future__ import annotations

import math
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import awakening as A  # noqa: E402
import pack  # noqa: E402

SCALE = 16384                   # units a metre
STATES = {"half": dict(blink=0.62), "shut": dict(blink=1.0), "wide": dict(blink=0.02), "smile": dict(smile=1.0), "brows": dict(brows=1.0), "knit": dict(knit=1.0), "turn": dict(turn=12.0),
          "nod": dict(nod=9.0)}
LIDS = {"half": 0.62, "shut": 1.0, "wide": 0.02}
CALM = 0.27


def rgb(text):
    return np.array([int(text[i:i + 2], 16) / 255 for i in (0, 2, 4)])


# Those of her model in the game: see beatriz.py.
SKIN, BLUSH, LIP, LIP_LIGHT = rgb("f2c4a0"), rgb("eb9c84"), rgb("b84c4c"), rgb("d8746c")
HAIR, HAIR_DARK, HAIR_LIGHT, ROOTS = rgb("cf9a3c"), rgb("9c682a"), rgb("e6bd60"), rgb("7c522c")
LINEN, LINEN_DARK, TRIM, RUSSET = rgb("efe6d2"), rgb("cbbb9c"), rgb("c08a34"), rgb("a4562e")
SAND = rgb("ead090")
PLAIN = np.array([0.40, 0.40, 0.40])  # what a texture is multiplied with: 0.5 is its own colour, and the sun adds to it
# From so near the morning sun is strong: what is round has to keep its shades.
SKIN, BLUSH, LIP, LIP_LIGHT = (c * 0.80 for c in (SKIN, BLUSH, LIP, LIP_LIGHT))
HAIR, HAIR_DARK, HAIR_LIGHT = (c * 0.84 for c in (HAIR, HAIR_DARK, HAIR_LIGHT))
LINEN, LINEN_DARK = LINEN * 0.84, LINEN_DARK * 0.84


class Net:
    """Points with a colour and a way they look, in all states; and faces in groups."""

    def __init__(self) -> None:
        self.points = {name: [] for name in ("calm", *STATES)}
        self.normals, self.colors, self.places = [], [], []
        self.count = 0
        self.groups = []  # (flags, nearer, faces)

    def add(self, poses, normals, colors, shines=False, places=None) -> int:
        first, n = self.count, len(poses["calm"])
        for name in self.points:
            self.points[name].append(np.asarray(poses.get(name, poses["calm"]), float))
        normals = np.broadcast_to(np.asarray(normals, float), (n, 3))
        self.normals.append(normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9))
        self.colors.append(np.concatenate([np.clip(np.broadcast_to(colors, (n, 3)), 0, 1) * 255, np.full((n, 1), 255 if shines else 0)], 1))
        self.places.append(np.zeros((n, 2)) if places is None else np.asarray(places, float))
        self.count += n
        return first

    def group(self, faces, flags=0, nearer=0) -> None:
        """Corners with the clock, as the camera sees them."""
        self.groups.append((flags, nearer, [f for f in faces if len(f) == 4], [f for f in faces if len(f) == 3]))

    def pack(self, eyes) -> bytes:
        place = lambda p, scale=SCALE: np.rint(np.stack([p[:, 0], -p[:, 2], p[:, 1]], -1) * scale).astype(int)
        points = {name: np.concatenate(parts) for name, parts in self.points.items()}
        base = place(points["calm"])
        assert np.abs(base).max() < 32768, np.abs(base).max()
        fill = -len(base) % 3
        more = lambda v: np.concatenate([v, np.zeros((fill, v.shape[1]), v.dtype)])
        body = more(base)
        data_points = np.concatenate([body, np.zeros((len(body), 1), int)], 1).astype("<i2").tobytes()
        shades = b"".join(struct.pack("<4B4h", *c, *n, 0) for c, n in zip(more(np.rint(np.concatenate(self.colors)).astype(int)), more(place(np.concatenate(self.normals), 4096))))
        on_sheet = np.clip(np.rint(more(np.concatenate(self.places))), 0, [255, 127]).astype(np.uint8).tobytes()
        targets, deltas, first = b"", b"", 0
        for name in STATES:
            change = place(points[name]) - base
            moves = np.flatnonzero(np.abs(change).max(1) > 1)
            targets += struct.pack("<HH", first, len(moves))
            deltas += np.concatenate([moves[:, None], change[moves]], 1).astype("<i2").tobytes()
            first += len(moves)
        groups, faces, at = b"", b"", 0
        for flags, nearer, fours, threes in self.groups:
            groups += struct.pack("<HHHBb", at, len(fours), len(threes), flags, nearer)
            at += len(fours) + len(threes)
            for f in fours:
                faces += struct.pack("<4H", f[0], f[1], f[3], f[2])  # the GPU wants them from side to side
            for f in threes:
                faces += struct.pack("<4H", *f, f[2])
        eye = b"".join(struct.pack("<4h", *place(m)[0], 0) for m in eyes)
        out, offsets = struct.pack("<8H", len(body), len(self.groups), len(STATES), at, *self.eye, 0) + b"\0" * 32, []
        for piece in (data_points, shades, on_sheet, targets, deltas, groups, faces, eye):
            out += b"\0" * (-len(out) % 4)
            offsets.append(len(out))
            out += piece
        out = out[:16] + struct.pack("<8I", *offsets) + out[48:]
        print(f"  {len(body)} points, {sum(len(g[2]) for g in self.groups)} quads, {sum(len(g[3]) for g in self.groups)} triangles, {first} moves, {len(out)} bytes")
        print("  groups:", [(len(g[2]), len(g[3])) for g in self.groups])
        return out


def grid(wide, high, first, turned=False):
    out = []
    for j in range(high - 1):
        for i in range(wide - 1):
            f = (first + j * wide + i, first + j * wide + i + 1, first + (j + 1) * wide + i + 1, first + (j + 1) * wide + i)
            out.append(f[::-1] if turned else f)
    return out


def build() -> bytes:
    got = A.things(["woman_fine", "woman"])
    fine, coarse = got["woman_fine"], got["woman"]
    raw = np.array([v.co[:] for v in fine.data.vertices])
    n = len(coarse.data.vertices)
    known, poses, lids, whole = {}, {}, {}, {}
    for name, state in {"calm": {}, **STATES}.items():
        blink = state.get("blink", CALM)
        if blink not in known:
            known[blink] = A.posed(fine, raw, blink)
        head, lids[name] = known[blink]
        whole[name] = A.expression(head, **{k: v for k, v in state.items() if k in ("smile", "brows", "knit")})
        poses[name] = ({k: v for k, v in state.items() if k in ("turn", "nod")})
    calm = whole["calm"]
    fine.data.vertices.foreach_set("co", calm.astype(np.float32).ravel())
    fine.data.update()
    normals = np.array([v.normal[:] for v in fine.data.vertices])
    net = Net()
    go = lambda name, p, along: A.turned(p, along, **poses[name])

    # ── Skin ──
    shut = whole["shut"][:n]
    wanted = []
    for f in (tuple(p.vertices) for p in coarse.data.polygons):
        q = shut[list(f)]
        normal = np.cross(q[2] - q[0], q[-1] - q[1]) if len(q) == 4 else np.cross(q[1] - q[0], q[2] - q[0])
        normal = normal / max(np.linalg.norm(normal), 1e-12)
        middle = q.mean(0)
        if normal[1] < (0.25 if middle[2] > -0.12 else 0.45) and middle[1] < (0.085 if middle[2] > -0.05 else 0.13) and -0.20 < middle[2] < 0.088 and not inside_head(q, middle):
            wanted.append(f)
    wanted = thinned(shut, wanted)
    used = sorted({v for f in wanted for v in f})
    number = {v: i for i, v in enumerate(used)}
    p = calm[used]
    along = lambda p: A.step(-0.165, -0.095, p[:, 2])
    at = net.add({name: go(name, whole[name][used], along(p)) for name in whole}, normals[used], skin(p))
    faces = []
    for f in wanted:
        a = shut[list(f)][:, [0, 2]]
        area = sum(a[i - 1, 0] * a[i, 1] - a[i, 0] * a[i - 1, 1] for i in range(len(f)))
        f = tuple(at + number[v] for v in f)
        faces.append(f[::-1] if area > 0 else f)
    net.group(faces)

    # What lies on the skin follows the skin that is nearest to it.
    front = np.flatnonzero((calm[:, 1] < 0.09) & (normals[:, 1] < 0.35))

    def on_skin(x, z, above):
        """Points over the skin, in all states, from where they are on the map."""
        near_ = np.array([front[np.argmin((calm[front, 0] - a) ** 2 + (calm[front, 2] - b) ** 2)] for a, b in zip(x, z)])
        off = np.stack([x, calm[near_, 1], z], -1) - calm[near_]
        return {name: go(name, whole[name][near_] + off + normals[near_] * above, along(calm[near_])) for name in whole}, normals[near_]

    # ── Brows ──
    t = np.linspace(0, 1, 9)
    strips = []
    for s in (1, -1):
        x = s * (0.0120 + 0.0420 * t)
        z = 0.0195 + 0.0052 * np.sin(t * 2.45) - 0.0040 * t ** 2.4
        half = 0.0030 * (1 - 0.80 * t ** 2.0) * (0.75 + 0.25 * np.minimum(1, t * 6))
        where, look = on_skin(np.tile(x, 3), np.concatenate([z + half, z, z - half]), 0.0009)
        color = np.concatenate([np.tile(ROOTS * 1.10, (9, 1)), np.tile(ROOTS * 0.86, (9, 1)), np.tile(ROOTS * 1.04, (9, 1))])
        strips += grid(9, 3, net.add(where, look, color), s < 0)
    net.group(strips, nearer=10)

    # ── Lashes: a dark edge on each lid, and the long ones at its outer end ──
    strips, count = [], 12
    for s in (1, -1):
        for upper in (True, False):
            row = {}
            for name in whole:
                blink = LIDS.get(name, CALM)
                edge = lids[name][s][0 if upper else 1]
                k = np.linspace(0, len(edge) - 1, count)
                root = np.stack([np.interp(k, np.arange(len(edge)), edge[:, i]) for i in range(3)], -1)
                u = k / (len(edge) - 1)
                up = (0.80 - 1.60 * float(A.step(0.22, 0.62, blink))) if upper else -0.5
                size = (0.0052 if upper else 0.0011) * (0.30 + 0.85 * u ** 0.8) * np.minimum(1, (1 - u) * 9 + 0.25)
                tip = root + size[:, None] * np.stack([s * (u - 0.30) * 1.00, np.full(count, -0.55), np.full(count, 0.12 + up * 0.75)], -1)
                back = root + [0, 0.0004, 0.0010 * max(blink, 0) if upper else 0]
                row[name] = go(name, np.concatenate([tip, back] if upper else [back, tip]), np.ones(2 * count))
            tone = rgb("3a2217") if upper else rgb("9a6450")
            strips += grid(count, 2, net.add(row, (0, -1, 0.2), tone, True), s < 0)
    net.group(strips, flags=1, nearer=8)

    # Dark between the lips.
    x = np.linspace(-0.021, 0.021, 9)
    line = A.LIPS[1] + 0.0030 * (x / A.LIPS[0]) ** 2
    where, look = on_skin(np.tile(x, 2), np.concatenate([line + 0.0030, line - 0.0030]), -0.0030)
    net.group(grid(9, 2, net.add(where, look, rgb("4a1c1a"), True)), flags=1, nearer=-2)
    hair(net, calm, normals, whole, go, on_skin)
    collar(net, on_skin)

    # ── Sand, darker under her ──
    wide, high = 11, 9
    x, z = np.meshgrid(np.linspace(-0.44, 0.44, wide), np.linspace(0.33, -0.33, high))
    dice = np.random.default_rng(4)
    tone = 1 + dice.normal(0, 0.020, x.shape)
    tone -= 0.40 * np.exp(-(((x - 0.035) / 0.155) ** 2 + ((z + 0.02) / 0.200) ** 2) ** 1.5)
    at = net.add({"calm": np.stack([x, np.full(x.shape, A.SAND + 0.004), z], -1).reshape(-1, 3)}, (0, -1, 0), SAND * tone.reshape(-1, 1), True)
    seen_ = [f for f in grid(wide, high, at) if not (np.abs(x.ravel()[[v - at for v in f]]).max() < 0.170 and z.ravel()[[v - at for v in f]].max() < 0.115)]
    net.group(seen_, flags=2 | 8, nearer=-100)

    # ── Eyes, each around its own middle ──
    spokes, ball = 18, 0.0120 * (1 + A.GROWN)
    white, rim, green, light, pupil = rgb("f6f1e8"), rgb("1f4a30"), rgb("2f8a48"), rgb("7cc868"), rgb("0c0a08")
    rings = [(0.0, pupil), (0.215, pupil), (0.216, green), (0.36, light), (0.475, green), (0.50, rim), (0.545, rim), (0.546, white), (0.85, white), (1.20, white * 0.86), (1.50, white * 0.7)]
    cap, tone = [], []
    for a, c in rings:
        for k in range(spokes):
            b = 2 * math.pi * k / spokes
            cap.append((ball * math.sin(a) * math.sin(b), -ball * math.cos(a), ball * math.sin(a) * math.cos(b)))
            shade = c * (1 - 0.30 * max(0, math.cos(b)) * min(1, a * 1.6))  # under the upper lid
            tone.append(shade)
    cap = np.array(cap)
    at = net.add({"calm": cap}, cap, np.array(tone), True)
    eye = []
    for r in range(len(rings) - 1):
        if rings[r + 1][0] - rings[r][0] < 0.002:
            continue
        for k in range(spokes):
            a, b = at + r * spokes + k, at + r * spokes + (k + 1) % spokes
            eye.append((a, a + spokes, b + spokes) if r == 0 else (a, a + spokes, b + spokes, b))
    net.group(eye, flags=4, nearer=-2)
    net.eye = (len(net.groups) - 1, at, len(cap))
    # The light in them stays where it is.
    shine = []
    for s in (1, -1):
        for dx, dz, r in ((-0.0026, 0.0031, 0.00125), (0.0022, -0.0026, 0.00060)):
            m = np.array([A.EYE * s + dx, A.DEEP - math.sqrt(ball ** 2 - dx ** 2 - dz ** 2) - 0.0002, dz])
            four = m + np.array([(-r, 0, r), (r, 0, r), (r, 0, -r), (-r, 0, -r)])
            at = net.add({name: go(name, four, np.ones(4)) for name in whole}, (0, -1, 0), (1, 1, 1), True)
            shine.append((at, at + 1, at + 2, at + 3))
    net.group(shine, nearer=-1)

    eyes = []
    for s in (1, -1):
        m = np.array([[A.EYE * s, A.DEEP, 0]])
        eyes += [m] + [go(name, m, np.ones(1)) - m for name in ("turn", "nod")]
    return pack.packs([[net.pack(eyes), strands()]])


def skin(p):
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    color = np.tile(SKIN, (len(p), 1))

    def over(tint, much):
        nonlocal color
        much = np.clip(much, 0, 1)[:, None]
        color = color * (1 - much) + tint * much

    over(BLUSH, 0.85 * A.near(q, (0.046, -0.012, -0.036), (0.020, 0.04, 0.016)) + 0.45 * A.near(q, (0, -0.040, -0.030), (0.010, 0.02, 0.010)))
    over(SKIN * 0.86, 0.9 * A.near(q, (A.EYE, -0.012, 0.0115), (0.017, 0.02, 0.0050)))
    half = np.clip(1 - (q[:, 0] / 0.0225) ** 2, 0, 1)
    line = A.LIPS[1] + 0.0030 * (q[:, 0] / A.LIPS[0]) ** 2
    lips = (half > 0) & (p[:, 1] < 0) & (p[:, 2] < line + 0.0088 * half ** 0.66) & (p[:, 2] > line - 0.0106 * half ** 0.60)
    color[lips] = np.where((p[:, 2] > line)[:, None], LIP, LIP_LIGHT)[lips]
    color[lips & (np.abs(p[:, 2] - line) < 0.0012)] = LIP * 0.72
    over(HAIR_DARK, A.step(-0.002, 0.004, p[:, 1] - np.interp(p[:, 2], *A.HAIR_LINE)) * (p[:, 2] > -0.02))
    return color


def through(points, count):
    """A smooth line through some places (Catmull and Rom)."""
    p = np.concatenate([[2 * points[0] - points[1]], points, [2 * points[-1] - points[-2]]])
    out = []
    for t in np.linspace(0, len(points) - 1, count):
        k = min(int(t), len(points) - 2)
        f, (a, b, c, d) = t - k, p[k:k + 4]
        out.append(0.5 * (2 * b + (c - a) * f + (2 * a - 5 * b + 4 * c - d) * f ** 2 + (3 * b - a - 3 * c + d) * f ** 3))
    return np.array(out)


def hair(net, calm, normals, whole, go, on_skin):
    """Seven locks to each side of the parting, each with a ridge and on the one behind it, as on her model in the game."""
    count, rows_ = 7, 11
    f = np.linspace(0, 1, rows_)
    for s in (-1, 1):
        for k in range(count):  # from the back to the front
            back = count - 1 - k
            lay = 0.0125 * back  # how much deeper than the first
            long = s > 0 and back == 0  # the one over her left shoulder
            line = through(np.array([
                (0.019 + s * 0.004, 0.006 + 0.016 * back, 0.0930 + 0.0030 * back - 0.0012 * back ** 2),
                (0.019 + s * (0.034 + 0.003 * back), 0.000 + 0.011 * back, 0.0850 + 0.0050 * back - 0.0006 * back ** 2),
                (s * (0.0790 + 0.0085 * back), 0.008 + lay, 0.0420 + 0.0060 * back),
                (s * (0.0905 + 0.0125 * back), 0.030 + lay, -0.0200),
                (s * (0.0830 + 0.0150 * back), 0.050 + lay, -0.0820),
                (s * ((0.0800 if long else 0.0880) + 0.0170 * back), (0.020 if long else 0.066) + lay, -0.1420 - 0.004 * back),
                (s * ((0.0860 if long else 0.0800) + 0.0190 * back), (0.022 if long else 0.075) + lay, -0.2300 + 0.008 * (back % 3))]), rows_)
            line[:, 0] += s * 0.0090 * np.sin(f * 10.5 + back * 1.9) * np.minimum(1, f * 2.5)
            ahead = np.gradient(line, axis=0)
            ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
            # All of them look up, so that none cuts into the next; the light still sees them as round.
            out = np.stack([line[:, 0] * 2.2, np.full(rows_, -1.0), np.maximum(line[:, 2], 0) * 3.0], -1)
            out -= ahead * np.sum(out * ahead, 1, keepdims=True)
            out /= np.linalg.norm(out, axis=1, keepdims=True)
            across = np.cross(ahead, out)
            wide = (0.0225 + 0.0015 * (back % 2)) * (0.60 + 0.52 * np.sin(np.pi * np.clip(0.10 + 0.72 * f, 0, 1))) * np.minimum(1, (1 - f) * 2.0 + 0.55)
            high = wide * 0.26
            rows = np.stack([line - across * wide[:, None], line - across * wide[:, None] * 0.36 + out * high[:, None], line + across * wide[:, None] * 0.40 + out * high[:, None] * 0.9, line + across * wide[:, None]], 1)
            turn = out + np.stack([line[:, 0] * 5, 0 * f, line[:, 2] * 4], -1)
            look = np.stack([turn - across * 1.1, turn - across * 0.35, turn + across * 0.35, turn + across * 1.1], 1)
            # The texture has the gold; here is only how bright it is, and the shade under the next lock.
            tone = np.broadcast_to((PLAIN * [1.0, 0.90, 1.08, 0.95][(back + (s > 0)) % 4]) * np.array([0.74, 1.0, 1.0, 0.74])[None, :, None], (rows_, 4, 3))
            lane = (back * 2 + (s > 0)) % 3
            across_ = np.array([0.5, 20, 43, 62.5])
            places = np.stack([np.broadcast_to(lane * 64 + (across_ if k % 2 else 63 - across_), (rows_, 4)), np.broadcast_to(f[:, None] * 127, (rows_, 4))], -1)
            points = rows.reshape(-1, 3)
            goes = A.step(0.165, 0.095, np.abs(points[:, 0])) * A.step(-0.180, -0.060, points[:, 2]) * A.step(0.150, 0.070, points[:, 1])
            at = net.add({name: go(name, points, goes) for name in whole}, look.reshape(-1, 3), tone.reshape(-1, 3), places=places.reshape(-1, 2))
            # Each is a layer of its own: a piece of it is never before one of the next lock.
            # Towards her face all but the first lie under the next one, and that part is left out.
            under = 2 if s > 0 else 0
            net.group([(at + j * 4 + i, at + j * 4 + i + 1, at + j * 4 + i + 5, at + j * 4 + i + 4) for j in range(rows_ - 1) for i in range(3) if back == 0 or j < 3 or i != under],
                      flags=1 | 8 | 16, nearer=(34 if back == 0 else 7) - 12 * back)
    # What one sees between them.
    wide, high = 7, 6
    x, z = np.meshgrid(np.linspace(-0.155, 0.155, wide), np.linspace(0.095, -0.200, high))
    x = x * np.where(z > 0, np.sqrt(np.clip(1 - (z / 0.118) ** 2, 0.05, 1)) * 0.92, 0.92)
    at = net.add({"calm": np.stack([x, 0.135 + 0 * x, z], -1).reshape(-1, 3)}, (0, -1, 0), HAIR_DARK * 0.62)
    net.group(grid(wide, high, at), flags=1 | 8, nearer=-88)
    # The thin braid over it, from the parting to behind her right ear: knots that take turns.
    n = 17
    line = through(np.array([(0.012, -0.006, 0.0965), (-0.034, -0.012, 0.0905), (-0.0700, -0.006, 0.0570), (-0.0880, 0.010, 0.0130), (-0.0960, 0.030, -0.0420)]), n)
    ahead = np.gradient(line, axis=0)
    ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
    out = np.stack([line[:, 0] * 2, np.full(n, -1.0), np.maximum(line[:, 2], 0) * 2], -1)
    out -= ahead * np.sum(out * ahead, 1, keepdims=True)
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    across = np.cross(ahead, out)
    rows = np.stack([line - across * 0.0070, line + out * 0.0045, line + across * 0.0070], 1)
    look = np.stack([out - across * 0.8, out, out + across * 0.8], 1)
    places = np.stack([np.broadcast_to(192 + np.array([0.5, 31.5, 62.5]), (n, 3)), np.broadcast_to(np.linspace(0, 127, n)[:, None], (n, 3))], -1)
    at = net.add({name: go(name, rows.reshape(-1, 3), np.ones(3 * n)) for name in whole}, look.reshape(-1, 3), PLAIN * 0.98, places=places.reshape(-1, 2))
    net.group(grid(3, n, at), flags=1 | 8 | 16, nearer=42)


def strands() -> bytes:
    """256 by 128 points in 16 colours, as an Image for the engine: three kinds of lock beside each other, from root to tip,
    and a braid. The first colour is nothing, so that locks end in single strands."""
    dice = np.random.default_rng(1640)
    tones = [rgb(c) for c in ("4e3018", "653f1e", "7c5026", "93632c", "aa7632", "bd8739", "cd9742", "dba74e", "e6b75d", "efc66f", "f5d484", "fae09a", "fdeab2", "fff2c8", "fff8de")]
    level = np.zeros((128, 256))
    there = np.ones((128, 256), bool)
    y = np.arange(128) / 127
    for lane in range(3):
        value = np.full((128, 64), 5.4)
        cover = np.zeros((128, 64), bool)
        # Strand over strand, each with a brightness, a place and a sway of its own; they part towards the tip.
        for k in range(190):
            at, tone, end = dice.uniform(0, 64), dice.normal(7.3, 1.45), 1.0 if k < 60 else dice.uniform(0.60, 1.02)
            sway = 2.6 * np.sin(y * 6.0 + lane * 2.1) + dice.uniform(0.3, 1.5) * np.sin(y * dice.uniform(5, 11) + dice.uniform(0, 6.28))
            together = 1 - 0.30 * A.step(0.35, 1.0, y)
            x = 32 + (at - 32) * together * (0.94 + 0.06 * np.sin(y * 7)) + sway * np.minimum(1, y * 3) * 0.8
            thick = dice.uniform(0.5, 1.5)
            shine = 2.6 * np.exp(-((y - 0.24 - 0.02 * lane) / 0.07) ** 2) + 2.0 * np.exp(-((y - 0.58 + 0.03 * lane) / 0.08) ** 2)
            for j in range(128):
                if y[j] > end:
                    break
                a, b = int(round(x[j] - thick / 2)), int(round(x[j] + thick / 2)) + 1
                a, b = max(a, 0), min(b, 64)
                value[j, a:b] = tone + shine[j] * (0.5 + 0.08 * tone)
                cover[j, a:b] = True
        inside = np.abs(np.arange(64) - 31.5)[None] < 26 - 12 * A.step(0.55, 1.0, y)[:, None]  # no holes in the middle
        value -= 4.6 * A.step(0.16, 0.0, y)[:, None]                                            # dark roots
        value -= 2.2 * (np.abs(np.arange(64) - 31.5) / 32)[None] ** 3
        level[:, lane * 64:lane * 64 + 64] = value
        there[:, lane * 64:lane * 64 + 64] = cover | (inside & (y < 0.90)[:, None])
    v, u = np.mgrid[0:128, 0:64]
    x = (u - 31.5) / 32
    turn = v / 128 * 6.5
    value, near_ = np.zeros((128, 64)), np.full((128, 64), -9.0)
    for k in range(3):
        a = (turn + k / 3) * 2 * np.pi
        middle, high = 0.44 * np.sin(a), np.cos(2 * a)
        off = (x - middle) / 0.50
        mine = (np.abs(off) < 1) & (high > near_)
        grain = 1.5 * np.sin(u * 2.1 + np.cos(a) * 9) + 0.9 * np.sin(u * 3.7 + k)
        value = np.where(mine, 4.2 + 4.0 * np.sqrt(np.clip(1 - off ** 2, 0, 1)) - 5.0 * np.abs(off) ** 4 + 1.2 * high + grain * 0.45, value)
        near_ = np.where(mine, high, near_)
    level[:, 192:], there[:, 192:] = value, near_ > -5
    order = np.tile(np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16 - 0.47, (32, 64))
    number = np.where(there, 1 + np.clip(np.rint(level + order * 0.7), 0, 14).astype(int), 0)
    colors = [0] + [int(c[0] * 31 + 0.5) | int(c[1] * 31 + 0.5) << 5 | int(c[2] * 31 + 0.5) << 10 for c in tones]
    four = number.reshape(128, 64, 4)
    words = four[..., 0] | four[..., 1] << 4 | four[..., 2] << 8 | four[..., 3] << 12
    return struct.pack("<4H", 64, 128, 1, 0) + np.array(colors, "<u2").tobytes() + words.astype("<u2").tobytes()


def collar(net, on_skin):
    wide = 21
    x = np.linspace(-0.205, 0.205, wide)
    top = -0.150 + 1.3 * x ** 2
    faces = []
    for rows in (((0.0, TRIM), (0.011, TRIM * 0.9)), ((0.011, LINEN_DARK), (0.030, LINEN), (0.060, LINEN))):
        where, look = on_skin(np.tile(x, len(rows)), np.concatenate([top - d for d, _ in rows]), 0.0045)
        faces += grid(wide, len(rows), net.add(where, look, np.concatenate([np.tile(c, (wide, 1)) for _, c in rows])))
    net.group(faces, flags=1, nearer=6)


def thinned(p, faces):
    """Fewer faces where she is smooth: there each point takes over its neighbours. Eyes, nose and mouth keep all of theirs."""
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    far = np.min([np.linalg.norm((q - at) / size, axis=1) for at, size in (((A.EYE, -0.010, 0.002), (0.0225, 0.04, 0.0165)), ((0, -0.03, -0.0665), (0.0255, 0.05, 0.0125)), ((0, -0.035, -0.030), (0.0225, 0.05, 0.0190)))], 0)
    beside = {}
    for f in faces:
        for a, b in zip(f, (*f[1:], f[0])):
            beside.setdefault(a, set()).add(b)
            beside.setdefault(b, set()).add(a)
    # The further from them, the larger.
    size = np.where(far < 1, 0, np.clip(0.0066 + 0.0048 * (far - 1), 0, 0.0165))
    to = {}
    for v in sorted(beside, key=lambda v: (round(p[v, 2], 3), p[v, 0])):
        if v in to:
            continue
        to[v] = v
        if size[v] == 0:
            continue
        reach, seen_ = [v], {v}
        while reach:
            for n in beside[reach.pop()]:
                if n not in seen_ and n not in to and size[n] > 0 and np.linalg.norm(p[n] - p[v]) < size[v]:
                    seen_.add(n)
                    to[n] = v
                    reach.append(n)
    out, known = [], set()
    for f in faces:
        g = []
        for v in f:
            if to[v] not in g:
                g.append(to[v])
        if len(g) > 2 and frozenset(g) not in known:
            known.add(frozenset(g))
            out.append(tuple(g))
    # Two triangles side by side are one face with four corners.
    edges = {}
    for i, f in enumerate(out):
        if len(f) == 3:
            for k in range(3):
                edges[(f[k], f[(k + 1) % 3])] = i
    gone, more = set(), []
    for (a, b), i in edges.items():
        j = edges.get((b, a))
        if j is None or i in gone or j in gone or i == j:
            continue
        c, d = next(v for v in out[i] if v not in (a, b)), next(v for v in out[j] if v not in (a, b))
        n1, n2 = np.cross(p[b] - p[a], p[c] - p[a]), np.cross(p[a] - p[b], p[d] - p[b])
        if n1 @ n2 < 0.94 * np.linalg.norm(n1) * np.linalg.norm(n2):
            continue
        corner = lambda m, l, r: (p[l] - p[m]) @ (p[r] - p[m]) / max(np.linalg.norm(p[l] - p[m]) * np.linalg.norm(p[r] - p[m]), 1e-12)
        if min(corner(a, c, d), corner(b, c, d)) < -0.90:
            continue
        gone |= {i, j}
        more.append((a, d, b, c))
    return [f for i, f in enumerate(out) if i not in gone] + more


def inside_head(q, middle) -> bool:
    """The mouth's inside, and what lies behind the lids."""
    for s in (1, -1):
        d = middle - [A.EYE * s, A.DEEP, 0]
        if np.linalg.norm(d) < 0.0120 * (1 + A.GROWN) * 1.06 and d[1] > 0.002:
            return True
    return np.abs(middle[0]) < 0.024 and -0.085 < middle[2] < -0.050 and middle[1] > 0.002


if __name__ == "__main__":
    data = build()
    with open(os.path.join(HERE, "..", "game", "src", "main.cpp")) as file:
        place = int(file.read().split("kPackPlaces[] = {")[1].split(",")[0])
    sectors = struct.unpack_from("<HH", data, 4)[1]
    assert sectors <= place, f"{sectors} sectors, but the large place in main.cpp has only {place}"
    with open(os.path.join(HERE, "..", "assets", "PORTRAIT.BIN"), "wb") as file:
        file.write(data)
    print(f"PORTRAIT.BIN: {len(data)} bytes")
