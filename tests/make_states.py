#!/usr/bin/env python3
"""make_states.py out.ppm: the still picture of tests/homebrew/states.c, calculated without a graphics chip and without RocsU's code."""
import sys
W, H = 1280, 720
picture = [[(.1, .1, .15)] * W for _ in range(H)]

def bar(x0, y0, x1, y1, color, part=1):
    for y in range(y0, y1):
        for x in range(x0, x1): picture[y][x] = tuple(int((n * part + o * (1 - part)) * 255 + .5) / 255 for n, o in zip(color, picture[y][x]))

bar(100, 100, 300, 300, (1, 0, 0)); bar(200, 200, 640, 400, (1, 1, 1), .5)  # the left side, colors are mixed
bar(100, 450, 300, 650, (0, 0, 1), .5)
bar(700, 100, 800, 200, (0, 1, 0)); bar(900, 100, 1000, 200, (0, 1, 1))     # two strips
bar(700, 300, 1000, 400, (1, 0, 1))
bar(640, 500, 1280, 501, (1, 1, 1))                                         # lines
bar(700, 540, 701, 640, (1, .5, 0)); bar(900, 540, 901, 640, (1, .5, 0))
bar(1100, 540, 1200, 640, (1, 1, 0))

with open(sys.argv[1], "wb") as f:
    f.write(b"P6\n%d %d\n255\n" % (W, H))
    f.write(bytes(int(c * 255 + .5) for row in picture for p in row for c in p))
