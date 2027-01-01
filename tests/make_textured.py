#!/usr/bin/env python3
"""make_textured.py out.ppm [floats]: the still picture of tests/homebrew/textured.c, calculated without a graphics chip, without the shaders and without RocsU's code.
floats: the points of the third texture are mixed.
All edges, also those between the points of a texture, run between the centers of the points on the screen."""
import sys
from math import floor
W, H = 1280, 720
LIGHT = (.8, 1, .65)

def colors(x, y): return ((x ^ y) * 4 & 255) / 255, (64 + x * 2) / 255, (255 - y * 3) / 255
def packed(x, y):
    a, b = x // 4, y // 4
    return (a / 31, 20 / 63, (31 - b) / 31) if (x ^ y) & 2 else ((31 - a) / 31, b * 4 / 63, 8 / 31)
def rings(x, y): return ((255 - ((x - 32) ** 2 + (y - 32) ** 2) // 8) / 255,) * 3

def look(texture, x, y):
    if not (texture is rings and "floats" in sys.argv): return texture(floor(x), floor(y))
    i, j = floor(x - .5), floor(y - .5)
    p, q = x - .5 - i, y - .5 - j
    return tuple((a * (1 - p) + b * p) * (1 - q) + (c * (1 - p) + d * p) * q for a, b, c, d in zip(texture(i, j), texture(i + 1, j), texture(i, j + 1), texture(i + 1, j + 1)))

def cube(picture, near, center, size, texture, seen):
    """size: half a side to the right, half a side down, half a side up. seen: how many of the 64 points are on one side"""
    r, d, u = size
    screen = lambda p: (center[0] + r * (p[0] - p[2]), center[1] + d * (p[0] + p[2]) - u * p[1])
    for axis in range(3):  # the three sides one can see: right, top, left
        i, j = (axis + 1) % 3, (axis + 2) % 3
        at = lambda a, b: [1 if k == axis else a if k == i else b for k in range(3)]
        (x0, y0), (xa, ya), (xb, yb) = screen(at(0, 0)), screen(at(1, 0)), screen(at(0, 1))
        ax, ay, bx, by = xa - x0, ya - y0, xb - x0, yb - y0
        det = ax * by - ay * bx
        for y in range(max(0, int(y0) - 200), min(len(picture), int(y0) + 200)):
            for x in range(max(0, int(x0) - 200), min(len(picture[0]), int(x0) + 200)):
                X, Y = x + .5 - x0, y + .5 - y0
                a, b = (X * by - Y * bx) / det, (ax * Y - ay * X) / det
                if not (-1 < a < 1 and -1 < b < 1): continue
                z = .5 - .05 * sum(at(a, b))
                if z >= near[y][x]: continue
                near[y][x] = z
                c = look(texture, 32 + a * seen / 2, 32 + b * seen / 2)
                picture[y][x] = tuple(v * LIGHT[axis] for v in c)

picture = [[(.02, .07, .16)] * W for _ in range(H)]
near = [[1.0] * W for _ in range(H)]
for center, texture in ((180, 252), colors), ((480, 432), packed), ((790, 252), rings): cube(picture, near, center, (80, 40, 90), texture, 40)
small = [[(.4, .2, .1)] * 256 for _ in range(256)]
cube(small, [[1.0] * 256 for _ in range(256)], (128, 128), (40, 20, 45), colors, 20)
def put(x0, y0, size, f):
    for y in range(size):
        for x in range(size): picture[y0 + y][x0 + x] = f(x, y)
put(960, 56, 256, lambda x, y: small[y][x])
put(960, 400, 128, lambda x, y: (x * 2 / 255, y * 2 / 255, 128 / 255))
put(1120, 400, 64, lambda x, y: (x * 4 / 255, (255 - y * 4) / 255, 0))

with open(sys.argv[1], "wb") as f:
    f.write(b"P6\n%d %d\n255\n" % (W, H))
    f.write(bytes(int(min(c, 1) * 255 + .5) for row in picture for p in row for c in p))
