# SPDX-License-Identifier: MIT
# Regenerates the glTF files of tests/assets/SceneAssetTests.cpp. The files are committed, so this only runs
# when they need to change:  python3 -I tests/assets/data/make_test_gltf.py
# Standard library only. The JSON is written by hand below; only the binary buffer is computed.
#
#   scene.gltf + scene.bin   the test scene, with its images as separate files (rgba_2x2.png, orange_16x8.jpg)
#   scene.glb                the same scene in one file, with rgba_2x2.png inside the binary buffer
#   requires_draco.gltf      a file that requires KHR_draco_mesh_compression, which the engine does not read
#
# What the scene holds, and what the tests expect from it, is described next to each part.
import copy
import json
import pathlib
import struct

HERE = pathlib.Path(__file__).resolve().parent

FLOAT, UNSIGNED_SHORT, UNSIGNED_INT = 5126, 5123, 5125
ARRAY_BUFFER, ELEMENT_ARRAY_BUFFER = 34962, 34963


class Buffer:
    """The binary buffer: each piece starts on a 4-byte boundary and gets a buffer view and an accessor."""

    def __init__(self):
        self.data = bytearray()
        self.views = []
        self.accessors = []

    def _view(self, payload, target=None):
        while len(self.data) % 4:
            self.data += b"\x00"
        view = {"buffer": 0, "byteOffset": len(self.data), "byteLength": len(payload)}
        if target is not None:
            view["target"] = target
        self.data += payload
        self.views.append(view)
        return len(self.views) - 1

    def floats(self, kind, rows, with_bounds=False):
        """An accessor of float vectors (VEC2, VEC3, VEC4) from a list of tuples."""
        payload = b"".join(struct.pack(f"<{len(row)}f", *row) for row in rows)
        accessor = {"bufferView": self._view(payload, ARRAY_BUFFER), "componentType": FLOAT,
                    "count": len(rows), "type": kind}
        if with_bounds:  # glTF requires min and max for positions
            accessor["min"] = [min(row[i] for row in rows) for i in range(len(rows[0]))]
            accessor["max"] = [max(row[i] for row in rows) for i in range(len(rows[0]))]
        self.accessors.append(accessor)
        return len(self.accessors) - 1

    def indices(self, values, component_type):
        fmt = "H" if component_type == UNSIGNED_SHORT else "I"
        payload = struct.pack(f"<{len(values)}{fmt}", *values)
        self.accessors.append({"bufferView": self._view(payload, ELEMENT_ARRAY_BUFFER),
                               "componentType": component_type, "count": len(values), "type": "SCALAR"})
        return len(self.accessors) - 1

    def blob(self, payload):
        """A buffer view without an accessor, for an image inside a .glb."""
        return self._view(payload)


buffer = Buffer()

# Mesh "Panel", primitive 0: a quad in the XY plane facing +Z, with everything: normals, tangents, uvs and
# 16-bit indices. Material "Painted".
quad_positions = buffer.floats("VEC3", [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)], with_bounds=True)
quad_normals = buffer.floats("VEC3", [(0, 0, 1)] * 4)
quad_tangents = buffer.floats("VEC4", [(1, 0, 0, 1)] * 4)
quad_uvs = buffer.floats("VEC2", [(0, 1), (1, 1), (1, 0), (0, 0)])
quad_indices = buffer.indices([0, 1, 2, 0, 2, 3], UNSIGNED_SHORT)

# Primitive 1: one triangle without normals and without indices: the loader computes its flat normal, +Z.
# Material "Plain".
triangle_positions = buffer.floats("VEC3", [(0, 0, 0), (2, 0, 0), (0, 2, 0)], with_bounds=True)
triangle_uvs = buffer.floats("VEC2", [(0, 0), (1, 0), (0, 1)])

# Primitive 2: a line, which the loader skips with a warning.
line_positions = buffer.floats("VEC3", [(0, 0, 0), (0, 1, 0)], with_bounds=True)

# Mesh "Wedge": a triangle facing +Y with normals and 32-bit indices, but without uvs and tangents. Its
# material, "Painted", has a normal map: the loader warns that the tangents are missing.
wedge_positions = buffer.floats("VEC3", [(0, 0, 0), (1, 0, 0), (0, 0, -1)], with_bounds=True)
wedge_normals = buffer.floats("VEC3", [(0, 1, 0)] * 3)
wedge_indices = buffer.indices([0, 1, 2], UNSIGNED_INT)

