#!/bin/bash
# run_picture.sh <homebrew folder> <rocsu-cli>
# Our test program must draw the right picture with Vulkan, without one complaint of Vulkan's own checker. Planted mistakes must be noticed.
# Needs a Vulkan 1.3 driver (here: Mesa's software one) and vulkan-validationlayers.
set -e -o pipefail
hb=$1; cli=$2; root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
say() { echo "$1"; cat $2; exit 1; }
[ -n "$VK_DRIVER_FILES" ] || for f in /usr/share/vulkan/icd.d/lvp_icd*.json; do [ ! -e "$f" ] || export VK_DRIVER_FILES=$f; done
export ASAN_OPTIONS=detect_leaks=0  # the driver keeps some memory until the end
python3 $root/tests/make_triangle.py $t/right.ppm
run() { timeout 100 $cli slow $hb/$1.rpx messages graphics=checked compare=200:$t/right.ppm $3 > $t/$1$2.out 2> $t/$1$2.err; }
run triangle & a=$!; run triangle-wrong & b=$!; run triangle-shader & c=$!; run triangle -window window & d=$!  # also through a window
wait $a || say "the picture test failed" $t/triangle.err
wait $d && grep -q "^picture 200 is right" $t/triangle-window.out && grep -q "^pictures: 240, shown in the window: 240$" $t/triangle-window.out || say "the window test failed" <(cat $t/triangle-window.*)
! wait $b || say "a picture that is one point too narrow was accepted" $t/triangle-wrong.out
! wait $c || say "an unknown shader was accepted" $t/triangle-shader.out
grep -q "^picture 200 is right: 1280x720 points" $t/triangle.out && grep -q "^240 pictures drawn$" $t/triangle.out && grep -q "^pictures: 240$" $t/triangle.out || say "no result" $t/triangle.out
! grep -q "^Vulkan: " $t/*.err || say "Vulkan's checker complains" <(cat $t/*.err)
grep -q "^ERROR: picture 200 is wrong: [0-9]* of 921600 points" $t/triangle-wrong.err || say "wrong reason" $t/triangle-wrong.err
grep -q "^ERROR: .*shaders are not translated yet (0.0.8). It is the pixel shader" $t/triangle-shader.err || say "wrong reason" $t/triangle-shader.err
grep "^graphics\|^picture 200" $t/triangle.out
grep "^ERROR" $t/triangle-wrong.err
