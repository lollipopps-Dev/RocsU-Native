#!/usr/bin/env python3
"""Draws RocsU Cut, the app's own typeface, and writes the .ttf files.

Every letter is described here as a few pen strokes; nothing is taken from another font. The idea: letters cut like a
stone. Round shapes have flat corners, and the top left and bottom right corners are cut deeper, like the app's buttons.

  pip install fonttools shapely        (only needed to change the font, not to build the app)
  design/font/make_font.py android/app/src/main/res/font
"""
import sys, pathlib
from fontTools.fontBuilder import FontBuilder
from fontTools.feaLib.builder import addOpenTypeFeaturesFromString
from fontTools.pens.ttGlyphPen import TTGlyphPen
from shapely.affinity import scale, translate
from shapely.geometry import LineString, LinearRing, Polygon, box
from shapely.geometry.polygon import orient
from shapely.ops import unary_union

CAP, XH, ASC, DESC = 700, 520, 740, -190
FLAT = 0.86          # sideways strokes are a little thinner, so they look equal

class Pen:
    """w: how thick upright strokes are. All coordinates are the middle of a stroke."""
    def __init__(self, w):
        self.w, self.h, self.v = w, w / 2, w * FLAT / 2      # h: half an upright stroke, v: half a sideways one
        self.side = 74 - w * 0.17                            # free space next to an upright stroke
        self.L = self.side + self.h                          # the left stroke
        self.B, self.X, self.T, self.A, self.D = self.v, XH - self.v, CAP - self.v, ASC - self.v, DESC + self.v
        self.parts = []
        self.grow = (w - 88) * 0.55                          # heavy letters are wider
    def wide(self, n): return self.L + n + self.grow
    def add(self, shape): self.parts.append(shape)
    def line(self, *points, closed=False):
        flat = [(x, y / FLAT) for x, y in points]
        s = (LinearRing(flat) if closed else LineString(flat)).buffer(self.h, cap_style=2, join_style=2, mitre_limit=8)
        self.add(scale(s, 1, FLAT, origin=(0, 0)))
    def slant(self, a, b, low, high, left=-900):
        """A slanted stroke that ends flat on two heights."""
        (x0, y0), (x1, y1) = a, b
        dx, dy = x1 - x0, y1 - y0
        s = LineString([(x0 - dx, (y0 - dy) / FLAT), (x1 + dx, (y1 + dy) / FLAT)]).buffer(self.h, cap_style=2)
        self.add(scale(s, 1, FLAT, origin=(0, 0)).intersection(box(left, low, 2000, high)))
    def dot(self, x, y, size=1.0):
        """A diamond: the fleck of gold in the stone."""
        r = (self.h * 1.30 + 9) * size
        self.add(Polygon([(x - r, y), (x, y + r), (x + r, y), (x, y - r)]))
    def block(self, x, y):
        a, b, c = self.h * 1.04, self.h * 1.04, self.h * 0.62
        self.add(Polygon([(x - a + c, y + b), (x + a, y + b), (x + a, y - b + c), (x + a - c, y - b), (x - a, y - b), (x - a, y + b - c)]))
    def shape(self): return unary_union(self.parts)

GLYPHS = {}
def glyph(char, right=None):
    def keep(f): GLYPHS[char] = (f, right); return f
    return keep

SMALL, DEEP = 92, 150           # corner cuts of small letters
CS, CD = 118, 196               # and of capitals

def ring(p, L, R, B, T, s, d): p.line((L + d, T), (R - s, T), (R, T - s), (R, B + d), (R - d, B), (L + s, B), (L, B + s), (L, T - d), closed=True)

# --- small letters: each returns the x of its right side (middle of the last upright stroke), or (x, 'open') when it ends in the air
@glyph('a')
def _(p):
    R, m = p.wide(292), p.X * 0.575
    p.line((p.L + 26, p.X), (R - SMALL, p.X), (R, p.X - SMALL), (R, 0))
    p.line((R, m), (p.L + SMALL, m), (p.L, m - SMALL * .8), (p.L, p.B + SMALL * .8), (p.L + SMALL, p.B), (R, p.B)); return R
@glyph('b')
def _(p):
    R = p.wide(318); p.line((p.L, 0), (p.L, ASC))
    p.line((p.L, p.X), (R - SMALL, p.X), (R, p.X - SMALL), (R, p.B + DEEP), (R - DEEP, p.B), (p.L, p.B)); return R
@glyph('c')
def _(p):
    R = p.wide(262); p.line((R, p.X), (p.L + DEEP, p.X), (p.L, p.X - DEEP), (p.L, p.B + SMALL), (p.L + SMALL, p.B), (R, p.B)); return R, 'open'
