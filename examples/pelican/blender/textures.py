"""The textures: house fronts, a tree and other things modelled and rendered with
Cycles, as PlayStation artists did it, and surfaces made of noise.

Everything ends up in 256x256 pages of 8 bits a texel, each picture with a palette of
its own. Colour 0 of a palette is transparent.
"""

from __future__ import annotations

import math
import os
import random

import bpy
import numpy as np

# ── Scene helpers ────────────────────────────────────────────────────────────


def clear() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    preferences = bpy.context.preferences.addons["cycles"].preferences
    try:
        preferences.compute_device_type = "METAL"
        preferences.get_devices()
        for device in preferences.devices:
            device.use = True
        scene.cycles.device = "GPU"
    except TypeError:
        pass  # another system: the processor does it
    scene.cycles.samples = 64
    scene.cycles.use_denoising = True
    scene.view_settings.view_transform = "Standard"
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"


def material(name: str, color, rough=0.8, noise=0.0, scale=8.0, emit=0.0, brick=None):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    shader = nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (*color, 1)
    shader.inputs["Roughness"].default_value = rough
    if emit:
        shader.inputs["Emission Color"].default_value = (*color, 1)
        shader.inputs["Emission Strength"].default_value = emit
    if brick or noise:
        where = nodes.new("ShaderNodeTexCoord")
        if brick:
            pattern = nodes.new("ShaderNodeTexBrick")
            pattern.inputs["Color1"].default_value = (*color, 1)
            pattern.inputs["Color2"].default_value = (*[c * 0.72 for c in color], 1)
            pattern.inputs["Mortar"].default_value = (*brick, 1)
            pattern.inputs["Scale"].default_value = 1.6
            pattern.inputs["Mortar Size"].default_value = 0.012
            turn = nodes.new("ShaderNodeMapping")
            turn.inputs["Rotation"].default_value = (math.pi / 2, 0, 0)
            links.new(where.outputs["Object"], turn.inputs["Vector"])
            links.new(turn.outputs["Vector"], pattern.inputs["Vector"])
            source = pattern.outputs["Color"]
        else:
            pattern = nodes.new("ShaderNodeTexNoise")
            pattern.inputs["Scale"].default_value = scale
            pattern.inputs["Detail"].default_value = 6
            links.new(where.outputs["Object"], pattern.inputs["Vector"])
            ramp = nodes.new("ShaderNodeMixRGB")
            ramp.inputs[1].default_value = (*[c * (1 - noise) for c in color], 1)
            ramp.inputs[2].default_value = (*[min(1, c * (1 + noise)) for c in color], 1)
            links.new(pattern.outputs[0], ramp.inputs[0])
            source = ramp.outputs[0]
        links.new(source, shader.inputs["Base Color"])
    return mat


def box(x0, x1, y0, y1, z0, z1, mat):
    bpy.ops.mesh.primitive_cube_add(size=1, location=((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))
    thing = bpy.context.object
    thing.scale = (x1 - x0, y1 - y0, z1 - z0)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    thing.data.materials.append(mat)
    return thing


def ball(at, radius, mat, squash=1.0):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=radius, location=at)
    thing = bpy.context.object
    thing.scale.z = squash
    thing.data.materials.append(mat)
    return thing


def daylight(strength=3.2, sky=(0.55, 0.68, 0.9), fill=0.9, towards=None) -> None:
    sun = bpy.data.lights.new("sun", "SUN")
    sun.energy = strength
    sun.angle = 0.02
    sun.color = (1, 0.94, 0.82)
    lamp = bpy.data.objects.new("sun", sun)
    lamp.rotation_euler = (math.radians(48), 0, math.radians(-38))
    if towards is not None:
        from mathutils import Vector

        lamp.rotation_euler = Vector(towards).to_track_quat("Z", "Y").to_euler()
    bpy.context.collection.objects.link(lamp)
    world = bpy.data.worlds.new("sky")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (*sky, 1)
    world.node_tree.nodes["Background"].inputs[1].default_value = fill
    bpy.context.scene.world = world


def shoot(path: str, x: float, z: float, width: float, height: float, pixels, transparent=False) -> np.ndarray:
    """Renders what lies between x and x + width, z and z + height, seen along +y."""
    scene = bpy.context.scene
    camera = bpy.data.cameras.new("camera")
    camera.type = "ORTHO"
    camera.ortho_scale = max(width, height)
    eye = bpy.data.objects.new("camera", camera)
    eye.location = (x + width / 2, -20, z + height / 2)
    eye.rotation_euler = (math.pi / 2, 0, 0)
    bpy.context.collection.objects.link(eye)
    scene.camera = eye
    scale = 4 * max(pixels[0] / width, pixels[1] / height)
    scene.render.resolution_x, scene.render.resolution_y = round(width * scale), round(height * scale)
    scene.render.film_transparent = transparent
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    return resized(load(path), *pixels)


