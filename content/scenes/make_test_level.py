# SPDX-License-Identifier: MIT
"""Writes test-level.glb in this folder: a science-fiction level of many rooms, joined by corridors, with its
lights and with the cells and the portals that say what can be seen from where. Standard library only:

    python3 -I content/scenes/make_test_level.py [--rooms N] [--lights N] [--seed N] [--output FILE]
                                                 [--texture-size N] [--plain]

The same options always give the same file. --rooms and --lights go up to hundreds, to measure the engine;
--plain leaves boxes in place of the pieces and no textures, for a file small enough for the tests.

A level is made of pieces, the functions with @piece: each gives a mesh, which the level places many times. To
add one, write its function and place it in Level.furnish or in Level.add_walls. Everything is in meters,
with Y up, on a grid of squares of MODULE meters.

    cell.<name>              a cell: a convex volume, the inside of a room or of a corridor
    portal.<cell>.<cell>     a portal: a flat polygon, the opening between two of them
"""

import argparse
import json
import math
import pathlib
import random
import struct
import zlib

MODULE = 3.0  # the side of a square of floor, and the length of a piece of wall
SLOT = 6  # each room has a square of the map of this many modules, and leaves at least one free
MIN_ROOM, MAX_ROOM = 3, 5  # the sides of a room, in modules
HEIGHT = 3.6  # of the rooms; UPPER more for the tall ones
UPPER = 1.8
TALL_ROOMS = 0.3  # how many of the rooms are tall
MORE_CORRIDORS = 0.35  # how many of the corridors that are not needed to get everywhere are there
DOOR_WIDTH, DOOR_HEIGHT = 2.0, 2.4
FRAME = 0.3  # the thickness of the wall that a door goes through, at each end of a corridor
CORRIDOR_WIDTH, CORRIDOR_HEIGHT = 2.6, 2.9

FLOAT, UNSIGNED_SHORT, UNSIGNED_INT = 5126, 5123, 5125
ARRAY_BUFFER, ELEMENT_ARRAY_BUFFER = 34962, 34963


# ---------------------------------------------------------------------------------------------- Geometry


def subtract(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def normalize(a):
    length = math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])
    return (a[0] / length, a[1] / length, a[2] / length)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


class Mesh:
    """Triangles, one part for each material. Front faces are counter-clockwise."""

    def __init__(self):
        self.parts = {}

    def _part(self, material):
        return self.parts.setdefault(
            material, {"positions": [], "normals": [], "tangents": [], "uvs": [], "indices": []})

    def polygon(self, material, corners, uv_size=1.5, fit=False):
        """A flat, convex polygon. The texture repeats every uv_size meters, upright along the first side, or
        covers a rectangle once with `fit`."""
        part = self._part(material)
        first = len(part["positions"])
        along = normalize(subtract(corners[1], corners[0]))
        normal = normalize(cross(along, subtract(corners[-1], corners[0])))
        up = cross(normal, along)
        width = dot(subtract(corners[1], corners[0]), along) if fit else uv_size
        height = dot(subtract(corners[-1], corners[0]), up) if fit else uv_size
        for corner in corners:
            offset = subtract(corner, corners[0]) if fit else corner
            part["positions"].append(corner)
            part["normals"].append(normal)
            part["tangents"].append((*along, 1.0))
            part["uvs"].append((dot(offset, along) / width, 1.0 - dot(offset, up) / height))
        for i in range(1, len(corners) - 1):
            part["indices"] += [first, first + i, first + i + 1]

    def panel(self, material, x0, y0, x1, y1, z0, z1, bevel=0.02, **uv):
        """A plate on a wall that faces +Z, from z0 to z1, with sloping sides and no back."""
        a, b, c, d = (x0, y0), (x1, y0), (x1, y1), (x0, y1)
        top = [(x0 + bevel, y0 + bevel, z1), (x1 - bevel, y0 + bevel, z1), (x1 - bevel, y1 - bevel, z1),
               (x0 + bevel, y1 - bevel, z1)]
        bottom = [(*corner, z0) for corner in (a, b, c, d)]
        self.polygon(material, top, **uv)
        for i in range(4):
            j = (i + 1) % 4
            self.polygon(material, [bottom[i], bottom[j], top[j], top[i]])

    def box(self, material, low, high, bevel=0.0, skip="", **uv):
        """A box with beveled edges, without the faces in `skip`, among -x +x -y +y -z +z."""
        x0, y0, z0 = low
        x1, y1, z1 = high
        faces = {
            "+z": [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)],
            "-z": [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)],
            "+x": [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)],
            "-x": [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)],
            "+y": [(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)],
            "-y": [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)],
        }
        middle = ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)

        def shrink(corner, axis):
            """The corner moved inside by the bevel, but for the axis its face looks along."""
            return tuple(value if i == axis else value + (bevel if value < middle[i] else -bevel)
                         for i, value in enumerate(corner))

        for name, corners in faces.items():
            if name not in skip.split():
                self.polygon(material, [shrink(corner, "xyz".index(name[1])) for corner in corners], **uv)
        if bevel <= 0.0:
            return
        # The twelve edges, each between two faces, and the eight corners.
        signs = {0: (x0, x1), 1: (y0, y1), 2: (z0, z1)}
        for axis in range(3):
            first, second = [i for i in range(3) if i != axis]
            for a in range(2):
                for b in range(2):
                    ends = []
                    for value in signs[axis]:
                        corner = [0.0, 0.0, 0.0]
                        corner[axis], corner[first], corner[second] = value, signs[first][a], signs[second][b]
                        ends.append((shrink(corner, first), shrink(corner, second)))
                    outward = [0.0, 0.0, 0.0]
                    outward[first], outward[second] = 2 * a - 1, 2 * b - 1
                    self._facing(material, [ends[0][0], ends[1][0], ends[1][1], ends[0][1]], outward)
        for corner in ((x, y, z) for x in signs[0] for y in signs[1] for z in signs[2]):
            self._facing(material, [shrink(corner, axis) for axis in range(3)], subtract(corner, middle))

    def _facing(self, material, corners, outward):
        normal = cross(subtract(corners[1], corners[0]), subtract(corners[-1], corners[0]))
        self.polygon(material, corners if dot(normal, outward) > 0.0 else corners[::-1])

    def cylinder(self, material, center, radius, y0, y1, sides=20, caps=True, uv_size=1.5):
        """Upright and smooth, with flat ends."""
        part = self._part(material)
        first = len(part["positions"])
        for i in range(sides + 1):
            angle = 2.0 * math.pi * (i % sides) / sides
            normal = (math.sin(angle), 0.0, math.cos(angle))
            for y in (y0, y1):
                part["positions"].append((center[0] + radius * normal[0], y, center[1] + radius * normal[2]))
                part["normals"].append(normal)
                part["tangents"].append((normal[2], 0.0, -normal[0], 1.0))
                part["uvs"].append((2.0 * math.pi * radius * i / sides / uv_size, -y / uv_size))
        for i in range(sides):
            a = first + 2 * i
            part["indices"] += [a, a + 2, a + 3, a, a + 3, a + 1]
        if caps:
            ring = [(center[0] + radius * math.sin(2.0 * math.pi * i / sides),
                     center[1] + radius * math.cos(2.0 * math.pi * i / sides)) for i in range(sides)]
            self.polygon(material, [(x, y1, z) for x, z in ring])
            self.polygon(material, [(x, y0, z) for x, z in reversed(ring)])

    def bounds(self):
        points = [position for part in self.parts.values() for position in part["positions"]]
        return (tuple(min(point[i] for point in points) for i in range(3)),
                tuple(max(point[i] for point in points) for i in range(3)))


