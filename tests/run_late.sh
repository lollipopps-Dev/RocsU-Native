#!/bin/bash
# run_late.sh slow|play <homebrew folder> <rocsu-cli command...>
# A program that needs 20 ms for each picture must get about 50 in a second. On a console it would fall to 30. Quick ones stay at 60.
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=("$hb/triangle-late.rpx")
if [ $what = play ]; then "$@" build "$hb/triangle-late.rpx" $t/late.rocsu > /dev/null; prog+=($t/late.rocsu); fi
timeout 60 "$@" $what "${prog[@]}" messages graphics=record:$t/list > $t/out 2> $t/err || { cat $t/out $t/err; exit 1; }
{ read -r first; read -r late; read -r last; } < $t/out
[ $first -ge 57 ] && [ $first -le 61 ] && [ $late -ge 43 ] && [ $late -le 51 ] && [ $last -ge 57 ] && [ $last -le 61 ] || { echo "wrong number of pictures in a second"; cat $t/out; exit 1; }
