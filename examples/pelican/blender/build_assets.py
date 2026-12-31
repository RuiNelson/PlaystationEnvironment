"""Makes assets/: run it with

    blender -b --factory-startup -P examples/pelican/blender/build_assets.py -- [textures] [models] [render] [film]

Everything by default. The results are in the repository, so this is only needed after
changing something here.
"""

from __future__ import annotations

import os
import pickle
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True

import numpy as np

import bitstream
import city
import pelican
import textures

ASSETS = os.path.join(HERE, "..", "assets")
WORK = os.environ.get("PELICAN_WORK") or os.path.join(HERE, "..", "..", "..", "build", "pelican-work")
SCALE = 256  #: the console's units in a metre

#: For the game: its own axes are x right, y down, z ahead.
TEXTURE_NAMES = [""] + [f"front{i}" for i in range(8)] + ["cobbles", "paving", "grass", "water", "tiles", "slate", "stone", "plaster", "cobbles_far", "paving_far", "gothic",
                                                         "clock", "glow", "tree", "cloud0", "cloud1", "spokes", "feathers", "eye", "lamp", "wicker", "skyline", "wheel"]


def convert(point) -> tuple[int, int, int]:
    return round(point[0] * SCALE), round(-point[2] * SCALE), round(point[1] * SCALE)


MOST = 84  #: points and shades of one part, which have to fit into the scratchpad


