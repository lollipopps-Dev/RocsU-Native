#!/bin/sh
# Downloads and builds two helper programs from devkitPro's wut-tools (GPL-2.0), used ONLY by the tests:
#   elf2rpl  turns our own homebrew test program into an RPX
#   readrpl  a second RPX reader to compare ours with
# They are separate programs. They are not part of RocsU Native and are not linked into it.
set -e
cd "$(dirname "$0")/.."
out=build/wut-tools
[ -x "$out/elf2rpl" ] && [ -x "$out/readrpl" ] && exit 0
rm -rf "$out"; mkdir -p "$out"; cd "$out"
get() { # name url commit
  git init -q "$1"; git -C "$1" fetch -q --depth 1 "$2" "$3"; git -C "$1" checkout -q FETCH_HEAD; }
get src  https://github.com/devkitPro/wut-tools.git b22de1a3c0c8950c4ad4b4df170c89c05d3196aa
get fmt  https://github.com/fmtlib/fmt.git   5386f1df20392a08844f5034e8436c6ec7ce0b03
get excmd https://github.com/exjam/excmd.git b48dab4954bdc074d7768e38065171441aaff7ce
inc="-Isrc/src/common -Ifmt/include -Iexcmd/src -std=c++17 -O1 -w -include cstdint"
g++ $inc src/src/elf2rpl/main.cpp fmt/src/format.cc -lz -o elf2rpl &
g++ $inc src/src/readrpl/*.cpp fmt/src/format.cc -lz -o readrpl &
wait
[ -x elf2rpl ] && [ -x readrpl ]
