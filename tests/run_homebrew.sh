#!/bin/bash
# run_homebrew.sh readrpl|slow|play <homebrew folder> <rocsu-cli command...>
set -e -o pipefail
what=$1; hb=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
case $what in
  readrpl) "$@" info "$hb/hello.rpx" > "$t/ours"; python3 -I "$(dirname "$0")/check_readrpl.py" "$t/ours" "$hb/hello.readrpl" "$hb/hello.elf" ;;
  slow) "$@" slow "$hb/hello.rpx" > "$t/out"; diff "$t/out" "$hb/hello.expected"; cat "$t/out" ;;
  play)
    "$@" build "$hb/hello.rpx" "$t/a.rocsu"
    "$@" build "$hb/hello.rpx" "$t/b.rocsu" > /dev/null
    cmp "$t/a.rocsu" "$t/b.rocsu"                          # same input, same file
    "$@" play "$hb/hello.rpx" "$t/a.rocsu" > "$t/out"      # a new process; fails if any code was missing from the build
    diff "$t/out" "$hb/hello.expected"; cat "$t/out" ;;
esac