def resized(image: np.ndarray, width: int, height: int) -> np.ndarray:
    """Every texel the mean of what it covers."""
    alpha = image[..., 3:4]
    work = np.concatenate([image[..., :3] * alpha, alpha], 2)
    for axis, count in ((0, height), (1, width)):
        size = work.shape[axis]
        total = np.concatenate([np.zeros_like(work.take([0], axis)), np.cumsum(work, axis, dtype=np.float64)], axis)
        at = np.arange(count + 1) * size / count
        low = np.minimum(at.astype(int), size - 1)
        part = (at - low).reshape([-1 if i == axis else 1 for i in range(3)])
        edges = total.take(low, axis) * (1 - part) + total.take(low + 1, axis) * part
        work = np.diff(edges, axis=axis) * count / size
    work[..., :3] /= np.maximum(work[..., 3:4], 1e-6)
    return work


def load(path: str) -> np.ndarray:
    """Rows from the top, RGBA from 0 to 1 as they are to be shown."""
    image = bpy.data.images.load(path, check_existing=False)
    image.colorspace_settings.name = "Non-Color"
    pixels = np.empty(image.size[0] * image.size[1] * 4, np.float32)
    image.pixels.foreach_get(pixels)
    result = pixels.reshape(image.size[1], image.size[0], 4)[::-1].copy()
    bpy.data.images.remove(image)
    return result