# ------------------------------------------------------------------------------------------------ Pieces

PIECES = {}


def piece(function):
    PIECES[function.__name__] = function
    return function


# The pieces of wall are MODULE long, centered on x = 0, with their back at z = 0, and face +Z, the inside of
# the room. Nothing of them goes behind their back: the cell of the room ends there.
HALF = MODULE / 2


def wall_skirt_and_top(mesh, x0=-HALF, x1=HALF):
    """What every wall has: the back, the plate at the floor, the line of light and the plates above it."""
    mesh.polygon("dark", [(x0, 0, 0.01), (x1, 0, 0.01), (x1, HEIGHT, 0.01), (x0, HEIGHT, 0.01)])
    mesh.panel("dark", x0, 0.0, x1, 0.32, 0.01, 0.12, 0.03)
    mesh.panel("light_white", x0, 2.62, x1, 2.68, 0.01, 0.05, 0.005)
    mesh.panel("dark", x0, 2.72, x1, 2.8, 0.01, 0.1, 0.02)
    mesh.panel("panel", x0 + 0.02, 2.84, x1 - 0.02, HEIGHT - 0.08, 0.01, 0.06)


@piece
def wall_plates():
    mesh = Mesh()
    wall_skirt_and_top(mesh)
    for x0, x1 in ((-HALF + 0.02, -0.02), (0.02, HALF - 0.02)):
        mesh.panel("panel", x0, 0.38, x1, 1.28, 0.01, 0.07)
        mesh.panel("panel", x0, 1.34, x1, 2.54, 0.01, 0.07)
    mesh.panel("accent", -HALF + 0.1, 1.0, -HALF + 0.42, 1.08, 0.07, 0.08, 0.005)
    return mesh


@piece
def wall_light():
    mesh = Mesh()
    wall_skirt_and_top(mesh)
    for side in (-1, 1):
        x0, x1 = sorted((side * (HALF - 0.02), side * 0.32))
        mesh.panel("panel", x0, 0.38, x1, 2.54, 0.01, 0.07)
        x0, x1 = sorted((side * 0.28, side * 0.12))
        mesh.panel("dark", x0, 0.38, x1, 2.54, 0.01, 0.13, 0.03)
    mesh.panel("light_blue", -0.06, 0.42, 0.06, 2.5, 0.01, 0.05, 0.01)
    return mesh


@piece
def wall_vents():
    mesh = Mesh()
    wall_skirt_and_top(mesh)
    mesh.panel("panel", -HALF + 0.02, 0.38, -0.8, 2.54, 0.01, 0.07)
    mesh.panel("panel", 0.8, 0.38, HALF - 0.02, 2.54, 0.01, 0.07)
    for i in range(9):
        y = 1.42 + 0.12 * i
        mesh.polygon("steel", [(-0.74, y, 0.1), (0.74, y, 0.1), (0.74, y + 0.09, 0.02), (-0.74, y + 0.09, 0.02)])
        mesh.polygon("steel", [(-0.74, y - 0.02, 0.09), (0.74, y - 0.02, 0.09), (0.74, y, 0.1), (-0.74, y, 0.1)])
    for i, radius in enumerate((0.05, 0.07, 0.05)):
        x = -0.4 + 0.4 * i
        mesh.cylinder("steel", (x, 0.12), radius, 0.32, 1.3, 12, caps=False)
        mesh.box("dark", (x - 0.11, 1.24, 0.01), (x + 0.11, 1.36, 0.22), 0.02, "-z")
    return mesh


@piece
def wall_console():
    mesh = Mesh()
    wall_skirt_and_top(mesh)
    mesh.panel("panel", -HALF + 0.02, 0.38, -1.06, 2.54, 0.01, 0.07)
    mesh.panel("panel", 1.06, 0.38, HALF - 0.02, 2.54, 0.01, 0.07)
    mesh.panel("dark", -1.02, 1.12, 1.02, 2.54, 0.01, 0.12, 0.04)
    mesh.panel("screen", -0.9, 1.3, 0.9, 2.4, 0.12, 0.13, 0.002, fit=True)
    # The desk: its top slopes towards who stands in front of it.
    mesh.box("dark", (-0.95, 0.0, 0.01), (0.95, 0.72, 0.45), 0.02, "-z -y")
    mesh.polygon("panel", [(-1.0, 0.78, 0.62), (1.0, 0.78, 0.62), (1.0, 0.96, 0.12), (-1.0, 0.96, 0.12)])
    mesh.polygon("dark", [(-1.0, 0.7, 0.62), (1.0, 0.7, 0.62), (1.0, 0.78, 0.62), (-1.0, 0.78, 0.62)])
    mesh.polygon("dark", [(-1.0, 0.7, 0.12), (1.0, 0.7, 0.12), (1.0, 0.7, 0.62), (-1.0, 0.7, 0.62)])
    for x, order in ((-1.0, 1), (1.0, -1)):
        mesh.polygon("dark", [(x, 0.7, 0.12), (x, 0.7, 0.62), (x, 0.78, 0.62), (x, 0.96, 0.12)][::order])
    for i in range(6):
        x = -0.8 + 0.32 * i
        light = ("light_blue", "light_orange", "light_blue", "light_blue", "light_red", "light_blue")[i]
        slope = lambda t: (0.785 + 0.18 * t, 0.62 - 0.5 * t)  # along the top, a little above it
        (y0, z0), (y1, z1) = slope(0.35), slope(0.5)
        mesh.polygon(light, [(x - 0.07, y0, z0), (x + 0.07, y0, z0), (x + 0.07, y1, z1), (x - 0.07, y1, z1)])
    return mesh


@piece
def wall_cabinet():
    """A niche behind glass."""
    mesh = Mesh()
    wall_skirt_and_top(mesh)
    mesh.panel("panel", -HALF + 0.02, 0.38, -1.02, 2.54, 0.01, 0.07)
    mesh.panel("panel", 1.02, 0.38, HALF - 0.02, 2.54, 0.01, 0.07)
    for low, high in (((-1.0, 0.32), (-0.92, 2.54)), ((0.92, 0.32), (1.0, 2.54)), ((-0.92, 0.32), (0.92, 0.42)),
                      ((-0.92, 2.44), (0.92, 2.54)), ((-0.92, 1.4), (0.92, 1.44))):
        mesh.box("steel", (*low, 0.01), (*high, 0.42), 0.01, "-z")
    mesh.panel("light_white", -0.86, 2.38, 0.86, 2.42, 0.02, 0.06, 0.005)
    for x, y, radius, height, material in ((-0.6, 0.42, 0.12, 0.6, "accent"), (-0.15, 0.42, 0.1, 0.45, "panel"),
                                           (0.45, 0.42, 0.16, 0.7, "steel"), (-0.45, 1.44, 0.14, 0.5, "steel"),
                                           (0.1, 1.44, 0.09, 0.65, "light_blue"), (0.55, 1.44, 0.12, 0.4, "accent")):
        mesh.cylinder(material, (x, 0.21), radius, y, y + height, 14)
    mesh.polygon("glass", [(-0.92, 0.42, 0.4), (0.92, 0.42, 0.4), (0.92, 2.44, 0.4), (-0.92, 2.44, 0.4)])
    return mesh


