# SPDX-License-Identifier: MIT
# Regenerates the test images of tests/assets/ImageTests.cpp. The files are committed, so this only runs when
# they need to change:  python3 tests/assets/data/make_test_images.py
# The PNG needs only the standard library; the JPEG needs Pillow (Fedora: python3-pillow).
import pathlib
import struct
import zlib

HERE = pathlib.Path(__file__).resolve().parent


def write_png(path, pixels):
    """RGBA, 8 bits per channel, no interlacing; `pixels` is a list of rows of (r, g, b, a)."""
    height = len(pixels)
    width = len(pixels[0])
    raw = b"".join(b"\x00" + b"".join(bytes(pixel) for pixel in row) for row in pixels)

    def chunk(kind, data):
        crc = zlib.crc32(kind + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", crc)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    path.write_bytes(png)


# Red, half-transparent green / blue, fully transparent white.
write_png(HERE / "rgba_2x2.png", [
    [(255, 0, 0, 255), (0, 255, 0, 128)],
    [(0, 0, 255, 255), (255, 255, 255, 0)],
])

# A uniform 16x8 orange JPEG: a flat color survives the compression almost unchanged.
from PIL import Image  # noqa: E402  (only needed for the JPEG)

Image.new("RGB", (16, 8), (200, 100, 50)).save(HERE / "orange_16x8.jpg", quality=100, subsampling=0)