def halves(part: pelican.Part) -> list[pelican.Part]:
    """The part, or as many as it takes to keep each small. They keep their normals."""
    if not hasattr(part, "baked"):
        normals, at = part.normals(), 0
        part.baked = {}
        for face in part.faces:
            part.baked[id(face)] = normals[at:at + len(face.corners)]
            at += len(face.corners)
    if len({tuple(np.rint(np.asarray(part.points[c]) * 1024)) for face in part.faces for c in face.corners}) <= MOST and len(part.faces) <= 60:
        return [part]
    middles = np.array([np.mean([part.points[c] for c in face.corners], 0) for face in part.faces])
    order = np.argsort(middles[:, int(np.argmax(np.ptp(middles, 0)))], kind="stable")
    out = []
    for chosen in (order[:len(order) // 2], order[len(order) // 2:]):
        half = pelican.Part(part.name, part.pivot)
        half.points, half.faces, half.baked = part.points, [part.faces[i] for i in sorted(chosen)], part.baked
        out += halves(half)
    return out


def drop_hidden(parts: dict) -> None:
    """Takes away what nobody can see from any side, however the pedals stand."""
    from mathutils import Vector as V
    from mathutils.bvhtree import BVHTree

    dice = np.random.default_rng(5)
    rays = dice.normal(size=(400, 3))
    rays /= np.linalg.norm(rays, axis=1, keepdims=True)
    rays = rays[rays[:, 2] > -0.15][:90]  # the camera never goes below the street
    seen = {name: set() for name in parts}
    for time in np.linspace(0, 1.22, 5, endpoint=False):
        points, polygons, faces = [], [], []
        for name, rotation, at in pelican.pose(float(time), beak=0.2):
            part = parts[name]
            base = len(points)
            points += [np.asarray(at) + rotation @ np.asarray(p) for p in part.points]
            for number, face in enumerate(part.faces):
                corners = [base + c for c in face.corners]
                faces.append((name, number, corners, face.both))
                if face.texture not in ("wheel", "eye"):
                    polygons.append(corners)
        tree = BVHTree.FromPolygons([V(p) for p in points], polygons)
        for name, number, corners, both in faces:
            if number in seen[name]:
                continue
            p = [points[c] for c in corners]
            middle = sum(p) / len(p)
            normal = np.cross(p[2] - p[0], p[-1] - p[1]) if len(p) == 4 else np.cross(p[1] - p[0], p[2] - p[0])
            length = np.linalg.norm(normal)
            if length < 1e-9:
                continue
            normal = normal / length
            for spot in [middle] + [0.8 * q + 0.2 * middle for q in p]:
                for ray in rays:
                    facing = float(ray @ normal)
                    if both:
                        side = normal if facing > 0 else -normal
                    elif facing <= 0.02:
                        continue
                    else:
                        side = normal
                    if tree.ray_cast(V(spot + side * 0.0015), V(ray), 4)[0] is None:
                        seen[name].add(number)
                        break
                if number in seen[name]:
                    break
    for name, part in parts.items():
        halves(part)  # normals as if all were there
        part.faces = [face for number, face in enumerate(part.faces) if number in seen[name]]


def model(part: pelican.Part, lit: bool, pages: textures.Pages, plain: float, like: pelican.Part | None = None) -> bytes:
    """In the form in which the game uses it; see src/model.hpp."""
    halves(part)
    pivot = np.asarray(part.pivot, float)
    used = sorted({c for face in part.faces for c in face.corners})
    if lit:
        placed = part.points
        reach = max(float(np.linalg.norm(placed[c])) for c in used)
    else:  # the city's are in world coordinates: put the pivot in the middle
        around = like or part  # a simple one is judged by the one it stands for
        points = np.array([around.points[c] for c in sorted({c for face in around.faces for c in face.corners})])
        pivot = (points.min(0) + points.max(0)) / 2
        placed = [p - pivot for p in part.points]
        reach = float(np.linalg.norm(points - pivot, axis=1).max())
    scale = SCALE * 4 if lit else SCALE  # finer for what is seen from near
    corners: dict[tuple, int] = {}
    shades: dict[tuple, int] = {}
    batches: dict[tuple, list[bytes]] = {}
    for face in part.faces:
        count = len(face.corners)
        where, tint = [], []
        colors = [np.array(c, float) * (128 if face.texture else 255) for c in face.colors]
        mine = [np.array(n, float) for n in part.baked[id(face)]]
        # One colour takes the GPU half the time. Small faces, and those nearly of one colour, get by with it.
        corners3 = np.array([placed[c] for c in face.corners])
        size = float(np.linalg.norm(np.cross(corners3[1] - corners3[0], corners3[-1] - corners3[0])))
        same = max(np.ptp([c[k] for c in colors]) for k in range(3)) <= (24 if lit else 30 if "front" in face.texture else 18)
        bent = min(float(n @ mine[0]) for n in mine)
        flat = (same and bent > 0.97) or (lit and size < plain)
        if flat:
            colors = [sum(colors) / count] * count
            middle = sum(mine)
            mine = [middle / max(float(np.linalg.norm(middle)), 1e-6)] * count
        for i, corner in enumerate(face.corners):
            where.append(corners.setdefault(tuple(int(round(k * scale)) for k in (placed[corner][0], -placed[corner][2], placed[corner][1])), len(corners)))
            color = tuple(int(np.clip(round(c / 4) * 4, 0, 255)) for c in colors[i])
            normal = tuple(int(round(k * 4096)) for k in (mine[i][0], -mine[i][2], mine[i][1])) if lit else ()
            tint.append(shades.setdefault((*color, *normal), len(shades)))
        order = [0, 1, 3, 2] if count == 4 else [0, 1, 2, 2]  # as the GPU wants quads
        kind = (count == 4) * 1 | bool(face.both) * 2 | (not flat) * 4 | bool(face.texture) * 8
        data = struct.pack("<8B", *[where[i] for i in order], *[tint[i] for i in order])
        if face.texture:
            _, _, _, w, h, _ = pages.places[face.texture]
            uvs = [(int(np.clip(u * (w - 1) + 0.5, 0, w - 1)), int(np.clip(t * (h - 1) + 0.5, 0, h - 1))) for u, t in face.uvs]
            data += struct.pack("<8B", *[k for i in order for k in uvs[i]])
        batches.setdefault((TEXTURE_NAMES.index(face.texture), kind), []).append(data)
    if lit and len(shades) > MOST:
        raise OverflowError
    assert len(corners) <= MOST and len(shades) <= 255, (part.name, len(corners), len(shades))
    points = list(corners)
    points += [points[-1]] * (-len(points) % 3)
    radius = reach * scale
    layer = {"ground": 1, "canal": 1, "water": 2, "boat": 1}.get(part.name, 0)
    head = struct.pack("<3hH4BHH", *convert(pivot), int(np.ceil(radius)), len(points), len(shades), len(batches), layer, round(getattr(part, "far", 0) * SCALE), getattr(part, "coarse", None) is not None)
    body = b"".join(struct.pack("<3hh", *p, 0) for p in points)
    body += b"".join(struct.pack("<4B", *s[:3], 0) + (struct.pack("<4h", *s[3:], 0) if lit else b"") for s in shades)
    for (texture, kind), faces in sorted(batches.items()):
        body += struct.pack("<BBH", texture, kind, len(faces)) + b"".join(faces)
    return head + body


def write_models(path: str, parts, lit: bool, pages: textures.Pages, plain: float = 0) -> None:
    """Parts one after another. A piece of the rider may be several: they say how many follow."""
    blobs, first = [], []
    for part in parts:
        first.append(len(blobs))
        todo = halves(part)
        while todo:
            one = todo.pop(0)
            try:
                blobs.append(model(one, lit, pages, plain))
                if getattr(one, "coarse", None):
                    blobs.append(model(one.coarse, lit, pages, plain, one))
            except OverflowError:
                middle = len(one.faces) // 2
                for faces in (one.faces[middle:], one.faces[:middle]):
                    half = pelican.Part(one.name, one.pivot)
                    half.points, half.faces, half.baked = one.points, faces, one.baked
                    todo.insert(0, half)
    first.append(len(blobs))
    if lit:
        save(os.path.basename(path).replace(".MDL", ".IDX"), bytes(first))
    offsets, at = [], 4 + 4 * len(blobs)
    for blob in blobs:
        offsets.append(at)
        at += len(blob)
    save(os.path.basename(path), struct.pack(f"<I{len(offsets)}I", len(blobs), *offsets) + b"".join(blobs))


def save(name: str, data: bytes) -> None:
    with open(os.path.join(ASSETS, name), "wb") as out:
        out.write(data)
    print("WROTE", name, len(data))


GLOWING = ("glow", "cloud0", "cloud1")  #: added to what is behind them
PAGES = ((640, 0), (768, 0), (640, 256), (768, 256), (896, 256))  #: where the pages go in VRAM


def write_textures(pages: textures.Pages) -> None:
    """How to find each texture at three sizes, then palettes, then texels. See src/model.hpp."""
    table = b""
    for name in TEXTURE_NAMES:
        found = None
        for level in range(3):
            place = pages.places.get(name if level == 0 else f"{name}/{level}") if name else None
            if place:
                page, x, y, w, h, palette = place
                left, top = PAGES[page]
                mask = (h - 1) << 8 | (w - 1) if w & (w - 1) == 0 and h & (h - 1) == 0 else 0xFFFF
                clut = (480 + palette // 2) << 6 | (palette % 2) * 16
                look = left // 64 | top // 256 << 4 | 1 << 7 | (1 << 5 if name in GLOWING else 0)
                found = struct.pack("<IIHHHBB", (y << 8 | x) * 0x10001, mask * 0x10001, clut, look, level, w - 1, h - 1)
            table += found or b"\0" * 16
    assert len(pages.palettes) <= 64
    palettes = [p.copy() for p in pages.palettes]
    for name in GLOWING:  # the mark that lets a texel shine through
        palette = palettes[pages.places[name][5]]
        palette[palette != 0] |= 0x8000
    data = struct.pack("<HH", len(TEXTURE_NAMES), len(pages.palettes)) + table
    save("TEXTURES.BIN", data + b"".join(p.astype("<u2").tobytes() for p in palettes) + pages.texels.tobytes())


def write_motion() -> None:
    """Five turns of the pedals, sixteen steps each. The wheels, the crank and the jaw turn by themselves."""
    turns, steps = 5, 16
    speed = 4.2
    period = turns * 2.4 * 2 * np.pi * pelican.WHEEL / speed
    straight = [pelican.pose(period * i / (turns * steps), speed, loop=period) for i in range(turns * steps)]
    bent = pelican.pose(0, speed, steer=0.25, loop=period)
    names = [name for name, _, _ in straight[0]]
    swap = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]])

    def packed(pose) -> bytes:
        out = b""
        for _, rotation, at in pose:
            r = np.clip(np.rint(swap @ rotation @ swap.T * 4096), -32768, 32767).astype("<i2")
            p = np.rint(swap @ np.asarray(at) * 8192).astype("<i2")
            out += r.tobytes() + p.tobytes()
        return out

    used = list(dict.fromkeys(names))
    data = struct.pack("<HHI", len(names), len(straight), round(period * 60 * 65536))
    data += bytes(used.index(n) for n in names) + b"\0" * (-len(names) % 4)
    save("MOTION.BIN", data + packed(bent) + b"".join(packed(p) for p in straight))
    print("ORDER", names)


