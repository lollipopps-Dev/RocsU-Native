#!/bin/bash
# run_more.sh slow|play <homebrew folder> <rocsu-cli command...>
# Later system functions, and news from the graphics chip: 10 runs of each, with the threads in different orders.
set -e -o pipefail
what=$1; hb=$2; shift 2; root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$root/tests/make_system_files.sh" $t
for p in ${ONLY:-more extra news}; do
  prog=($hb/$p.rpx)
  if [ $what = play ]; then "$@" build $hb/$p.rpx $t/$p.rocsu > /dev/null; prog+=($t/$p.rocsu); fi
  if [ $p != news ]; then right=$root/tests/homebrew/$p.expected; else right=$t/news.expected; echo "20 pictures drawn" > $right; fi
  for n in 0 1 2 3 4 5 6 7 8 9; do
    how="files=$t/game save=$t/save$n"; [ $p = more ] || how="$how graphics=record:/dev/null"
    timeout 60 "$@" $what "${prog[@]}" $how messages shuffle=$n > $t/out$n 2> $t/err$n & runs[$n]=$!  # they mostly sleep
    if [ $((n % 5)) = 4 ]; then for k in $((n - 4)) $((n - 3)) $((n - 2)) $((n - 1)) $n; do
      wait ${runs[$k]} || { echo "$p, run $k failed"; cat $t/out$k $t/err$k; exit 1; }
      diff $right $t/out$k || { echo "$p, run $k is wrong"; exit 1; }
    done; fi
  done
done
[[ $ONLY != *extra* ]] || for n in 0 1 2; do  # the cores at the same time, files read by helpers, and a user who types
  prog=($hb/extra.rpx); [ $what != play ] || prog+=($t/extra.rocsu)
  timeout 60 "$@" $what ${prog[@]} files=$t/game.wua save=$t/save$n graphics=record:/dev/null messages at-once type=Link > $t/out 2> $t/err || { echo "extra at once, run $n failed"; cat $t/out $t/err; exit 1; }
  diff $root/tests/homebrew/extra.expected $t/out || { echo "extra at once, run $n is wrong"; exit 1; }
done
echo "all runs are right"
