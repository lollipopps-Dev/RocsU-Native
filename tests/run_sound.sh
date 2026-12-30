#!/bin/bash
# run_sound.sh slow|play <homebrew folder> <rocsu-cli command...>
# The timing of the sound library, 10 times with threads in different orders.
set -e -o pipefail
what=$1; hb=$2; shift 2; root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=($hb/sound.rpx)
if [ $what = play ]; then "$@" build $hb/sound.rpx $t/s.rocsu > /dev/null; prog+=($t/s.rocsu); fi
for n in 0 1 2 3 4 5 6 7 8 9; do
  timeout 100 "$@" $what "${prog[@]}" messages shuffle=$n > $t/out 2> $t/err || { echo "run $n failed"; cat $t/out $t/err; exit 1; }
  diff $root/tests/homebrew/sound.expected $t/out || { echo "run $n is wrong"; exit 1; }
done
echo "10 of 10 runs are right"
