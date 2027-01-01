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
STATES = {"half": dict(blink=0.58), "shut": dict(blink=1.0), "wide": dict(blink=-0.02), "smile": dict(smile=1.0), "brows": dict(brows=1.0), "knit": dict(knit=1.0), "turn": dict(turn=12.0),
          "nod": dict(nod=9.0)}
LIDS = {"half": 0.58, "shut": 1.0, "wide": -0.02}
CALM = 0.16


def rgb(text):
    return np.array([int(text[i:i + 2], 16) / 255 for i in (0, 2, 4)])


# Calibrated for morning sunlight in portrait.cpp (ambient + sun + camera fill ≈ 1.44, 1.34, 1.22 at peak):
# keeps fair warm peach complexion luminous without blowing out forehead or cheek contours.
SKIN = rgb("b59789")
BLUSH = rgb("b27b73")
LIP_UP, LIP_LO, LIP_SHINE, LIP_SEAM = rgb("9e6263"), rgb("ae7270"), rgb("be8782"), rgb("7c4a4c")
BROW_CORE, BROW_SOFT = rgb("6b5134"), rgb("846746")
LINEN, LINEN_DARK, TRIM = rgb("c8bea8"), rgb("a7997e"), rgb("a4762c")
SAND = rgb("ead090")
PLAIN = np.array([0.40, 0.40, 0.40])  # what a texture is multiplied with: 0.5 is its own colour, and the sun adds to it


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
    lip_info = A.lip_metrics(calm)
    fine.data.vertices.foreach_set("co", calm.astype(np.float32).ravel())
    fine.data.update()
    normals = np.array([v.normal[:] for v in fine.data.vertices])
    net = Net()
    go = lambda name, p, along: A.turned(p, along, **poses[name])

    # ── Skin ──
    shut = whole["shut"][:n]
    lip_w, lip_seam, _, _ = lip_info
    wanted = []
    for f in (tuple(p.vertices) for p in coarse.data.polygons):
        q = shut[list(f)]
        normal = np.cross(q[2] - q[0], q[-1] - q[1]) if len(q) == 4 else np.cross(q[1] - q[0], q[2] - q[0])
        normal = normal / max(np.linalg.norm(normal), 1e-12)
        middle = q.mean(0)
        at_lip_seam = abs(middle[0]) < lip_w + 0.004 and abs(middle[2] - lip_seam) < 0.0045 and middle[1] < -0.016
        lim = 0.58 if at_lip_seam else (0.28 if middle[2] > -0.12 else 0.45)
        if normal[1] < lim and middle[1] < (0.085 if middle[2] > -0.05 else 0.13) and -0.20 < middle[2] < 0.092 and not inside_head(q, middle):
            wanted.append(f)
    wanted = thinned(shut, wanted, lip_info)
    used = sorted({v for f in wanted for v in f})
    number = {v: i for i, v in enumerate(used)}
    p = calm[used]
    nrm = normals[used].copy()
    # Soften extreme downward normals right under the nostrils smoothly so they look discreet with no hard ridge.
    nostril_under = A.near(np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1), (0.0085, -0.032, -0.0385), (0.0085, 0.010, 0.0060))
    down_fade = A.step(-0.20, -0.60, nrm[:, 2])
    nrm[:, 1] -= 0.28 * nostril_under * down_fade
    nrm[:, 2] *= 1 - 0.25 * nostril_under * down_fade
    # Occluded top rim of the lower lip sits under the upper lip and should not catch direct overhead sun.
    lip_rim = A.near(np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1), (0.0, -0.030, lip_seam), (lip_w * 1.05, 0.012, 0.0025))
    nrm[:, 2] *= 1 - 0.85 * lip_rim * A.step(0.15, 0.65, nrm[:, 2])
    nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
    along = lambda pts: A.step(-0.165, -0.095, pts[:, 2])
    at = net.add({name: go(name, whole[name][used], along(p)) for name in whole}, nrm, skin(p, lip_info))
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

    # ── Eyebrows: darker blonde / light brown, fine to medium, mostly straight with subtle outer-third arch ──
    t = np.linspace(0, 1, 9)
    strips = []
    for s in (1, -1):
        x = s * (0.0135 + 0.0390 * t)
        # Mostly straight across inner two-thirds (no inner downturn), gentle arch around t = 0.68, soft tail.
        arch = 0.0017 * np.exp(-((t - 0.68) / 0.25) ** 2) + 0.0004 * t - 0.0024 * np.maximum(t - 0.68, 0) ** 1.65 * 4.2
        z = 0.0210 + arch
        half = 0.0025 * (1 - 0.70 * t ** 2.2) * (0.64 + 0.36 * A.step(0.0, 0.20, t))
        where, look = on_skin(np.tile(x, 4), np.concatenate([z + half, z + half * 0.34, z - half * 0.34, z - half]), 0.00105)
        # Smooth the brow ribbon slightly along its length in each pose so forehead curvature never cracks a quad.
        for name in where:
            w = where[name].reshape(4, 9, 3)
            w[:, 1:-1, 1] = 0.25 * w[:, :-2, 1] + 0.50 * w[:, 1:-1, 1] + 0.25 * w[:, 2:, 1]
            where[name] = w.reshape(-1, 3)
        end_fade = A.step(0.0, 0.16, t) * A.step(1.0, 0.80, t)
        edge_mix = (0.34 * end_fade)[:, None]
        core_mix = (0.88 * (0.52 + 0.48 * end_fade))[:, None]
        edge_col = SKIN * (1 - edge_mix) + BROW_SOFT * edge_mix
        core_col = SKIN * (1 - core_mix) + BROW_CORE * core_mix
        mid_col = SKIN * (1 - core_mix * 0.90) + BROW_SOFT * (core_mix * 0.90)
        color = np.concatenate([edge_col, mid_col, core_col, edge_col])
        strips += grid(9, 4, net.add(where, look, color), s < 0)
    # 28 OT slots keeps brows cleanly over curving forehead quads while staying well behind front hair locks (88 slots).
    net.group(strips, flags=1, nearer=28)

    # ── Lashes: naturally defined, soft dark-brown lashes (not heavy eyeliner) ──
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
                up = (0.68 - 1.48 * float(A.step(0.22, 0.72, blink))) if upper else -0.45
                size = (0.0034 if upper else 0.00075) * (0.24 + 0.88 * u ** 0.85) * np.minimum(1, (1 - u) * 8 + 0.25)
                tip = root + size[:, None] * np.stack([s * (u - 0.22) * 0.85, np.full(count, -0.58), np.full(count, 0.14 + up * 0.72)], -1)
                back = root + [0, 0.0003, 0.0009 * max(blink, 0) if upper else 0]
                row[name] = go(name, np.concatenate([tip, back] if upper else [back, tip]), np.ones(2 * count))
            if upper:
                tip_col = np.tile(rgb("624634"), (count, 1))
                root_col = np.tile(rgb("402a1e"), (count, 1))
                tone = np.concatenate([tip_col, root_col])
            else:
                tone = rgb("a6806e")
            strips += grid(count, 2, net.add(row, (0, -1, 0.2), tone, True), s < 0)
    net.group(strips, flags=1, nearer=7)

    # Subtle safety backing directly behind (+y) the full closed lip seam so no sand pixel ever peeks through.
    x = np.linspace(-lip_w * 0.98, lip_w * 0.98, 9)
    line = lip_seam + 0.0010 * (x / lip_w) ** 2
    where, look = on_skin(np.tile(x, 2), np.concatenate([line + 0.0026, line - 0.0026]), 0.0)
    where = {name: pts + [0.0, 0.0030, 0.0] for name, pts in where.items()}
    net.group(grid(9, 2, net.add(where, look, LIP_SEAM * 0.90, True)), flags=1, nearer=-3)

    hair(net, calm, normals, whole, go)
    collar(net, calm)

    # ── Sand, softly shaded under her hair and shoulders ──
    wide, high = 11, 9
    x, z = np.meshgrid(np.linspace(-0.44, 0.44, wide), np.linspace(0.33, -0.33, high))
    dice = np.random.default_rng(4)
    tone = 1 + dice.normal(0, 0.018, x.shape)
    tone -= 0.36 * np.exp(-(((x - 0.025) / 0.165) ** 2 + ((z + 0.01) / 0.210) ** 2) ** 1.5)
    at = net.add({"calm": np.stack([x, np.full(x.shape, A.SAND + 0.004), z], -1).reshape(-1, 3)}, (0, -1, 0), SAND * tone.reshape(-1, 1), True)
    seen_ = [f for f in grid(wide, high, at) if not (np.abs(x.ravel()[[v - at for v in f]]).max() < 0.170 and z.ravel()[[v - at for v in f]].max() < 0.115)]
    net.group(seen_, flags=2 | 8, nearer=-100)

    # ── Eyes: natural luminous light green, larger harmonious iris with soft limbal ring and upper-lid shadow ──
    spokes, ball = 18, 0.0120 * (1 + A.GROWN)
    white = rgb("f4eee6")
    rim = rgb("435b48")
    iris_out = rgb("588257")
    iris_mid = rgb("7ea869")
    iris_in = rgb("99a366")
    pupil = rgb("131211")
    rings = [
        (0.0, pupil), (0.205, pupil),
        (0.206, iris_in), (0.315, iris_mid), (0.45, iris_out),
        (0.525, rim), (0.585, rim),
        (0.586, white * 0.96), (0.85, white), (1.18, white * 0.87), (1.48, white * 0.72),
    ]
    cap, tone = [], []
    for r_idx, (a, c) in enumerate(rings):
        for k in range(spokes):
            b = 2 * math.pi * k / spokes
            cap.append((ball * math.sin(a) * math.sin(b), -ball * math.cos(a), ball * math.sin(a) * math.cos(b)))
            fiber = 1.0 + (0.065 * math.sin(k * 2.5 + r_idx) if 0.205 < a < 0.53 else 0.0)
            lid_shadow = 1.0 - 0.36 * max(0.0, math.cos(b)) ** 1.15 * min(1.0, a * 1.80)
            bounce = 1.0 + (0.10 * max(0.0, -math.cos(b)) if 0.22 < a < 0.50 else 0.0)
            tone.append(np.clip(c * fiber * lid_shadow * bounce, 0, 1))
    cap = np.array(cap)
    at = net.add({"calm": cap}, cap, np.array(tone), True)
    eye = []
    for r in range(len(rings) - 1):
        if rings[r + 1][0] - rings[r][0] < 0.002:
            continue
        for k in range(spokes):
            a, b = at + r * spokes + k, at + r * spokes + (k + 1) % spokes
            eye.append((a, a + spokes, b + spokes) if r == 0 else (a, a + spokes, b + spokes, b))
    net.group(eye, flags=4, nearer=-3)
    net.eye = (len(net.groups) - 1, at, len(cap))

    # Crisp natural catchlights (sun reflection on upper-left of iris + tiny soft lower-right glint).
    shine = []
    for s in (1, -1):
        for dx, dz, r, col in ((-0.0024, 0.0025, 0.00105, (0.98, 0.99, 0.97)), (0.0021, -0.0023, 0.00048, (0.86, 0.90, 0.85))):
            m = np.array([A.EYE * s + dx, A.DEEP - math.sqrt(ball ** 2 - dx ** 2 - dz ** 2) - 0.00010, dz])
            four = m + np.array([(-r, 0, r), (r, 0, r), (r, 0, -r), (-r, 0, -r)])
            at = net.add({name: go(name, four, np.ones(4)) for name in whole}, (0, -1, 0), col, True)
            shine.append((at, at + 1, at + 2, at + 3))
    net.group(shine, nearer=-2)

    eyes = []
    for s in (1, -1):
        m = np.array([[A.EYE * s, A.DEEP, 0]])
        eyes += [m] + [go(name, m, np.ones(1)) - m for name in ("turn", "nod")]
    return pack.packs([[net.pack(eyes), strands()]])


