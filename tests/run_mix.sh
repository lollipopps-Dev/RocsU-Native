#!/bin/bash
# run_mix.sh slow|play <homebrew folder> <rocsu-cli command...>
# What sounds sound like: the program compares by itself. Then a look at what would go to the speaker.
set -e -o pipefail
what=$1; hb=$2; shift 2; root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=($hb/mix.rpx)
if [ $what = play ]; then "$@" build $hb/mix.rpx $t/s.rocsu > /dev/null; prog+=($t/s.rocsu); fi
for n in 0 1 2; do
  timeout 100 "$@" $what "${prog[@]}" messages shuffle=$n sound=$t/sound > $t/out 2> $t/err || { echo "run $n failed"; cat $t/out $t/err; exit 1; }
  diff $root/tests/homebrew/mix.expected $t/out || { echo "run $n is wrong"; exit 1; }
  python3 - $t/sound <<'P'
import array, sys
a = array.array('h', open(sys.argv[1], 'rb').read())
assert len(a) % 288 == 0 and len(a) > 288 * 100, "strange length %d" % len(a)
loud = [k for k in range(0, len(a), 2) if a[k] == 32767 and a[k + 1] == 32767]
assert len(loud) > 500, "too loud: only %d samples are the largest number" % len(loud)
assert min(a[loud[0]:loud[500]]) == 32767, "too loud: it wraps around"
P
done
echo "3 of 3 runs are right"
