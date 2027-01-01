"""The detailed Maria Beatriz of the awakening, lying on the sand and seen from above. Her head comes from Blender's
Human Base Meshes (CC0, see head/head.blend); here it gets her features,
and its lids, brows and mouth learn to move. portrait.py makes the game's model from it.

Metres; the middle between her eyes is at 0, her face looks to -y, z goes to the top of her head, and the sand is at +y."""

from __future__ import annotations

import math
import os

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OWN = 0.0329                 #: how far from the middle the eyes of the head in the file are
EYE, DEEP = 0.0334, 0.0010   # and hers,
GROWN = 0.13                 # which are a little larger
SAND = 0.168


def near(p, at, size):
    """1 at a place, and less and less around it."""
    return np.exp(-np.sum(((p - np.asarray(at)) / np.asarray(size)) ** 2, -1))


def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def flat(p, at, size):
    """As near(), but it stays at 1 for longer."""
    return np.exp(-np.sum(((p - np.asarray(at)) / np.asarray(size)) ** 2, -1) ** 2)


def hers(p):
    """Her features: where a point of the head goes."""
    own = np.array(p, float)
    p = own.copy()
    side = np.sign(p[:, 0])
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    # A small, short nose that turns up a little.
    nose = flat(q, (0, -0.034, -0.030), (0.026, 0.026, 0.026))
    p[:, 0] *= 1 - 0.20 * nose
    p[:, 1] += (np.clip(-0.0215 - p[:, 1], 0, 1) * 0.20) * nose
    p[:, 2] += 0.0036 * near(q, (0, -0.040, -0.040), (0.022, 0.024, 0.020))
    tip = near(q, (0, -0.042, -0.031), (0.012, 0.012, 0.010))
    p[:, 0] += side * 0.0010 * tip * step(0, 0.006, q[:, 0])
    p[:, 1] += 0.0010 * tip
    # The mouth: narrower and full, its corners up.
    lips = near(q, (0, -0.033, -0.0695), (0.026, 0.018, 0.0125))
    p[:, 0] *= 1 - 0.13 * flat(q, (0, -0.028, -0.0700), (0.034, 0.030, 0.017))
    p[:, 2] += (p[:, 2] + 0.0700) * 0.20 * lips
    p[:, 1] -= 0.0018 * lips
    p[:, 2] += 0.0012 * near(q, (0.0225, -0.022, -0.0700), (0.009, 0.014, 0.008))
    # Round cheeks, and below them a small chin.
    cheek = near(q, (0.046, -0.006, -0.040), (0.028, 0.034, 0.028))
    p[:, 0] += side * 0.0048 * cheek
    p[:, 1] -= 0.0034 * cheek
    p[:, 0] *= 1 - 0.03 * flat(q, (0.020, 0.0, -0.104), (0.060, 0.050, 0.030))
    p[:, 1] -= 0.0030 * near(q, (0, -0.022, -0.098), (0.018, 0.020, 0.014))
    # A shorter face under a larger, rounder skull.
    p[:, 2] = np.where(p[:, 2] < -0.018, p[:, 2] + 0.060 * (-0.018 - np.maximum(p[:, 2], -0.118)), p[:, 2])
    skull = step(-0.050, 0.040, p[:, 2])
    p[:, 0] *= 1 + 0.025 * skull * (0.4 + 0.6 * step(0.0, 0.05, q[:, 1]))
    # The eyes, each with its lids as one piece: what was done above ends around them.
    for s in (-1, 1):
        middle = np.array([OWN * s, 0, 0])
        r = np.linalg.norm((own - middle - [0, -0.003, 0]) / [1.12, 1.25, 1.0], axis=1)
        part = step(0.0430, 0.0185, r)[:, None]
        p = p * (1 - part) + ((own - middle) * (1 + GROWN) + [EYE * s, DEEP, 0]) * part
    return p


def evened(mesh, raw, head, rounds=160):
    """Around the eyes, where one change ends and another begins, each point goes along with its neighbours."""
    edges = np.empty(len(mesh.edges) * 2, int)
    mesh.edges.foreach_get("vertices", edges)
    a, b = edges.reshape(-1, 2).T
    far = np.min([np.linalg.norm((raw - [OWN * s, -0.003, 0]) / [1.12, 1.25, 1.0], axis=1) for s in (-1, 1)], 0)
    free = (step(0.0175, 0.0205, far) * step(0.075, 0.050, far))[:, None]
    count = np.maximum(np.bincount(np.concatenate([a, b]), minlength=len(raw)), 1)[:, None]
    way = head - raw
    for _ in range(rounds):
        total = np.stack([np.bincount(a, way[b, i], len(raw)) + np.bincount(b, way[a, i], len(raw)) for i in range(3)], -1)
        way = way * (1 - free) + total / count * free
    return raw + way


