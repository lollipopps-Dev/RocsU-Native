#!/bin/bash
# run_picture.sh triangle|cube|textured|states <homebrew folder> <rocsu-cli>
# Our test programs must draw the right picture with Vulkan, without one complaint of Vulkan's own checker. Planted mistakes must be noticed.
# Needs a Vulkan 1.3 driver (here: Mesa's software one) and vulkan-validationlayers.
set -e -o pipefail
name=$1; hb=$2; cli=$3; root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
say() { echo "$1"; cat $2; exit 1; }
[ -n "$VK_DRIVER_FILES" ] || for f in /usr/share/vulkan/icd.d/lvp_icd*.json; do [ ! -e "$f" ] || export VK_DRIVER_FILES=$f; done
export ASAN_OPTIONS=detect_leaks=0  # the driver keeps some memory until the end
if [ $name = triangle ]; then all=240 at=200; elif [ $name = states ]; then all=20 at=16; else all=180 at=150; fi
python3 $root/tests/make_$name.py $t/right.ppm
run() { timeout 100 $cli slow $hb/$1.rpx messages graphics=checked compare=$at:$t/right.ppm $3 > $t/$1$2.out 2> $t/$1$2.err; }
run $name & a=$!; run $name-wrong & b=$!; run $name -window "second window" & d=$!  # also through a window
[ $name != textured ] || { run $name -disturbed "disturb=$((1 + RANDOM)) second window" & e=$!; }  # the user pauses, and the window goes away and comes back
[ $name != textured ] || { run textured-tall & h=$!; }  # the same picture, but a texture is drawn in two halves
[ $name != textured ] || {
  python3 $root/tests/make_$name.py $t/floats.ppm floats
  floats() { timeout 100 $cli slow $hb/textured-floats.rpx messages graphics=checked compare=$at:$t/floats.ppm $2 > $t/textured-floats$1.out 2> $t/textured-floats$1.err; }
  floats & i=$!; floats -few few-mixes & j=$!
  run textured-bytes & m=$!  # the same picture, but a texture is drawn with four of its points at a time, and the fronts of triangles are moved away
}  # a texture with 32 bit numbers, also on a chip that cannot mix them
[ $name != triangle ] || {
  run triangle-shader & c=$!
  python3 $root/tests/make_triangle.py $t/srgb.ppm srgb
  timeout 100 $cli slow $hb/triangle-srgb.rpx messages graphics=checked compare=$at:$t/srgb.ppm > $t/triangle-srgb.out 2> $t/triangle-srgb.err & f=$!
}
[ $name != triangle ] || {  # vertices and indices that change now and then
  timeout 100 $cli slow $hb/triangle-often.rpx messages skip graphics=checked compare=300:$t/right.ppm > $t/triangle-often.out 2> $t/triangle-often.err || say "a kept mesh is wrong" $t/triangle-often.err
  grep -q "^picture 300 is right" $t/triangle-often.out && [ "$(sed -n 's/.*Meshes used again: \([0-9]*\) of.*/\1/p' $t/triangle-often.err | sort -n | tail -1)" -ge 2 ] || say "no mesh was kept" $t/triangle-often.err
}
[ $name != states ] || for n in new again damaged; do  # the driver's own work, kept for the next run
  [ $n != damaged ] || printf 'xxxx' | dd of=$t/kept bs=1 seek=20 conv=notrunc 2> /dev/null
  run states -kept-$n shaders=$t/kept && [ -s $t/kept ] || say "kept shaders, $n" $t/states-kept-$n.err
