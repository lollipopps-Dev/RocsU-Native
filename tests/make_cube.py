#!/usr/bin/env python3
"""make_cube.py out.ppm: the still picture of tests/homebrew/cube.c, calculated without a graphics chip, without the shaders and without RocsU's code.
All edges run between the centers of the points, never through one."""
import sys
W, H = 1280, 720
picture = [[(.02, .07, .16)] * W for _ in range(H)]
near = [[1.0] * W for _ in range(H)]
LIGHT, AROUND = (.48, .8, .36), (.25, .2, .3)
CUBES = [((-1.5, 0, 1.5), (1, .45, .3)), ((1.5, 0, -1.5), (.35, .85, .5)), ((1.5, 0, 1.5), (.4, .6, 1))]

def screen(p): return 640 + 80 * (p[0] - p[2]), 300 + 40 * (p[0] + p[2]) - 90 * p[1]

for place, color in CUBES:
    for axis in range(3):  # the three sides one can see: right, top, left
        i, j = (axis + 1) % 3, (axis + 2) % 3
        at = lambda a, b: [place[k] + (1 if k == axis else a if k == i else b) for k in range(3)]
        (x0, y0), (xa, ya), (xb, yb) = screen(at(0, 0)), screen(at(1, 0)), screen(at(0, 1))
        ax, ay, bx, by = xa - x0, ya - y0, xb - x0, yb - y0
        d = ax * by - ay * bx
        for y in range(int(y0) - 200, int(y0) + 200):
            for x in range(int(x0) - 200, int(x0) + 200):
                X, Y = x + .5 - x0, y + .5 - y0
                a, b = (X * by - Y * bx) / d, (ax * Y - ay * X) / d
                if not (-1 < a < 1 and -1 < b < 1): continue
                z = .5 - .05 * sum(at(a, b))
                if z >= near[y][x]: continue
                near[y][x] = z
                q = (1 + a * a + b * b) * .3
                shade = 1 - .1 * (q + q * q + q ** 3)
                picture[y][x] = tuple(color[k] * (AROUND[k] + LIGHT[axis] * .75) * shade for k in range(3))

with open(sys.argv[1], "wb") as f:
    f.write(b"P6\n%d %d\n255\n" % (W, H))
    f.write(bytes(int(min(c, 1) * 255 + .5) for row in picture for p in row for c in p))
