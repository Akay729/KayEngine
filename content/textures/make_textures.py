# SPDX-License-Identifier: MIT
"""Writes the textures in this folder. Standard library only: python3 make_textures.py

checker.png, 256x256: the sandbox cube's texture. Light and dark tiles with a darker border, and two
markers that show how the image is oriented on a face: a red tile at the top-left corner and a green one at
the top-right corner. A rotated or mirrored image moves them elsewhere.
"""

import pathlib
import struct
import zlib

SIZE = 256
TILE = 32
BORDER = 2
LIGHT = (235, 225, 205)
DARK = (60, 80, 110)
TOP_LEFT = (200, 60, 50)
TOP_RIGHT = (70, 160, 80)


def tile_color(column: int, row: int) -> tuple[int, int, int]:
    last = SIZE // TILE - 1
    if row == 0 and column == 0:
        return TOP_LEFT
    if row == 0 and column == last:
        return TOP_RIGHT
    return LIGHT if (column + row) % 2 == 0 else DARK


def pixel(x: int, y: int) -> tuple[int, int, int]:
    color = tile_color(x // TILE, y // TILE)
    inside_x = x % TILE
    inside_y = y % TILE
    on_border = min(inside_x, inside_y, TILE - 1 - inside_x, TILE - 1 - inside_y) < BORDER
    if on_border:
        return tuple(channel * 4 // 5 for channel in color)
    return color


def png_chunk(kind: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def write_png(path: pathlib.Path) -> None:
    rows = bytearray()
    for y in range(SIZE):
        rows.append(0)  # filter: none
        for x in range(SIZE):
            rows.extend(pixel(x, y))
    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)  # 8-bit RGB
    png = b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header)
    png += png_chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + png_chunk(b"IEND", b"")
    path.write_bytes(png)


if __name__ == "__main__":
    write_png(pathlib.Path(__file__).with_name("checker.png"))
