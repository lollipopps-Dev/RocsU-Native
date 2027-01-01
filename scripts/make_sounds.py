#!/usr/bin/env python3
"""Makes RocsU's own sounds and lobby music, out of nothing but sine waves and noise. No recordings, no samples, nobody else's work.
Needs numpy and ffmpeg. The results are committed: android/app/src/main/res/raw. Run it again after changing something here.

The idea: everything is stone. A stone marimba (long bars of slate, struck with a mallet) plays the tune, gems ring above it, a slow
drone is the mountain, water drips in the cave, and a small pick keeps the time. Every sound of a button is in the key of the music."""
import os, subprocess, sys
import numpy as np

RATE = 48000
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "../android/app/src/main/res/raw")
rng = np.random.default_rng(2026)
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}

def hz(name):  # "F#4"
    return 440 * 2 ** ((NAMES[name[0]] + name.count("#") - name.count("b") + 12 * (int(name[-1]) + 1) - 69) / 12)
def time(seconds): return np.arange(int(seconds * RATE)) / RATE
def soft_start(x, seconds):
    n = max(1, int(seconds * RATE)); x[:n] *= np.linspace(0, 1, n); return x
def soft_end(x, seconds):
    n = min(len(x), int(seconds * RATE)); x[-n:] *= np.linspace(1, 0, n); return x
def band(x, low, high):  # keeps only what lies between two pitches
    f = np.fft.rfft(x); at = np.fft.rfftfreq(len(x), 1 / RATE)
    return np.fft.irfft(f / (1 + (at / high) ** 4) * (at ** 4 / (at ** 4 + low ** 4 + 1e-9)), len(x))

def struck(f, seconds, partials, mallet=0.0, dull=9000):
    """Something hit: each partial is (how many times the pitch, loudness, seconds until it is gone)."""
    t = time(seconds); x = np.zeros_like(t)
    for k, loud, gone in partials:
        if f * k < 18000: x += loud * np.exp(-t * 5 / gone) * np.sin(2 * np.pi * f * k * t)
    if mallet: x += mallet * band(rng.normal(size=len(t)), 300, dull) * np.exp(-t * 260)
    return soft_end(soft_start(x, 0.0015), 0.03)
def slate(f, v=1): return v * struck(f, 1.5, [(1, 1, 1.3), (2.76, 0.32 * v, 0.34), (5.4, 0.13 * v, 0.13), (8.93, 0.05 * v, 0.06)], 0.22 * v, 3500)
def gem(f, v=1): return v * struck(f, 3.2, [(1, 1, 3), (1.003, 0.5, 2.6), (2.32, 0.42, 1.5), (4.25, 0.24, 0.8), (6.63, 0.1, 0.35)])
def pebble(f, v=1): return v * struck(f, 0.25, [(1, 1, 0.12), (1.71, 0.6, 0.07), (2.9, 0.3, 0.04)], 0.5, 7000)
def thud(f, v=1):
    t = time(0.7); return v * soft_end(soft_start(np.sin(2 * np.pi * (f * t + f * 0.05 * (1 - np.exp(-t * 30)))) * np.exp(-t * 7) + 0.25 * band(rng.normal(size=len(t)), 60, 500) * np.exp(-t * 30), 0.002), 0.05)
def grind(seconds, low, high, up=True):  # stone on stone
    t = time(seconds); x = band(rng.normal(size=len(t)), low, high) * (0.55 + 0.45 * np.sign(np.sin(2 * np.pi * np.cumsum(np.linspace(18, 46, len(t)) if up else np.linspace(46, 18, len(t))) / RATE)))
    return band(x, low, high) * np.sin(np.pi * t / seconds) ** 1.5
def drip(f, v=1):
    t = time(0.3); return v * soft_end(soft_start(np.sin(2 * np.pi * np.cumsum(f * (1 + 0.9 * np.exp(-((t - 0.1) / 0.05) ** 2) * (t < 0.1) + 0.9 * (t >= 0.1))) / RATE) * np.exp(-t * 28), 0.003), 0.03)