@piece
def wall_door():
    """The side of the room of a wall with a door in it: the opening belongs to the corridor."""
    mesh = Mesh()
    half = DOOR_WIDTH / 2
    for x0, x1 in ((-HALF, -half), (half, HALF)):
        mesh.polygon("dark", [(x0, 0, 0.01), (x1, 0, 0.01), (x1, HEIGHT, 0.01), (x0, HEIGHT, 0.01)])
        mesh.box("dark", (x0, 0.0, 0.0), (x1, DOOR_HEIGHT + 0.25, 0.22), 0.04, "-z -y")
        middle = (x0 + x1) / 2
        mesh.panel("light_orange", middle - 0.03, 0.4, middle + 0.03, DOOR_HEIGHT - 0.2, 0.22, 0.235, 0.005)
    mesh.polygon("dark", [(-half, DOOR_HEIGHT, 0.01), (half, DOOR_HEIGHT, 0.01), (half, HEIGHT, 0.01),
                          (-half, HEIGHT, 0.01)])
    mesh.box("dark", (-half, DOOR_HEIGHT, 0.0), (half, DOOR_HEIGHT + 0.25, 0.22), 0.04, "-z -x +x")
    mesh.panel("hazard", -half + 0.06, DOOR_HEIGHT + 0.07, half - 0.06, DOOR_HEIGHT + 0.19, 0.22, 0.225, 0.002)
    mesh.panel("panel", -HALF + 0.02, DOOR_HEIGHT + 0.3, HALF - 0.02, HEIGHT - 0.08, 0.01, 0.06)
    return mesh


@piece
def wall_upper():
    """The rest of the wall of a tall room, from y = 0 on: the level places it above the others."""
    mesh = Mesh()
    mesh.polygon("dark", [(-HALF, 0, 0.01), (HALF, 0, 0.01), (HALF, UPPER, 0.01), (-HALF, UPPER, 0.01)])
    mesh.panel("dark", -HALF, -0.06, HALF, 0.14, 0.01, 0.16, 0.03)
    mesh.panel("panel", -HALF + 0.02, 0.2, HALF - 0.02, UPPER - 0.1, 0.01, 0.07)
    mesh.box("dark", (-0.12, 0.14, 0.0), (0.12, UPPER, 0.2), 0.03, "-z")
    return mesh


@piece
def corner():
    """The column in the corner of a room: the corner is at x = 0, z = 0, and the room towards +X and +Z."""
    mesh = Mesh()
    size, cut = 0.42, 0.2
    points = [(size, 0.0), (size, cut), (cut, size), (0.0, size)]
    for (xa, za), (xb, zb) in zip(points, points[1:]):
        mesh.polygon("dark", [(xb, 0.0, zb), (xa, 0.0, za), (xa, HEIGHT, za), (xb, HEIGHT, zb)])
    a, b = 0.36, 0.64  # along the face at 45 degrees, a line of light just in front of it
    xa, za = size + (cut - size) * a + 0.004, cut + (size - cut) * a + 0.004
    xb, zb = size + (cut - size) * b + 0.004, cut + (size - cut) * b + 0.004
    mesh.polygon("light_white", [(xb, 0.5, zb), (xa, 0.5, za), (xa, 2.5, za), (xb, 2.5, zb)])
    return mesh


# Floors and ceilings cover a square of MODULE meters around the origin.


@piece
def floor_plates():
    mesh = Mesh()
    mesh.polygon("deck", [(-HALF, 0, HALF), (HALF, 0, HALF), (HALF, 0, -HALF), (-HALF, 0, -HALF)])
    return mesh


@piece
def floor_light():
    """A floor with two lines of light in it."""
    mesh = Mesh()
    x = 0.9
    for x0, x1 in ((-HALF, -x - 0.05), (-x + 0.05, x - 0.05), (x + 0.05, HALF)):
        mesh.polygon("deck", [(x0, 0, HALF), (x1, 0, HALF), (x1, 0, -HALF), (x0, 0, -HALF)])
    for side in (-x, x):
        mesh.polygon("light_blue", [(side - 0.05, 0, HALF), (side + 0.05, 0, HALF), (side + 0.05, 0, -HALF),
                                    (side - 0.05, 0, -HALF)])
    return mesh


def ceiling(mesh):
    """Towards -Y, with its plates below y = 0, where the ceiling of the room is."""
    mesh.polygon("dark", [(-HALF, -0.01, -HALF), (HALF, -0.01, -HALF), (HALF, -0.01, HALF), (-HALF, -0.01, HALF)])
    mesh.box("dark", (-HALF, -0.22, -HALF), (HALF, 0.0, -HALF + 0.15), 0.03, "+y -x +x")
    mesh.box("dark", (-HALF, -0.22, HALF - 0.15), (HALF, 0.0, HALF), 0.03, "+y -x +x")


@piece
def ceiling_plates():
    mesh = Mesh()
    ceiling(mesh)
    for x0, x1 in ((-HALF + 0.03, -0.03), (0.03, HALF - 0.03)):
        mesh.box("panel", (x0, -0.1, -HALF + 0.2), (x1, 0.0, HALF - 0.2), 0.03, "+y")
    return mesh


@piece
def ceiling_light():
    mesh = Mesh()
    ceiling(mesh)
    for x0, x1 in ((-HALF + 0.03, -0.45), (0.45, HALF - 0.03)):
        mesh.box("panel", (x0, -0.1, -HALF + 0.2), (x1, 0.0, HALF - 0.2), 0.03, "+y")
    for x0, x1 in ((-0.4, -0.26), (0.26, 0.4)):
        mesh.box("dark", (x0, -0.2, -HALF + 0.2), (x1, 0.0, HALF - 0.2), 0.03, "+y")
    mesh.polygon("light_white", [(-0.26, -0.08, -HALF + 0.25), (0.26, -0.08, -HALF + 0.25),
                                 (0.26, -0.08, HALF - 0.25), (-0.26, -0.08, HALF - 0.25)])
    return mesh


# A corridor goes along Z, with its floor at y = 0 and its middle at x = 0; a piece of it is MODULE long.


def corridor_profile():
    """From the floor on the right to the floor on the left, by the ceiling: the upper corners are cut."""
    half = CORRIDOR_WIDTH / 2
    return [(half, 0.0), (half, 2.1), (half - 0.55, CORRIDOR_HEIGHT), (-half + 0.55, CORRIDOR_HEIGHT),
            (-half, 2.1), (-half, 0.0)]