def halve(image: np.ndarray) -> np.ndarray:
    h, w = image.shape[0] // 2 * 2, image.shape[1] // 2 * 2
    image = image[:h, :w]
    alpha = image[..., 3:4]
    premultiplied = np.concatenate([image[..., :3] * alpha, alpha], 2)
    small = premultiplied.reshape(h // 2, 2, w // 2, 2, 4).mean((1, 3))
    small[..., :3] /= np.maximum(small[..., 3:4], 1e-6)
    return small


# ── House fronts ─────────────────────────────────────────────────────────────

WIDTH, HEIGHT = 7.0, 9.0

#: wall colour, brick mortar or None, shutters or None, frames, flowers, shop awning or None, arched
FRONTS = [
    ((0.80, 0.52, 0.22), None, (0.10, 0.25, 0.17), (0.92, 0.90, 0.84), True, None, False),
    ((0.42, 0.13, 0.08), (0.55, 0.50, 0.44), None, (0.95, 0.94, 0.90), False, (0.60, 0.07, 0.07), False),
    ((0.72, 0.68, 0.58), None, (0.12, 0.22, 0.42), (0.95, 0.95, 0.92), True, None, True),
    ((0.68, 0.27, 0.18), None, (0.30, 0.36, 0.30), (0.93, 0.90, 0.82), True, (0.08, 0.28, 0.16), False),
    ((0.33, 0.46, 0.50), None, None, (0.96, 0.96, 0.94), False, None, True),
    ((0.50, 0.25, 0.13), (0.62, 0.57, 0.50), (0.07, 0.16, 0.10), (0.94, 0.92, 0.86), True, None, False),
    ((0.84, 0.70, 0.44), None, None, (0.42, 0.26, 0.14), True, (0.72, 0.42, 0.05), True),
    ((0.76, 0.48, 0.44), None, (0.92, 0.90, 0.86), (0.95, 0.94, 0.90), False, None, False),
]


def front(index: int, folder: str) -> np.ndarray:
    wall, mortar, shutters, frames, flowers, awning, arched = FRONTS[index]
    dice = random.Random(index)
    clear()
    daylight()
    walls = material("wall", wall, noise=0.10, scale=3, brick=mortar)
    trim = material("trim", (0.80, 0.77, 0.70), noise=0.06)
    frame = material("frame", frames, 0.4)
    glass = material("glass", (0.05, 0.08, 0.12), 0.05)
    curtain = material("curtain", (0.75, 0.72, 0.66))
    wood = material("wood", (0.20, 0.09, 0.04), 0.5, noise=0.2, scale=12)
    leaf = material("leaf", (0.07, 0.22, 0.05))
    petals = [material("petal", c) for c in ((0.75, 0.04, 0.06), (0.85, 0.25, 0.40), (0.90, 0.75, 0.15))]
    shutter = material("shutter", shutters, 0.6) if shutters else None

    columns = 3 if index % 3 != 1 else 2
    holes = []  # x0, x1, z0, z1, kind
    for storey, (low, tall) in enumerate(((0.0, 2.45), (3.85, 1.75), (6.75, 1.45))):
        for column in range(columns):
            middle = WIDTH * (column + 0.5) / columns
            half = 0.5 if columns == 3 else 0.72
            if storey == 0:
                door = column == index % columns
                if awning and not door:
                    holes.append((middle - 0.95, middle + 0.95, 0.55, 2.55, "shop"))
                else:
                    holes.append((middle - half, middle + half, 0.12 if door else 0.95, 2.55, "door" if door else "window"))
            else:
                holes.append((middle - half, middle + half, low, low + tall, "window"))

    xs = sorted({0.0, WIDTH, *[h[0] for h in holes], *[h[1] for h in holes]})
    zs = sorted({0.0, HEIGHT, *[h[2] for h in holes], *[h[3] for h in holes]})
    for x0, x1 in zip(xs, xs[1:]):
        for z0, z1 in zip(zs, zs[1:]):
            if not any(h[0] <= x0 and x1 <= h[1] and h[2] <= z0 and z1 <= h[3] for h in holes):
                box(x0, x1, 0, 0.35, z0, z1, walls)
    box(0, WIDTH, 0.35, 0.4, 0, HEIGHT, material("inside", (0.02, 0.02, 0.03)))
    box(0, WIDTH, -0.05, 0, 0, 0.45, trim)
    box(-0.1, WIDTH + 0.1, -0.12, 0, 3.05, 3.25, trim)
    box(-0.1, WIDTH + 0.1, -0.08, 0, 6.05, 6.17, trim)
    box(-0.1, WIDTH + 0.1, -0.22, 0, HEIGHT - 0.28, HEIGHT - 0.12, trim)
    box(-0.1, WIDTH + 0.1, -0.30, 0, HEIGHT - 0.12, HEIGHT + 0.1, trim)

    for x0, x1, z0, z1, kind in holes:
        if kind == "door":
            box(x0, x1, 0.18, 0.24, z0, z1 - 0.5, wood)
            box(x0, x1, 0.18, 0.22, z1 - 0.5, z1, glass)
            for side in (0.08, 0.54):
                for low in (0.15, 0.95):
                    box(x0 + side * (x1 - x0), x0 + (side + 0.38) * (x1 - x0), 0.15, 0.18, z0 + low, z0 + low + 0.65, wood)
            box(x0 - 0.2, x1 + 0.2, -0.35, 0, 0, 0.12, trim)
            ball((x1 - 0.16, 0.14, z0 + 0.95), 0.05, material("brass", (0.8, 0.55, 0.15), 0.3))
        else:
            box(x0, x1, 0.22, 0.24, z0, z1, glass)
            if dice.random() < 0.7 and kind == "window":
                for a, b in ((x0, x0 + 0.24), (x1 - 0.24, x1)):
                    box(a, b, 0.205, 0.22, z0, z1, curtain)
            bars = [x0, (x0 + x1) / 2, x1]
            for x in bars:
                box(max(x0, x - 0.05), min(x1, x + 0.05), 0.15, 0.21, z0, z1, frame)
            for z in (z0, z0 + (z1 - z0) * 0.62, z1):
                box(x0, x1, 0.15, 0.21, max(z0, z - 0.05), min(z1, z + 0.05), frame)
            box(x0 - 0.1, x1 + 0.1, -0.14, 0.15, z0 - 0.1, z0, trim)
        for a, b in ((x0 - 0.13, x0), (x1, x1 + 0.13)):
            box(a, b, -0.05, 0.02, z0, z1, trim)
        box(x0 - 0.2, x1 + 0.2, -0.09, 0.02, z1, z1 + 0.18, trim)
        if arched and kind == "window":
            bpy.ops.mesh.primitive_cylinder_add(radius=(x1 - x0) / 2 + 0.13, depth=0.1, vertices=24,
                                                location=((x0 + x1) / 2, 0, z1 + 0.1), rotation=(math.pi / 2, 0, 0))
            bpy.context.object.data.materials.append(trim)
            bpy.context.object.scale.y = 0.45
        if shutter and kind == "window":
            half = (x1 - x0) * 0.42
            for a in (x0 - 0.1 - half, x1 + 0.1):
                box(a, a + half, -0.07, 0, z0, z1, shutter)
                for step in range(9):
                    z = z0 + (z1 - z0) * (step + 0.5) / 9
                    box(a + 0.05, a + half - 0.05, -0.10, -0.06, z - 0.03, z + 0.03, shutter)
        if flowers and kind == "window" and z0 > 3:
            box(x0, x1, -0.34, -0.10, z0 - 0.06, z0 + 0.14, wood)
            for _ in range(26):
                at = (dice.uniform(x0, x1), dice.uniform(-0.36, -0.14), z0 + dice.uniform(0.10, 0.36))
                ball(at, dice.uniform(0.05, 0.10), leaf if dice.random() < 0.5 else dice.choice(petals))
    if awning:
        light = material("stripe", (0.90, 0.87, 0.80))
        dark = material("awning", awning)
        for stripe in range(14):
            x = 0.3 + (WIDTH - 0.6) * stripe / 14
            part = box(x, x + (WIDTH - 0.6) / 14, -0.95, 0, 2.78, 2.82, dark if stripe % 2 else light)
            part.rotation_euler.x = math.radians(24)
            box(x, x + (WIDTH - 0.6) / 14, -0.94, -0.90, 2.40, 2.62, dark if stripe % 2 else light)
        box(1.3, WIDTH - 1.3, -0.04, 0, 3.35, 3.68, dark)
        for letter in range(9):
            x = 1.7 + letter * 0.42
            box(x, x + 0.22, -0.07, -0.04, 3.43, 3.60, light)
    return shoot(os.path.join(folder, f"front{index}.png"), 0, 0, WIDTH, HEIGHT, (128, 128))


# ── Other rendered things ────────────────────────────────────────────────────


def tree(folder: str) -> np.ndarray:
    clear()
    daylight(3.6, fill=1.1)
    dice = random.Random(5)
    bark = material("bark", (0.17, 0.11, 0.07), noise=0.3, scale=9)
    greens = [material("leaf", c) for c in ((0.10, 0.27, 0.05), (0.17, 0.36, 0.07), (0.27, 0.45, 0.10), (0.07, 0.19, 0.05))]
    bpy.ops.mesh.primitive_cone_add(vertices=10, radius1=0.20, radius2=0.10, depth=2.4, location=(0, 0, 1.2))
    bpy.context.object.data.materials.append(bark)
    bpy.ops.mesh.primitive_plane_add(size=0.34)
    leaf = bpy.context.object
    meshes = []
    for green in greens:
        mesh = leaf.data.copy()
        mesh.materials.append(green)
        meshes.append(mesh)
    bpy.data.objects.remove(leaf)
    lumps = [((0, 0, 3.9), 1.35), ((-0.85, 0, 3.3), 0.95), ((0.9, 0.1, 3.4), 0.95), ((0.2, -0.4, 4.8), 0.95), ((-0.5, 0.2, 4.5), 0.9)]
    for _ in range(2600):
        (x, y, z), radius = dice.choice(lumps)
        a, b = dice.uniform(0, 2 * math.pi), math.acos(dice.uniform(-1, 1))
        r = radius * dice.uniform(0.75, 1.02)
        thing = bpy.data.objects.new("leaf", dice.choice(meshes))
        thing.location = (x + r * math.sin(b) * math.cos(a), y + r * math.sin(b) * math.sin(a), z + r * math.cos(b))
        thing.rotation_euler = [dice.uniform(0, 6.3) for _ in range(3)]
        bpy.context.collection.objects.link(thing)
    return shoot(os.path.join(folder, "tree.png"), -2, 0, 4, 6, (85, 128), True)


def clock(folder: str) -> np.ndarray:
    clear()
    daylight(2.5)
    stone = material("stone", (0.62, 0.57, 0.47), noise=0.12, scale=5)
    face = material("face", (0.90, 0.88, 0.80))
    dark = material("dark", (0.03, 0.03, 0.05))
    gold = material("gold", (0.80, 0.55, 0.14), 0.35)
    box(-1, 1, 0, 0.3, -1, 1, stone)
    for radius, depth, mat in ((0.92, 0.16, gold), (0.84, 0.18, face)):
        bpy.ops.mesh.primitive_cylinder_add(radius=radius, depth=depth, vertices=48, rotation=(math.pi / 2, 0, 0))
        bpy.context.object.data.materials.append(mat)
    for hour in range(12):
        angle = hour * math.pi / 6
        mark = box(-0.045, 0.045, -0.13, -0.09, 0.60, 0.80, dark)
        mark.location = (0.70 * math.sin(angle), -0.11, 0.70 * math.cos(angle))
        mark.rotation_euler.y = angle
    for angle, length, wide in ((math.radians(305), 0.45, 0.06), (math.radians(60), 0.66, 0.04)):
        hand = box(-wide, wide, -0.15, -0.12, -length / 2, length / 2, dark)
        hand.location = (length / 2 * math.sin(angle), -0.14, length / 2 * math.cos(angle))
        hand.rotation_euler.y = angle
    return shoot(os.path.join(folder, "clock.png"), -1, -1, 2, 2, (64, 64))


def gothic(folder: str) -> np.ndarray:
    """A bay of the church: a pointed window between buttresses."""
    clear()
    daylight()
    stone = material("stone", (0.62, 0.57, 0.47), noise=0.12, scale=5, brick=None)
    trim = material("trim", (0.75, 0.70, 0.60))
    lead = material("lead", (0.03, 0.03, 0.04))
    box(0, 4, 0.3, 0.5, 0, 6, stone)
    for x0, x1 in ((0, 0.9), (3.1, 4)):
        box(x0, x1, 0, 0.3, 0, 6, stone)
    box(0.9, 3.1, 0, 0.3, 0, 1.2, stone)
    for x in (0.0, 3.75):
        box(x, x + 0.25, -0.5, 0, 0, 5.2, trim)
    dice = random.Random(3)
    colors = [(0.75, 0.08, 0.08), (0.08, 0.16, 0.65), (0.85, 0.60, 0.08), (0.08, 0.45, 0.18), (0.45, 0.10, 0.50)]
    panes = [material("pane", c, 0.2, emit=0.35) for c in colors]
    for row in range(14):
        for column in range(8):
            x, z = 0.95 + column * 0.262, 1.25 + row * 0.30
            half = 1.1 if z < 3.6 else max(0.0, 1.1 * (1 - ((z - 3.6) / 1.7) ** 1.6))
            if abs(x + 0.13 - 2.0) < half:
                box(x, x + 0.25, 0.24, 0.28, z, z + 0.28, dice.choice(panes))
            else:
                box(x, x + 0.262, 0.05, 0.3, z, z + 0.30, stone)
    box(0.9, 3.1, 0.26, 0.29, 1.2, 5.5, lead)
    box(1.93, 2.07, 0.12, 0.26, 1.2, 4.9, trim)
    box(0.9, 3.1, 0, 0.3, 5.3, 6, stone)
    box(0, 4, -0.2, 0, 5.75, 6, trim)
    return shoot(os.path.join(folder, "gothic.png"), 0, 0, 4, 6, (64, 96))


# ── Surfaces made of noise ───────────────────────────────────────────────────


def noise(size: int, cells: int, seed: int) -> np.ndarray:
    """Smooth, from 0 to 1, and going on at the other side."""
    grid = np.random.default_rng(seed).random((cells, cells))
    at = np.arange(size) * cells / size
    low = at.astype(int)
    part = at - low
    part = part * part * (3 - 2 * part)
    high = (low + 1) % cells
    rows = grid[low][:, low] * (1 - part) + grid[low][:, high] * part
    rows2 = grid[high][:, low] * (1 - part) + grid[high][:, high] * part
    return rows * (1 - part[:, None]) + rows2 * part[:, None]


def fractal(size: int, cells: int, seed: int) -> np.ndarray:
    total, weight = np.zeros((size, size)), 0.0
    for octave in range(4):
        if cells << octave > size:
            break
        total += noise(size, cells << octave, seed + octave) / (1 << octave)
        weight += 1 / (1 << octave)
    return total / weight


def tinted(shade: np.ndarray, color) -> np.ndarray:
    image = np.ones((*shade.shape, 4))
    image[..., :3] = np.clip(shade[..., None] * np.array(color), 0, 1)
    return image


def lit(height: np.ndarray, strength: float) -> np.ndarray:
    """A bumpy surface with the light from the upper left."""
    return 1 + strength * ((height - np.roll(height, 1, 0)) + (height - np.roll(height, 1, 1)))


def stones(size: int, rows: int, columns: int, seed: int, gap: float, color, spread: float, shift=True) -> np.ndarray:
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:size, 0:size] / size
    row = np.floor(y * rows).astype(int)
    moved = x * columns + (row % 2) * 0.5 * shift
    column = np.floor(moved).astype(int) % columns
    dx, dy = np.abs(moved % 1 - 0.5) * 2, np.abs(y * rows % 1 - 0.5) * 2
    edge = np.maximum(dx ** 3, dy ** 3)
    height = np.clip((1 - edge) * 3, 0, 1)
    tone = 1 - spread / 2 + spread * rng.random((rows, columns))[row, column]
    warm = 1 + 0.10 * (rng.random((rows, columns))[row, column] - 0.5)
    shade = tone * lit(height, 0.30) * (0.90 + 0.2 * fractal(size, 8, seed)) * np.where(height < gap, 0.55, 1)
    image = tinted(shade, color)
    image[..., 0] = np.clip(image[..., 0] * warm, 0, 1)
    return image