def room(seconds, seed, bright=5000):  # the echo of a cave
    r = np.random.default_rng(seed); t = time(seconds)
    x = np.stack([band(r.normal(size=len(t)), 150, bright) * np.exp(-t * 5.5 / seconds) * np.clip(t / 0.012, 0, 1) for _ in range(2)])
    return x / np.sqrt((x ** 2).sum(axis=1, keepdims=True))
def echo(x, r, wet, around=False):  # around: what rings on after the end comes back at the start, so that a loop has no seam
    n = x.shape[1] if around else x.shape[1] + r.shape[1]
    w = np.stack([np.fft.irfft(np.fft.rfft(x[k], n) * np.fft.rfft(np.pad(r[k], (0, max(0, n - r.shape[1])))[:n], n), n) for k in range(2)])
    return np.pad(x, ((0, 0), (0, n - x.shape[1]))) + wet * w

def save(name, x, peak, quality):
    x = x * peak / np.abs(x).max()
    data = (np.clip(x.T, -1, 1) * 32767).round().astype("<i2").tobytes()
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", str(x.shape[0]), "-i", "-", "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact",
                    "-c:a", "libvorbis", "-q:a", str(quality), os.path.join(OUT, name + ".ogg")], input=data, check=True)
    print(f"{name}: {x.shape[1] / RATE:.2f} s, loudness {20 * np.log10(np.sqrt((x ** 2).mean())):.1f} dB")

def effect(name, peak, *parts, wet=0.35):  # parts: (when it starts, sound)
    x = np.zeros(int(max(at * RATE + len(s) for at, s in parts)) + 1)
    for at, s in parts: x[int(at * RATE):int(at * RATE) + len(s)] += s
    y = echo(np.stack([x, x]), room(0.9, 7, 7000), wet)
    loud = np.nonzero(np.abs(y).max(axis=0) > 0.002 * np.abs(y).max())[0][-1]
    save("sound_" + name, np.stack([soft_end(c, 0.02) for c in y[:, :loud + 1].copy()]), peak, 4)

def effects():
    n = hz
    effect("up", 0.35, (0, pebble(n("A6"))))
    effect("down", 0.35, (0, pebble(n("D6"))))
    effect("left", 0.35, (0, pebble(n("E6"))))
    effect("right", 0.35, (0, pebble(n("G6"))))
    effect("select", 0.5, (0, slate(n("D5"))), (0.055, slate(n("A5"), 0.8)))
    effect("back", 0.45, (0, slate(n("A4"))), (0.06, slate(n("D4"), 0.9)))
    effect("settings", 0.45, (0, pebble(n("D6"))), (0.05, pebble(n("G6"))), (0.10, pebble(n("A6"))), (0.10, gem(n("D6"), 0.25)))
    effect("view", 0.4, (0, grind(0.22, 500, 3500)), (0.16, pebble(n("A5"))))
    effect("previous", 0.4, (0, grind(0.14, 300, 1800, False)), (0.09, slate(n("E4"), 0.8)))
    effect("next", 0.4, (0, grind(0.14, 500, 2800)), (0.09, slate(n("B4"), 0.8)))
    effect("on", 0.45, (0, pebble(n("D5"))), (0.07, gem(n("A5"), 0.7)))
    effect("off", 0.45, (0, pebble(n("A5"))), (0.07, thud(n("D3"), 0.9)))
    effect("other", 0.3, (0, pebble(n("B5"))), (0.045, pebble(n("B5"), 0.6)))
    effect("touch", 0.3, (0, drip(n("D5"))))
    effect("start", 0.55, (0, pebble(1900)), (0.13, pebble(2100)), (0.26, pebble(2350)), (0.26, slate(n("D4"))))
    effect("done", 0.6, *[(k * 0.085, gem(n(p), 0.7)) for k, p in enumerate(["D5", "F#5", "A5", "B5", "D6", "A6"])], (0.42, slate(n("D4"))), wet=0.6)
    effect("wrong", 0.55, (0, thud(n("A2"))), (0.02, slate(n("F4"), 0.6)), (0.16, thud(n("E2"))), (0.18, slate(n("E4"), 0.6)))
    effect("news", 0.5, (0, gem(n("A5"), 0.7)), (0.14, gem(n("E6"), 0.6)), (0.28, gem(n("B5"), 0.4)), wet=0.6)
    effect("play", 0.65, (0, thud(n("D2"))), (0.05, grind(0.8, 120, 1400)), *[(0.12 + k * 0.1, slate(n(p), 0.75)) for k, p in enumerate(["D4", "A4", "D5", "E5", "A5"])], (0.64, gem(n("D6"), 0.6)), (0.64, thud(n("D2"))), wet=0.6)
    effect("saved", 0.45, (0, drip(n("A4"))), (0.09, drip(n("D5"))), (0.18, gem(n("A5"), 0.5)))
    effect("hello", 0.55, (0, grind(0.5, 150, 1500)), (0.3, slate(n("D4"))), (0.42, slate(n("A4"))), (0.54, gem(n("E5"), 0.7)), (0.72, gem(n("B5"), 0.5)), wet=0.7)