def softened(mesh, p, much, rounds):
    """Each point moves towards the middle of its neighbours, as far as @p much says."""
    edges = np.empty(len(mesh.edges) * 2, int)
    mesh.edges.foreach_get("vertices", edges)
    a, b = edges.reshape(-1, 2).T
    count = np.maximum(np.bincount(np.concatenate([a, b]), minlength=len(p)), 1)[:, None]
    for _ in range(rounds):
        total = np.stack([np.bincount(a, p[b, i], len(p)) + np.bincount(b, p[a, i], len(p)) for i in range(3)], -1)
        p = p + (total / count - p) * much[:, None]
    return p


def soft_nose(mesh, p):
    """No edges along its bridge, and a round tip."""
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    p = softened(mesh, p, 0.85 * flat(q, (0, -0.030, -0.016), (0.0150, 0.022, 0.0240)), 26)
    middle, size = np.array([0, -0.0285, -0.0275]), np.array([0.0112, 0.0112, 0.0098])
    way = (p - middle) / size
    far = np.linalg.norm(way, axis=1)
    part = 0.80 * flat(p, middle + [0, -0.008, 0.0005], (0.0125, 0.0120, 0.0105)) * (p[:, 1] < -0.024)
    p = p + (middle + way / np.maximum(far, 1e-6)[:, None] * size - p) * part[:, None]
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    return softened(mesh, p, 0.6 * flat(q, (0, -0.032, -0.0265), (0.0160, 0.020, 0.0130)), 7)


def soft_lids(mesh, p, lids, blink):
    """The skin above a lid that is coming down is stretched, and its fold goes away with that."""
    for s, (upper, _) in lids.items():
        q = p - [EYE * s, DEEP, 0]
        far = np.linalg.norm(q, axis=1)
        height = np.degrees(np.arctan2(q[:, 2], -q[:, 1]))
        e = (upper - [EYE * s, DEEP, 0]) * [s, 1, 1]
        order = np.argsort(e[:, 0])
        edge = np.interp(q[:, 0] * s, e[order, 0], np.degrees(np.arctan2(e[order, 2], -e[order, 1])))
        above = step(1.5, 7.0, height - edge) * step(88, 62, height) * step(0.0360, 0.0270, far) * step(0.0270, 0.0200, np.abs(q[:, 0])) * (q[:, 1] < 0.002)
        p = softened(mesh, p, above * (0.30 + 0.60 * blink), int(8 + 46 * blink))
    return p


def over_eyes(p):
    """Skin before an eyeball lies on it, and not in it."""
    for s in (-1, 1):
        q = p - [EYE * s, DEEP, 0]
        far, least = np.linalg.norm(q, axis=1), 0.0120 * (1 + GROWN) * 1.045
        front = (q[:, 1] < -0.003) & (far > least * 0.55)
        p = np.where(front[:, None], [EYE * s, DEEP, 0] + q * np.maximum(1, least / np.maximum(far, 1e-6))[:, None], p)
    return p


def lid(p, edges, s, upper=0.0, lower=0.0):
    """Turns the lids about the middle of the eyeball, so that they stay on it: with @p upper at 1 they meet, and less than
    0 opens the eye wider. The skin above goes along less and less."""
    q = p - [EYE * s, DEEP, 0]
    far = np.linalg.norm(q, axis=1)
    height = np.degrees(np.arctan2(q[:, 2], -q[:, 1]))
    x = q[:, 0] * s
    line = lambda edge: (lambda e: np.interp(x, e[:, 0][np.argsort(e[:, 0])], np.degrees(np.arctan2(e[:, 2], -e[:, 1]))[np.argsort(e[:, 0])]))((edge - [EYE * s, DEEP, 0]) * [s, 1, 1])
    top, low = line(edges[0]), line(edges[1])
    # Towards the corners the two edges meet, so there the lid moves less and less by itself.
    within = step(0.0262, 0.0190, far) * (q[:, 1] < 0.004)
    middle = (top + low) / 2
    meet = low + 0.07 * (top - low)
    down = np.where(height > middle, (meet - top) * upper * step(58, 0, height - top), 0)
    up = np.where(height <= middle, (top - low) * lower * step(-34, 0, height - low), 0)
    a = np.radians((down + up) * within)
    y, z = q[:, 1] * np.cos(a) + q[:, 2] * np.sin(a), -q[:, 1] * np.sin(a) + q[:, 2] * np.cos(a)
    return np.stack([q[:, 0], y, z], -1) + [EYE * s, DEEP, 0]


def things(names):
    with bpy.data.libraries.load(os.path.join(HERE, "head", "head.blend")) as (_, wanted):
        wanted.objects = list(names)
    return {o.name.split(".")[0]: o for o in wanted.objects}


LIPS = (0.0205, -0.0668)  #: half their width, and the height of their line


HAIR_LINE = ([-0.060, -0.030, 0.000, 0.030, 0.050, 0.062, 0.072], [0.110, 0.080, 0.038, 0.020, 0.006, -0.004, -0.060])