def write_film(name: str, frames: list[str], limit: int) -> None:
    from concurrent.futures import ThreadPoolExecutor

    images = [textures.load(os.path.join(WORK, "film", f)) for f in frames]
    with ThreadPoolExecutor(4) as pool:
        done = list(pool.map(lambda image: bitstream.compress(image[:, :, :3], limit), images))
    print("QUALITY", name, [int.from_bytes(d[4:6], "little") for d in done][::6])
    head = struct.pack(f"<HHI{len(done)}I", images[0].shape[1], images[0].shape[0], len(done), *map(len, done))
    save(name, head + b"".join(done))


def get_textures(again: bool) -> textures.Pages:
    saved = os.path.join(WORK, "textures.pickle")
    if again or not os.path.exists(saved):
        os.makedirs(WORK, exist_ok=True)
        with open(saved, "wb") as out:
            pickle.dump(textures.make(WORK), out)
    with open(saved, "rb") as source:
        return pickle.load(source)


def main() -> None:
    wanted = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    wanted = wanted or ["textures", "models", "render", "film"]
    os.makedirs(ASSETS, exist_ok=True)
    pages = get_textures("textures" in wanted)
    if "textures" in wanted:
        textures.preview(pages, os.path.join(WORK, "textures.png"))
    if "models" in wanted:
        write_textures(pages)
        used = list(dict.fromkeys(name for name, _, _ in pelican.pose(0)))
        for name, detail, plain in (("PELICAN.MDL", 0.75, 0.0012), ("PELICAN2.MDL", 0.45, 0.010)):
            parts = {n: part for n, part in pelican.parts(detail).items() if n in used}
            before = sum(len(part.faces) for part in parts.values())
            drop_hidden(parts)
            print("SEEN", name, sum(len(part.faces) for part in parts.values()), "of", before)
            write_models(name, [parts[n] for n in used], True, pages, plain)
        write_models("CITY.MDL", city.City().build(), False, pages)
        write_motion()
    if "render" in wanted:
        import film

        film.make(os.path.join(WORK, "film"), pages)
    if "film" in wanted:
        import film

        write_film("OPENING.BS", [f"opening{i:03d}.png" for i in range(film.FRAMES)], 7 * 2016)


main()
