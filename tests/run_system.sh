#!/bin/bash
# run_system.sh slow|play <homebrew folder> <rocsu-cli command...>
# Memory, threads, locks, timers and files: 100 runs, each with the threads in another order. One failure or freeze is a fail.
# With AT_ONCE=1, the three cores run at the same time, and every run is different by itself.
# Half of the runs read the game's files from a folder, half from a .wua archive.
set -e -o pipefail
what=$1; hb=$2; shift 2
root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$root/tests/make_system_files.sh" $t
prog=("$hb/system.rpx")
if [ $what = play ]; then "$@" build "$hb/system.rpx" "$t/system.rocsu" > /dev/null; prog+=("$t/system.rocsu"); fi
one() { # number, command...
  local n=$1 from=$t/game code=0; shift
  local order=shuffle=$n; [ -z "$AT_ONCE" ] || order=at-once
  [ $((n % 2)) = 0 ] || from=$t/game.wua
  timeout 60 "$@" files=$from save=$t/save$n messages $order > $t/$n.out 2> $t/$n.err || code=$?
  if [ $code != 0 ] || ! cmp -s $t/$n.out "$root/tests/homebrew/system.expected"; then
    { echo "run $n: code $code (124 is a freeze)"; diff $t/$n.out "$root/tests/homebrew/system.expected"; cat $t/$n.err; } > $t/$n.bad || true
  fi
}
runs=${RUNS:-100}; busy=$(( ($(nproc) + 1) / 2 ))
for n in $(seq 0 $((runs - 1))); do
  while [ "$(jobs -rp | wc -l)" -ge $busy ]; do wait -n || true; done
  one $n "$@" $what "${prog[@]}" &
done
wait
bad=$(ls $t | grep -c '\.bad$' || true)
if [ $bad != 0 ]; then head -30 $(ls $t/*.bad | head -3); echo "$bad of $runs runs failed"; exit 1; fi
echo "$runs runs passed"