def skin(p, lip_info):
    """Fair warm peach complexion with faint natural cheek pinkness, gentle eyelid crease,
    natural nose warmth, and smooth vertex-accurate natural-pink lips."""
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    color = np.tile(SKIN, (len(p), 1))

    def over(tint, much):
        nonlocal color
        much = np.clip(much, 0, 1)[:, None]
        color = color * (1 - much) + tint * much

    # Faint natural pinkness across the soft rounded cheeks, and subtle warm variation on the nose.
    over(BLUSH, 0.44 * A.near(q, (0.045, -0.013, -0.036), (0.026, 0.042, 0.022))
         + 0.22 * A.near(q, (0.0, -0.038, -0.030), (0.012, 0.022, 0.013)))
    # Very gentle warm peach-cream highlight on forehead center, nose bridge, and chin tip.
    over(SKIN * 1.045, 0.35 * A.near(q, (0.0, -0.026, 0.044), (0.028, 0.022, 0.020))
         + 0.30 * A.near(q, (0.0, -0.036, -0.018), (0.006, 0.014, 0.016)))

    # Gentle upper eyelid crease following the subtly lifted almond eye contour.
    ex = q[:, 0] - A.EYE
    crease_z = 0.0092 + 0.0017 * A.step(-0.003, 0.012, ex) - 0.0015 * ((ex - 0.001) / 0.014) ** 2
    crease = np.exp(-((q[:, 2] - crease_z) / 0.0027) ** 2 - ((ex - 0.001) / 0.0145) ** 2) * A.step(0.004, -0.006, q[:, 1])
    over(SKIN * 0.83, 0.80 * crease)
    over(SKIN * 0.91, 0.42 * A.near(q, (A.EYE + 0.001, -0.012, -0.0085), (0.014, 0.016, 0.0032)))

    # Warm soft tint under the chin / neck so shadows stay warm peach rather than cool grey.
    over(SKIN * np.array([1.06, 1.00, 0.94]), 0.40 * A.step(-0.095, -0.130, p[:, 2]))

    # Smooth, anti-aliased natural-pink lips anchored to exact deformed lip landmarks.
    lip_w, lip_seam, up_top, lo_bot = lip_info
    up_h = max(up_top - lip_seam, 0.0045)
    lo_h = max(lip_seam - lo_bot, 0.0068)
    u = q[:, 0] / lip_w
    span = np.clip(1.0 - u ** 2, 0.0, 1.0)
    line = lip_seam + 0.0009 * (u ** 2) - 0.0004 * (u ** 4)
    # Modestly defined Cupid's bow tucked cleanly to the vermilion ridge (no bleed onto the philtrum).
    cupid = 0.0011 * np.exp(-((q[:, 0] - 0.0052) / 0.0038) ** 2) - 0.0006 * np.exp(-(q[:, 0] / 0.0030) ** 2)
    upper_border = line + (up_h * 0.72) * (span ** 0.70) + cupid * span
    lower_border = line - (lo_h * 0.92) * (span ** 0.56)
    front_lip = A.step(-0.004, -0.016, p[:, 1]) * A.step(1.06, 0.86, u)
    in_upper = front_lip * A.step(line - 0.0007, line + 0.0007, p[:, 2]) * A.step(upper_border + 0.0010, upper_border - 0.0009, p[:, 2])
    in_lower = front_lip * A.step(line + 0.0007, line - 0.0007, p[:, 2]) * A.step(lower_border - 0.0013, lower_border + 0.0010, p[:, 2])
    over(LIP_UP, in_upper * 0.94)
    over(LIP_LO, in_lower * 0.94)
    # Soft center highlight on the fuller lower lip.
    lo_glow = in_lower * A.near(q, (0.0, -0.034, lip_seam - lo_h * 0.40), (0.0105, 0.012, 0.0038))
    over(LIP_SHINE, lo_glow * 0.65)
    # Delicate closed-lip shadow strictly within the pink lips (never extending as a dark tail outside the corners).
    seam_shade = front_lip * A.step(0.84, 0.55, u) * np.exp(-((p[:, 2] - line) / 0.0014) ** 2)
    over(LIP_SEAM, seam_shade * 0.62)

    # Gentle warm shadow along the forehead hairline where her hair rests over her upper temples.
    hair_shadow = A.step(-0.005, 0.010, p[:, 1] - np.interp(p[:, 2], *A.HAIR_LINE)) * A.step(0.022, 0.062, p[:, 2])
    over(SKIN * np.array([0.85, 0.81, 0.76]), 0.62 * hair_shadow)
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


