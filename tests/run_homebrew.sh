#!/bin/bash
# run_homebrew.sh readrpl|slow|play|cancel|report <homebrew folder> <rocsu-cli command...>
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
case $what in
  readrpl) "$@" info "$hb/hello.rpx" > "$t/ours"; python3 -I "$(dirname "$0")/check_readrpl.py" "$t/ours" "$hb/hello.readrpl" "$hb/hello.elf" ;;
  slow) "$@" slow "$hb/hello.rpx" messages > "$t/out"; diff "$t/out" "$hb/hello.expected"; cat "$t/out" ;;
  report)
    # gaps.rpx has planted problems: two missing functions, one missing piece of data and one unknown instruction.
    # It also has traps: a function it never uses, and data between functions that looks like an unknown instruction.
    "$@" report "$hb/gaps.rpx" | grep -v SHA > "$t/out"
    diff "$t/out" "$(dirname "$0")/homebrew/gaps.expected"
    "$@" report "$hb/hello.rpx" > "$t/out"; head -1 "$t/out" | grep -qx "needs 1 missing 0 unknown 0"
    grep -q "$(sha256sum < "$hb/hello.rpx" | cut -c1-64)" "$t/out"
    # Running them stops with the name: a variable before the start, a function when it is called.
    ! "$@" slow "$hb/gaps.rpx" > "$t/out" 2>&1; grep -q "system variable coreinit.OSSomeData is missing" "$t/out"
    ! "$@" slow "$hb/gaps-function.rpx" > "$t/out" 2>&1; grep -q "system function coreinit.OSDoesNotExist is missing" "$t/out" ;;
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
    code=0; timeout -s KILL 2 "$@" slow "$rpx" messages > "$t/out" 2> /dev/null || code=$?
    [ $code = 137 ]; grep -q "never stops" "$t/out" ;;
  play)
    "$@" build "$hb/hello.rpx" "$t/a.rocsu"
    "$@" build "$hb/hello.rpx" "$t/b.rocsu" > /dev/null
    cmp "$t/a.rocsu" "$t/b.rocsu"                          # same input, same file
    "$@" play "$hb/hello.rpx" "$t/a.rocsu" messages > "$t/out"      # a new process; fails if any code was missing from the build
    diff "$t/out" "$hb/hello.expected"; cat "$t/out" ;;
esac
