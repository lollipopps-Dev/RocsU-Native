#!/bin/bash
# run_triangle.sh slow|play <homebrew folder> <rocsu-cli command...>
# What the graphics chip is told to do, without a graphics chip: must be the same everywhere as in tests/homebrew/triangle.expected.
set -e -o pipefail
what=$1; hb=$2; shift 2; root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=($hb/triangle.rpx)
if [ $what = play ]; then "$@" build $hb/triangle.rpx $t/t.rocsu > /dev/null; prog+=($t/t.rocsu); fi
timeout 100 "$@" $what "${prog[@]}" messages graphics=record:$t/drawn > $t/out 2> $t/err || { cat $t/err; exit 1; }
[ "$(cat $t/out)" = "240 pictures drawn" ] || { cat $t/out; exit 1; }
# The first two pictures, the last one, and a fingerprint of everything.
{ awk 'n < 2; /^swap/ { n++ }' $t/drawn; echo ...; tac $t/drawn | awk '/^swap/ { n++ } n < 2' | tac; sha256sum < $t/drawn; } > $t/short
diff $root/tests/homebrew/triangle.expected $t/short && echo "$(grep -c ^draw $t/drawn) draws, all as expected"