def hair(net, calm, normals, whole, go):
    """Cohesive sculpted wavy golden-blonde hair volume (unified lighting, organic wavy outline on sand,
    visible darker blonde roots at a slightly off-centre parting) plus delicate loose framing waves that
    partly conceal her upper forehead corners and softly frame her rounded cheeks."""
    part_x = 0.014  # slightly off-centre parting

    # ── 1. Continuous wavy hair volume on each side, meeting seamlessly along the parting ──
    cols, rows_ = 8, 14
    us = np.linspace(0, 1, cols)
    vs = np.linspace(0, 1, rows_)
    for s in (-1, 1):
        sweep = 0.010 if s < 0 else -0.004
        # Inner hairline spine hugs her upper forehead and curves cleanly behind her cheeks/neck.
        inner = through(np.array([
            (part_x, -0.003, 0.080),
            (part_x + s * 0.034 + sweep, -0.009, 0.072),
            (s * 0.075 + sweep * 0.3, 0.006, 0.040),
            (s * 0.086, 0.024, -0.014),
            (s * 0.080, 0.040, -0.076),
            (s * 0.068, 0.056, -0.136),
            (s * 0.076, 0.068, -0.200),
            (s * 0.084, 0.078, -0.258),
        ]), rows_)
        # Organic, softly undulating outer hair outline spreading loosely onto the sand (not a rigid semi-circle).
        outer = through(np.array([
            (part_x, 0.076, 0.114),
            (part_x + s * 0.088 + sweep * 0.4, 0.086, 0.118),
            (s * 0.162, 0.104, 0.082),
            (s * 0.214, 0.122, 0.014),
            (s * 0.218, 0.136, -0.062),
            (s * 0.234, 0.148, -0.136),
            (s * 0.216, 0.156, -0.206),
            (s * 0.236, 0.162, -0.266),
        ]), rows_)
        grid_p = np.zeros((rows_, cols, 3))
        for j, v in enumerate(vs):
            for i, u in enumerate(us):
                base = inner[j] * (1 - u) + outer[j] * u
                # Gentle rounded volume lift across the hair mass.
                arch_y = -0.022 * math.sin(math.pi * u) * (1 - 0.50 * v)
                arch_z = 0.014 * math.sin(math.pi * u) * (1 - v) ** 1.35
                # Flowing loose S-waves rippling smoothly across the whole hair curtain.
                w_env = float(A.step(0.08, 0.38, v)) * (0.28 + 0.72 * u)
                wave_phase = v * 8.4 + u * 4.8 + (1.1 if s > 0 else 0.0)
                wx = s * 0.0115 * math.sin(wave_phase) * w_env
                wy = -0.0085 * math.cos(wave_phase * 1.1 + u * 1.8) * float(A.step(0.06, 0.32, v)) * math.sin(math.pi * (0.10 + 0.80 * u))
                grid_p[j, i] = base + np.array([wx, arch_y + wy, arch_z])
        # Unified, soft forward-tilted macro normals (matching the framing waves!) so the entire head of hair
        # glows as one cohesive golden-blonde volume rather than a dark bowl behind bright ribbons.
        wave_tilt_x = 0.22 * np.cos(vs[:, None] * 8.4 + us[None, :] * 4.8 + (1.1 if s > 0 else 0.0)) * A.step(0.08, 0.35, vs)[:, None]
        nx = s * (0.12 + 0.28 * us[None, :]) + wave_tilt_x
        ny = np.full((rows_, cols), -1.0)
        nz = 0.26 * (1.0 - vs[:, None]) - 0.08 * vs[:, None] + 0.14 * np.sin(vs[:, None] * 8.4 + us[None, :] * 4.8) * A.step(0.10, 0.40, vs)[:, None]
        nrm = np.stack([nx, ny, nz], -1)
        nrm /= np.maximum(np.linalg.norm(nrm, axis=2, keepdims=True), 1e-9)
        # Soft depth shading: gently darker right behind her neck/jaw, sunlit golden across waves & mid-lengths.
        shade = 0.96 + 0.07 * np.sin(vs[:, None] * 8.4 + us[None, :] * 4.8) * A.step(0.10, 0.38, vs)[:, None]
        shade *= 0.82 + 0.20 * A.step(0.0, 0.32, us)[None, :]
        shade *= 1.0 - 0.12 * A.step(0.62, 1.0, vs)[:, None] * (0.4 + 0.6 * us[None, :])
        # Subtle shadow right in the parting crease.
        shade *= 0.89 + 0.11 * A.step(0.0, 0.12, vs)[:, None]
        tone = np.broadcast_to(PLAIN, (rows_, cols, 3)) * shade[:, :, None]
        u_tex = 1.0 + us * 125.0 if s > 0 else 126.0 - us * 125.0
        places = np.stack([np.broadcast_to(u_tex[None, :], (rows_, cols)), np.broadcast_to(vs[:, None] * 127.0, (rows_, cols))], -1)
        pts = grid_p.reshape(-1, 3)
        goes = A.step(0.175, 0.095, np.abs(pts[:, 0])) * A.step(-0.175, -0.055, pts[:, 2]) * A.step(0.125, 0.040, pts[:, 1])
        at = net.add({name: go(name, pts, goes) for name in whole}, nrm.reshape(-1, 3), tone.reshape(-1, 3), places=places.reshape(-1, 2))
        net.group(grid(cols, rows_, at, s < 0), flags=1 | 8 | 16, nearer=-12)

    # ── 2. Soft, feathered loose framing waves draping across her upper forehead corners & cheek outline ──
    # Positioned cleanly in front of the outer cheek edge so they gently partly obscure the face outline
    # without clipping on head turns, while leaving her full rounded cheeks & oval/heart contour clearly visible.
    locks = [
        # Right side (viewer's left): sweeping gently across upper forehead corner and down beside her soft cheek.
        (-1, 14, 0.0175, 22, 1.00, 0.2, [
            (part_x, -0.005, 0.0795),
            (-0.024, -0.016, 0.0685),
            (-0.063, -0.014, 0.0410),
            (-0.082, -0.005, -0.0060),
            (-0.080, 0.003, -0.0580),
            (-0.072, 0.014, -0.1160),
            (-0.082, 0.028, -0.1780),
            (-0.088, 0.044, -0.2440),
        ]),
        # Right side: outer flowing wave adding soft natural layering over the hair volume.
        (-1, 12, 0.0220, 8, 0.96, 1.9, [
            (part_x - 0.003, -0.001, 0.0850),
            (-0.038, -0.005, 0.0790),
            (-0.088, 0.004, 0.0520),
            (-0.110, 0.018, -0.0060),
            (-0.114, 0.032, -0.0700),
            (-0.106, 0.046, -0.1380),
            (-0.118, 0.058, -0.2040),
        ]),
        # Left side (viewer's right): soft framing wave across upper forehead corner, curving softly over left shoulder.
        (1, 14, 0.0175, 22, 1.01, 0.7, [
            (part_x, -0.005, 0.0795),
            (0.044, -0.015, 0.0685),
            (0.073, -0.012, 0.0390),
            (0.084, -0.005, -0.0080),
            (0.081, -0.001, -0.0600),
            (0.072, 0.007, -0.1180),
            (0.076, 0.012, -0.1800),
            (0.084, 0.020, -0.2440),
        ]),
        # Left side: outer flowing wave adding soft natural layering over the hair volume.
        (1, 12, 0.0220, 8, 0.97, 2.4, [
            (part_x + 0.003, -0.001, 0.0850),
            (0.056, -0.005, 0.0790),
            (0.096, 0.004, 0.0500),
            (0.114, 0.018, -0.0080),
            (0.116, 0.032, -0.0720),
            (0.110, 0.046, -0.1380),
            (0.122, 0.058, -0.2040),
        ]),
    ]
    for s, rn, base_w, near_bias, shade_m, phase, ctrl in locks:
        f = np.linspace(0, 1, rn)
        line = through(np.array(ctrl), rn)
        w_env = A.step(0.14, 0.45, f)
        line[:, 0] += s * 0.0095 * np.sin(f * 7.8 + phase) * w_env
        line[:, 1] += 0.0025 * np.cos(f * 7.8 + phase) * w_env
        ahead = np.gradient(line, axis=0)
        ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
        out = np.stack([line[:, 0] * 1.4, np.full(rn, -1.0), np.maximum(line[:, 2], 0) * 1.8], -1)
        out -= ahead * np.sum(out * ahead, 1, keepdims=True)
        out /= np.linalg.norm(out, axis=1, keepdims=True)
        across = np.cross(ahead, out)
        wide = base_w * (0.58 + 0.48 * np.sin(np.pi * np.clip(0.12 + 0.72 * f, 0, 1))) * np.minimum(1, (1 - f) * 2.4 + 0.45)
        high = wide * 0.16
        rows = np.stack([line - across * wide[:, None], line + out * high[:, None], line + across * wide[:, None]], 1)
        # Consistent soft forward macro normals matching the hair volume seamlessly.
        macro = np.stack([line[:, 0] * 1.5, np.full(rn, -1.0), 0.24 * (1 - f) - 0.06 * f], -1)
        macro /= np.linalg.norm(macro, axis=1, keepdims=True)
        look = np.stack([macro - across * 0.28, macro, macro + across * 0.28], 1)
        tone = np.broadcast_to(PLAIN * shade_m * np.array([0.94, 1.0, 0.94])[None, :, None], (rn, 3, 3))
        u_arr = np.array([128.5, 159.5, 190.5]) if s > 0 else np.array([190.5, 159.5, 128.5])
        places = np.stack([np.broadcast_to(u_arr[None, :], (rn, 3)), np.broadcast_to(f[:, None] * 127.0, (rn, 3))], -1)
        pts = rows.reshape(-1, 3)
        goes = A.step(0.165, 0.095, np.abs(pts[:, 0])) * A.step(-0.180, -0.060, pts[:, 2]) * A.step(0.135, 0.055, pts[:, 1])
        at = net.add({name: go(name, pts, goes) for name in whole}, look.reshape(-1, 3), tone.reshape(-1, 3), places=places.reshape(-1, 2))
        net.group(grid(3, rn, at), flags=1 | 8 | 16, nearer=near_bias)

    # ── 3. Clean, delicate thin golden braid tucked softly along her right wave (matches GAME.md) ──
    n = 14
    bf = np.linspace(0, 1, n)
    line = through(np.array([
        (part_x - 0.004, -0.009, 0.0825),
        (-0.032, -0.017, 0.0750),
        (-0.074, -0.012, 0.0450),
        (-0.096, 0.002, -0.0040),
        (-0.102, 0.020, -0.0640),
    ]), n)
    ahead = np.gradient(line, axis=0)
    ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
    out = np.stack([line[:, 0] * 1.4, np.full(n, -1.0), np.maximum(line[:, 2], 0) * 1.6], -1)
    out -= ahead * np.sum(out * ahead, 1, keepdims=True)
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    across = np.cross(ahead, out)
    bw = 0.0048 * (0.68 + 0.32 * A.step(0.0, 0.14, bf)) * (1.0 - 0.62 * A.step(0.66, 1.0, bf))
    rows = np.stack([line - across * bw[:, None], line + out * (bw * 0.45)[:, None], line + across * bw[:, None]], 1)
    look = np.stack([out - across * 0.38, out, out + across * 0.38], 1)
    places = np.stack([np.broadcast_to(192 + np.array([6.0, 31.5, 57.0]), (n, 3)), np.broadcast_to(bf[:, None] * 127, (n, 3))], -1)
    at = net.add({name: go(name, rows.reshape(-1, 3), np.ones(3 * n)) for name in whole}, look.reshape(-1, 3), PLAIN * 0.96, places=places.reshape(-1, 2))
    net.group(grid(3, n, at), flags=1 | 8 | 16, nearer=30)


