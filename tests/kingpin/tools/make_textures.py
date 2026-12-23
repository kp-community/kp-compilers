"""Writes the Kingpin test textures, testmaps/kingpin/textures/kpc/*.tga: uncompressed 32-bit TGA files drawn here.

    python tests/kingpin/tools/make_textures.py

Run it again after changing a texture below; the .tga files are committed.
"""
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "..", "testmaps", "kingpin", "textures", "kpc")


def tga(path, width, height, pixel):
    """pixel(x, y) -> (r, g, b, a), y = 0 the top row"""
    # id length, colour map type, image type 2 (true colour), colour map spec, x and y origin, size, 32 bits per
    # pixel, descriptor: 8 alpha bits, top-left origin
    header = struct.pack("<BBB5sHHHHBB", 0, 0, 2, b"\0" * 5, 0, 0, width, height, 32, 0x28)
    data = bytearray()
    for y in range(height):
        for x in range(width):
            r, g, b, a = pixel(x, y)
            data += bytes((b, g, r, a))
    with open(path, "wb") as f:
        f.write(header + data)


def checker(c1, c2, size=16):
    return lambda x, y: c1 if ((x // size) + (y // size)) % 2 == 0 else c2


def fence(x, y):
    # a grid of bars with see-through holes between them
    bar = x % 16 < 4 or y % 16 < 4
    return (90, 90, 96, 255) if bar else (0, 0, 0, 0)


def brick_red(x, y):
    # red bricks 32 x 16 in courses offset by half a brick, with grey mortar between them
    mortar = y % 16 < 2 or (x + 16 * (y // 16 % 2)) % 32 < 2
    return (150, 150, 140, 255) if mortar else (170, 50, 40, 255)


TEXTURES = {
    "wall": (64, 64, checker((120, 100, 80, 255), (100, 84, 66, 255))),
    "far": (96, 80, checker((90, 130, 90, 255), (70, 104, 70, 255))),
    "floor": (64, 64, checker((80, 80, 80, 255), (64, 64, 64, 255), 32)),
    "fence": (64, 64, fence),
    "brick_red": (64, 64, brick_red),
    "glass": (64, 64, lambda x, y: (150, 190, 210, 128)),
    "light_warm": (64, 64, lambda x, y: (255, 200, 140, 255)),
    "light_cool": (64, 64, lambda x, y: (140, 180, 255, 255)),
    "sky": (64, 64, lambda x, y: (60, 90, 160 + y, 255)),
    "size_tga": (64, 32, checker((200, 40, 40, 255), (40, 40, 200, 255), 8)),
}

if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for name, (width, height, pixel) in TEXTURES.items():
        tga(os.path.join(OUT, name + ".tga"), width, height, pixel)