@piece
def corridor_segment():
    mesh = Mesh()
    half = CORRIDOR_WIDTH / 2
    mesh.polygon("deck", [(-half, 0, HALF), (half, 0, HALF), (half, 0, -HALF), (-half, 0, -HALF)])
    profile = corridor_profile()
    for (xa, ya), (xb, yb) in zip(profile, profile[1:]):
        mesh.polygon("dark", [(xa, ya, -HALF), (xa, ya, HALF), (xb, yb, HALF), (xb, yb, -HALF)])
    for side in (-1, 1):
        # Plates on the walls, and a line of light in each upper corner.
        x = side * half
        inner = x - side * 0.05
        order = -side
        for z0, z1 in ((-HALF + 0.24, -0.02), (0.02, HALF - 0.24)):
            face = [(inner, 0.4, z0), (inner, 0.4, z1), (inner, 1.9, z1), (inner, 1.9, z0)]
            mesh.polygon("panel", face if order > 0 else face[::-1])
            for a, b in ((face[0], face[1]), (face[1], face[2]), (face[2], face[3]), (face[3], face[0])):
                out_a, out_b = (x, a[1], a[2]), (x, b[1], b[2])
                mesh.polygon("panel", [out_a, out_b, b, a] if order > 0 else [b, out_b, out_a, a][::1])
        low, high = 0.35, 0.55  # along the cut corner
        ax, ay = side * (half - 0.55 * low), 2.1 + (CORRIDOR_HEIGHT - 2.1) * low - 0.004
        bx, by = side * (half - 0.55 * high), 2.1 + (CORRIDOR_HEIGHT - 2.1) * high - 0.004
        strip = [(ax - side * 0.004, ay, -HALF + 0.3), (ax - side * 0.004, ay, HALF - 0.3),
                 (bx - side * 0.004, by, HALF - 0.3), (bx - side * 0.004, by, -HALF + 0.3)]
        mesh.polygon("light_white", strip if order < 0 else strip[::-1])
        x0, x1 = sorted((x, x - side * 0.1))
        mesh.box("dark", (x0, 0.0, -HALF), (x1, 0.3, HALF), 0.02, "-y -z +z")
    # The ribs at the two ends.
    for z0, z1 in ((-HALF, -HALF + 0.18), (HALF - 0.18, HALF)):
        shrunk = [(x * 0.9, y if y == 0.0 else y - 0.12) for x, y in profile]
        for i in range(len(profile) - 1):
            (xa, ya), (xb, yb) = shrunk[i], shrunk[i + 1]
            mesh.polygon("steel", [(xa, ya, z0), (xa, ya, z1), (xb, yb, z1), (xb, yb, z0)])
            for z, order in ((z0, 1), (z1, -1)):
                (oa, pa), (ob, pb) = profile[i], profile[i + 1]
                side = [(oa, pa, z), (xa, ya, z), (xb, yb, z), (ob, pb, z)]
                mesh.polygon("steel", side[::order])
    return mesh


@piece
def corridor_end():
    """The wall at the end of a corridor and the opening through it, FRAME deep: the room is at z = 0, towards
    -Z, and the corridor towards +Z."""
    mesh = Mesh()
    half = DOOR_WIDTH / 2
    side = CORRIDOR_WIDTH / 2
    z = FRAME
    mesh.polygon("dark", [(half, 0, z), (side, 0, z), (side, 2.1, z), (side - 0.2, DOOR_HEIGHT, z),
                          (half, DOOR_HEIGHT, z)])
    mesh.polygon("dark", [(-side, 0, z), (-half, 0, z), (-half, DOOR_HEIGHT, z), (-side + 0.2, DOOR_HEIGHT, z),
                          (-side, 2.1, z)])
    mesh.polygon("dark", [(-side + 0.2, DOOR_HEIGHT, z), (side - 0.2, DOOR_HEIGHT, z),
                          (side - 0.55, CORRIDOR_HEIGHT, z), (-side + 0.55, CORRIDOR_HEIGHT, z)])
    mesh.panel("light_orange", -half, DOOR_HEIGHT + 0.12, half, DOOR_HEIGHT + 0.17, z, z + 0.02, 0.005)
    mesh.polygon("steel", [(-half, 0, z), (-half, 0, 0), (-half, DOOR_HEIGHT, 0), (-half, DOOR_HEIGHT, z)])
    mesh.polygon("steel", [(half, 0, 0), (half, 0, z), (half, DOOR_HEIGHT, z), (half, DOOR_HEIGHT, 0)])
    mesh.polygon("steel", [(-half, DOOR_HEIGHT, 0), (half, DOOR_HEIGHT, 0), (half, DOOR_HEIGHT, z),
                           (-half, DOOR_HEIGHT, z)])
    mesh.polygon("hazard", [(-half, 0.004, z), (half, 0.004, z), (half, 0.004, 0), (-half, 0.004, 0)], 0.6)
    return mesh


@piece
def door_leaf():
    """Half of a sliding door, which closes towards -X: at x = 0 there is the edge that meets the other half."""
    mesh = Mesh()
    width = DOOR_WIDTH / 2
    mesh.box("steel", (0.0, 0.01, -0.05), (width, DOOR_HEIGHT, 0.05), 0.02)
    for facing in (-1, 1):
        z = facing * 0.052
        face = [(0.12, 0.3, z), (width - 0.12, 0.3, z), (width - 0.12, 2.1, z), (0.12, 2.1, z)]
        mesh.polygon("accent", face if facing > 0 else face[::-1])
    return mesh


# What stands on the floor, around the origin.


CRATE_HEIGHT = 0.904


@piece
def crate():
    mesh = Mesh()
    half = 0.5
    mesh.box("dark", (-half, 0.0, -half), (half, 0.9, half), 0.05, "-y")
    for turn in range(4):
        def turned(x, y, z, turn=turn):
            for _ in range(turn):
                x, z = z, -x
            return (x, y, z)
        for x0, x1 in ((-0.4, -0.04), (0.04, 0.4)):
            mesh.polygon("panel", [turned(x0, 0.12, half + 0.004), turned(x1, 0.12, half + 0.004),
                                   turned(x1, 0.78, half + 0.004), turned(x0, 0.78, half + 0.004)])
    mesh.polygon("accent", [(-0.38, CRATE_HEIGHT, 0.38), (0.38, CRATE_HEIGHT, 0.38), (0.38, CRATE_HEIGHT, -0.38),
                            (-0.38, CRATE_HEIGHT, -0.38)])
    return mesh


@piece
def tank():
    """A glass cylinder with something that glows in it."""
    mesh = Mesh()
    mesh.cylinder("dark", (0, 0), 0.62, 0.0, 0.35, 24)
    mesh.cylinder("steel", (0, 0), 0.55, 0.35, 0.45, 24)
    mesh.cylinder("light_blue", (0, 0), 0.1, 0.45, 2.0, 12, caps=False)
    mesh.cylinder("glass", (0, 0), 0.48, 0.45, 2.0, 24, caps=False)
    mesh.cylinder("steel", (0, 0), 0.55, 2.0, 2.1, 24)
    mesh.cylinder("dark", (0, 0), 0.62, 2.1, 2.4, 24)
    return mesh


@piece
def table():
    """A low table with a map that glows."""
    mesh = Mesh()
    mesh.box("dark", (-0.55, 0.0, -0.35), (0.55, 0.7, 0.35), 0.04, "-y")
    mesh.box("steel", (-0.95, 0.7, -0.65), (0.95, 0.8, 0.65), 0.03)
    mesh.polygon("screen", [(-0.8, 0.804, 0.5), (0.8, 0.804, 0.5), (0.8, 0.804, -0.5), (-0.8, 0.804, -0.5)], fit=True)
    return mesh


@piece
def partition():
    """A wall of glass, waist-high plates below."""
    mesh = Mesh()
    mesh.box("panel", (-1.2, 0.0, -0.08), (1.2, 0.8, 0.08), 0.03, "-y")
    for x in (-1.2, 1.12):
        mesh.box("steel", (x, 0.8, -0.05), (x + 0.08, 2.1, 0.05), 0.015, "-y")
    mesh.box("steel", (-1.12, 2.02, -0.05), (1.12, 2.1, 0.05), 0.015, "-x +x")
    for facing in (-1, 1):
        z = facing * 0.012
        face = [(-1.12, 0.8, z), (1.12, 0.8, z), (1.12, 2.02, z), (-1.12, 2.02, z)]
        mesh.polygon("glass", face if facing > 0 else face[::-1])
    return mesh


# ---------------------------------------------------------------------------------------------- Textures