@glyph('d')
def _(p):
    R = p.wide(318); p.line((R, 0), (R, ASC))
    p.line((R, p.X), (p.L + DEEP, p.X), (p.L, p.X - DEEP), (p.L, p.B + SMALL), (p.L + SMALL, p.B), (R, p.B)); return R
@glyph('e')
def _(p):
    R, m = p.wide(312), p.X * 0.485
    p.line((p.L, m), (R, m), (R, p.X - SMALL), (R - SMALL, p.X), (p.L + DEEP, p.X), (p.L, p.X - DEEP), (p.L, p.B + SMALL), (p.L + SMALL, p.B), (R - 14, p.B)); return R
@glyph('f')
def _(p):
    x = p.side + 62 + p.h; p.line((x + 178, p.A), (x + SMALL, p.A), (x, p.A - SMALL), (x, 0)); p.line((p.side - 22, p.X), (x + 164, p.X)); return x + 146, 'open'
@glyph('g')
def _(p):
    R = p.wide(318); p.line((R, XH), (R, p.D + DEEP * .8), (R - DEEP * .8, p.D), (p.L + 30, p.D))
    p.line((R, p.X), (p.L + DEEP, p.X), (p.L, p.X - DEEP), (p.L, p.B + SMALL), (p.L + SMALL, p.B), (R, p.B)); return R
@glyph('h')
def _(p):
    R = p.wide(304); p.line((p.L, 0), (p.L, ASC)); p.line((p.L, p.X), (R - SMALL, p.X), (R, p.X - SMALL), (R, 0)); return R
@glyph('ı')
def _(p): p.line((p.L, 0), (p.L, XH)); return p.L
@glyph('i')
def _(p): p.line((p.L, 0), (p.L, XH)); p.dot(p.L, 672); return p.L
@glyph('j')
def _(p): x = p.L + 6; p.line((x, XH), (x, p.D + 76), (x - 76, p.D), (x - 142, p.D)); p.dot(x, 672); return x
@glyph('k')
def _(p):
    R = p.wide(280); p.line((p.L, 0), (p.L, ASC)); m = 214
    p.slant((p.L + 10, m), (R + 6, XH), m - 60, XH, p.L)
    p.slant((p.L + (R - p.L) * .36, m + 86), (R + 20, 0), 0, m + 92, p.L + 60); return R + 16, 'open'
@glyph('l')
def _(p): p.line((p.L, ASC), (p.L, p.B + 72), (p.L + 72, p.B), (p.L + 118 + p.h * .5, p.B)); return p.L + 100 + p.h * .5, 'open'
@glyph('m')
def _(p):
    n = 252 + p.grow; a, R = p.L + n, p.L + 2 * n; p.line((p.L, 0), (p.L, XH))
    p.line((p.L, p.X), (R - SMALL, p.X), (R, p.X - SMALL), (R, 0)); p.line((a, p.X), (a, 0)); return R
@glyph('n')
def _(p):
    R = p.wide(304); p.line((p.L, 0), (p.L, XH)); p.line((p.L, p.X), (R - SMALL, p.X), (R, p.X - SMALL), (R, 0)); return R
@glyph('o')
def _(p): R = p.wide(322); ring(p, p.L, R, p.B, p.X, SMALL, DEEP); return R
@glyph('p')
def _(p):
    R = p.wide(318); p.line((p.L, DESC), (p.L, XH))
    p.line((p.L, p.X), (R - SMALL, p.X), (R, p.X - SMALL), (R, p.B + DEEP), (R - DEEP, p.B), (p.L, p.B)); return R
@glyph('q')
def _(p):
    R = p.wide(318); p.line((R, DESC), (R, XH))
    p.line((R, p.X), (p.L + DEEP, p.X), (p.L, p.X - DEEP), (p.L, p.B + SMALL), (p.L + SMALL, p.B), (R, p.B)); return R
@glyph('r')
def _(p): p.line((p.L, 0), (p.L, XH)); R = p.wide(196); p.line((p.L, p.X), (R, p.X)); return R - 22, 'open'
def snake(p, L, R, B, T, c, d, m):
    p.line((R - 8, T), (L + d, T), (L, T - d), (L, m + c), (L + c, m), (R - c, m), (R, m - c), (R, B + d), (R - d, B), (L + 8 - p.h * .4, B))
@glyph('s')
def _(p): R = p.wide(272); snake(p, p.L, R, p.B, p.X, 76, 92, (p.B + p.X) / 2 + 6); return R
@glyph('t')
def _(p):
    x = p.side + 56 + p.h; p.line((x, 672), (x, p.B + 78), (x + 78, p.B), (x + 172, p.B)); p.line((p.side - 22, p.X), (x + 168, p.X)); return x + 152, 'open'
