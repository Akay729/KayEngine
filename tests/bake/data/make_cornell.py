# SPDX-License-Identifier: MIT
"""Writes cornell.glb, the scene of tests/bake/CornellTests.cpp. The file is committed, so this only runs when it
has to change:

    python3 -I tests/bake/data/make_cornell.py

It is the box of the Cornell university, with round measures: two meters a side,
open toward +Z, a red wall on the left and a green one on the right, two white blocks, and a panel under the
ceiling that gives all the light. No lamp stands for the panel: what one sees comes from the lightmaps alone.
Standard library only.
"""
import argparse
import json
import math
import pathlib
import struct

# The colors, linear: those that most renderers give to its paints.
WHITE = (0.725, 0.71, 0.68)
RED = (0.63, 0.065, 0.05)
GREEN = (0.14, 0.45, 0.091)
# Of the panel, in cd/m²: a warm light.
PANEL = (4000.0, 2820.0, 940.0)

HALF = 1.0  # of the side of the box, in meters
PANEL_GAP = 0.01  # under the ceiling


def quad(center, right, up):
    """Four corners around `center`, from half of two sides; it faces right x up."""
    def corner(x, y):
        return tuple(center[i] + x * right[i] + y * up[i] for i in range(3))

    normal = (right[1] * up[2] - right[2] * up[1], right[2] * up[0] - right[0] * up[2],
              right[0] * up[1] - right[1] * up[0])
    length = math.sqrt(sum(value * value for value in normal))
    positions = [corner(-1, -1), corner(1, -1), corner(1, 1), corner(-1, 1)]
    return positions, [tuple(value / length for value in normal)] * 4, [0, 1, 2, 0, 2, 3]


def block(half):
    """A closed box around the origin, from half of its sides."""
    x, y, z = half
    faces = [quad((x, 0, 0), (0, 0, -z), (0, y, 0)), quad((-x, 0, 0), (0, 0, z), (0, y, 0)),
             quad((0, y, 0), (x, 0, 0), (0, 0, -z)), quad((0, -y, 0), (x, 0, 0), (0, 0, z)),
             quad((0, 0, z), (x, 0, 0), (0, y, 0)), quad((0, 0, -z), (-x, 0, 0), (0, y, 0))]
    positions, normals, indices = [], [], []
    for face_positions, face_normals, face_indices in faces:
        indices += [len(positions) + index for index in face_indices]
        positions += face_positions
        normals += face_normals
    return positions, normals, indices


def objects():
    """Name, geometry, material, place and turn around +Y in degrees."""
    h = HALF
    return [
        ("Floor", quad((0, 0, 0), (h, 0, 0), (0, 0, -h)), "White", (0, 0, -h), 0),
        ("Ceiling", quad((0, 0, 0), (h, 0, 0), (0, 0, h)), "White", (0, 2 * h, -h), 0),
        ("Back", quad((0, 0, 0), (h, 0, 0), (0, h, 0)), "White", (0, h, -2 * h), 0),
        ("Left", quad((0, 0, 0), (0, 0, -h), (0, h, 0)), "Red", (-h, h, -h), 0),
        ("Right", quad((0, 0, 0), (0, 0, h), (0, h, 0)), "Green", (h, h, -h), 0),
        ("Tall block", block((0.3, 0.6, 0.3)), "White", (-0.35, 0.6, -1.3), 18),
        ("Short block", block((0.3, 0.3, 0.3)), "White", (0.35, 0.3, -0.65), -17),
        ("Panel", quad((0, 0, 0), (0.25, 0, 0), (0, 0, 0.2)), "Panel", (0, 2 * h - PANEL_GAP, -h), 0),
    ]


def material(name, color, emission=None):
    result = {"name": name, "pbrMetallicRoughness": {"baseColorFactor": [*color, 1.0], "metallicFactor": 0.0,
                                                     "roughnessFactor": 1.0}}
    if emission is not None:
        strength = max(emission)
        result["emissiveFactor"] = [value / strength for value in emission]
        result["extensions"] = {"KHR_materials_emissive_strength": {"emissiveStrength": strength}}
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--output", type=pathlib.Path, default=pathlib.Path(__file__).with_name("cornell.glb"))
    output = parser.parse_args().output

    materials = [material("White", WHITE), material("Red", RED), material("Green", GREEN),
                 material("Panel", (0.0, 0.0, 0.0), PANEL)]
    numbers = {entry["name"]: index for index, entry in enumerate(materials)}
    data = bytearray()
    views, accessors, meshes, nodes = [], [], [], []

    def add(payload, target, **accessor):
        views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(payload), "target": target})
        accessors.append({"bufferView": len(views) - 1, **accessor})
        data.extend(payload + b"\0" * (-len(payload) % 4))
        return len(accessors) - 1

    for name, (positions, normals, indices), paint, place, turn in objects():
        stored = [struct.unpack("<3f", struct.pack("<3f", *position)) for position in positions]
        attributes = {
            "POSITION": add(b"".join(struct.pack("<3f", *row) for row in positions), 34962, componentType=5126,
                            count=len(positions), type="VEC3", min=[min(axis) for axis in zip(*stored)],
                            max=[max(axis) for axis in zip(*stored)]),
            "NORMAL": add(b"".join(struct.pack("<3f", *row) for row in normals), 34962, componentType=5126,
                          count=len(normals), type="VEC3"),
        }
        index = add(struct.pack(f"<{len(indices)}H", *indices), 34963, componentType=5123, count=len(indices),
                    type="SCALAR")
        meshes.append({"name": name, "primitives": [{"attributes": attributes, "indices": index,
                                                     "material": numbers[paint]}]})
        node = {"name": name, "mesh": len(meshes) - 1, "translation": list(place)}
        if turn != 0:
            half = math.radians(turn) / 2
            node["rotation"] = [0.0, round(math.sin(half), 7), 0.0, round(math.cos(half), 7)]
        nodes.append(node)

    document = {
        "asset": {"version": "2.0", "generator": "make_cornell.py"},
        "extensionsUsed": ["KHR_materials_emissive_strength"],
        "scene": 0,
        "scenes": [{"name": "Cornell box", "nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "meshes": meshes,
        "materials": materials,
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(data)}],
    }
    text = json.dumps(document, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    output.write_bytes(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(text) + 8 + len(data)) +
                       struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(data), b"BIN\0") +
                       data)


if __name__ == "__main__":
    main()
