"""The film that opens the game."""

from __future__ import annotations

import math
import os

import bpy
import numpy as np
from mathutils import Matrix

import city
import stage
import textures

FRAMES = 112  #: of the opening, at 18.75 a second


def picture(pages: textures.Pages, name: str) -> np.ndarray:
    page, x, y, w, h, number = pages.places[name]
    palette = pages.palettes[number]
    colors = np.stack([palette & 31, palette >> 5 & 31, palette >> 10 & 31, np.where(palette > 0, 31, 0)], 1) / 31
    return colors[pages.texels[page, y:y + h, x:x + w]].astype(np.float32)


def build_city(pages: textures.Pages) -> None:
    town = city.City()
    parts = town.build(lit=False)  # the light is Blender's here
    names = {face.texture for part in parts for face in part.faces}
    materials = {name: stage.texture_material(name, picture(pages, name)) if name else stage.paint() for name in names}
    for part in parts:
        thing = bpy.data.objects.new(part.name, stage.mesh_of(part, materials))
        bpy.context.collection.objects.link(thing)
    tree = stage.texture_material("tree", picture(pages, "tree"))
    for x, y in city.City.TREES:
        for turn in (0, math.pi / 2):
            bpy.ops.mesh.primitive_plane_add(size=1, location=(x, y, city.KERB + 2.6), rotation=(math.pi / 2, 0, turn))
            bpy.context.object.scale = (3.6, 5.2, 1)
            bpy.context.object.data.materials.append(tree)
            white = bpy.context.object.data.color_attributes.new("color", "FLOAT_COLOR", "CORNER")
            for corner in white.data:
                corner.color = (1, 1, 1, 1)


def rider_at(s: float) -> np.ndarray:
    at, ahead = city.street(s)
    at = city.beside(s, 0.9)
    matrix = np.eye(4)
    matrix[:3, 0], matrix[:3, 1], matrix[:3, 2], matrix[:3, 3] = ahead, (-ahead[1], ahead[0], 0), (0, 0, 1), at
    return matrix


def make(folder: str, pages: textures.Pages, only: list[int] | None = None) -> None:
    textures.clear()
    textures.daylight(3.4, sky=(0.42, 0.62, 0.98), fill=0.85, towards=city.SUN)
    scene = bpy.context.scene
    scene.cycles.samples = 24
    build_city(pages)
    rider = stage.Rider()
    os.makedirs(folder, exist_ok=True)

    def smooth(t: float) -> float:
        t = min(1.0, max(0.0, t))
        return t * t * (3 - 2 * t)

    def shoot(name: str, time: float, s: float, eye, to, lens: float, size, beak=0.0) -> None:
        for old in [o for o in bpy.data.objects if o.type == "CAMERA"]:
            bpy.data.objects.remove(old)
        where = rider_at(s)
        rider.place(time, where, beak=beak)
        world = lambda p: tuple((where @ np.array([*p, 1.0]))[:3])
        stage.camera(world(eye), world(to), lens)
        scene.render.resolution_x, scene.render.resolution_y = size
        scene.render.filepath = os.path.join(folder, name)
        bpy.ops.render.render(write_still=True)

    speed, start = 4.2, 6.0
    for i in range(FRAMES):
        if only is not None and i not in only:
            continue
        time = i / 18.75
        s = start + speed * time
        if i < 30:  # the front wheel
            t = i / 30
            view = ((1.5, -1.3 + 0.2 * t, 0.35), (0.45, 0, 0.42), 45)
        elif i < 58:  # the head, and a word from it
            t = (i - 30) / 28
            view = ((1.55 - 0.2 * t, -1.15, 2.05), (0.24, 0, 1.90), 50)
        else:  # up and away over the street
            t = smooth((i - 58) / 50)
            view = ((-1.8 - 5.2 * t, -2.2 + 1.0 * t, 1.6 + 5.6 * t), (0.3 + 3 * t, 0, 1.2 + 0.4 * t), 32)
        beak = 0.30 * max(0.0, math.sin((i - 36) * 0.5)) if 36 <= i < 55 else 0.0
        shoot(f"opening{i:03d}.png", time, s, *view, (320, 240), beak)


def sheet(folder: str, names: list[str], path: str) -> None:
    images = [textures.load(os.path.join(folder, name)) for name in names]
    h, w = images[0].shape[:2]
    row = np.concatenate(images, 1)
    image = bpy.data.images.new("sheet", w * len(images), h)
    image.colorspace_settings.name = "Non-Color"
    image.pixels.foreach_set(row[::-1].ravel())
    image.filepath_raw, image.file_format = path, "PNG"
    image.save()