def strands() -> bytes:
    """256 by 128 points in 16 colours:
    - u = 0..127 (128px): seamless golden-blonde loose-wave volume with darker blonde roots
    - u = 128..191 (64px): feathered wispy framing lock with alpha-keyed (index 0) soft edges and roots
    - u = 192..255 (64px): delicate thin golden braid."""
    dice = np.random.default_rng(1640)
    # Rich, authentic golden-blonde gradient with darker blonde roots (not pale straw, not orange wood).
    tones = [rgb(c) for c in (
        "4f3b1e", "604825", "72562d", "856636", "997740",
        "ad884b", "bf9957", "cfa964", "ddb873", "e8c682",
        "f0d293", "f6dda4", "fae6b6", "fdefc8", "fff6dc",
    )]
    level = np.zeros((128, 256))
    there = np.ones((128, 256), bool)
    y = np.arange(128) / 127.0

    # ── Lanes 0..1 (128px wide): seamless wavy golden-blonde hair mass ──
    u128 = np.arange(128)
    val = np.full((128, 128), 6.5)
    # Gentle undulating wave bands across the continuous volume.
    wave_field = 1.15 * np.sin(y[:, None] * 11.5 + u128[None, :] * 0.16) * A.step(0.10, 0.35, y)[:, None]
    val += wave_field
    for k in range(520):
        at = dice.uniform(0, 128)
        tone = dice.normal(7.8, 1.35)
        sway = 2.8 * np.sin(y * 7.2 + at * 0.14) + dice.uniform(0.3, 1.2) * np.sin(y * dice.uniform(5, 10) + dice.uniform(0, 6.28))
        x = (at + sway * np.minimum(1.0, y * 2.5)) % 128.0
        thick = dice.uniform(0.6, 1.35)
        shine = (1.6 * np.exp(-((y - 0.28) / 0.11) ** 2)
                 + 1.5 * np.exp(-((y - 0.56) / 0.12) ** 2)
                 + 1.1 * np.exp(-((y - 0.82) / 0.12) ** 2))
        for j in range(128):
            a = int(round(x[j] - thick / 2))
            b = int(round(x[j] + thick / 2)) + 1
            for col in range(a, b):
                c = col % 128
                val[j, c] = 0.38 * val[j, c] + 0.62 * (tone + shine[j] * (0.45 + 0.06 * tone))
    # Clearly visible, natural darker blonde roots along the parting and top ~28%.
    val -= 5.4 * A.step(0.30, 0.0, y)[:, None] ** 1.15
    val = 0.22 * np.roll(val, 1, axis=0) + 0.56 * val + 0.22 * np.roll(val, -1, axis=0)
    level[:, 0:128] = val
    there[:, 0:128] = True

    # ── Lane 2 (64px wide): wispy alpha-keyed golden framing wave with darker roots ──
    u64 = np.arange(64)
    fval = np.full((128, 64), 6.8)
    cover = np.zeros((128, 64), bool)
    for k in range(320):
        at = dice.uniform(4, 60)
        tone = dice.normal(8.0, 1.15)
        end = 1.0 if k < 120 else dice.uniform(0.65, 1.02)
        sway = 2.4 * np.sin(y * 6.8) + dice.uniform(0.25, 1.1) * np.sin(y * dice.uniform(4.5, 9.5) + dice.uniform(0, 6.28))
        gather = 1.0 - 0.22 * A.step(0.45, 1.0, y)
        x = 31.5 + (at - 31.5) * gather + sway * np.minimum(1.0, y * 2.8) * 0.60
        thick = dice.uniform(0.55, 1.25)
        shine = 1.65 * np.exp(-((y - 0.27) / 0.11) ** 2) + 1.45 * np.exp(-((y - 0.58) / 0.12) ** 2) + 1.0 * np.exp(-((y - 0.84) / 0.12) ** 2)
        for j in range(128):
            if y[j] > end:
                break
            a = max(int(round(x[j] - thick / 2)), 0)
            b = min(int(round(x[j] + thick / 2)) + 1, 64)
            if b > a:
                nv = tone + shine[j] * (0.45 + 0.06 * tone)
                fval[j, a:b] = np.where(cover[j, a:b], 0.35 * fval[j, a:b] + 0.65 * nv, nv)
                cover[j, a:b] = True
    half_solid = 21.5 - 8.5 * A.step(0.60, 1.0, y)
    inside = np.abs(u64 - 31.5)[None, :] < half_solid[:, None]
    fval -= 5.2 * A.step(0.29, 0.0, y)[:, None] ** 1.15
    fval -= 1.25 * (np.abs(u64 - 31.5) / 32.0)[None, :] ** 2.4
    fval = 0.22 * np.roll(fval, 1, axis=0) + 0.56 * fval + 0.22 * np.roll(fval, -1, axis=0)
    level[:, 128:192] = fval
    edge_ok = (u64 >= 3) & (u64 <= 60)
    there[:, 128:192] = (cover & edge_ok[None, :]) | (inside & (y < 0.92)[:, None])

    # ── Lane 3 (64px wide): solid-cored delicate fine braid (no internal alpha holes to speckle at 320x240) ──
    v, u = np.mgrid[0:128, 0:64]
    x = (u - 31.5) / 32.0
    turn = v / 128.0 * 7.5
    bval, near_ = np.full((128, 64), 4.0), np.full((128, 64), -9.0)
    for k in range(3):
        a = (turn + k / 3.0) * 2 * np.pi
        middle, high = 0.38 * np.sin(a), np.cos(2 * a)
        off = (x - middle) / 0.54
        mine = (np.abs(off) < 1.0) & (high > near_)
        grain = 0.9 * np.sin(u * 2.0 + np.cos(a) * 7)
        bval = np.where(mine, 5.8 + 3.2 * np.sqrt(np.clip(1 - off ** 2, 0, 1)) - 2.6 * np.abs(off) ** 3 + 0.9 * high + grain * 0.3, bval)
        near_ = np.where(mine, high, near_)
    bval -= 4.2 * A.step(0.28, 0.0, v / 127.0)
    level[:, 192:], there[:, 192:] = bval, np.abs(x) < 0.88

    order = np.tile(np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16 - 0.47, (32, 64))
    number = np.where(there, 1 + np.clip(np.rint(level + order * 0.65), 0, 14).astype(int), 0)
    colors = [0] + [int(c[0] * 31 + 0.5) | int(c[1] * 31 + 0.5) << 5 | int(c[2] * 31 + 0.5) << 10 for c in tones]
    four = number.reshape(128, 64, 4)
    words = four[..., 0] | four[..., 1] << 4 | four[..., 2] << 8 | four[..., 3] << 12
    return struct.pack("<4H", 64, 128, 1, 0) + np.array(colors, "<u2").tobytes() + words.astype("<u2").tobytes()


