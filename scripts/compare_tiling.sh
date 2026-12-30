#!/bin/sh
# Compares how we find the points of a shuffled picture with two others: Cemu (where our code comes from) and decaf-emu (written on its own).
# Their files are downloaded at a fixed version for this test only. They are not part of RocsU Native.
set -e
cd "$(dirname "$0")/.."
out=build/tiling-compare; mkdir -p "$out/common"
get() { [ -s "$out/$2" ] || { curl --retry 5 --retry-all-errors -sSf "https://raw.githubusercontent.com/$1" -o "$out/part" && mv "$out/part" "$out/$2"; }; }
cemu=cemu-project/Cemu/f1e764eabd1c14e367659ba1fae3b03383105ed2/src/Cafe
decaf=decaf-emu/decaf-emu/e6c528a20a41c34e0f9eb91dd3da40f119db2dee/src/libgpu
get $cemu/HW/Latte/ISA/LatteReg.h LatteReg.h
for f in LatteAddrLib.h LatteAddrLib.cpp LatteAddrLib_Coord.cpp; do get $cemu/HW/Latte/LatteAddrLib/$f $f; done
get $cemu/OS/libs/gx2/GX2_Surface.cpp GX2_Surface.cpp
get $decaf/gpu7_tiling.h gpu7_tiling.h; get $decaf/gpu7_tiling_cpu.h gpu7_tiling_cpu.h; get $decaf/src/gpu7_tiling_cpu.cpp gpu7_tiling_cpu.cpp
# Only the parts we compare with, without the rest of both programs.
(sed '/PM4 packet field enums/,$d; /pragma once/d' "$out/LatteReg.h"; echo '}') > "$out/reg.inc"
for f in LatteAddrLib.h LatteAddrLib.cpp LatteAddrLib_Coord.cpp gpu7_tiling_cpu.cpp; do sed '/#include/d; /#pragma once/d' "$out/$f" > "$out/$f.inc"; done
(echo 'namespace GX2 {'; sed -n '/void GX2CalculateSurfaceInfo(GX2Surface/,/void _GX2CalcSurfaceSizeAndAlignmentWorkaround/p' "$out/GX2_Surface.cpp" | sed '$d'
 echo 'void _GX2CalcSurfaceSizeAndAlignmentWorkaround(GX2Surface*) {}'; sed -n '/void GX2CalcSurfaceSizeAndAlignment(/,/^	}/p' "$out/GX2_Surface.cpp"; echo '}') > "$out/surface.inc"
cat > "$out/common/enum_start.inl" <<'X'
#define ENUM_BEG(n, t) enum class n : t {
#define ENUM_VALUE(n, v) n = v,
#define ENUM_END(n) };
#define FLAGS_BEG ENUM_BEG
#define FLAGS_VALUE ENUM_VALUE
#define FLAGS_END ENUM_END
X
: > "$out/common/enum_end.inl"
g++ -std=c++20 -O2 -w -I"$out" -I. tests/test_tiling_others.cpp runtime/gfx/tiling.cpp -o "$out/test"
"$out/test"