@glyph('u')
def _(p):
    R = p.wide(304); p.line((R, 0), (R, XH)); p.line((p.L, XH), (p.L, p.B + SMALL), (p.L + SMALL, p.B), (R, p.B)); return R
def vee(p, x0, x1, top, bottom=0):
    m, e = (x0 + x1) / 2, p.h * .16
    p.slant((x0, top), (m - e, bottom), bottom, top); p.slant((x1, top), (m + e, bottom), bottom, top)
@glyph('v')
def _(p): a = p.side * .25 + p.h; b = a + 356 + p.grow; vee(p, a, b, XH); return b, 'tight'
@glyph('w')
def _(p):
    a, n = p.side * .25 + p.h, 288 + p.grow * .8; vee(p, a, a + n, XH); vee(p, a + n, a + 2 * n, XH); return a + 2 * n, 'tight'
@glyph('x')
def _(p): a = p.side * .3 + p.h; b = a + 330 + p.grow; p.slant((a, 0), (b, XH), 0, XH); p.slant((a, XH), (b, 0), 0, XH); return b, 'tight'
@glyph('y')
def _(p):
    a = p.side * .25 + p.h; b = a + 356 + p.grow; m = (a + b) / 2; e = p.h * .16
    p.slant((a, XH), (m - e, 0), 0, XH); s = (b - m - e) / XH
    p.slant((b, XH), (m + e, 0), DESC, XH); return b, 'tight'
@glyph('z')
def _(p): R = p.wide(270); p.line((p.L - p.h * .7, p.X), (R + p.h * .7, p.X)); p.line((p.L - p.h * .7, p.B), (R + p.h * .7, p.B)); p.slant((p.L, 0), (R, XH), 0, XH); return R

# --- capitals
@glyph('A')
def _(p):
    a = p.side * .2 + p.h; b = a + 506 + p.grow; m = (a + b) / 2; e = p.h * .16
    p.slant((a, 0), (m - e, CAP), 0, CAP); p.slant((b, 0), (m + e, CAP), 0, CAP); y = 196; k = (m - a) * y / CAP; p.line((a + k, y), (b - k, y)); return b, 'tight'
@glyph('B')
def _(p):
    R, m = p.wide(396), p.T * .535; p.line((p.L, 0), (p.L, CAP))
    p.line((p.L, p.T), (R - 22 - SMALL, p.T), (R - 22, p.T - SMALL), (R - 22, m + 76), (R - 98, m), (p.L, m))
    p.line((R - 98, m), (R, m - 98), (R, p.B + DEEP), (R - DEEP, p.B), (p.L, p.B)); return R
@glyph('C')
def _(p): R = p.wide(396); p.line((R, p.T), (p.L + CD, p.T), (p.L, p.T - CD), (p.L, p.B + CS), (p.L + CS, p.B), (R, p.B)); return R, 'open'
@glyph('D')
def _(p):
    R = p.wide(440); p.line((p.L, p.T), (R - CS, p.T), (R, p.T - CS), (R, p.B + CD), (R - CD, p.B), (p.L, p.B), closed=True); return R
@glyph('E')
def _(p):
    R = p.wide(346); p.line((R + 14, p.T), (p.L, p.T), (p.L, p.B), (R + 14, p.B)); p.line((p.L, p.T * .53), (R - 22, p.T * .53)); return R, 'open'
@glyph('F')
def _(p):
    R = p.wide(336); p.line((R + 14, p.T), (p.L, p.T), (p.L, 0)); p.line((p.L, p.T * .5), (R - 22, p.T * .5)); return R, 'open'
@glyph('G')
def _(p):
    R = p.wide(428); p.line((R - 10, p.T), (p.L + CD, p.T), (p.L, p.T - CD), (p.L, p.B + CS), (p.L + CS, p.B), (R, p.B), (R, 336), (p.L + 236, 336)); return R
@glyph('H')
def _(p): R = p.wide(436); p.line((p.L, 0), (p.L, CAP)); p.line((R, 0), (R, CAP)); p.line((p.L, p.T * .53), (R, p.T * .53)); return R
@glyph('I')
def _(p): p.line((p.L, 0), (p.L, CAP)); return p.L
@glyph('J')
def _(p): L = p.side * .7 + p.h; R = L + 268 + p.grow; p.line((R, CAP), (R, p.B + CD * .8), (R - CD * .8, p.B), (L, p.B)); return R
@glyph('K')
def _(p):
    R = p.wide(400); p.line((p.L, 0), (p.L, CAP)); p.slant((p.L + 6, 250), (R + 8, CAP), 170, CAP, p.L)
    p.slant((p.L + 118, 384), (R + 26, 0), 0, 386, p.L + 100); return R + 18, 'open'