gltf = {
    "asset": {"version": "2.0", "generator": "KayEngine tests/assets/data/make_test_gltf.py"},
    "extensionsUsed": ["KHR_lights_punctual", "KHR_materials_emissive_strength"],
    "scene": 0,
    # Nodes, in an order the loader changes: it lists parents before children, depth first, and drops the
    # nodes outside the scene. Expected: Root, PanelNode, Lamp, WedgeNode, Sun.
    "scenes": [{"name": "Test scene", "nodes": [1, 4]}],
    "nodes": [
        # 0: the panel, 5 m in front of Root, placed with a matrix (column-major).
        {"name": "PanelNode", "mesh": 0,
         "matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -5, 1]},
        # 1: translated, turned 90 degrees around Y and scaled 2 times. PanelNode ends at (-9, 2, 3).
        {"name": "Root", "children": [0, 2], "translation": [1, 2, 3],
         "rotation": [0, 0.70710678, 0, 0.70710678], "scale": [2, 2, 2]},
        # 2: the spot light, with a child.
        {"name": "Lamp", "children": [5], "translation": [0, 3, 0],
         "extensions": {"KHR_lights_punctual": {"light": 0}}},
        # 3: not in the scene: dropped, but its mesh is still loaded (every mesh of the file is).
        {"name": "Orphan", "mesh": 1},
        # 4: the sun, a second root, turned to shine downwards (-Z becomes -Y).
        {"name": "Sun", "rotation": [-0.70710678, 0, 0, 0.70710678],
         "extensions": {"KHR_lights_punctual": {"light": 1}}},
        # 5: the wedge, 1 m in front of the lamp.
        {"name": "WedgeNode", "mesh": 1, "translation": [0, 0, 1]},
    ],
    "meshes": [
        {"name": "Panel", "primitives": [
            {"attributes": {"POSITION": quad_positions, "NORMAL": quad_normals, "TANGENT": quad_tangents,
                            "TEXCOORD_0": quad_uvs},
             "indices": quad_indices, "material": 0},
            {"attributes": {"POSITION": triangle_positions, "TEXCOORD_0": triangle_uvs}, "material": 1},
            {"attributes": {"POSITION": line_positions}, "mode": 1},
        ]},
        {"name": "Wedge", "primitives": [
            {"attributes": {"POSITION": wedge_positions, "NORMAL": wedge_normals}, "indices": wedge_indices,
             "material": 0},
        ]},
    ],
    # "Painted" uses every texture slot. Images in the SceneAsset, in the order they are first used:
    # 0 Checker in sRGB (base color, then emissive), 1 orange in linear (metallic-roughness, then occlusion),
    # 2 Checker in linear (normal map).
    "materials": [
        {"name": "Painted",
         "pbrMetallicRoughness": {"baseColorFactor": [0.5, 0.25, 1.0, 1.0], "baseColorTexture": {"index": 0},
                                  "metallicFactor": 0.25, "roughnessFactor": 0.75,
                                  "metallicRoughnessTexture": {"index": 1}},
         "normalTexture": {"index": 2, "scale": 0.5},
         "occlusionTexture": {"index": 1, "strength": 0.8},
         "emissiveTexture": {"index": 0},
         "emissiveFactor": [1.0, 0.5, 0.0],
         "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 4.0}},
         "alphaMode": "MASK", "alphaCutoff": 0.3, "doubleSided": True},
        # Nothing but a name: glTF's defaults.
        {"name": "Plain"},
    ],
    "textures": [{"source": 0}, {"source": 1}, {"source": 0}],
    "images": [{"name": "Checker", "uri": "rgba_2x2.png"}, {"uri": "orange_16x8.jpg"}],
    "extensions": {"KHR_lights_punctual": {"lights": [
        {"name": "Spot", "type": "spot", "color": [1.0, 0.9, 0.8], "intensity": 100.0, "range": 10.0,
         "spot": {"innerConeAngle": 0.2, "outerConeAngle": 0.5}},
        {"name": "SunLight", "type": "directional", "intensity": 5.0},
        # Placed by no node: loaded anyway.
        {"name": "Bulb", "type": "point"},
    ]}},
}


def write_gltf():
    data = bytes(buffer.data)
    document = copy.deepcopy(gltf)
    document["buffers"] = [{"uri": "scene.bin", "byteLength": len(data)}]
    document["bufferViews"] = buffer.views
    document["accessors"] = buffer.accessors
    (HERE / "scene.bin").write_bytes(data)
    (HERE / "scene.gltf").write_text(json.dumps(document, indent=1) + "\n", encoding="utf-8")


def write_glb():
    # The same scene, with Checker inside the binary buffer instead of next to the file.
    glb_buffer = copy.deepcopy(buffer)
    png_view = glb_buffer.blob((HERE / "rgba_2x2.png").read_bytes())
    while len(glb_buffer.data) % 4:
        glb_buffer.data += b"\x00"
    data = bytes(glb_buffer.data)
    document = copy.deepcopy(gltf)
    document["images"][0] = {"name": "Checker", "bufferView": png_view, "mimeType": "image/png"}
    document["buffers"] = [{"byteLength": len(data)}]
    document["bufferViews"] = glb_buffer.views
    document["accessors"] = glb_buffer.accessors
    json_chunk = json.dumps(document, separators=(",", ":")).encode("utf-8")
    json_chunk += b" " * (-len(json_chunk) % 4)
    chunks = struct.pack("<I4s", len(json_chunk), b"JSON") + json_chunk
    chunks += struct.pack("<I4s", len(data), b"BIN\x00") + data
    (HERE / "scene.glb").write_bytes(struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks)


def write_requires_draco():
    document = {
        "asset": {"version": "2.0"},
        "extensionsUsed": ["KHR_draco_mesh_compression"],
        "extensionsRequired": ["KHR_draco_mesh_compression"],
        "scene": 0,
        "scenes": [{"nodes": []}],
    }
    (HERE / "requires_draco.gltf").write_text(json.dumps(document, indent=1) + "\n", encoding="utf-8")


write_gltf()
write_glb()
write_requires_draco()