def noise_table(rng, size):
    return [[rng.random() for _ in range(size)] for _ in range(size)]


class Noise:
    """Smooth random values from 0 to 1 that repeat at the sides of the texture."""

    def __init__(self, rng, octaves):
        self.octaves = [(noise_table(rng, cells), cells, weight) for cells, weight in octaves]
        self.total = sum(weight for _, _, weight in self.octaves)

    def row(self, v, size):
        values = [0.0] * size
        for table, cells, weight in self.octaves:
            y = v * cells / size
            y0 = int(y)
            fy = y - y0
            fy = fy * fy * (3.0 - 2.0 * fy)
            top, bottom = table[y0 % cells], table[(y0 + 1) % cells]
            line = [a + (b - a) * fy for a, b in zip(top, bottom)]
            line.append(line[0])
            for u in range(size):
                x = u * cells / size
                x0 = int(x)
                fx = x - x0
                values[u] += weight * (line[x0] + (line[x0 + 1] - line[x0]) * fx * fx * (3.0 - 2.0 * fx))
        return [value / self.total for value in values]


def byte(value):
    return 0 if value <= 0.0 else 255 if value >= 1.0 else int(value * 255.0 + 0.5)


def normal_map(heights, size, strength):
    """From heights in meters over a texture of 1.5 m: x to the right, y up, z out."""
    scale = strength * size / 1.5 / 2.0
    rows = []
    for v in range(size):
        above, here, below = heights[v - 1], heights[v], heights[(v + 1) % size]
        row = bytearray()
        for u in range(size):
            x = (here[u - 1] - here[(u + 1) % size]) * scale
            y = (below[u] - above[u]) * scale
            length = math.sqrt(x * x + y * y + 1.0)
            row += bytes((byte(0.5 + 0.5 * x / length), byte(0.5 + 0.5 * y / length), byte(0.5 + 0.5 / length)))
        rows.append(bytes(row))
    return rows


def make_textures(size):
    """The images, each as (width, height, rows of RGB), by name. They do not depend on the seed."""
    rng = random.Random(1)
    textures = {}

    # Painted or bare metal, for everything but the floor: stains and long, thin scratches.
    stains = Noise(rng, ((4, 1.0), (9, 0.6), (23, 0.35), (61, 0.2)))
    grain = Noise(rng, ((size // 4, 1.0),))
    scratches = [0.0] * (size * size)
    for _ in range(90):
        u, v, angle = rng.random() * size, rng.random() * size, (rng.random() - 0.5) * 0.9
        depth = 0.3 + 0.7 * rng.random()
        for step in range(int(size * (0.05 + 0.25 * rng.random()))):
            at = int(v + step * math.sin(angle)) % size * size + int(u + step * math.cos(angle)) % size
            scratches[at] = max(scratches[at], depth)
    color, surface = [], []
    for v in range(size):
        stain, fine = stains.row(v, size), grain.row(v, size)
        line, other = bytearray(), bytearray()
        for u in range(size):
            scratch = scratches[v * size + u]
            shade = byte(0.78 + 0.24 * stain[u] + 0.03 * fine[u] - 0.1 * scratch)
            line += bytes((shade, shade, shade))
            other += bytes((255, byte(0.62 + 0.55 * stain[u] - 0.12 * fine[u] - 0.3 * scratch), 255))
        color.append(bytes(line))
        surface.append(bytes(other))
    textures["metal_color"] = (size, size, color)
    textures["metal_surface"] = (size, size, surface)

    # The floor: two plates by two with a gap around each, bolts at the corners and rows of studs.
    dirt = Noise(rng, ((5, 1.0), (13, 0.6), (37, 0.4)))
    half = size // 2
    gap, edge = size * 0.008, size * 0.02
    bolt_at, bolt_radius = size * 0.045, size * 0.012
    studs = 8
    stud_length, stud_width = size * 0.018, size * 0.0055
    heights, color, surface = [], [], []
    for v in range(size):
        stain = dirt.row(v, size)
        y = v % half
        to_side_y = min(y, half - y)
        row, line, other = [], bytearray(), bytearray()
        for u in range(size):
            x = u % half
            to_side = min(x, half - x, to_side_y)
            height, shade, rough = 0.0, 0.52, 0.42
            if to_side < gap:
                height, shade, rough = -0.006, 0.2, 0.9
            elif to_side < edge:
                height = -0.003 * (edge - to_side) / (edge - gap)
                shade = 0.6
            else:
                bolt = math.hypot(min(x, half - x) - bolt_at, to_side_y - bolt_at)
                if bolt < bolt_radius:
                    height, shade = 0.002, 0.7
                elif to_side > size * 0.075:
                    column, line_number = int(x * studs / half), int(y * studs / half)
                    cx = (x * studs / half - column - 0.5) * half / studs
                    cy = (y * studs / half - line_number - 0.5) * half / studs
                    if (column + line_number) % 2:
                        cx, cy = cy, cx
                    inside = (cx / stud_length) ** 2 + (cy / stud_width) ** 2
                    if inside < 1.0:
                        height, shade, rough = 0.0025 * (1.0 - inside), 0.66, 0.3
            row.append(height)
            shade *= 0.8 + 0.35 * stain[u]
            line += bytes((byte(shade), byte(shade * 1.01), byte(shade * 1.04)))
            other += bytes((255, byte(rough + 0.35 * (stain[u] - 0.5)), 255))
        heights.append(row)
        color.append(bytes(line))
        surface.append(bytes(other))
    textures["deck_color"] = (size, size, color)
    textures["deck_surface"] = (size, size, surface)
    textures["deck_normal"] = (size, size, normal_map(heights, size, 1.0))

    # Yellow and black, at 45 degrees.
    small = size // 4
    textures["hazard"] = (small, small, [
        b"".join(bytes((225, 160, 20)) if (u + v) % small < small // 2 else bytes((28, 28, 30))
                 for u in range(small)) for v in range(small)])

    # What the screens show: a frame, a grid, a curve, columns and lines of text.
    width, height = size, size // 2
    bars = [0.15 + 0.8 * rng.random() for _ in range(16)]
    words = [[rng.random() for _ in range(24)] for _ in range(16)]
    rows = []
    for v in range(height):
        line = bytearray()
        y = v / height
        for u in range(width):
            x = u / width
            red, green, blue = 0.01, 0.05, 0.09
            if x < 0.012 or x > 0.988 or y < 0.024 or y > 0.976:
                red, green, blue = 0.1, 0.55, 0.75
            elif 0.04 < x < 0.62 and 0.1 < y < 0.62:
                gx, gy = (x - 0.04) / 0.58 * 12 % 1.0, (y - 0.1) / 0.52 * 6 % 1.0
                if gx < 0.04 or gy < 0.05:
                    red, green, blue = 0.02, 0.18, 0.28
                curve = 0.36 + 0.13 * math.sin(x * 23.0) * math.cos(x * 9.0) + 0.04 * math.sin(x * 71.0)
                if abs(y - curve) < 0.012:
                    red, green, blue = 0.4, 0.95, 1.0
            elif 0.04 < x < 0.62 and 0.68 < y < 0.92:
                at = (x - 0.04) / 0.58 * len(bars)
                if at % 1.0 < 0.7 and (0.92 - y) / 0.24 < bars[int(at)]:
                    red, green, blue = (1.0, 0.5, 0.1) if bars[int(at)] > 0.8 else (0.1, 0.6, 0.8)
            elif 0.67 < x < 0.95 and 0.1 < y < 0.92:
                at = (y - 0.1) / 0.82 * len(words)
                word = words[int(at)]
                letter = (x - 0.67) / 0.28 * len(word)
                if at % 1.0 < 0.45 and letter < 8 + 16 * word[0] and word[int(letter)] > 0.25 and letter % 1.0 < 0.8:
                    red, green, blue = 0.15, 0.6, 0.7
            line += bytes((byte(red), byte(green), byte(blue)))
        rows.append(bytes(line))
    textures["screen"] = (width, height, rows)
    return textures


def png(width, height, rows):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    # Each row as the difference from the one above, which compresses better.
    filtered = bytearray()
    above = bytes(width * 3)
    for row in rows:
        filtered.append(2)
        filtered += bytes((a - b) & 0xFF for a, b in zip(row, above))
        above = row
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(bytes(filtered), 9)) + chunk(b"IEND", b""))


# --------------------------------------------------------------------------------------------- Materials


def metal(color, metallic, roughness):
    return {"pbrMetallicRoughness": {
        "baseColorFactor": [*color, 1.0], "baseColorTexture": "metal_color", "metallicFactor": metallic,
        "roughnessFactor": roughness, "metallicRoughnessTexture": "metal_surface"}}


def glow(color, luminance):
    """A surface that shines with `luminance`, in cd/m2."""
    return {"pbrMetallicRoughness": {"baseColorFactor": [0.05, 0.05, 0.05, 1.0], "metallicFactor": 0.0},
            "emissiveFactor": list(color),
            "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": luminance}}}


