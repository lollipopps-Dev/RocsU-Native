#!/bin/bash
# run_tls.sh slow|play <homebrew folder> <rocsu-cli command...>
# Thread-local variables: every thread has its own copy, which starts with the program's values, also in memory that an older thread has used.
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
prog=("$hb/tls.rpx")
if [ $what = play ]; then "$@" build "$hb/tls.rpx" $t/tls.rocsu > /dev/null; prog+=($t/tls.rocsu); fi
for how in shuffle=0 shuffle=1 shuffle=2 at-once at-once; do
  timeout 60 "$@" $what "${prog[@]}" messages $how > $t/out 2> $t/err || { echo "$how"; cat $t/out $t/err; exit 1; }
  [ "$(cat $t/out)" = "every thread has its own variables" ] || { echo "$how"; cat $t/out; exit 1; }
done