@glyph('L')
def _(p): R = p.wide(326); p.line((p.L, CAP), (p.L, p.B), (R + 12, p.B)); return R, 'open'
@glyph('M')
def _(p):
    R = p.wide(540); m = (p.L + R) / 2; p.line((p.L, 0), (p.L, CAP)); p.line((R, 0), (R, CAP))
    e = p.h * .3; p.slant((p.L, CAP), (m - e, 170), 170, CAP, p.L - p.h); p.slant((R, CAP), (m + e, 170), 170, CAP)
    p.parts = [unary_union(p.parts).intersection(box(p.L - p.h, 0, R + p.h, CAP))]; return R
@glyph('N')
def _(p): R = p.wide(446); p.line((p.L, 0), (p.L, CAP)); p.line((R, 0), (R, CAP)); p.slant((p.L, CAP), (R, 0), 0, CAP); return R
@glyph('O')
def _(p): R = p.wide(466); ring(p, p.L, R, p.B, p.T, CS, CD); return R
@glyph('P')
def _(p):
    R, m = p.wide(386), 262; p.line((p.L, 0), (p.L, CAP)); p.line((p.L, p.T), (R - CS, p.T), (R, p.T - CS), (R, m + CS), (R - CS, m), (p.L, m)); return R
@glyph('Q')
def _(p): R = p.wide(466); ring(p, p.L, R, p.B, p.T, CS, CD); p.line((R - 150, 170), (R + 30, -30)); return R
@glyph('R')
def _(p):
    R, m = p.wide(392), 284; p.line((p.L, 0), (p.L, CAP)); p.line((p.L, p.T), (R - CS, p.T), (R, p.T - CS), (R, m + CS), (R - CS, m), (p.L, m))
    p.slant((p.L + 190, m), (R + 14, 0), 0, m); return R + 8, 'open'
@glyph('S')
def _(p): R = p.wide(376); snake(p, p.L, R, p.B, p.T, 100, 128, (p.B + p.T) / 2 + 8); return R
@glyph('T')
def _(p): a = p.side * .3; b = a + 456 + p.grow + p.w * .4; p.line((a, p.T), (b, p.T)); p.line(((a + b) / 2, 0), ((a + b) / 2, CAP)); return b - p.h, 'tight'
@glyph('U')
def _(p): R = p.wide(434); p.line((p.L, CAP), (p.L, p.B + 96), (p.L + 96, p.B), (R - 130, p.B), (R, p.B + 130), (R, CAP)); return R
@glyph('V')
def _(p): a = p.side * .2 + p.h; b = a + 492 + p.grow; vee(p, a, b, CAP); return b, 'tight'
@glyph('W')
def _(p): a, n = p.side * .2 + p.h, 388 + p.grow * .8; vee(p, a, a + n, CAP); vee(p, a + n, a + 2 * n, CAP); return a + 2 * n, 'tight'
@glyph('X')
def _(p): a = p.side * .25 + p.h; b = a + 442 + p.grow; p.slant((a, 0), (b, CAP), 0, CAP); p.slant((a, CAP), (b, 0), 0, CAP); return b, 'tight'
@glyph('Y')
def _(p):
    a = p.side * .15 + p.h; b = a + 456 + p.grow; m = (a + b) / 2; p.line((m, 0), (m, 330)); e = p.h * .1
    p.slant((a, CAP), (m - e, 290), 290, CAP); p.slant((b, CAP), (m + e, 290), 290, CAP); return b, 'tight'
@glyph('Z')
def _(p): R = p.wide(394); p.line((p.L - p.h * .7, p.T), (R + p.h * .7, p.T)); p.line((p.L - p.h * .7, p.B), (R + p.h * .7, p.B)); p.slant((p.L, 0), (R, CAP), 0, CAP); return R

# --- figures: all equally wide, so a changing number does not shake
FIG = 340
def fig(char):
    def keep(f):
        def run(p): f(p, p.L, p.wide(FIG)); return p.wide(FIG)
        GLYPHS[char] = (run, None); return f
    return keep
@fig('0')
def _(p, L, R): ring(p, L, R, p.B, p.T, CS, 150)
@fig('1')
def _(p, L, R): m = (L + R) / 2 + 24; p.line((m, 0), (m, CAP)); p.slant((m - 150, CAP - 156), (m, CAP - 24), CAP - 178, CAP); p.line((L + 34, p.B), (R + 14, p.B))
@fig('2')
def _(p, L, R):
    p.line((L + 6, p.T), (R - CS, p.T), (R, p.T - CS), (R, 440), (L + 4, 118), (L + 4, p.B), (R + 14, p.B))
@fig('3')
def _(p, L, R):
    m = p.T * .54; p.line((L + 4, p.T), (R - 106, p.T), (R - 8, p.T - 98), (R - 8, m + 74), (R - 84, m), (L + 96, m)); p.line((R - 84, m), (R, m - 84), (R, p.B + 140), (R - 140, p.B), (L, p.B))
