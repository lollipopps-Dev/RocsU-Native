#!/bin/bash
# run_pad.sh slow|play <homebrew folder> <rocsu-cli command...>
# A program must see every button go down once and up once, however short, and where the sticks are; every touch; blowing; and how it is turned. It also makes it shake.
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=("$hb/pad.rpx")
if [ $what = play ]; then "$@" build "$hb/pad.rpx" $t/pad.rocsu > /dev/null; prog+=($t/pad.rocsu); fi
# after how many milliseconds, buttons, left stick, right stick
{ echo "300 0 0 0 0 0"
  for b in 8000 4000 2000 1000 800 400 200 100 80 40 20 10 4 20000 40000; do echo "$((RANDOM % 12)) $b 0 0 0 0"; echo "0 0 0.05 -0.05 0 0"; done
  echo "5 ffffffff 0 0 0 0"; echo "3000 fffffffe 0 0 0 0"  # a pause of 3 seconds: the program must not notice it
  echo "5 0 0.7 -0.7 -1 0"; echo "20 8 0.7 -0.7 -1 0"; echo "20 0 0.7 -0.7 -1 0"
  echo "300 fffffffd 0 0 1 0"; echo "1 fffffffd 0 0 0 0"; echo "40 fffffffd 1 1 1 0"; echo "0 fffffffd 1 1 0 0"  # two very short taps, in the corners
  echo "40 fffffffd 0.25 0.75 1 0"; echo "40 fffffffd 0.25 0.75 0 0"
  echo "40 fffffffd 0.5 0.5 1 0"; for x in 0.6 0.7 0.8; do echo "40 fffffffd $x 0.5 1 0"; done; echo "40 fffffffd 0.9 0.6 0 0"
  echo "500 fffffffc 1 0 0 0"; echo "500 fffffffc 0 0 0 0"
  pose() { echo "500 fffffffb $1"; echo "0 fffffffa $2"; echo "0 fffffff9 $3"; }  # force and turning, each with how the picture is turned; place
  pose "0 0 9.80665 0" "0 0 0 0" "0 0 0 1"; pose "0 0 9.80665 0" "1 2 3 0" "0 0 0 1"; pose "0 0 9.80665 1" "1 2 3 1" "0 0 0 1"
  # A real GamePad gave these axes (Cemu's notes in MotionSample.h), but for a few degrees: turned by 45 degrees to the right; up on its bottom side; leaning to the left
  pose "0 0 9.80665 0" "0 0 0 0" "0 0 -0.382683 0.923880"; pose "0 9.80665 0 0" "0 0 0 0" "0.707107 0 0 0.707107"; pose "6.93435 0 6.93435 0" "0 0 0 0" "0 -0.382683 0 0.923880"
  pose "0 19.6133 0 3" "0 0 0 0" "0 0 0 1"; } > $t/hands
from=$(date +%s%N)
timeout 60 "$@" $what "${prog[@]}" messages hands=$t/hands > $t/out 2> $t/err || { cat $t/out $t/err; exit 1; }
diff $t/out - <<'X' || { cat $t/err; exit 1; }
ready
down 0006fffc, up 0006fffc, twice 00000000, wrong 0
sticks 70 -70 -100 0, held 2c000000
the clock rested too
touched 0 0
touched 1279 719
touched 320 540
touched 640 360
moved yes, ended at 1024 360
blown once, samples right, -81 0 0
0 -100 0, 0 0 0, 100 0 0, 0 100 0, 0 0 100, 100 100 0
0 -100 0, -16 48 32, 100 0 0, 0 100 0, 0 0 100, 100 100 0
0 -100 0, 32 48 16, 100 0 0, 0 100 0, 0 0 100, 100 100 0
0 -100 0, 0 0 0, 71 0 71, 0 100 0, -71 0 71, 100 100 0
0 0 -100, 0 0 0, 100 0 0, 0 0 -100, 0 100 0, 100 0 100
71 -71 0, 0 0 0, 71 -71 0, 71 71 0, 0 0 100, 100 100 0
200 0 0, 0 0 0, 100 0 0, 0 100 0, 0 0 100, 200 100 0
vibration right
X
grep "^shakes" $t/err > $t/shakes || true
diff <(head -4 $t/shakes) - <<'X' || { cat $t/shakes; exit 1; }
shakes for 500 ms, strength 255
shakes for 375 ms, strength 130
shakes for 1000 ms, strength 255
shakes for 0 ms, strength 0
X
[ "$(tail -1 $t/shakes)" = "shakes for 0 ms, strength 0" ] || { echo "it did not stop"; cat $t/shakes; exit 1; }
[ $(($(date +%s%N) - from)) -gt 3000000000 ] || { echo "it did not pause"; exit 1; }