def calmer(image: np.ndarray, amount: float) -> np.ndarray:
    """Less contrast, for what fills the picture and would flicker."""
    out = image.copy()
    out[:, :, :3] = image[:, :, :3] * amount + image[:, :, :3].mean((0, 1)) * (1 - amount)
    return out


def tiles(size: int, seed: int, color) -> np.ndarray:
    """Roof tiles in overlapping rows."""
    y, x = np.mgrid[0:size, 0:size] / size
    rows, columns = 8, 8
    row = np.floor(y * rows).astype(int)
    moved = x * columns + (row % 2) * 0.5
    round_ = np.sin(np.pi * (moved % 1))
    down = y * rows % 1
    rng = np.random.default_rng(seed)
    tone = 0.78 + 0.4 * rng.random((rows, columns))[row, np.floor(moved).astype(int) % columns]
    return tinted(tone * (0.55 + 0.45 * round_) * (0.62 + 0.5 * down) * (0.9 + 0.2 * fractal(size, 8, seed)), color)


def cloud(seed: int) -> np.ndarray:
    """For adding to the sky: black where there is none."""
    y, x = np.mgrid[0:32, 0:64]
    body = np.clip(1.15 - ((x - 31.5) / 30) ** 2 - ((y - 18) / 13) ** 2, 0, 1)
    dense = np.clip(body * 1.6 * (fractal(64, 4, seed)[:32] * 1.5 - 0.15), 0, 1)
    light = dense * (1 - 0.35 * y / 32)
    image = tinted(light, (0.62, 0.60, 0.58))
    image[..., 3] = light > 0.04
    return image