@fig('4')
def _(p, L, R): p.line((R - 62, 0), (R - 62, 420)); p.line((R + 34, 168), (L, 168)); p.slant((L + 6, 168), (R - 128, CAP), 168 - p.v, CAP)
@fig('5')
def _(p, L, R): p.line((R - 4, p.T), (L + 8, p.T), (L + 8, 400), (R - CS, 400), (R, 400 - CS), (R, p.B + 140), (R - 140, p.B), (L, p.B))
@fig('6')
def _(p, L, R): p.line((R - 24, p.T), (L + 150, p.T), (L, p.T - 150), (L, p.B + CS), (L + CS, p.B), (R - 128, p.B), (R, p.B + 128), (R, 402 - 100), (R - 100, 402), (L, 402))
@fig('7')
def _(p, L, R): p.line((L - 8, p.T), (R, p.T), (R, p.T - 60), (L + 118, 120), (L + 118, 0))
@fig('8')
def _(p, L, R):
    m = p.T * .54; p.line((L + 104, m), (L + 12, m + 82), (L + 12, p.T - 104), (L + 122, p.T), (R - 96, p.T), (R - 12, p.T - 84), (R - 12, m + 82), (R - 92, m), closed=True)
    p.line((L + 92, m), (R - 92, m), (R, m - 86), (R, p.B + 132), (R - 128, p.B), (L + 96, p.B), (L, p.B + 92), (L, m - 86), closed=True)
@fig('9')
def _(p, L, R): p.line((L + 24, p.B), (R - 150, p.B), (R, p.B + 150), (R, p.T - CS), (R - CS, p.T), (L + 128, p.T), (L, p.T - 128), (L, 298 + 100), (L + 100, 298), (R, 298))

# --- signs
def dots(char, *ys):
    @glyph(char)
    def _(p):
        for y in ys: p.block(p.L, y if y else p.h * 1.04)
        return p.L
dots('.', 0); dots(':', 0, 400)
def tail(p, x, y, n=1.0): p.add(Polygon([(x - p.h, y + p.h), (x + p.h * 1.05, y + p.h), (x + p.h * 1.05, y - p.h * .2), (x - p.h * .3, y - p.h * 1.9 - 30 * n), (x - p.h * 1.1, y - p.h * 1.9 - 30 * n), (x - p.h * .1, y - p.h), (x - p.h, y - p.h)]))
@glyph(',')
def _(p): tail(p, p.L, p.h); return p.L
@glyph(';')
def _(p): tail(p, p.L, p.h); p.block(p.L, 400); return p.L
@glyph('…')
def _(p):
    n = p.w + 96
    for k in range(3): p.block(p.L + k * n, p.h * 1.04)
    return p.L + 2 * n
@glyph('!')
def _(p): p.line((p.L, 226), (p.L, CAP)); p.block(p.L, p.h * 1.04); return p.L
@glyph('?')
def _(p): R = p.wide(270); p.line((p.L - 10, p.T), (R - 108, p.T), (R, p.T - 108), (R, 420), (R - 124, 318), (R - 124, 212)); p.block(R - 124, p.h * 1.04); return R
@glyph("'")
def _(p): p.line((p.L, 470), (p.L, CAP)); return p.L
@glyph('"')
def _(p): n = p.w + 70; p.line((p.L, 470), (p.L, CAP)); p.line((p.L + n, 470), (p.L + n, CAP)); return p.L + n
@glyph('’')
def _(p): tail(p, p.L, CAP - p.h); return p.L
@glyph('”')
def _(p): n = p.w + 74; tail(p, p.L, CAP - p.h); tail(p, p.L + n, CAP - p.h); return p.L + n
def flipped(p, *xs):
    q = Pen(p.w)
    for x in xs: tail(q, x, 0)
    s = scale(q.shape(), -1, -1, origin=((xs[0] + xs[-1]) / 2, 0)); p.add(translate(s, 0, CAP - s.bounds[3]))
@glyph('‘')
def _(p): flipped(p, p.L); return p.L
@glyph('“')
def _(p): n = p.w + 74; flipped(p, p.L, p.L + n); return p.L + n
def bar(char, n, y):
    @glyph(char)
    def _(p): p.line((p.side, y), (p.side + n, y)); return p.side + n - p.h