def expression(p, smile=0.0, brows=0.0, knit=0.0):
    """What is added to her calm face: on the finished head's points."""
    p = p.copy()
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    side = np.sign(p[:, 0])
    corner = near(q, (0.0215, -0.022, -0.0665), (0.012, 0.022, 0.012))
    cheek = near(q, (0.040, -0.012, -0.036), (0.018, 0.028, 0.015))
    p[:, 0] += side * (0.0034 * corner + 0.0008 * cheek) * smile
    p[:, 2] += (0.0042 * corner + 0.0026 * cheek) * smile
    p[:, 1] += (0.0016 * corner - 0.0022 * cheek) * smile
    brow = near(q, (0.030, -0.012, 0.0240), (0.026, 0.024, 0.0110))
    inner = near(q, (0.0120, -0.018, 0.0215), (0.0095, 0.018, 0.0100))
    p[:, 2] += 0.0046 * brow * brows + 0.0022 * inner * knit
    p[:, 0] -= side * 0.0022 * inner * knit
    return p


def turned(p, along, turn=0.0, nod=0.0):
    """The head on its neck: to her left, and back, in degrees; each point as far as it goes along."""
    a, b = np.radians(turn) * along, np.radians(nod) * along
    q = p - [0, 0.085, -0.085]
    x, y = q[:, 0] * np.cos(a) - q[:, 1] * np.sin(a), q[:, 0] * np.sin(a) + q[:, 1] * np.cos(a)
    y, z = y * np.cos(b) + q[:, 2] * np.sin(b), -y * np.sin(b) + q[:, 2] * np.cos(b)
    return np.stack([x, y, z], -1) + [0, 0.085, -0.085]


def posed(fine, raw, blink, under=0.10):
    """The head's points with the lids so far down, and the edges of the lids."""
    head = over_eyes(evened(fine.data, raw, soft_nose(fine.data, hers(raw))))
    lids = {side: lid_edges(head, side) for side in (1, -1)}
    for side in (1, -1):
        edges = lids[side]
        moved = lid(head, edges, side, blink, under)
        lids[side] = [lid(edge, edges, side, blink, under) for edge in edges]
        head = over_eyes(moved)
    return over_eyes(soft_lids(fine.data, head, lids, max(blink, 0))), lids


def lid_edges(head, s, count=31):
    """The upper and the lower edge of an eye's opening, from the nose outwards. All around the opening, the skin that comes
    nearest to its middle is its edge; clean curves are laid through that, which meet in the corners."""
    p = (head - [EYE * s, DEEP, 0]) * [s, 1, 1]
    ball = 0.0120 * (1 + GROWN)
    far = np.linalg.norm(p, axis=1)
    near_ = np.flatnonzero((p[:, 1] < -0.001) & (far > ball * 1.02) & (far < ball * 1.75) & (np.abs(p[:, 0]) < ball * 1.5) & (np.abs(p[:, 2]) < ball))
    x, z = p[near_, 0], p[near_, 2]
    around, out = np.arctan2(z, x), np.hypot(x, z)
    angles = np.linspace(-math.pi, math.pi, 73)[:-1]
    rim = []
    for a in angles:
        k = np.abs((around - a + math.pi) % (2 * math.pi) - math.pi) < 0.085
        rim.append(out[k].min() if k.any() else np.nan)
    rim = np.array(rim)
    known = ~np.isnan(rim)
    rim = np.interp(angles, angles[known], rim[known], period=2 * math.pi)
    rim = (np.roll(rim, 1) + 2 * rim + np.roll(rim, -1)) / 4
    rx, rz = rim * np.cos(angles), rim * np.sin(angles)
    inner, outer = np.argmin(rx), np.argmax(rx)
    a, b = np.array([rx[inner], rz[inner]]), np.array([rx[outer], rz[outer]])
    e = np.clip((rx - a[0]) / (b[0] - a[0]) * 2 - 1, -1, 1)
    line = a[1] + (b[1] - a[1]) * (e + 1) / 2
    edges = []
    for sign in (1, -1):
        mine = ((rz - line) * sign > 0) & (np.abs(e) < 0.96)
        shapes = np.stack([(1 - e ** 2) ** 0.72, e * (1 - e ** 2), (1 - e ** 2) ** 2], -1)
        much = np.linalg.lstsq(shapes[mine], (rz - line)[mine], rcond=None)[0]
        t = -np.cos(np.linspace(0, math.pi, count))
        height = a[1] + (b[1] - a[1]) * (t + 1) / 2 + np.stack([(1 - t ** 2) ** 0.72, t * (1 - t ** 2), (1 - t ** 2) ** 2], -1) @ much
        across = a[0] + (b[0] - a[0]) * (t + 1) / 2
        lies = ball * 1.07
        depth = -np.sqrt(np.maximum(lies ** 2 - across ** 2 - height ** 2, (lies * 0.25) ** 2))
        edges.append(np.stack([across, depth, height], -1) * [s, 1, 1] + [EYE * s, DEEP, 0])
    return edges