def glow() -> np.ndarray:
    y, x = np.mgrid[0:64, 0:64] - 31.5
    far = np.hypot(x, y) / 32
    light = np.clip(1 - far, 0, 1) ** 2
    image = tinted(light, (1, 1, 1))
    image[..., 3] = light > 0.02
    return image


def skyline() -> np.ndarray:
    """Roofs, towers and hills far away: 128 by 32, going on at the other side."""
    dice = random.Random(11)
    image = np.zeros((32, 128, 4))
    ridge = 8 + 5 * noise(128, 4, 4)[0] + 2 * noise(128, 9, 5)[0]
    for x in range(128):
        image[32 - int(ridge[x]):, x] = (0.56, 0.66, 0.74, 1)
    x = 0
    while x < 128:
        wide, tall = dice.randint(4, 8), dice.randint(4, 8)
        shade = dice.uniform(0.50, 0.62)
        for i in range(wide):
            roof = tall + min(i, wide - 1 - i) + 1
            at = (x + i) % 128
            image[32 - roof:, at] = (shade * 1.08, shade * 0.94, shade * 0.98, 1)
            image[32 - tall:, at] = (shade * 1.24, shade * 1.18, shade * 1.14, 1)
        x += wide
    for x, tall in ((22, 24), (76, 28), (81, 28), (109, 20)):
        for i in range(-2, 3):
            top = tall if i == 0 else tall - 5 - abs(i)
            image[32 - top:, (x + i) % 128] = (0.54, 0.57, 0.65, 1)
    return image


