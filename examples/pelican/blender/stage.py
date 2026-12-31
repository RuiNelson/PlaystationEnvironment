"""Puts the pelican into a Blender scene, for pictures of it and for the film."""

from __future__ import annotations

import math

import bpy
import numpy as np

import pelican
import textures


def texture_material(name: str, picture: np.ndarray):
    h, w = picture.shape[:2]
    image = bpy.data.images.new(name, w, h, alpha=True)
    image.pixels.foreach_set(picture[::-1].astype(np.float32).ravel())
    image.pack()
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    shader = nodes["Principled BSDF"]
    shader.inputs["Roughness"].default_value = 0.8
    source, tint, mix = nodes.new("ShaderNodeTexImage"), nodes.new("ShaderNodeVertexColor"), nodes.new("ShaderNodeMixRGB")
    source.image, source.interpolation = image, "Closest"
    tint.layer_name = "color"
    mix.blend_type = "MULTIPLY"
    mix.inputs[0].default_value = 1
    links.new(source.outputs["Color"], mix.inputs[1])
    links.new(tint.outputs["Color"], mix.inputs[2])
    links.new(mix.outputs[0], shader.inputs["Base Color"])
    links.new(source.outputs["Alpha"], shader.inputs["Alpha"])
    return mat


def paint():
    mat = bpy.data.materials.new("paint")
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    tint = nodes.new("ShaderNodeVertexColor")
    tint.layer_name = "color"
    links.new(tint.outputs["Color"], nodes["Principled BSDF"].inputs["Base Color"])
    nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.65
    return mat


def mesh_of(part: pelican.Part, materials: dict):
    mesh = bpy.data.meshes.new(part.name)
    mesh.from_pydata([tuple(p) for p in part.points], [], [f.corners for f in part.faces])
    names = sorted({f.texture for f in part.faces})
    for name in names:
        mesh.materials.append(materials[name])
    colors = mesh.color_attributes.new("color", "FLOAT_COLOR", "CORNER")
    uvs = mesh.uv_layers.new(name="uv")
    corner = 0
    for polygon, face in zip(mesh.polygons, part.faces):
        polygon.material_index = names.index(face.texture)
        for i in range(len(face.corners)):
            colors.data[corner].color = (*[c ** 2.2 for c in face.colors[i]], 1)
            uvs.data[corner].uv = (face.uvs[i][0], 1 - face.uvs[i][1]) if face.uvs else (0, 0)
            corner += 1
    mesh.normals_split_custom_set([tuple(n) for n in part.normals()])
    return mesh


class Rider:
    def __init__(self) -> None:
        materials = {"": paint(), "wicker": texture_material("wicker", textures.wicker()),
                     "spokes": texture_material("spokes", textures.spokes()), "eye": texture_material("eye", textures.eye()),
                     "feathers": texture_material("feathers", textures.feathers())}
        self.meshes = {name: mesh_of(part, materials) for name, part in pelican.parts().items()}
        self.things = []
        for name, _, _ in pelican.pose(0):
            thing = bpy.data.objects.new(name, self.meshes[name])
            bpy.context.collection.objects.link(thing)
            self.things.append(thing)

    def place(self, time: float, where=np.eye(4), **more) -> None:
        from mathutils import Matrix

        for thing, (_, rotation, at) in zip(self.things, pelican.pose(time, **more)):
            matrix = np.eye(4)
            matrix[:3, :3], matrix[:3, 3] = rotation, at
            thing.matrix_world = Matrix((where @ matrix).tolist())


def camera(at, to, lens: float):
    from mathutils import Vector

    data = bpy.data.cameras.new("camera")
    data.lens = lens
    eye = bpy.data.objects.new("camera", data)
    eye.location = at
    eye.rotation_euler = (Vector(to) - Vector(at)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.collection.objects.link(eye)
    bpy.context.scene.camera = eye
    return eye