MATERIALS = {
    "panel": metal((0.62, 0.64, 0.66), 0.0, 0.62),
    "dark": metal((0.13, 0.14, 0.16), 0.6, 0.7),
    "steel": metal((0.5, 0.51, 0.53), 1.0, 0.5),
    "accent": metal((0.75, 0.24, 0.04), 0.0, 0.6),
    "deck": {"pbrMetallicRoughness": {
        "baseColorFactor": [0.55, 0.56, 0.6, 1.0], "baseColorTexture": "deck_color", "metallicFactor": 0.7,
        "roughnessFactor": 1.0, "metallicRoughnessTexture": "deck_surface"},
        "normalTexture": "deck_normal"},
    "hazard": {"pbrMetallicRoughness": {"baseColorTexture": "hazard", "metallicFactor": 0.0,
                                        "roughnessFactor": 0.6}},
    "glass": {"pbrMetallicRoughness": {"baseColorFactor": [0.55, 0.8, 0.85, 0.18], "metallicFactor": 0.0,
                                       "roughnessFactor": 0.08}, "alphaMode": "BLEND"},
    "screen": {"pbrMetallicRoughness": {"baseColorFactor": [0.02, 0.02, 0.02, 1.0], "metallicFactor": 0.0,
                                        "roughnessFactor": 0.25},
               "emissiveFactor": [1.0, 1.0, 1.0], "emissiveTexture": "screen",
               "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 60.0}}},
    "light_white": glow((1.0, 0.94, 0.85), 400.0),
    "light_blue": glow((0.12, 0.55, 1.0), 25.0),
    "light_orange": glow((1.0, 0.38, 0.06), 25.0),
    "light_red": glow((1.0, 0.08, 0.04), 20.0),
}

ACCENT_LIGHTS = ((0.15, 0.55, 1.0), (1.0, 0.4, 0.1), (0.2, 1.0, 0.6), (1.0, 0.12, 0.1), (0.7, 0.3, 1.0))


# ------------------------------------------------------------------------------------------------- Level


class Cell:
    """The inside of a room or of a corridor, as a box."""

    def __init__(self, name, low, high):
        self.name, self.low, self.high = name, low, high

    def center(self):
        return tuple((a + b) / 2 for a, b in zip(self.low, self.high))


# Turns around Y, as quaternions: by quarters of a turn, counter-clockwise from above.
QUARTER = math.sqrt(0.5)
TURNS = ((0.0, 0.0, 0.0, 1.0), (0.0, QUARTER, 0.0, QUARTER), (0.0, 1.0, 0.0, 0.0), (0.0, -QUARTER, 0.0, QUARTER))


class Level:
    def __init__(self, rooms, lights, seed):
        # Only random(), whose values are the same in every version of Python.
        self.rng = random.Random(seed)
        self.cells = []
        self.portals = []  # the two cells, the middle of the bottom side, the quarters of a turn
        self.nodes = []  # the name, the piece, the position, the turn
        self.lights = []  # the name, the light, the position
        self.columns = max(1, math.ceil(math.sqrt(rooms)))
        self.plan = [self.plan_room(i) for i in range(rooms)]
        self.doors = [{} for _ in range(rooms)]  # for each room, the module of the door on each side
        corridors = self.plan_corridors()
        for i in range(rooms):
            self.add_room(i)
        for number, (a, b) in enumerate(corridors):
            self.add_corridor(number, a, b)
        self.add_accent_lights(lights - len(self.lights))

    def pick(self, count):
        return min(int(self.rng.random() * count), count - 1)

    def choose(self, options):
        """One of (weight, value)."""
        at = self.rng.random() * sum(weight for weight, _ in options)
        for weight, value in options:
            at -= weight
            if at < 0.0:
                return value
        return options[-1][1]

    def plan_room(self, index):
        """Its rectangle on the map, in modules. The first room is around the origin."""
        width = MIN_ROOM + self.pick(MAX_ROOM - MIN_ROOM + 1)
        depth = MIN_ROOM + self.pick(MAX_ROOM - MIN_ROOM + 1)
        x = index % self.columns * SLOT + self.pick(MAX_ROOM - width + 1)
        z = index // self.columns * SLOT + self.pick(MAX_ROOM - depth + 1)
        tall = self.rng.random() < TALL_ROOMS
        return {"x0": x, "x1": x + width, "z0": z, "z1": z + depth, "height": HEIGHT + (UPPER if tall else 0.0)}

    def plan_corridors(self):
        """Pairs of neighbors: enough to get from any room to any other, and some more, which make rings."""
        count = len(self.plan)
        neighbors = [[] for _ in range(count)]
        for i in range(count):
            for j in ([i + 1] if (i + 1) % self.columns else []) + [i + self.columns]:
                if j < count:
                    neighbors[i].append(j)
                    neighbors[j].append(i)
        reached, corridors = {0}, []
        while len(reached) < count:
            edges = [(i, j) for i in sorted(reached) for j in neighbors[i] if j not in reached]
            i, j = edges[self.pick(len(edges))]
            reached.add(j)
            corridors.append((min(i, j), max(i, j)))
        for i in range(count):
            for j in neighbors[i]:
                if i < j and (i, j) not in corridors and self.rng.random() < MORE_CORRIDORS:
                    corridors.append((i, j))
        # Where each one meets its two rooms: a module that both have.
        for a, b in corridors:
            sideways = b == a + 1
            axis = ("z0", "z1") if sideways else ("x0", "x1")
            low = max(self.plan[a][axis[0]], self.plan[b][axis[0]])
            high = min(self.plan[a][axis[1]], self.plan[b][axis[1]])
            at = low + self.pick(high - low)
            self.doors[a]["+x" if sideways else "+z"] = at
            self.doors[b]["-x" if sideways else "-z"] = at
        return corridors

    def world(self, module):
        """The meters of a line of the map."""
        return module * MODULE

    def place(self, name, position, turn=0):
        self.nodes.append((name, name, position, TURNS[turn % 4]))

    def add_light(self, name, kind, color, intensity, reach, position, cones=None):
        light = {"type": kind, "color": list(color), "intensity": intensity, "range": reach}
        if cones:
            light["spot"] = {"innerConeAngle": cones[0], "outerConeAngle": cones[1]}
        self.lights.append((name, light, position))

    def add_room(self, index):
        room = self.plan[index]
        x0, x1, z0, z1 = (self.world(room[key]) for key in ("x0", "x1", "z0", "z1"))
        name = f"room-{index + 1:02}"
        self.cells.append(Cell(name, (x0, 0.0, z0), (x1, room["height"], z1)))
        self.add_walls(index, room)
        for x, z, turn in ((x0, z0, 0), (x0, z1, 1), (x1, z1, 2), (x1, z0, 3)):
            self.place("corner", (x, 0.0, z), turn)
        for column in range(room["x0"], room["x1"]):
            for row in range(room["z0"], room["z1"]):
                x, z = (column + 0.5) * MODULE, (row + 0.5) * MODULE
                middle = column in (room["x0"] + (room["x1"] - room["x0"]) // 2,)
                self.place("floor_light" if middle else "floor_plates", (x, 0.0, z))
                lit = (column - room["x0"]) % 2 == 1 and (row - room["z0"]) % 2 == 1
                self.place("ceiling_light" if lit else "ceiling_plates", (x, room["height"], z))
                if lit:
                    self.add_light(f"{name} ceiling", "spot", (1.0, 0.93, 0.84),
                                   170.0 if room["height"] == HEIGHT else 330.0, room["height"] + 5.0,
                                   (x, room["height"] - 0.25, z), (0.6, 1.25))
        self.furnish(room)

    def add_walls(self, index, room):
        """All around, with a door where a corridor starts."""
        sides = (("-z", 0, "x0", "x1"), ("+z", 2, "x0", "x1"), ("-x", 1, "z0", "z1"), ("+x", 3, "z0", "z1"))
        for side, turn, low, high in sides:
            line = self.world(room[{"-z": "z0", "+z": "z1", "-x": "x0", "+x": "x1"}[side]])
            for module in range(room[low], room[high]):
                along = (module + 0.5) * MODULE
                position = (along, 0.0, line) if side[1] == "z" else (line, 0.0, along)
                if self.doors[index].get(side) == module:
                    wall = "wall_door"
                else:
                    wall = self.choose(((5, "wall_plates"), (2, "wall_light"), (2, "wall_vents"),
                                        (2, "wall_console"), (1.5, "wall_cabinet")))
                self.place(wall, position, turn)
                if room["height"] > HEIGHT:
                    self.place("wall_upper", (position[0], HEIGHT, position[2]), turn)

    def furnish(self, room):
        """Objects on some of the modules that are neither in the middle nor in front of a door."""
        doors = set()
        index = self.plan.index(room)
        for side, module in self.doors[index].items():
            doors.add({"-x": (room["x0"], module), "+x": (room["x1"] - 1, module), "-z": (module, room["z0"]),
                       "+z": (module, room["z1"] - 1)}[side])
        middle = ((room["x0"] + room["x1"] - 1) / 2, (room["z0"] + room["z1"] - 1) / 2)
        for column in range(room["x0"], room["x1"]):
            for row in range(room["z0"], room["z1"]):
                if (column, row) in doors or max(abs(column - middle[0]), abs(row - middle[1])) < 0.75:
                    continue
                x, z = (column + 0.5) * MODULE, (row + 0.5) * MODULE
                what = self.choose(((5, None), (2, "crates"), (1.5, "tank"), (1.2, "table"), (1, "partition")))
                turn = self.pick(4)
                if what == "crates":
                    # They can move: none is inside another, or in what stands against the wall.
                    first = x - (0.75 if column == room["x1"] - 1 else 0.3)
                    self.place("crate", (first, 0.0, z - 0.2), turn)
                    if self.rng.random() < 0.6:
                        self.place("crate", (first + 1.11, 0.0, z + 0.1), turn + 1)
                    if self.rng.random() < 0.4:
                        self.place("crate", (first + 0.05, CRATE_HEIGHT, z - 0.15), turn + 1)
                elif what is not None:
                    self.place(what, (x, 0.0, z), turn)

    def add_corridor(self, number, a, b):
        sideways = b == a + 1
        side = "+x" if sideways else "+z"
        name = f"corridor-{number + 1:02}"
        across = (self.doors[a][side] + 0.5) * MODULE
        start = self.plan[a]["x1" if sideways else "z1"]
        end = self.plan[b]["x0" if sideways else "z0"]
        half = CORRIDOR_WIDTH / 2

        def at(along, height=0.0):
            return (along, height, across) if sideways else (across, height, along)

        def volume(along, offset, height):
            return (along, height, across + offset) if sideways else (across + offset, height, along)

        first, last = self.world(start), self.world(end)
        self.cells.append(Cell(name, volume(first, -half, 0.0), volume(last, half, CORRIDOR_HEIGHT)))
        # A piece of corridor goes along Z: a quarter of a turn brings its +Z to +X.
        turn = 1 if sideways else 0
        for module in range(start, end):
            self.place("corridor_segment", at((module + 0.5) * MODULE), turn)
        self.place("corridor_end", at(first), turn)
        self.place("corridor_end", at(last), turn + 2)
        for place, room in ((first, a), (last, b)):
            self.portals.append((self.cells[room].name, name, at(place), turn))
            inside = place + (FRAME / 2 if place == first else -FRAME / 2)
            open_width = DOOR_WIDTH / 2 - 0.1
            for facing in (0, 2):
                offset = open_width if facing == 0 else -open_width
                if sideways:  # +X of the piece goes to -Z
                    self.place("door_leaf", volume(inside, -offset, 0.0), turn + facing)
                else:
                    self.place("door_leaf", volume(inside, offset, 0.0), turn + facing)
        length = last - first
        count = max(1, round(length / 6.0))
        for i in range(count):
            self.add_light(f"{name} light", "point", (0.85, 0.93, 1.0), 26.0, 6.0,
                           at(first + length * (i + 0.5) / count, CORRIDOR_HEIGHT - 0.45))

    def add_accent_lights(self, count):
        """Small lights of many colors, until there are as many as somebody asked for."""
        rooms = [cell for cell in self.cells if cell.name.startswith("room")]
        for i in range(max(0, count)):
            cell = rooms[i % len(rooms)]
            position = tuple(low + 0.6 + (high - low - 1.2) * self.rng.random()
                             for low, high in zip(cell.low, cell.high))
            self.add_light(f"{cell.name} accent", "point", ACCENT_LIGHTS[self.pick(len(ACCENT_LIGHTS))], 9.0, 3.0,
                           (position[0], 0.3 + 1.9 * self.rng.random(), position[2]))


# -------------------------------------------------------------------------------------------------- glTF


class Buffer:
    """The binary part of the file: every piece of data starts at a multiple of four bytes."""

    def __init__(self):
        self.data = bytearray()
        self.views = []
        self.accessors = []

    def view(self, payload, target=None):
        while len(self.data) % 4:
            self.data.append(0)
        view = {"buffer": 0, "byteOffset": len(self.data), "byteLength": len(payload)}
        if target is not None:
            view["target"] = target
        self.data += payload
        self.views.append(view)
        return len(self.views) - 1

    def vectors(self, kind, rows, with_bounds=False):
        rows = [tuple(tidy(value) for value in row) for row in rows]
        accessor = {"bufferView": self.view(b"".join(struct.pack(f"<{len(row)}f", *row) for row in rows), ARRAY_BUFFER),
                    "componentType": FLOAT, "count": len(rows), "type": kind}
        if with_bounds:  # of the numbers that the file holds, which are rounded to 32 bits
            stored = [struct.unpack(f"<{len(row)}f", struct.pack(f"<{len(row)}f", *row)) for row in rows]
            accessor["min"] = [min(row[i] for row in stored) for i in range(3)]
            accessor["max"] = [max(row[i] for row in stored) for i in range(3)]
        self.accessors.append(accessor)
        return len(self.accessors) - 1

    def indices(self, values, vertex_count):
        kind, letter = (UNSIGNED_SHORT, "H") if vertex_count < 65535 else (UNSIGNED_INT, "I")
        payload = struct.pack(f"<{len(values)}{letter}", *values)
        self.accessors.append({"bufferView": self.view(payload, ELEMENT_ARRAY_BUFFER), "componentType": kind,
                               "count": len(values), "type": "SCALAR"})
        return len(self.accessors) - 1


def tidy(value):
    """Rounded, so that two machines whose mathematics differ in the last digit write the same file."""
    return round(value, 5) + 0.0


def box_of(mesh):
    """What takes the place of a piece in a plain level."""
    low, high = mesh.bounds()
    box = Mesh()
    box.box("panel", low, tuple(b if b > a else a + 0.01 for a, b in zip(low, high)))
    return box


def write_glb(level, path, texture_size, plain):
    buffer = Buffer()
    images, textures, materials = [], [], []
    texture_numbers = {}
    if not plain:
        for name, (width, height, rows) in make_textures(texture_size).items():
            texture_numbers[name] = len(textures)
            textures.append({"sampler": 0, "source": len(images)})
            images.append({"name": name, "mimeType": "image/png", "bufferView": buffer.view(png(width, height, rows))})

    def with_textures(value):
        if not isinstance(value, dict):
            return value
        result = {}
        for key, inside in value.items():
            if key.endswith("Texture"):
                if not plain:
                    result[key] = {"index": texture_numbers[inside]}
            else:
                result[key] = with_textures(inside)
        return result

    material_numbers = {}
    for name in ("panel",) if plain else MATERIALS:
        material_numbers[name] = len(materials)
        materials.append({"name": name, **with_textures(MATERIALS[name])})

    meshes, mesh_numbers = [], {}

    def add_mesh(name, mesh, shape_only=False):
        primitives = []
        for material, part in mesh.parts.items():
            attributes = {"POSITION": buffer.vectors("VEC3", part["positions"], with_bounds=True)}
            if not shape_only:
                attributes["NORMAL"] = buffer.vectors("VEC3", part["normals"])
            if not shape_only and not plain:
                attributes["TANGENT"] = buffer.vectors("VEC4", part["tangents"])
                attributes["TEXCOORD_0"] = buffer.vectors("VEC2", part["uvs"])
            primitive = {"attributes": attributes, "indices": buffer.indices(part["indices"], len(part["positions"]))}
            if not shape_only:
                primitive["material"] = material_numbers[material]
            primitives.append(primitive)
        mesh_numbers[name] = len(meshes)
        meshes.append({"name": name, "primitives": primitives})

    used = {name for _, name, _, _ in level.nodes}
    for name, function in PIECES.items():
        if name in used:
            mesh = function()
            add_mesh(name, box_of(mesh) if plain else mesh)
    unit = Mesh()  # each cell is this box, and each portal this square, with a scale
    unit.box("shape", (-0.5, -0.5, -0.5), (0.5, 0.5, 0.5))
    add_mesh("cell", unit, shape_only=True)
    square = Mesh()
    square.polygon("shape", [(-0.5, 0.0, 0.0), (0.5, 0.0, 0.0), (0.5, 1.0, 0.0), (-0.5, 1.0, 0.0)])
    add_mesh("portal", square, shape_only=True)

    nodes = []

    def add_node(name, position, turn=TURNS[0], **more):
        node = {"name": name, "translation": [tidy(value) for value in position]}
        if turn != TURNS[0]:
            node["rotation"] = list(turn)
        nodes.append({**node, **more})

    for cell in level.cells:
        size = [tidy(b - a) for a, b in zip(cell.low, cell.high)]
        add_node(f"cell.{cell.name}", cell.center(), mesh=mesh_numbers["cell"], scale=size)
    for a, b, position, turn in level.portals:
        add_node(f"portal.{a}.{b}", position, TURNS[turn], mesh=mesh_numbers["portal"],
                 scale=[DOOR_WIDTH, DOOR_HEIGHT, 1.0])
    for name, mesh, position, turn in level.nodes:
        add_node(name, position, turn, mesh=mesh_numbers[mesh])
    down = (-QUARTER, 0.0, 0.0, QUARTER)  # a light shines along -Z
    lights = []
    for name, light, position in level.lights:
        add_node(name, position, down if light["type"] == "spot" else TURNS[0],
                 extensions={"KHR_lights_punctual": {"light": len(lights)}})
        lights.append({"name": name, **light})

    document = {
        "asset": {"version": "2.0", "generator": "KayEngine make_test_level.py", "copyright": "MIT License, KayEngine"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "meshes": meshes,
        "materials": materials,
        "accessors": buffer.accessors,
        "bufferViews": buffer.views,
        "buffers": [{"byteLength": len(buffer.data)}],
        "extensionsUsed": ["KHR_lights_punctual"] + ([] if plain else ["KHR_materials_emissive_strength"]),
        "extensions": {"KHR_lights_punctual": {"lights": lights}},
    }
    if images:
        document |= {"images": images, "textures": textures, "samplers": [{"wrapS": 10497, "wrapT": 10497}]}
    text = json.dumps(document, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    data = bytes(buffer.data) + b"\0" * (-len(buffer.data) % 4)
    path.write_bytes(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(text) + 8 + len(data)) +
                     struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(data), b"BIN\0") + data)


def main():
    parser = argparse.ArgumentParser(description="Writes a science-fiction level of many rooms.")
    parser.add_argument("--rooms", type=int, default=12, help="how many rooms, from 1 to 1000 (default: 12)")
    parser.add_argument("--lights", type=int, default=0,
                        help="add small lights until there are this many: without them, those of the rooms")
    parser.add_argument("--seed", type=int, default=1, help="another number gives another level (default: 1)")
    parser.add_argument("--texture-size", type=int, default=512, help="a power of two, from 64 to 2048")
    parser.add_argument("--plain", action="store_true", help="boxes in place of the pieces, and no textures")
    parser.add_argument("--output", type=pathlib.Path, default=pathlib.Path(__file__).with_name("test-level.glb"))
    options = parser.parse_args()
    if not 1 <= options.rooms <= 1000 or not 0 <= options.lights <= 100000:
        parser.error("--rooms goes from 1 to 1000, --lights from 0 to 100000")
    if options.texture_size not in (64, 128, 256, 512, 1024, 2048):
        parser.error("--texture-size must be a power of two from 64 to 2048")
    level = Level(options.rooms, options.lights, options.seed)
    write_glb(level, options.output, options.texture_size, options.plain)
    print(f"{options.output}: {len(level.cells)} cells ({options.rooms} rooms), {len(level.portals)} portals, "
          f"{len(level.nodes)} objects, {len(level.lights)} lights, {options.output.stat().st_size / 1048576:.1f} MiB")


if __name__ == "__main__":
    main()
