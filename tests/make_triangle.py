#!/usr/bin/env python3
"""make_triangle.py out.ppm [srgb]: the still picture of tests/homebrew/triangle.c, calculated without a graphics chip and without RocsU's code.
All edges run exactly between the centers of the points, so every correct graphics chip fills the same ones."""
import sys
W, H = 1280, 720
back = (.1, .1, .15)
picture = [[back] * W for _ in range(H)]

def bar(y0, y1, x0, x1, color):
    for y in range(y0, y1):
        for x in range(x0, x1): picture[y][x] = color(x + .5, y + .5, picture[y][x])

bar(300, 420, 200, 1080, lambda x, y, old: (.25 + .25 * (x - 200) / 880, .3, .4))  # behind the triangle, so first here
for y in range(120, 600):
    down = (y + .5 - 120) / 480                       # 0 at the top, 1 at the bottom
    left, right = 640 - 240 * down, 640 + 240 * down
    for x in range(W):
        if left < x + .5 < right:
            green = (x + .5 - left) / (right - left) * down
            picture[y][x] = (1 - down, green, down - green)
bar(440, 560, 560, 680, lambda x, y, old: tuple(c * .5 + .5 for c in old))  # half white

def number(c):
    c = int(c * 255 + .5)  # the picture that the program draws has 256 steps
    if len(sys.argv) < 3: return c
    c /= 255
    return int((c * 12.92 if c <= .0031308 else 1.055 * c ** (1 / 2.4) - .055) * 255 + .5)

with open(sys.argv[1], "wb") as f:
    f.write(b"P6\n%d %d\n255\n" % (W, H))
    f.write(bytes(number(c) for row in picture for p in row for c in p))