def collar(net, calm):
    """Smooth linen dress neckline with ochre trim resting cleanly over her collarbone and shoulders."""
    wide = 19
    x = np.linspace(-0.210, 0.210, wide)
    top_z = -0.156 + 1.15 * x ** 2
    # Smooth collarbone/chest depth curve (avoids noisy nearest-vertex dips on the sternum).
    base_y = 0.022 + 1.05 * x ** 2
    faces = []
    for rows in (((0.0, TRIM), (0.010, TRIM * 0.92)), ((0.010, LINEN_DARK), (0.032, LINEN), (0.068, LINEN))):
        pts, nrms, cols = [], [], []
        for d, c in rows:
            z = top_z - d
            y = base_y + 0.08 * d + 0.0018 * np.cos(x * 38.0) * (d > 0.012)
            pts.append(np.stack([x, y, z], -1))
            nrm = np.stack([x * 2.2, np.full(wide, -1.0), np.full(wide, 0.28)], -1)
            nrms.append(nrm)
            cols.append(np.tile(c, (wide, 1)))
        faces += grid(wide, len(rows), net.add({"calm": np.concatenate(pts)}, np.concatenate(nrms), np.concatenate(cols)))
    net.group(faces, flags=1, nearer=6)


def thinned(p, faces, lip_info):
    """Fewer faces where she is smooth: there each point takes over its neighbours. Eyes, nose, mouth and
    eyelid creases keep all of theirs."""
    _, lip_seam, _, _ = lip_info
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    far = np.min([
        np.linalg.norm((q - at) / size, axis=1)
        for at, size in (
            ((A.EYE, -0.010, 0.003), (0.0235, 0.04, 0.0180)),
            ((0, -0.03, lip_seam), (0.0285, 0.05, 0.0165)),
            ((0, -0.030, -0.012), (0.0220, 0.05, 0.0320)),
        )
    ], 0)
    beside = {}
    for f in faces:
        for a, b in zip(f, (*f[1:], f[0])):
            beside.setdefault(a, set()).add(b)
            beside.setdefault(b, set()).add(a)
    size = np.where(far < 1, 0, np.clip(0.0074 + 0.0052 * (far - 1), 0, 0.0175))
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
