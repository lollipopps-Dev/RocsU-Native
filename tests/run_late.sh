#!/bin/bash
# run_late.sh slow|play <homebrew folder> <rocsu-cli command...>
# A program that needs 20 ms for each picture must get about 50 in a second. On a console it would fall to 30. Quick ones stay at 60, also after a slow one.
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=("$hb/triangle-late.rpx")
if [ $what = play ]; then "$@" build "$hb/triangle-late.rpx" $t/late.rocsu > /dev/null; prog+=($t/late.rocsu); fi
timeout 60 "$@" $what "${prog[@]}" messages graphics=record:$t/list > $t/out 2> $t/err || { cat $t/out $t/err; exit 1; }
n=0
while read -r got; do  # three ways of waiting. For each: quick, 20 ms, and twice quick with a slow one now and then
  case $((n++ % 4)) in 0) least=57;; 1) least=43;; *) least=53;; esac
  [ "$got" -ge $least ] && [ "$got" -le 61 ] || { echo "wrong number of pictures in a second"; cat $t/out; exit 1; }
done < <(head -12 $t/out)
[ $n = 12 ] || { cat $t/out $t/err; exit 1; }