bar('-', 250, 258); bar('–', 420, 258); bar('—', 700, 258); bar('_', 480, -90)
@glyph('(')
def _(p): p.line((p.L + 118, ASC), (p.L, ASC - 172), (p.L, -20), (p.L + 118, DESC)); return p.L + 96, 'open'
@glyph(')')
def _(p): L = p.side * .6 + p.h; p.line((L, ASC), (L + 118, ASC - 172), (L + 118, -20), (L, DESC)); return L + 118
@glyph('[')
def _(p): p.line((p.L + 140, p.A), (p.L, p.A), (p.L, p.D), (p.L + 140, p.D)); return p.L + 120, 'open'
@glyph(']')
def _(p): L = p.side * .6; p.line((L, p.A), (L + 140, p.A), (L + 140, p.D), (L, p.D)); return L + 140
@glyph('/')
def _(p): p.slant((p.L, -60), (p.L + 280, ASC), -60, ASC); return p.L + 280, 'tight'
@glyph('\\')
def _(p): p.slant((p.L, ASC), (p.L + 280, -60), -60, ASC); return p.L + 280, 'tight'
@glyph('|')
def _(p): p.line((p.L, DESC), (p.L, ASC)); return p.L
@glyph('+')
def _(p): p.line((p.L - 20, 330), (p.L + 380, 330)); p.line((p.L + 180, 330 - 200 * FLAT), (p.L + 180, 330 + 200 * FLAT)); return p.L + 350
@glyph('=')
def _(p): p.line((p.L - 20, 420), (p.L + 380, 420)); p.line((p.L - 20, 236), (p.L + 380, 236)); return p.L + 350
@glyph('×')
def _(p): p.slant((p.L, 170), (p.L + 300, 490), 170, 490); p.slant((p.L, 490), (p.L + 300, 170), 170, 490); return p.L + 300
@glyph('<')
def _(p): p.line((p.L + 330, 560), (p.L + 10, 330), (p.L + 330, 100)); return p.L + 310
@glyph('>')
def _(p): p.line((p.L, 560), (p.L + 320, 330), (p.L, 100)); return p.L + 310
@glyph('*')
def _(p):
    q = Pen(p.w * .62)
    for a, b in (((0, 140), (0, -140)), ((-125, 70), (125, -70)), ((-125, -70), (125, 70))): q.line((p.L + 110 + a[0], 560 + a[1]), (p.L + 110 + b[0], 560 + b[1]))
    p.add(q.shape()); return p.L + 220
@glyph('·')
def _(p): p.dot(p.L, 270); return p.L
@glyph('•')
def _(p): p.dot(p.L + 24, 270, 1.7); return p.L + 48
@glyph('#')
def _(p):
    for x in (120, 300): p.slant((p.L + x - 40, 0), (p.L + x + 40, CAP), 0, CAP)
    for y in (236, 464): p.line((p.L - 20, y), (p.L + 440, y))
    return p.L + 420
@glyph('%')
def _(p):
    q = Pen(p.w * .82); n = 170 + p.grow
    for x, y in ((p.L, CAP - q.v - 236), (p.L + 350 + p.grow, q.v)): q.line((x + 78, y + 236), (x + n - 56, y + 236), (x + n, y + 180), (x + n, y + 78), (x + n - 78, y), (x + 56, y), (x, y + 56), (x, y + 158), closed=True)
    p.add(q.shape()); p.slant((p.L + 100, 0), (p.L + 420 + p.grow, CAP), 0, CAP); return p.L + 520 + 2 * p.grow
@glyph('&')
def _(p):
    R = p.wide(420); x = p.L + 34
    p.line((R + 30, 0 + p.B * .3), (x, 470), (x, p.T - 84), (x + 84, p.T), (x + 172, p.T), (x + 250, p.T - 78), (x + 250, 520), (p.L, 270), (p.L, p.B + 110), (p.L + 110, p.B), (R - 150, p.B), (R - 10, 150), (R - 10, 310)); return R + 6, 'open'
@glyph('@')
def _(p):
    R = p.wide(600); p.line((R - 40, -90), (p.L + 150, -90), (p.L, 60), (p.L, 460), (p.L + 170, 630), (R - 130, 630), (R, 500), (R, 130), (R - 150, 130))
    a, b = p.L + 170, R - 150; p.line((b, 130), (b, 440), (a + 90, 440), (a, 350), (a, 200), (a + 70, 130), (b, 130)); return R
@glyph('$')
def _(p): R = p.wide(340); snake(p, p.L, R, p.B, p.T, 96, 120, (p.B + p.T) / 2 + 8); m = (p.L + R) / 2; p.line((m, -90), (m, 40)); p.line((m, 660), (m, 790)); return R
@glyph('€')
def _(p):
    R = p.wide(396); L = p.L + 40; p.line((R, p.T), (L + 160, p.T), (L, p.T - 160), (L, p.B + CS), (L + CS, p.B), (R, p.B))
    p.line((p.L - 30, 420), (R - 60, 420)); p.line((p.L - 30, 272), (R - 90, 272)); return R, 'open'
