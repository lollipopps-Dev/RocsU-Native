#!/bin/bash
# make_system_files.sh <empty folder>: the made-up game that tests/homebrew/system.c reads. game: as a folder. game.wua: the same, packed.
set -e
root=$(cd "$(dirname "$0")/.." && pwd); t=$1
base=$t/tree/0005000010123400_v0; update=$t/tree/0005000e10123400_v16
mkdir -p $base/content/data $base/meta $update/content/data
python3 -I - $base/content/data/numbers.bin <<'P'
import struct, sys
open(sys.argv[1], "wb").write(b"".join(struct.pack(">I", i) for i in range(50000)))
P
echo "small" > $base/content/data/small.txt; : > $base/content/data/empty
echo '<menu><region type="hexBinary" length="4">00000004</region></menu>' > $base/meta/meta.xml
cp -r $base $t/game; ln -s /etc/passwd $t/game/content/link   # must not be followed
# In the archive, the base game has an old file that the update replaces.
echo "an old file" > $base/content/data/small.txt; echo "small" > $update/content/data/small.txt
"$root/build/zarchive/zarchive" "$t/tree" "$t/game.wua" > /dev/null
rm -r $t/tree
