#!/bin/bash
# run_homebrew.sh readrpl|slow|play|cancel <homebrew folder> <rocsu-cli command...>
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
case $what in
  readrpl) "$@" info "$hb/hello.rpx" > "$t/ours"; python3 -I "$(dirname "$0")/check_readrpl.py" "$t/ours" "$hb/hello.readrpl" "$hb/hello.elf" ;;
  slow) "$@" slow "$hb/hello.rpx" > "$t/out"; diff "$t/out" "$hb/hello.expected"; cat "$t/out" ;;
  cancel)
    # Stopped at a random moment, a build must be absent or whole. Then a retry must work.
    rpx=$hb/cancel.rpx
    for wait in 0.05 0.3 0.8 1.5; do
      timeout -s KILL $wait "$@" build "$rpx" "$t/c.rocsu" > /dev/null 2>&1 || true
      [ ! -e "$t/c.rocsu" ] || "$@" check "$rpx" "$t/c.rocsu"
      rm -f "$t/c.rocsu"
    done
    "$@" build "$rpx" "$t/c.rocsu"
    "$@" check "$rpx" "$t/c.rocsu"
    "$@" ready "$t/c.rocsu"
    head -c -1 "$t/c.rocsu" > "$t/short.rocsu"; ! "$@" ready "$t/short.rocsu"
    ! "$@" check "$hb/hello.rpx" "$t/c.rocsu" 2> /dev/null   # made for another program
    # It never ends by itself, but must say hello before it is stopped.
    code=0; timeout -s KILL 2 "$@" slow "$rpx" > "$t/out" 2> /dev/null || code=$?
    [ $code = 137 ]; grep -q "never stops" "$t/out" ;;
  play)
    "$@" build "$hb/hello.rpx" "$t/a.rocsu"
    "$@" build "$hb/hello.rpx" "$t/b.rocsu" > /dev/null
    cmp "$t/a.rocsu" "$t/b.rocsu"                          # same input, same file
    "$@" play "$hb/hello.rpx" "$t/a.rocsu" > "$t/out"      # a new process; fails if any code was missing from the build
    diff "$t/out" "$hb/hello.expected"; cat "$t/out" ;;
esac