def music():
    beat = 60 / 88
    bars = 32
    size = round(bars * 4 * beat * RATE)
    dry, far = np.zeros((2, size)), np.zeros((2, size))  # far: more echo
    def put(to, when, x, side=0.0):  # when: in beats
        at = np.arange(len(x)) + round(when * beat * RATE)
        for c, loud in ((0, np.cos((side + 1) * np.pi / 4)), (1, np.sin((side + 1) * np.pi / 4))): np.add.at(to[c], at % size, x * loud)
    # Four parts of 8 bars: the cave, the tune, deeper down, and the tune with everything.
    chords = [["D2", "A3", "E4", "F#4"], ["B1", "F#3", "D4", "E4"], ["G1", "D3", "B3", "A4"], ["A1", "E3", "B3", "D4"],
              ["D2", "A3", "E4", "F#4"], ["C2", "G3", "D4", "E4"], ["G1", "D3", "B3", "F#4"], ["A1", "E3", "C#4", "E4"]]
    deep = [["B1", "F#3", "C#4", "D4"], ["G1", "D3", "A3", "B3"], ["E2", "B3", "D4", "G4"], ["F#1", "C#4", "E4", "A4"],
            ["B1", "F#3", "C#4", "D4"], ["G1", "D3", "A3", "B3"], ["C2", "G3", "E4", "B4"], ["A1", "E3", "B3", "D4"]]
    song = chords + chords + deep + chords
    for bar, chord in enumerate(song):
        t = time(4 * beat + 1.6)
        for k, p in enumerate(chord):  # the mountain: slow, and never quite still
            f = hz(p); x = np.zeros_like(t)
            for off in (-0.0022, 0.0019): x += sum(np.sin(2 * np.pi * f * (1 + off) * h * t + bar + k * h) / h ** 2.2 for h in (1, 2, 3))
            swell = np.clip(t / 1.4, 0, 1) * np.clip((t[-1] - t) / 1.6, 0, 1)
            put(far, bar * 4, x * swell * (0.085 if k == 0 else 0.036), (0, -0.5, 0.5, 0.15)[k])
        put(dry, bar * 4, thud(hz(chord[0]), 0.34)); put(dry, bar * 4 + 2.5, thud(hz(chord[0]), 0.2))
    # The stone marimba below the tune: the notes of the chord, up and down, uneven like steps on rock.
    for bar, chord in enumerate(song):
        if bar < 2: continue
        up = [chord[1], chord[2], chord[3], chord[2], chord[1], chord[3], chord[2], chord[3]]
        for k, p in enumerate(up):
            if bar < 8 and k % 2: continue
            put(dry, bar * 4 + k * 0.5 + (0.04 if k % 2 else 0), slate(hz(p), (0.2, 0.11, 0.15, 0.1)[k % 4]), -0.35 + 0.1 * (k % 3))
    # The tune: (beat, note, loudness). It goes up like a climber, with a rest at each ledge.
    first = [(0, "A4", 1), (0.75, "D5", .8), (1.5, "E5", 1), (3, "F#5", .9), (4, "E5", .8), (4.75, "D5", .8), (5.5, "B4", 1), (8, "B4", 1), (8.75, "D5", .8), (9.5, "G5", 1), (11, "F#5", .8), (12, "E5", 1), (13.5, "B4", .7), (14.5, "D5", .7),
             (16, "A4", 1), (16.75, "D5", .8), (17.5, "E5", 1), (19, "A5", 1), (20, "G5", .9), (20.75, "E5", .8), (21.5, "D5", .9), (24, "B4", .9), (24.75, "D5", .8), (25.5, "F#5", 1), (27, "E5", .8), (28, "C#5", .9), (29.5, "E5", .7), (30.5, "A5", .6)]
    second = [(0, "F#5", .9), (1.5, "D5", .7), (2.5, "C#5", .7), (4, "B4", .9), (6.5, "D5", .6), (8, "G5", .9), (9.5, "E5", .7), (10.5, "D5", .7), (12, "C#5", .9), (14.5, "E5", .6),
              (16, "F#5", .9), (17.5, "B5", .9), (18.5, "A5", .7), (20, "G5", .9), (22.5, "D5", .6), (24, "E5", .9), (25.5, "G5", .8), (26.5, "B5", .8), (28, "A5", 1), (30.5, "E5", .6)]
    for start, tune in ((32, first), (96, first)):
        for at, p, v in tune: put(dry, start + at, slate(hz(p), 0.36 * v), 0.15)
    for at, p, v in second: put(far, 64 + at, gem(hz(p), 0.15 * v), 0.25)
    for at, p, v in first[::2]: put(far, 96 + at, gem(hz(p) * 2, 0.06 * v), -0.4)  # at the end the gems sing along
    for bar in range(0, bars, 2):  # gems that catch the light
        for k, p in enumerate(rng.permutation(["D6", "E6", "A6", "B6", "F#6"])[:3]): put(far, bar * 4 + 3 + k * 0.5, gem(hz(p), 0.035), (-0.7, 0.7, 0.2)[k])
    for bar in range(8, bars):  # the small pick, and pebbles after it
        if 16 <= bar < 20: continue
        for at, f, v in ((1, 2300, .05), (3, 2300, .055), (1.75, 1500, .02), (2.5, 1700, .025), (3.75, 1500, .022)): put(dry, bar * 4 + at, pebble(f, v), 0.45 if f > 2000 else -0.5)
    for _ in range(22): put(far, rng.uniform(0, bars * 4), drip(rng.choice([hz("D5"), hz("A5"), hz("E5")]), 0.03), rng.uniform(-0.9, 0.9))
    x = echo(dry, room(1.6, 3), 0.22, True) + echo(far, room(3.6, 4, 4000), 0.7, True)
    save("lobby", np.tanh(x * 1.2 / np.abs(x).max()), 0.7, 4)

def color():  # the grey rock gets its color. After the music, so that the chance numbers of the older sounds stay the same
    n = hz
    effect("grow", 0.4, (0, pebble(n("D6"), 0.5)), (0.01, gem(n("D6"), 0.6)))
    shine = [(0.30 + k * 0.045, gem(n(p), 0.45)) for k, p in enumerate(["D5", "A5", "D6", "E6", "F#6", "A6", "B6"])]
    effect("color", 0.65, (0, grind(0.42, 300, 5000)), (0.30, thud(n("D2"))), (0.30, slate(n("D4"))), (0.30, slate(n("A4"), 0.8)), (0.30, slate(n("F#5"), 0.6)), *shine,
           (0.95, gem(n("D6"), 0.3)), (1.1, gem(n("A6"), 0.22)), wet=0.8)

os.makedirs(OUT, exist_ok=True)
effects()
music()
color()