@glyph('~')
def _(p): p.line((p.L, 268), (p.L + 90, 372), (p.L + 170, 372), (p.L + 230, 288), (p.L + 310, 288), (p.L + 400, 392)); return p.L + 380
@glyph('°')
def _(p): q = Pen(p.w * .8); q.line((p.L + 70, 690), (p.L + 150, 690), (p.L + 190, 650), (p.L + 190, 560), (p.L + 120, 500), (p.L + 40, 500), (p.L, 540), (p.L, 620), closed=True); p.add(q.shape()); return p.L + 180
@glyph('→')
def _(p): p.line((p.L - 20, 300), (p.L + 470, 300)); p.line((p.L + 280, 490), (p.L + 480, 300), (p.L + 280, 110)); return p.L + 490
def trademark(char, draw):
    @glyph(char)
    def _(p): return draw(p)
def _tm(p):
    q = Pen(max(46, p.w * .56)); y0, y1 = 430, CAP; x = p.side
    q.line((x, y1 - q.v), (x + 210, y1 - q.v)); q.line((x + 105, y0), (x + 105, y1)); a, b = x + 270, x + 490
    q.line((a, y0), (a, y1)); q.line((b, y0), (b, y1)); q.line((a, y1 - 30), ((a + b) / 2, y1 - 160), (b, y1 - 30)); p.add(q.shape()); return b - p.h * .4
trademark('™', _tm)
def _circled(letter):
    def f(p):
        q = Pen(max(44, p.w * .5)); x, n = p.side + q.h, 380; B, T = 330, 710
        q.line((x + 130, T), (x + n - 90, T), (x + n, T - 90), (x + n, B + 130), (x + n - 130, B), (x + 90, B), (x, B + 90), (x, T - 130), closed=True)
        a, b = x + 130, x + n - 116
        if letter == 'R': q.line((a, 420), (a, 616), (b - 30, 616), (b, 586), (b, 548), (b - 30, 518), (a, 518)); q.line((a + 60, 518), (b + 8, 420))
        else: q.line((b, 610), (a + 50, 610), (a, 560), (a, 470), (a + 40, 430), (b, 430))
        p.add(q.shape()); return x + n - p.h + q.h
    return f
trademark('®', _circled('R')); trademark('©', _circled('C'))

# --- accents, placed over the middle of a letter. y: the top of the letter
def accent(p, kind, m, y):
    y += 66
    if kind == 'acute': p.slant((m - 34, y), (m + 62, y + 130), y, y + 126)
    if kind == 'grave': p.slant((m + 34, y), (m - 62, y + 130), y, y + 126)
    if kind == 'circumflex': p.line((m - 122, y + 14), (m, y + 112), (m + 122, y + 14))
    if kind == 'caron': p.line((m - 122, y + 112), (m, y + 14), (m + 122, y + 112))
    if kind == 'dieresis': p.dot(m - 98 - p.h * .3, y + 74); p.dot(m + 98 + p.h * .3, y + 74)
    if kind == 'macron': p.line((m - 140, y + 60), (m + 140, y + 60))
    if kind == 'tilde': p.line((m - 150, y + 22), (m - 84, y + 88), (m - 22, y + 88), (m + 26, y + 34), (m + 88, y + 34), (m + 150, y + 100))
    if kind == 'ring': q = Pen(p.w * .78); q.line((m - 34, y + 150), (m + 34, y + 150), (m + 72, y + 112), (m + 72, y + 52), (m + 34, y + 14), (m - 34, y + 14), (m - 72, y + 52), (m - 72, y + 112), closed=True); p.add(q.shape())
    if kind == 'cedilla': q = Pen(p.w * .7); q.line((m, 10), (m, -70), (m + 62, -112), (m + 62, -150), (m + 24, -178), (m - 60, -178)); p.add(q.shape())
import unicodedata
NAMES = {'\u0301': 'acute', '\u0300': 'grave', '\u0302': 'circumflex', '\u030c': 'caron', '\u0308': 'dieresis', '\u0304': 'macron', '\u0303': 'tilde', '\u030a': 'ring', '\u0327': 'cedilla'}
ACCENTED = 'ÀÁÂÃÄÅÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝàáâãäåçèéêëìíîïñòóôõöùúûüýÿĀāĒēĪīŌōŪūŠšŽžČčŘřĚě'

KERN = [  # left letters, right letters, how much closer
    ('T F P', 'a c d e g o q s u m n p r', -44), ('T V W Y F P', 'comma period ellipsis', -84), ('V W Y', 'a c d e g o q s', -30),
    ('A L R K', 'T V W Y quoteright', -46), ('L', 'quoteright quotedblright y v', -56), ('T V W Y', 'A', -46), ('A', 'v w y', -18), ('v w y r', 'comma period ellipsis', -52),
    ('r f t', 'a c d e g o q', -10), ('O D Q', 'A V W Y T X', -16), ('A K X', 'O C G Q', -18), ('F P T V W Y', 'J', -60), ('k x', 'c d e o q', -14), ('f', 'quoteright quotedblright parenright question exclam', 34),
]

