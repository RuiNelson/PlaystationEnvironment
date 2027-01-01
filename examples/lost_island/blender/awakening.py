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
EYE, DEEP = 0.0332, 0.0012   # and hers,
GROWN = 0.09                 # medium-sized, open almond eyes
SAND = 0.168

# Centerline mouth landmarks in the base `woman` mesh (see head/head.blend):
# upper lip vermilion border, upper lip inner seam, lower lip inner seam, lower lip bottom border.
V_LIP_UP_TOP = 3644
V_LIP_UP_SEAM = 3641
V_LIP_LO_SEAM = 3623
V_LIP_LO_BOT = 3619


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
    """Her features: where a point of the head goes.

    Youthful 18-year-old softly rounded face: soft oval with a slight heart-shaped quality, broad forehead and upper
    cheeks, soft chubby fullness across and beneath the cheeks, smooth tapered jawline to a small short rounded chin,
    straight narrow-bridge nose with a softly rounded tip and discreet nostrils, medium-full closed lips with a modest
    Cupid's bow and slightly fuller lower lip, and medium-sized almond eyes with subtly lifted outer corners."""
    own = np.array(p, float)
    p = own.copy()
    side = np.sign(p[:, 0])
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)

    # ── Nose: small to medium, straight narrow bridge, softly rounded tip, discreet nostrils ──
    bridge = near(q, (0, -0.030, -0.015), (0.015, 0.022, 0.022))
    p[:, 0] *= 1 - 0.14 * bridge
    nose_body = flat(q, (0, -0.036, -0.029), (0.021, 0.022, 0.020))
    # Gently reduce projection and lift tip slightly so the nose is dainty and proportionate.
    p[:, 1] += 0.0028 * near(q, (0, -0.043, -0.032), (0.016, 0.016, 0.016))
    p[:, 1] += 0.0012 * near(q, (0, -0.034, -0.018), (0.012, 0.015, 0.016))
    p[:, 2] += 0.0020 * near(q, (0, -0.041, -0.037), (0.018, 0.020, 0.016))
    p[:, 0] *= 1 - 0.08 * nose_body
    # Discreet nostrils: softly tuck the alae inward and slightly up.
    ala = near(q, (0.0135, -0.031, -0.0375), (0.0085, 0.014, 0.0085))
    p[:, 0] -= side * 0.0019 * ala
    p[:, 2] += 0.0009 * ala

    # ── Lips: cleanly closed, medium-full, lower lip slightly fuller, modest Cupid's bow ──
    # In the base mesh the lip seam lies at z = -0.06735 (upper inner -0.0670, lower inner -0.0677).
    mouth = flat(q, (0, -0.028, -0.0680), (0.032, 0.026, 0.016))
    p[:, 0] *= 1 - 0.06 * mouth
    # Slightly shorter youthful philtrum: lift mouth and corners together evenly (+1.3mm).
    p[:, 2] += 0.0013 * flat(q, (0, -0.028, -0.0680), (0.038, 0.030, 0.020))
    # Bring the inner lip edges gently together so the mouth is completely closed with no gap, corners included.
    seam_band = near(q, (0, -0.028, -0.06735), (0.023, 0.014, 0.0038))
    p[:, 2] -= 0.00075 * seam_band * step(-0.06745, -0.0665, own[:, 2])
    p[:, 2] += 0.00075 * seam_band * step(-0.06725, -0.0683, own[:, 2])
    # Gently lift and fill out the recessed outer mouth corners so her neutral mouth looks soft and relaxed (never frowning).
    corner_soft = near(q, (0.0235, -0.022, -0.0682), (0.013, 0.018, 0.012))
    p[:, 2] += 0.0011 * corner_soft
    p[:, 1] -= 0.0020 * near(q, (0.0245, -0.021, -0.0700), (0.011, 0.016, 0.011))
    # Upper lip: gentle medium fullness and a modestly defined Cupid's bow.
    up_lip = near(q, (0, -0.034, -0.0622), (0.0185, 0.012, 0.0048))
    p[:, 1] -= 0.0014 * up_lip
    cupid_peak = near(q, (0.0052, -0.034, -0.0586), (0.0040, 0.010, 0.0034))
    cupid_dip = near(q, (0, -0.034, -0.0582), (0.0028, 0.010, 0.0032))
    p[:, 2] += 0.00075 * cupid_peak - 0.00045 * cupid_dip
    p[:, 1] -= 0.00065 * cupid_peak
    # Lower lip: slightly fuller than the upper lip, smoothly rounded below the seam.
    lo_lip = near(q, (0, -0.033, -0.0732), (0.0175, 0.013, 0.0056))
    p[:, 1] -= 0.0028 * lo_lip
    p[:, 2] -= 0.0010 * near(q, (0, -0.032, -0.0755), (0.016, 0.012, 0.0052))

    # ── Face contour: soft oval with slight heart shape + youthful 18yo chubby fullness ──
    # Broad, softly contoured forehead and upper cheeks.
    forehead = step(-0.005, 0.045, own[:, 2]) * step(0.098, 0.055, own[:, 2])
    p[:, 0] *= 1 + 0.038 * forehead
    upper_cheek = near(q, (0.052, -0.006, -0.022), (0.029, 0.038, 0.027))
    p[:, 0] += side * 0.0052 * upper_cheek
    p[:, 1] -= 0.0030 * upper_cheek
    # Soft, chubby fullness across and beneath the cheekbones (fills hollows, youthful 18yo roundness).
    mid_cheek = near(q, (0.047, -0.008, -0.048), (0.030, 0.038, 0.029))
    p[:, 0] += side * 0.0086 * mid_cheek
    p[:, 1] -= 0.0052 * mid_cheek
    lower_cheek = near(q, (0.039, -0.013, -0.068), (0.026, 0.033, 0.024))
    p[:, 0] += side * 0.0052 * lower_cheek
    p[:, 1] -= 0.0034 * lower_cheek
    # Smooth, gently tapered jawline without sharp angles, narrowing to a small, short, rounded chin.
    jaw_angle = near(q, (0.052, 0.022, -0.088), (0.020, 0.028, 0.020))
    p[:, 0] -= side * 0.0028 * jaw_angle
    chin_side = flat(q, (0.024, -0.006, -0.104), (0.028, 0.032, 0.018))
    p[:, 0] *= 1 - 0.070 * chin_side
    chin_tip = near(q, (0, -0.018, -0.103), (0.020, 0.024, 0.016))
    p[:, 1] -= 0.0018 * chin_tip
    # Soften deep chin cleft / labiomental crease slightly for youthful softness, and keep chin short & rounded.
    p[:, 1] -= 0.0014 * near(q, (0, -0.023, -0.087), (0.016, 0.016, 0.008))
    p[:, 2] += 0.0032 * near(q, (0, -0.014, -0.111), (0.024, 0.025, 0.013))
    # Youthful soft neck and under-chin transition.
    neck = step(-0.108, -0.148, own[:, 2])
    p[:, 0] *= 1 + 0.050 * neck
    under_chin = near(q, (0, 0.008, -0.118), (0.036, 0.032, 0.016))
    p[:, 1] -= 0.0045 * under_chin
    p[:, 2] -= 0.0018 * under_chin

    # Gently shorter youthful lower face under a softly rounded skull.
    p[:, 2] = np.where(own[:, 2] < -0.020, p[:, 2] + 0.045 * (-0.020 - np.maximum(own[:, 2], -0.118)), p[:, 2])
    skull = step(-0.045, 0.045, own[:, 2])
    p[:, 0] *= 1 + 0.022 * skull * (0.45 + 0.55 * step(0.0, 0.05, q[:, 1]))

    # ── Eyes: medium-sized, almond-shaped, subtly lifted outer corners, gentle lid crease ──
    for s in (-1, 1):
        middle = np.array([OWN * s, 0, 0])
        rel = own - middle
        ex = rel[:, 0] * s  # negative toward nose, positive toward temple
        e = rel * (1 + GROWN)
        # Subtly lift the outer half/corner of the eye for a graceful open almond shape.
        outer_lift = 0.0021 * step(-0.003, 0.013, ex) * near(rel, (0.008 * s, -0.008, 0.0), (0.017, 0.020, 0.015))
        e[:, 2] += outer_lift
        # Gentle almond arch on upper lid, softly fuller open look.
        e[:, 2] += 0.0005 * near(rel, (0.001 * s, -0.010, 0.0055), (0.009, 0.010, 0.0045))
        # Subtle real 3D crease fold along the upper eyelid (~4mm above lash line).
        crease_z = 0.0096 + 0.0016 * step(-0.003, 0.012, ex) - 0.0014 * ((ex - 0.001) / 0.014) ** 2
        crease = np.exp(-((rel[:, 2] - crease_z) / 0.0022) ** 2 - ((ex - 0.001) / 0.0135) ** 2) * step(-0.002, -0.008, rel[:, 1])
        e[:, 1] += 0.0011 * crease
        r = np.linalg.norm((own - middle - [0, -0.003, 0]) / [1.14, 1.25, 1.0], axis=1)
        part = step(0.0420, 0.0185, r)[:, None]
        p = p * (1 - part) + (e + [EYE * s, DEEP, 0]) * part
    return p


