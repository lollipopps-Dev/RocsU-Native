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
# Streamed music: not one sample may be missing.
prog=($hb/stream.rpx)
if [ $what = play ]; then "$@" build $hb/stream.rpx $t/m.rocsu > /dev/null; prog+=($t/m.rocsu); fi
for n in 0 1 2; do  # they mostly wait, so all three at the same time. 0: no shuffling
  order=; [ $n = 0 ] || order=shuffle=$n
  timeout 100 "$@" $what "${prog[@]}" messages $order > $t/out$n 2> $t/err$n &
done
wait
for n in 0 1 2; do diff <(printf 'way 0: nothing is missing\nway 1: nothing is missing\n') $t/out$n || { echo "streamed music is wrong (run $n)"; cat $t/err$n; exit 1; }; done
echo "streamed music is right"
# A thread that changes sounds must be done before the next piece, also while the rest of the program is busy. Up to 3 tries: this one needs real time.
prog=($hb/late.rpx)
if [ $what = play ]; then "$@" build $hb/late.rpx $t/l.rocsu > /dev/null; prog+=($t/l.rocsu); fi
for n in 1 2 3; do
  timeout 60 "$@" $what "${prog[@]}" messages > $t/out 2> $t/err || { cat $t/out $t/err; exit 1; }
  [ "$(cat $t/out)" != "in time" ] || { echo "in time"; exit 0; }
done
cat $t/out; exit 1
