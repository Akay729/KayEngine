#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Makes DfgTable.inc, the table of render::DfgTable: how much of the light that comes evenly from all around
the specular lobe of shaders/common/brdf.slang reflects, for each angle of view and each roughness.

    python3 -I make_dfg_table.py

Each entry has two numbers, A and B: a surface whose reflectance at normal incidence is f0 reflects f0 * A + B
(the split sum of Karis, "Real Shading in Unreal Engine 4", 2013). They are parts of 65535, columns first. The
square root of the cosine between the normal and the view goes from 0 to 1 along the columns, the perceptual
roughness along the rows, first and last entry included. tests/render/DfgTableTests.cpp computes them again in
another way. It takes about two seconds.
"""
import math
import pathlib

SIDE = 32
ANGLES = 128  # samples of the half vector from the normal, and around it
TURNS = 48
MIN_ROUGHNESS = 0.045  # kMinPerceptualRoughness
MIN_COSINE = 1e-4  # kMinNDotV


def entry(n_dot_v, roughness):
    alpha2 = roughness**4
    view_x = math.sqrt(1.0 - n_dot_v * n_dot_v)
    smith_v = math.sqrt(n_dot_v * n_dot_v * (1.0 - alpha2) + alpha2)
    cosines = [math.cos(math.pi * (turn + 0.5) / TURNS) for turn in range(TURNS)]
    a = 0.0
    b = 0.0
    for i in range(ANGLES):
        # Half vectors as likely as the distribution of the microfacets, and then more of them where they lie along
        # the surface: there the lobe has a peak, 1 / cosine, that `step` levels.
        step = (i + 0.5) / ANGLES
        u = 1.0 - step * step
        cosine2 = (1.0 - u) / (1.0 + (alpha2 - 1.0) * u)
        cosine = math.sqrt(cosine2)
        side = view_x * math.sqrt(max(0.0, 1.0 - cosine2))
        for turn in cosines:
            v_dot_h = side * turn + n_dot_v * cosine
            n_dot_l = 2.0 * v_dot_h * cosine - n_dot_v
            if n_dot_l <= 0.0 or v_dot_h <= 0.0:
                continue
            smith_l = math.sqrt(n_dot_l * n_dot_l * (1.0 - alpha2) + alpha2)
            weight = 4.0 * step * n_dot_l * v_dot_h / (cosine * (n_dot_l * smith_v + n_dot_v * smith_l))
            fresnel = (1.0 - v_dot_h) ** 5
            a += (1.0 - fresnel) * weight
            b += fresnel * weight
    samples = ANGLES * TURNS
    return a / samples, b / samples


def main():
    lines = [
        "// SPDX-License-Identifier: MIT",
        "// Made by make_dfg_table.py: do not change it by hand.",
    ]
    numbers = []
    for row in range(SIDE):
        roughness = max(MIN_ROUGHNESS, row / (SIDE - 1))
        for column in range(SIDE):
            n_dot_v = max(MIN_COSINE, (column / (SIDE - 1)) ** 2)
            for value in entry(n_dot_v, roughness):
                numbers.append(f"{round(min(max(value, 0.0), 1.0) * 65535)},")
    line = ""
    for number in numbers:
        if len(line) + 1 + len(number) > 110:
            lines.append(line)
            line = ""
        line += (" " if line else "") + number
    lines.append(line)
    pathlib.Path(__file__).with_name("DfgTable.inc").write_text("\n".join(lines) + "\n", encoding="utf-8")


main()
