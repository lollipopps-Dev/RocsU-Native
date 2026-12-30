#!/bin/bash
# run_boot.sh slow|play <homebrew folder> <rocsu-cli command...>
# A program that starts like a game must reach its first graphics call, 10 times out of 10. Programs that never get there must say why.
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
mkdir -p $t/game/content
run() { # program, number, options...
  local p=$1 n=$2 prog; shift 2; prog=("$hb/$p.rpx")
  if [ $what = play ]; then [ -e $t/$p.rocsu ] || "${tool[@]}" build "$hb/$p.rpx" $t/$p.rocsu > /dev/null; prog+=($t/$p.rocsu); fi
  timeout 100 "${tool[@]}" $what "${prog[@]}" files=$t/game save=$t/save$n messages until=gx2.GX2Init "$@" > $t/$p$n.out 2> $t/$p$n.err
}
tool=("$@")
say() { echo "$1"; cat $2; exit 1; }
for n in 1 2 3 4 5 6 7 8 9 10; do
  run boot $n list shuffle=$((n - 1)) || say "start $n failed" $t/boot$n.err
  [ "$(cat $t/boot$n.out)" = "ready for graphics" ] || say "start $n: wrong text" $t/boot$n.out
  grep -q "^REACHED gx2.GX2Init after .* instructions outside the build: 0$" $t/boot$n.err || say "start $n: no result" $t/boot$n.err
  grep -q "^  gx2.GX2Init x1$" $t/boot$n.err && grep -q "^  nn_save.SAVEOpenFile x4$" $t/boot$n.err || say "start $n: wrong list" $t/boot$n.err
done
# Each of these must fail, with the reason and the way there.
bad() { # program, limit, reason
  ! run $1 0 limit=$2 || say "$1 must fail" $t/${1}0.err
  grep -q "^ERROR: .*$3" $t/${1}0.err && grep -q "called from 02" $t/${1}0.err || say "$1: wrong reason" $t/${1}0.err
}
bad boot-stuck 4 "gx2.GX2Init was not reached in 4 seconds. The threads:" &
a=$!; bad boot-early 30 "the program ended with .* before it reached gx2.GX2Init" &
b=$!; bad boot-busy 4 "gx2.GX2Init was not reached in 4 seconds. The threads:" &
wait $a; wait $b; wait $!
grep -q "ready to run, at 02.*, in a loop that reads [01]" $t/boot-busy0.err || say "boot-busy: it must say where it waits" $t/boot-busy0.err
echo "10 of 10 starts reached GX2Init; 3 of 3 planted failures were explained"