def name_of(ch):
    from fontTools.agl import UV2AGL
    return UV2AGL.get(ord(ch), 'uni%04X' % ord(ch))

def draw(shape):
    pen = TTGlyphPen(None)
    for poly in getattr(shape, 'geoms', [shape]):
        if poly.is_empty or poly.geom_type != 'Polygon' or poly.area < 40: continue
        poly = orient(poly.simplify(0.6), -1)                      # TrueType: outside clockwise
        for r in (poly.exterior, *poly.interiors):
            pts = [(round(x), round(y)) for x, y in r.coords[:-1]]
            pts = [q for i, q in enumerate(pts) if q != pts[i - 1]]
            if len(pts) < 3: continue
            pen.moveTo(pts[0]); [pen.lineTo(q) for q in pts[1:]]; pen.closePath()
    return pen.glyph()

def make(style, weight, w, path):
    glyphs, widths, cmap = {}, {}, {}
    def put(ch, p, right):
        x, how = right if isinstance(right, tuple) else (right, None)
        space = {'open': p.side * .55, 'tight': p.side * .25}.get(how, p.side)
        n = name_of(ch); glyphs[n], widths[n], cmap[ord(ch)] = draw(p.shape()), round(x + p.h + space), n
    for ch, (f, _) in GLYPHS.items():
        p = Pen(w); put(ch, p, f(p))
    for ch in ACCENTED:
        base, mark = unicodedata.normalize('NFD', ch); p = Pen(w); right = GLYPHS['ı' if base == 'i' else base][0](p)
        s = p.shape().bounds; m = (s[0] + s[2]) / 2
        if base in 'ıiI':
            p.parts = [translate(q, 34) for q in p.parts]; m += 34; right = right + 68    # room for the accent
        accent(p, NAMES[mark], m, 0 if mark == '\u0327' else CAP if base.isupper() else XH); put(ch, p, right)
    p = Pen(w); ring(p, p.L, p.wide(400), p.B, p.T, CS, CD); glyphs['.notdef'], widths['.notdef'] = draw(p.shape()), round(p.wide(400) + p.L)
    for c, n in ((32, 236), (160, 236), (0x2009, 120)): k = {32: 'space', 160: 'uni00A0', 0x2009: 'uni2009'}[c]; glyphs[k], widths[k], cmap[c] = draw(Polygon()), n, k
    order = ['.notdef'] + sorted(n for n in glyphs if n != '.notdef')
    fb = FontBuilder(1000, isTTF=True); fb.setupGlyphOrder(order); fb.setupCharacterMap(cmap); fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics({n: (widths[n], fb.font['glyf'][n].xMin if fb.font['glyf'][n].numberOfContours else 0) for n in order})
    fb.setupHorizontalHeader(ascent=930, descent=-240)
    family = 'RocsU Cut'
    fb.setupNameTable({'familyName': family, 'styleName': style, 'uniqueFontIdentifier': f'{family} {style} 1.0', 'fullName': f'{family} {style}', 'psName': f'RocsUCut-{style}', 'version': 'Version 1.0',
                       'copyright': 'Made for RocsU Native by the RocsU Native authors', 'licenseDescription': 'GPL-3.0, like RocsU Native. Using the font in a document does not put the document under the GPL.'})
    fb.setupOS2(sTypoAscender=930, sTypoDescender=-240, sTypoLineGap=0, usWinAscent=1000, usWinDescent=260, sxHeight=XH, sCapHeight=CAP, usWeightClass=weight, fsType=0)
    fb.setupPost()
    accents = {}
    for ch in ACCENTED: accents.setdefault(unicodedata.normalize('NFD', ch)[0], []).append(name_of(ch))
    full = lambda names: ' '.join(' '.join([n] + accents.get(n, [])) for n in names.split())
    fea = 'languagesystem DFLT dflt; languagesystem latn dflt; feature kern {\n' + ''.join(f'  pos [{full(a)}] [{full(b)}] {k}; subtable;\n' for a, b, k in KERN) + '} kern;'
    addOpenTypeFeaturesFromString(fb.font, fea)
    fb.font['head'].created = fb.font['head'].modified = 3_860_000_000   # same input, same file
    fb.font.recalcTimestamp = False
    fb.save(path)

if __name__ == '__main__':
    out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
    for style, weight, w in (('Regular', 400, 80), ('Medium', 500, 92), ('Bold', 700, 124)):
        make(style, weight, w, out / f'rocsu_cut_{style.lower()}.ttf')
        print(style, (out / f'rocsu_cut_{style.lower()}.ttf').stat().st_size, 'bytes')