def evened(mesh, raw, head, rounds=150):
    """Around the eyes, where one change ends and another begins, each point goes along with its neighbours."""
    edges = np.empty(len(mesh.edges) * 2, int)
    mesh.edges.foreach_get("vertices", edges)
    a, b = edges.reshape(-1, 2).T
    far = np.min([np.linalg.norm((raw - [OWN * s, -0.003, 0]) / [1.14, 1.25, 1.0], axis=1) for s in (-1, 1)], 0)
    free = (step(0.0175, 0.0205, far) * step(0.075, 0.048, far))[:, None]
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


def soft_contours(mesh, p):
    """Smooths the nasal bridge, softens the tip slightly, and removes harsh cheek/nasolabial/mouth-corner creases."""
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    # Smooth bridge & gently rounded tip without flattening its delicate structure.
    p = softened(mesh, p, 0.55 * flat(q, (0, -0.030, -0.016), (0.0140, 0.020, 0.024)), 14)
    p = softened(mesh, p, 0.45 * near(q, (0, -0.040, -0.031), (0.0115, 0.013, 0.010)), 8)
    # Soften alar creases slightly so nostrils look discreet.
    p = softened(mesh, p, 0.35 * near(q, (0.0155, -0.030, -0.037), (0.007, 0.012, 0.008)), 8)
    # Soft youthful cheeks, smooth nasolabial transition, and gentle relaxed mouth corners.
    cheek_smooth = 0.48 * near(q, (0.036, -0.018, -0.052), (0.027, 0.032, 0.028))
    corner_smooth = 0.52 * near(q, (0.024, -0.022, -0.066), (0.009, 0.014, 0.010))
    p = softened(mesh, p, np.clip(cheek_smooth + corner_smooth, 0, 0.65), 12)
    return p


