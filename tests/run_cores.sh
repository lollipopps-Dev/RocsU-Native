#!/bin/bash
# run_cores.sh slow|play <homebrew folder> <rocsu-cli command...>
# Three cores that work at the same time and share memory, locks, events and messages. All sums must be right, and three cores must be faster than taking turns.
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=("$hb/cores.rpx")
if [ $what = play ]; then "$@" build "$hb/cores.rpx" $t/cores.rocsu > /dev/null; prog+=($t/cores.rocsu); fi
for n in 1 2 3; do
  timeout 60 "$@" $what "${prog[@]}" messages at-once > $t/out 2> $t/err || { cat $t/out $t/err; exit 1; }
  grep -q "^ALL PARTS OK$" $t/out || { cat $t/out; exit 1; }
  took=$(sed -n 's/^three times the work took \([0-9]*\)%.*/\1/p' $t/out)
  # Taking turns needs 300. Three cores need 100, if nothing else runs on this machine.
  if [ "$(nproc)" -ge 4 ] && [ "$took" -lt 200 ]; then quick=yes; fi
done
[ "$(nproc)" -lt 4 ] || [ -n "$quick" ] || { echo "the cores do not work at the same time: $took% of the time"; exit 1; }
