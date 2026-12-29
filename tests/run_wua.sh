#!/bin/bash
# run_wua.sh <homebrew folder> <test_wua command...>
# Packs our own homebrew and all kinds of made-up data with the real tool, then compares what our reader finds with the original files.
set -e -o pipefail
hb=$1; shift
root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
base=$t/tree/0005000010123400_v0; update=$t/tree/0005000e10123400_v32; extra=$t/tree/0005000c10123400_v0
mkdir -p $base/{code,content,meta} $update/{code,meta} $extra/content
cp "$hb/cancel.rpx" $base/code/game.rpx
cp "$hb/hello.rpx" $update/code/Game.RPX
echo '<menu><longname_en type="string">Base</longname_en></menu>' > $base/meta/meta.xml
echo '<menu><longname_en type="string">Update</longname_en></menu>' > $update/meta/meta.xml
echo x > $extra/content/x
echo icon > $update/meta/iconTex.tga; echo banner > $update/meta/bootTvTex.tga
python3 -I - $base/content "$root" <<'P'
import sys, random, pathlib, struct
out, root = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
r = random.Random(5)
def w(n, b): (out / n).write_bytes(b)
src = b"".join(p.read_bytes() for p in sorted((root / "core").rglob("*.cpp")))
w("source.txt", src)
w("zeros.bin", bytes(300000))
w("random.bin", r.randbytes(200000))
w("empty.bin", b"")
w("skewed.bin", bytes(min(255, int(r.expovariate(0.2))) for _ in range(300000)))
w("two.bin", bytes(r.choice(b"ab") for _ in range(100000)))
w("numbers.bin", b"".join(struct.pack(">I", i * 12) for i in range(60000)))
w("floats.bin", b"".join(struct.pack(">f", r.gauss(0, 1)) for _ in range(40000)))
b = bytearray()
while len(b) < 900000:   # copies of older data at all distances and lengths, with new data between
    if len(b) > 10 and r.random() < 0.6:
        d, n = r.randint(1, min(len(b), 2 ** r.randint(1, 16))), 2 ** r.randint(2, 14) + r.randint(0, 9)
        for _ in range(n): b.append(b[-d])
    else: b += r.randbytes(r.randint(1, 2 ** r.randint(1, 9)))
w("copies.bin", bytes(b))
for i in range(150): w("a long name to need two length bytes " + "x" * (i % 150) + str(i), r.randbytes(r.randint(0, 40)))
P
"$root/build/zarchive/zarchive" "$t/tree" "$t/game.wua" > /dev/null
"$@" "$t/game.wua" "$t/tree" "$t/damaged.wua"
