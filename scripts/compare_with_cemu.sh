#!/bin/sh
# Compares our paired-single maths with Cemu's interpreter, instruction by instruction.
# Cemu's file is downloaded at a fixed version for this test only. It is not part of RocsU Native.
set -e
cd "$(dirname "$0")/.."
c=f1e764eabd1c14e367659ba1fae3b03383105ed2
out=build/cemu-compare; mkdir -p "$out"
base=https://raw.githubusercontent.com/cemu-project/Cemu/$c/src/Cafe/HW/Espresso/Interpreter
[ -s "$out/PPCInterpreterPS.cpp" ] || curl --retry 5 --retry-all-errors -sSf "$base/PPCInterpreterPS.cpp" -o "$out/PPCInterpreterPS.cpp"
cp tests/cemu_shim.h "$out/PPCInterpreterInternal.h"
g++ -std=c++20 -O1 -w -ffp-contract=off -frounding-math -I"$out" -I. tests/test_cemu.cpp core/ppc/*.cpp -o "$out/test_cemu"
"$out/test_cemu"