done
if [ $name = cube ]; then  # something new appears, and its shaders take 900 ms. With `background`, no picture may wait for them, and the cube is there later
  timeout 100 $cli slow $hb/cube-later.rpx messages skip graphics=checked slowly=900 compare=470:$t/right.ppm > $t/waits.out 2> $t/waits.err & g=$!
  timeout 100 $cli slow $hb/cube-later.rpx messages skip graphics=checked slowly=900 background compare=470:$t/right.ppm > $t/later.out 2> $t/later.err || say "preparing later failed" $t/later.err
  wait $g || say "a cube that appears later failed" $t/waits.err
  # The longest that one picture waited for shaders. Not how long it took: a busy machine has slow pictures for other reasons.
  waited() { sed -n 's/^ *[0-9]* ms: .*telling the chip: [^;]*shaders \([0-9]*\).*/\1/p' $1 | sort -n | tail -1; }
  for f in waits later; do grep -q "^picture 470 is right" $t/$f.out || say "a cube that appears later is wrong" $t/$f.out; done
  w=$(waited $t/waits.err); [ "${w:-0}" -ge 900 ] || say "the slow picture is not in the log" $t/waits.err
  s=$(waited $t/later.err); [ "${s:-0}" -lt 100 ] && ! grep -q ": 0 drawings missing" $t/later.err || say "a picture waited for new shaders" $t/later.err
  # The next run remembers them, and has them ready before the third cube comes. A damaged file, or one of a run that crashed, is not used.
  mkdir -p $t/first $t/second $t/damaged $t/crashed; rm -f $t/{first,second,damaged,crashed}/*
  again() { timeout 100 $cli slow $hb/cube-later.rpx messages skip graphics=checked background shaders=$t/$1/kept compare=470:$t/right.ppm $2 > $t/$1.out 2> $t/$1.err; }
  again first
  for f in ways shaders; do [ -s $t/first/kept.$f ] || say "nothing was kept" $t/first.err; cp $t/first/kept.$f $t/second/; cp $t/first/kept.$f $t/damaged/; done
  for f in ways shaders; do n=$(stat -c %s $t/first/kept.$f); printf 'damage' | dd of=$t/damaged/kept.$f bs=1 seek=$((n - 300)) conv=notrunc 2> /dev/null; done
  cp $t/first/kept.shaders $t/crashed/; cp $t/first/kept.ways $t/crashed/kept.ways.trying
  again second "slowly=300 first" & x=$!; again damaged & y=$!; again crashed & wait $x $y $!
  for f in first second damaged crashed; do grep -q "^picture 470 is right" $t/$f.out || say "a run that remembers is wrong: $f" $t/$f.err; done
  grep -q "last runs: 0 shaders, 0 ways" $t/first.err || say "the first run remembers something" $t/first.err
  grep -q ": 0 drawings missing.*last runs: 4 shaders, 2 ways of drawing, 2 of them ready" $t/second.err || say "the second run did not use what the first one kept" $t/second.err
  grep -q "^prepared 2 of 2 ways of drawing before the start" $t/second.err || say "nothing was prepared before the start" $t/second.err
  cmp -s $t/second/kept.ways $t/first/kept.ways || say "the same things were kept twice"
  grep -q "last runs: 3 shaders, 1 ways of drawing" $t/damaged.err || say "a damaged piece was used" $t/damaged.err
  cmp -s $t/damaged/kept.shaders $t/first/kept.shaders || say "the damaged piece was not replaced"
  grep -q "last runs: 4 shaders, 0 ways of drawing" $t/crashed.err || say "the ways of a run that crashed were used" $t/crashed.err
fi
wait $a || say "the picture test failed" $t/$name.err
wait $d && grep -q "^picture $at is right" $t/$name-window.out && grep -q "^pictures: $all, shown in the window: $all$" $t/$name-window.out || say "the window test failed" <(cat $t/$name-window.*)
second=$(sed -n "s/^shown in the GamePad's window: //p" $t/$name-window.out); [ "${second:-0}" -ge $((all / 2)) ] || say "the GamePad's window got too few pictures" <(cat $t/$name-window.*)  # some may be left out when it is busy
[ $name != textured ] || { wait $e && grep -q "^picture $at is right" $t/$name-disturbed.out && grep -q "^pictures: $all" $t/$name-disturbed.out; } || say "the test with pauses and new windows failed" <(cat $t/$name-disturbed.*)
[ $name != textured ] || { wait $h && grep -q "^picture $at is right" $t/textured-tall.out; } || say "a texture that was drawn in two halves is wrong" <(cat $t/textured-tall.*)
[ $name != textured ] || { wait $i && wait $j && grep -q "^picture $at is right" $t/textured-floats.out && grep -q "^picture $at is right" $t/textured-floats-few.out; } || say "a texture with 32 bit numbers is wrong" <(cat $t/textured-floats*)
[ $name != textured ] || { wait $m && grep -q "^picture $at is right" $t/textured-bytes.out; } || say "a picture read as one with smaller points, or an offset for one side, is wrong" <(cat $t/textured-bytes.*)
[ $name != cube ] || {  # smooth motion: the same with 30 pictures in a second. Nearly as many are made in between
  timeout 100 $cli slow $hb/cube-half.rpx messages graphics=checked smooth compare=$at:$t/right.ppm window > $t/cube-half.out 2> $t/cube-half.err || say "30 pictures in a second failed" $t/cube-half.err
  shown=$(sed -n "s/^pictures: $all, shown in the window: //p" $t/cube-half.out)
  grep -q "^picture $at is right" $t/cube-half.out && [ "${shown:-0}" -ge $((all * 3 / 2)) ] || say "smooth motion showed too few pictures" <(cat $t/cube-half.*)
}
! wait $b || say "a picture with a small mistake was accepted" $t/$name-wrong.out
grep -q "^picture $at is right: 1280x720 points" $t/$name.out && grep -q "^$all pictures drawn$" $t/$name.out && grep -q "^pictures: $all$" $t/$name.out || say "no result" $t/$name.out
! grep -q "^Vulkan: " $t/*.err || say "Vulkan's checker complains" <(cat $t/*.err)
grep -q "^ERROR: picture $at is wrong: [0-9]* of 921600 points" $t/$name-wrong.err || say "wrong reason" $t/$name-wrong.err
if [ $name = triangle ]; then
  wait $f && grep -q "^picture $at is right" $t/triangle-srgb.out || say "wrong colors on an sRGB screen" <(cat $t/triangle-srgb.*)
  ! wait $c || say "an unknown shader was accepted" $t/triangle-shader.out
  grep -q "^ERROR: .*not translated yet: .*It is the pixel shader" $t/triangle-shader.err || say "wrong reason" $t/triangle-shader.err
fi
if [ $name = states ]; then  # what we cannot draw ends the run, or is left out and listed, if we ask for that
  ! run states-leaveout || say "a picture with smoothed edges was accepted" $t/states-leaveout.out
  grep -q "^ERROR: this program cannot draw yet: a color buffer with smoothed edges (AA)" $t/states-leaveout.err || say "wrong reason" $t/states-leaveout.err
  run states-leaveout -skip skip || say "leaving out did not work" $t/states-leaveout-skip.err
  grep -q "^picture $at is right" $t/states-leaveout-skip.out && grep -q "20 pictures, 140 draws, 60 left out" $t/states-leaveout-skip.err || say "wrong list" <(cat $t/states-leaveout-skip.*)
  grep -q "^NOTE: drawn, but simpler.*(AA)" $t/states-leaveout-skip.err && grep -q "^  20 x drawn, but simpler.*(AA)" $t/states-leaveout-skip.err || say "nothing about smoothed edges" $t/states-leaveout-skip.err
  for what in "polygons drawn as lines or points" "drawing in the special state 7" "geometry shaders"; do
    [ $(grep -c "^LEFT OUT: this program cannot draw yet: $what$" $t/states-leaveout-skip.err) = 1 ] && grep -q "^  20 x this program cannot draw yet: $what$" $t/states-leaveout-skip.err || say "$what is not in the list" $t/states-leaveout-skip.err
  done
fi
grep "^graphics\|^picture $at" $t/$name.out
grep "^ERROR" $t/$name-wrong.err