def soft_lids(mesh, p, lids, blink):
    """When a lid closes, the skin above it stretches and its fold softens; when open, the gentle crease stays."""
    stretch = float(step(0.18, 0.95, blink))
    if stretch <= 0.01:
        return p
    for s, (upper, _) in lids.items():
        q = p - [EYE * s, DEEP, 0]
        far = np.linalg.norm(q, axis=1)
        height = np.degrees(np.arctan2(q[:, 2], -q[:, 1]))
        e = (upper - [EYE * s, DEEP, 0]) * [s, 1, 1]
        order = np.argsort(e[:, 0])
        edge = np.interp(q[:, 0] * s, e[order, 0], np.degrees(np.arctan2(e[order, 2], -e[order, 1])))
        above = step(1.5, 7.0, height - edge) * step(88, 62, height) * step(0.0360, 0.0270, far) * step(0.0270, 0.0200, np.abs(q[:, 0])) * (q[:, 1] < 0.002)
        p = softened(mesh, p, above * (0.25 + 0.65 * stretch), int(6 + 44 * stretch))
    return p


def over_eyes(p, extra=0.0):
    """Skin before an eyeball lies cleanly outside it, so the iris never pokes through."""
    for s in (-1, 1):
        q = p - [EYE * s, DEEP, 0]
        far, least = np.linalg.norm(q, axis=1), 0.0120 * (1 + GROWN) * (1.068 + extra)
        front = (q[:, 1] < -0.001) & (far > least * 0.50)
        p = np.where(front[:, None], [EYE * s, DEEP, 0] + q * np.maximum(1, least / np.maximum(far, 1e-6))[:, None], p)
    return p


def lid(p, edges, s, upper=0.0, lower=0.0):
    """Turns the lids about the middle of the eyeball, so that they stay on it: with @p upper at 1 they seal shut,
    and less than 0 opens the eye wider. The skin above goes along less and less."""
    q = p - [EYE * s, DEEP, 0]
    far = np.linalg.norm(q, axis=1)
    height = np.degrees(np.arctan2(q[:, 2], -q[:, 1]))
    x = q[:, 0] * s
    line = lambda edge: (lambda e: np.interp(x, e[:, 0][np.argsort(e[:, 0])], np.degrees(np.arctan2(e[np.argsort(e[:, 0]), 2], -e[np.argsort(e[:, 0]), 1]))))((edge - [EYE * s, DEEP, 0]) * [s, 1, 1])
    top, low = line(edges[0]), line(edges[1])
    within = step(0.0265, 0.0188, far) * (q[:, 1] < 0.004)
    middle = (top + low) / 2
    # Clean overlap when upper=1 so shut eyelids seal completely over the eyeball even as the head turns.
    meet = low - (0.04 + 0.09 * float(step(0.65, 1.0, upper))) * (top - low)
    down = np.where(height > middle, (meet - top) * upper * step(56, 0, height - top), 0)
    up = np.where(height <= middle, (top - low) * lower * step(-34, 0, height - low), 0)
    a = np.radians((down + up) * within)
    y, z = q[:, 1] * np.cos(a) + q[:, 2] * np.sin(a), -q[:, 1] * np.sin(a) + q[:, 2] * np.cos(a)
    return np.stack([q[:, 0], y, z], -1) + [EYE * s, DEEP, 0]


