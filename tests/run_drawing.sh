#!/bin/bash
# run_drawing.sh triangle|again|cube|textured|states slow|play <homebrew folder> <rocsu-cli command...>
# What the graphics chip is told to do, without a graphics chip: must be the same everywhere as in tests/homebrew/<program>.expected.
set -e -o pipefail
name=$1; what=$2; hb=$3; shift 3; root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
file=$name late=
if [ $name = again ]; then name=triangle file=triangle-again late=late=25; fi  # uses its memory again when the graphics say that they are done. They are slower than the screen here
prog=($hb/$file.rpx)
if [ $what = play ]; then "$@" build $hb/$file.rpx $t/t.rocsu > /dev/null; prog+=($t/t.rocsu); fi
timeout 100 "$@" $what "${prog[@]}" messages $late graphics=record:$t/drawn > $t/out 2> $t/err || { cat $t/err; exit 1; }
grep -qx "[0-9]* pictures drawn" $t/out && [ "$(wc -l < $t/out)" = 1 ] || { cat $t/out; exit 1; }
# The first two pictures, the last one, and a fingerprint of everything.
{ awk 'n < 2; /^swap/ { n++ }' $t/drawn; echo ...; tac $t/drawn | awk '/^swap/ { n++ } n < 2' | tac; sha256sum < $t/drawn; } > $t/short
diff $root/tests/homebrew/$name.expected $t/short && echo "$(grep -c ^draw $t/drawn) draws, all as expected"
