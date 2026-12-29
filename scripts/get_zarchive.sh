#!/bin/sh
# Downloads and builds ZArchive (MIT-0, by Exzap), the tool that makes .wua files. Used ONLY by the tests, to check our own reader.
# It is not part of RocsU Native. Needs libzstd-dev.
set -e
cd "$(dirname "$0")/.."
out=build/zarchive
[ -x "$out/zarchive" ] && exit 0
rm -rf "$out"; mkdir -p "$out"; cd "$out"
git init -q src; git -C src fetch -q --depth 1 https://github.com/Exzap/ZArchive.git 965b66c8d67b6b7e30fd63b3b75aa91a99ff303b; git -C src checkout -q FETCH_HEAD
gcc -O1 -w -c src/src/sha_256.c -o sha.o
g++ -std=c++20 -O1 -w -include cstdint -Isrc/include src/src/main.cpp src/src/zarchivereader.cpp src/src/zarchivewriter.cpp sha.o -lzstd -o zarchive