def spokes() -> np.ndarray:
    """A wheel from the side, as thin as it may be."""
    y, x = np.mgrid[0:64, 0:64] - 31.5
    far, angle = np.hypot(x, y), np.arctan2(y, x)
    image = np.zeros((64, 64, 4))
    for spoke in range(16):
        turn = angle - spoke * math.pi / 8
        off = np.abs(far * np.sin(turn))
        image[(off < 0.55) & (np.cos(turn) > 0) & (far < 30)] = (0.82, 0.84, 0.88, 1)
    image[(far > 27.5) & (far < 31)] = (0.72, 0.74, 0.78, 1)
    image[far < 4] = (0.60, 0.62, 0.68, 1)
    return image


def wheel() -> np.ndarray:
    """A whole wheel from the side, with its tyre: the game has nothing more of it. Drawn large and
    made smaller, so that thin spokes keep their weight."""
    size, more = 128, 4
    y, x = (np.mgrid[0:size * more, 0:size * more] + 0.5) / (size * more / 2) - 1
    far, angle = np.hypot(x, y), np.arctan2(y, x)
    color, solid = np.zeros((*far.shape, 3)), np.zeros(far.shape)

    def put(where, tint) -> None:
        color[where], solid[where] = tint, 1

    for spoke in range(20):  # they leave the hub to one side and the other, as real ones do
        turn = angle - spoke * math.pi / 10 - 0.10 * (1 if spoke % 2 else -1) * (0.9 - far)
        put((np.abs(far * np.sin(turn)) < 0.0085) & (np.cos(turn) > 0) & (far < 0.86), (0.86, 0.88, 0.92))
    put(far < 0.095, (0.66, 0.68, 0.74))
    put(far < 0.045, (0.30, 0.31, 0.35))
    put((far > 0.835) & (far < 0.885), (0.80, 0.82, 0.86))
    put((far >= 0.885) & (far < 0.93), (0.24, 0.24, 0.26))
    put((far >= 0.93) & (far < 0.995), (0.11, 0.11, 0.12))
    dots = (far > 0.94) & (far < 0.985) & (np.sin(angle * 60) > 0.55)
    put(dots, (0.19, 0.19, 0.20))

    def smaller(a: np.ndarray) -> np.ndarray:
        return a.reshape(size, more, size, more, -1).mean((1, 3))

    cover = smaller(solid[:, :, None])
    image = np.zeros((size, size, 4))
    image[:, :, :3] = smaller(color * solid[:, :, None]) / np.maximum(cover, 1e-6)
    image[:, :, 3] = cover[:, :, 0] > 0.38
    return image


def eye() -> np.ndarray:
    y, x = np.mgrid[0:16, 0:16] - 7.5
    far = np.hypot(x, y)
    image = np.ones((16, 16, 4))
    image[..., :3] = (0.93, 0.62, 0.52)
    image[far > 7.6] = 0
    image[far < 6.6, :3] = (0.98, 0.90, 0.55)
    image[far < 5.0, :3] = (0.05, 0.04, 0.05)
    image[np.hypot(x + 1.8, y + 1.8) < 1.5, :3] = (1, 1, 1)
    return image


