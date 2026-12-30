#!/bin/bash
# run_pad.sh slow|play <homebrew folder> <rocsu-cli command...>
# A program must see every button go down once and up once, however short, and where the sticks are.
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=("$hb/pad.rpx")
if [ $what = play ]; then "$@" build "$hb/pad.rpx" $t/pad.rocsu > /dev/null; prog+=($t/pad.rocsu); fi
# after how many milliseconds, buttons, left stick, right stick
{ echo "300 0 0 0 0 0"
  for b in 8000 4000 2000 1000 800 400 200 100 80 40 20 10 4 20000 40000; do echo "$((RANDOM % 12)) $b 0 0 0 0"; echo "0 0 0.05 -0.05 0 0"; done
  echo "5 ffffffff 0 0 0 0"; echo "3000 fffffffe 0 0 0 0"  # a pause of 3 seconds: the program must not notice it
  echo "5 0 0.7 -0.7 -1 0"; echo "20 8 0.7 -0.7 -1 0"; echo "20 0 0.7 -0.7 -1 0"; } > $t/hands
from=$(date +%s%N)
timeout 60 "$@" $what "${prog[@]}" messages hands=$t/hands > $t/out 2> $t/err || { cat $t/out $t/err; exit 1; }
diff $t/out - <<'X' || { cat $t/err; exit 1; }
ready
down 0006fffc, up 0006fffc, twice 00000000, wrong 0
sticks 70 -70 -100 0, held 2c000000
the clock rested too
X
[ $(($(date +%s%N) - from)) -gt 3000000000 ] || { echo "it did not pause"; exit 1; }