def things(names):
    with bpy.data.libraries.load(os.path.join(HERE, "head", "head.blend")) as (_, wanted):
        wanted.objects = list(names)
    return {o.name.split(".")[0]: o for o in wanted.objects}


def lip_metrics(head):
    """Exact vertical coordinates of the upper lip top, closed seam, and lower lip bottom on the deformed head."""
    up_top = float(head[V_LIP_UP_TOP, 2])
    seam = 0.5 * float(head[V_LIP_UP_SEAM, 2] + head[V_LIP_LO_SEAM, 2])
    lo_bot = float(head[V_LIP_LO_BOT, 2])
    return 0.0218, seam, up_top, lo_bot


HAIR_LINE = ([-0.060, -0.030, 0.000, 0.030, 0.050, 0.062, 0.072], [0.110, 0.080, 0.038, 0.020, 0.006, -0.004, -0.060])


def expression(p, smile=0.0, brows=0.0, knit=0.0):
    """What is added to her calm face: on the finished head's points."""
    p = p.copy()
    q = np.stack([np.abs(p[:, 0]), p[:, 1], p[:, 2]], -1)
    side = np.sign(p[:, 0])
    _, seam, _, _ = lip_metrics(p)
    # Gentle, closed-mouth relieved smile: lifts mouth corners and apples of the cheeks softly.
    corner = near(q, (0.0220, -0.022, seam + 0.0005), (0.013, 0.022, 0.012))
    cheek = near(q, (0.043, -0.012, -0.036), (0.021, 0.030, 0.019))
    p[:, 0] += side * (0.0038 * corner + 0.0012 * cheek) * smile
    p[:, 2] += (0.0048 * corner + 0.0028 * cheek) * smile
    p[:, 1] += (0.0018 * corner - 0.0024 * cheek) * smile
    brow = near(q, (0.032, -0.012, 0.0235), (0.026, 0.024, 0.0110))
    inner = near(q, (0.0125, -0.018, 0.0210), (0.0095, 0.018, 0.0100))
    p[:, 2] += 0.0042 * brow * brows + 0.0020 * inner * knit
    p[:, 0] -= side * 0.0020 * inner * knit
    return p


def turned(p, along, turn=0.0, nod=0.0):
    """The head on its neck: to her left, and back, in degrees; each point as far as it goes along."""
    a, b = np.radians(turn) * along, np.radians(nod) * along
    q = p - [0, 0.085, -0.085]
    x, y = q[:, 0] * np.cos(a) - q[:, 1] * np.sin(a), q[:, 0] * np.sin(a) + q[:, 1] * np.cos(a)
    y, z = y * np.cos(b) + q[:, 2] * np.sin(b), -y * np.sin(b) + q[:, 2] * np.cos(b)
    return np.stack([x, y, z], -1) + [0, 0.085, -0.085]


def posed(fine, raw, blink, under=None):
    """The head's points with the lids so far down, and the edges of the lids."""
    if under is None:
        # Gently lift lower lid as eyes close, while keeping open eyes relaxed and wide.
        under = 0.03 + 0.16 * float(step(0.35, 1.0, blink))
    extra = 0.038 * float(step(0.55, 1.0, blink))
    head = over_eyes(evened(fine.data, raw, soft_contours(fine.data, hers(raw))), extra)
    lids = {side: lid_edges(head, side) for side in (1, -1)}
    for side in (1, -1):
        edges = lids[side]
        moved = lid(head, edges, side, blink, under)
        lids[side] = [lid(edge, edges, side, blink, under) for edge in edges]
        head = over_eyes(moved, extra)
    return over_eyes(soft_lids(fine.data, head, lids, max(blink, 0)), extra), lids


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
        lies = ball * 1.075
        depth = -np.sqrt(np.maximum(lies ** 2 - across ** 2 - height ** 2, (lies * 0.25) ** 2))
        edges.append(np.stack([across, depth, height], -1) * [s, 1, 1] + [EYE * s, DEEP, 0])
    return edges