def feathers() -> np.ndarray:
    y, x = np.mgrid[0:64, 0:64] / 64
    rows, columns = 7, 6
    row = np.floor(y * rows).astype(int)
    moved = (x * columns + (row % 2) * 0.5) % 1
    down = y * rows % 1
    scallop = np.clip(1 - np.abs(moved - 0.5) * 2, 0, 1) ** 0.5
    shade = 0.88 + 0.10 * scallop + 0.06 * (1 - down) - 0.08 * (down > 0.45 + 0.5 * scallop)
    return tinted(shade * (0.96 + 0.08 * fractal(64, 8, 2)), (0.98, 0.97, 0.94))


def wicker() -> np.ndarray:
    y, x = np.mgrid[0:32, 0:32]
    over = ((x // 4 + y // 4) % 2) == 0
    shade = np.where(over, 0.75 + 0.25 * np.sin((y % 4 + 0.5) / 4 * np.pi), 0.55 + 0.2 * np.sin((x % 4 + 0.5) / 4 * np.pi))
    return tinted(shade, (0.72, 0.50, 0.25))


def lamp() -> np.ndarray:
    """The pane of a street lamp."""
    y, x = np.mgrid[0:16, 0:16] - 7.5
    image = np.ones((16, 16, 4))
    image[..., :3] = np.clip(1.0 - np.hypot(x, y)[..., None] / 26, 0, 1) * np.array((1.0, 0.92, 0.70))
    image[(np.abs(x) > 6.5) | (np.abs(y) > 6.5), :3] = (0.10, 0.12, 0.12)
    return image


def shop_window() -> np.ndarray:
    """Panes for the backs of houses, which nobody looks at closely."""
    shade = 0.9 + 0.2 * fractal(64, 6, 21)
    image = tinted(shade, (0.80, 0.78, 0.74))
    for top in (6, 36):
        for left in (8, 38):
            image[top:top + 20, left:left + 16, :3] = (0.86, 0.84, 0.78)
            image[top + 2:top + 18, left + 2:left + 14, :3] = (0.16, 0.20, 0.26)
            image[top + 9:top + 11, left + 2:left + 14, :3] = (0.86, 0.84, 0.78)
            image[top + 2:top + 18, left + 7:left + 9, :3] = (0.86, 0.84, 0.78)
    return image


# ── Palettes and pages ───────────────────────────────────────────────────────


def to_15_bits(colors: np.ndarray) -> np.ndarray:
    five = np.clip(np.round(colors * 31), 0, 31).astype(np.uint16)
    value = five[..., 0] | five[..., 1] << 5 | five[..., 2] << 10
    return np.where(value == 0, 1 << 10 | 1 << 5 | 1, value).astype("<u2")  # 0 would be transparent


def quantise(image: np.ndarray, count: int = 255) -> tuple[np.ndarray, np.ndarray]:
    """255 colours by median cut, and the texels with their error spread."""
    solid = image[..., 3] > 0.5
    pixels = image[solid][:, :3]
    boxes = [pixels] if len(pixels) else [np.zeros((1, 3))]
    while len(boxes) < count:
        spans = [np.ptp(b, 0).max() * len(b) ** 0.4 if len(b) > 1 else 0 for b in boxes]
        widest = int(np.argmax(spans))
        if spans[widest] <= 1e-4:
            break
        cut = boxes.pop(widest)
        axis = int(np.argmax(np.ptp(cut, 0)))
        cut = cut[np.argsort(cut[:, axis], kind="stable")]
        boxes += [cut[: len(cut) // 2], cut[len(cut) // 2:]]
    colors = np.array([b.mean(0) for b in boxes])
    colors = np.round(colors * 31) / 31
    result = np.zeros(image.shape[:2], np.uint8)
    work = image[..., :3].astype(np.float64).copy()
    for y in range(work.shape[0]):
        for x in range(work.shape[1]):
            if not solid[y, x]:
                continue
            wanted = np.clip(work[y, x], 0, 1)
            index = int(np.argmin(((colors - wanted) ** 2).sum(1)))
            result[y, x] = index + 1
            error = (wanted - colors[index]) * 0.7
            for dy, dx, part in ((0, 1, 7 / 16), (1, -1, 3 / 16), (1, 0, 5 / 16), (1, 1, 1 / 16)):
                if y + dy < work.shape[0] and 0 <= x + dx < work.shape[1]:
                    work[y + dy, x + dx] += error * part
    palette = np.zeros(256, "<u2")
    palette[1: len(colors) + 1] = to_15_bits(colors)
    return result, palette


def indexed(image: np.ndarray, palette: np.ndarray) -> np.ndarray:
    """A smaller version of a picture in the palette it has already."""
    colors = np.stack([palette & 31, palette >> 5 & 31, palette >> 10 & 31], 1) / 31
    used = np.flatnonzero(palette)
    distance = ((image[..., None, :3] - colors[used]) ** 2).sum(-1)
    return np.where(image[..., 3] > 0.5, used[np.argmin(distance, -1)], 0).astype(np.uint8)


class Pages:
    """Pages of 256 by 256 texels, and a palette for each picture."""

    def __init__(self, count: int) -> None:
        self.texels = np.zeros((count, 256, 256), np.uint8)
        self.palettes: list[np.ndarray] = []
        #: name: (page, x, y, width, height, palette)
        self.places: dict[str, tuple[int, int, int, int, int, int]] = {}

    def put(self, name: str, image: np.ndarray, page: int, x: int, y: int, smaller: list[tuple[int, int, int]] = []) -> None:
        texels, palette = quantise(image)
        number = len(self.palettes)
        self.palettes.append(palette)
        h, w = texels.shape
        self.texels[page, y:y + h, x:x + w] = texels
        self.places[name] = (page, x, y, w, h, number)
        for level, (p, px, py) in enumerate(smaller, 1):
            image = halve(image)
            small = indexed(image, palette)
            h, w = small.shape
            self.texels[p, py:py + h, px:px + w] = small
            self.places[f"{name}/{level}"] = (p, px, py, w, h, number)


def make(folder: str) -> Pages:
    os.makedirs(folder, exist_ok=True)
    pages = Pages(5)
    for index in range(8):
        pages.put(f"front{index}", front(index, folder), index // 4, index % 2 * 128, index // 2 % 2 * 128,
                  [(3, 128 + index % 2 * 64, index // 2 * 64)])
    ground = {
        "cobbles": calmer(stones(64, 9, 7, 1, 0.45, (0.56, 0.53, 0.50), 0.22), 0.6),
        "paving": stones(64, 4, 4, 2, 0.12, (0.70, 0.66, 0.59), 0.12),
        "grass": tinted(0.72 + 0.5 * fractal(64, 12, 3), (0.36, 0.52, 0.20)),
        "water": tinted(0.75 + 0.45 * fractal(64, 5, 8), (0.22, 0.40, 0.44)),
        "tiles": tiles(64, 4, (0.78, 0.36, 0.22)),
        "slate": tiles(64, 5, (0.42, 0.46, 0.54)),
        "stone": stones(64, 6, 4, 6, 0.2, (0.70, 0.64, 0.54), 0.16),
        "plaster": tinted(0.86 + 0.22 * fractal(64, 6, 7), (0.90, 0.90, 0.90)),
    }
    for index, (name, image) in enumerate(ground.items()):
        x, y = index % 4 * 64, index // 4 * 64
        pages.put(name, image, 2, x, y, [(2, index % 8 * 32, 128), (2, index % 4 * 16, 160 + index // 4 * 16)])
    for index, name in enumerate(("cobbles", "paving")):  # eight of them at once, for far away
        pages.put(f"{name}_far", np.tile(halve(halve(ground[name])), (2, 4, 1)), 2, 128 + index * 64, 160)
    pages.put("gothic", gothic(folder), 2, 64, 160)
    pages.put("clock", clock(folder), 2, 128, 192)
    pages.put("glow", glow(), 2, 192, 192)
    pages.put("tree", tree(folder), 3, 0, 0)
    pages.put("cloud0", cloud(31), 3, 0, 128)
    pages.put("cloud1", cloud(47), 3, 64, 128)
    pages.put("spokes", spokes(), 3, 0, 160)
    pages.put("feathers", feathers(), 3, 64, 160)
    pages.put("eye", eye(), 3, 86, 0)
    pages.put("lamp", lamp(), 3, 102, 0)
    pages.put("wicker", wicker(), 3, 86, 16)
    pages.put("skyline", skyline(), 3, 0, 224)
    pages.put("wheel", wheel(), 4, 0, 0, [(4, 128, 0), (4, 192, 0)])
    return pages


def preview(pages: Pages, path: str) -> None:
    sheet = np.ones((512, 768, 4), np.float32)
    for name, (page, x, y, w, h, number) in pages.places.items():
        palette = pages.palettes[number]
        colors = np.stack([palette & 31, palette >> 5 & 31, palette >> 10 & 31, np.full(256, 31)], 1) / 31
        colors[0] = (1, 0, 1, 1)
        left, top = page % 3 * 256 + x, page // 3 * 256 + y
        sheet[top:top + h, left:left + w] = colors[pages.texels[page, y:y + h, x:x + w]]
    image = bpy.data.images.new("sheet", 768, 512)
    image.colorspace_settings.name = "Non-Color"
    image.pixels.foreach_set(sheet[::-1].ravel())
    image.filepath_raw = path
    image.file_format = "PNG"
    image.save()
