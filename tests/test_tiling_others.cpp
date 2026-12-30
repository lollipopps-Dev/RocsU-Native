// Our shuffled pictures against Cemu and decaf-emu. See scripts/compare_tiling.sh.
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
#include "runtime/gfx/tiling.h"
using uint8 = uint8_t; using uint16 = uint16_t; using uint32 = uint32_t; using uint64 = uint64_t; using sint32 = int32_t; using sint64 = int64_t; using sint8 = int8_t;
#define cemu_assert(x) ((void)0)
#define cemu_assert_debug(x) ((void)0)
#define cemu_assert_suspicious() ((void)0)
#define cemu_assert_unimplemented() ((void)0)
#define DEFINE_ENUM_FLAG_OPERATORS(x)
using DWORD = uint32_t;
static void _BitScanReverse(uint32_t* at, uint32_t v) { *at = 31 - std::countl_zero(v); }
#include "reg.inc"
#include "LatteAddrLib.h.inc"
#include "LatteAddrLib.cpp.inc"
#include "LatteAddrLib_Coord.cpp.inc"
enum { GX2_RESFLAG_USAGE_COLOR_BUFFER = 2, GX2_RESFLAG_USAGE_DEPTH_BUFFER = 4, GX2_RESFLAG_USAGE_SCAN_BUFFER = 8 };
struct GX2Surface { Latte::E_DIM dim; uint32 width, height, depth, numLevels; Latte::E_GX2SURFFMT format; uint32 aa, resFlag, imageSize, mipSize; Latte::E_GX2TILEMODE tileMode; uint32 swizzle, alignment, pitch, mipOffset[13]; };
#include "surface.inc"
#define decaf_abort(x) abort()
#include "gpu7_tiling_cpu.h"
#include "gpu7_tiling_cpu.cpp.inc"
using namespace rocsu::gfx;

int main() {
  std::mt19937 rnd(7);
  auto pick = [&](uint32_t n) { return rnd() % n; };
  const uint32_t formats[] = {1, 2, 5, 6, 7, 8, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10, 0x11, 0x16, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x22, 0x23, 0x31, 0x32, 0x33, 0x34, 0x35};
  int sizes = 0, bad = 0;
  uint64_t points = 0, others = 0;
  for (int n = 0; n < 100000 && bad < 10; n++) {
    Surface s;
    s.shape = Shape(pick(6)); s.format = formats[pick(std::size(formats))];
    auto side = [&] { return pick(3) ? 1u << pick(11) : 1 + pick(1500); };
    s.width = side(); s.height = side(); s.depth = s.shape == Shape::Cube ? 6 : pick(2) ? 1u << pick(6) : 1 + pick(40); s.levels = pick(14);
    s.mode = pick(3) ? pick(17) : pick(2) ? 0 : 32; s.swizzle = pick(8) << 8;
    s.forDepth = !pick(6) && (s.format == 5 || s.format == 0x11 || s.format == 0xE || s.format == 0x1C); s.forScreen = !pick(8); s.forColor = !pick(4);
    if (isMacro(s.mode) && s.shape == Shape::Flat && !pick(5)) s.shape = Shape::FlatSmooth, s.smooth = 1 + pick(3), s.levels = 1;
    const uint32_t use = (s.forDepth ? 4 : 0) | (s.forScreen ? 8 : 0) | (s.forColor ? 2 : 0);
    GX2Surface c{Latte::E_DIM(s.shape), s.width, s.height, s.depth, s.levels, Latte::E_GX2SURFFMT(s.format), s.smooth, use, 0, 0, Latte::E_GX2TILEMODE(s.mode), s.swizzle};
    const uint32_t asked = s.mode;
    Layout l;
    const bool fine = layoutOf(s, l);
    GX2::GX2CalcSurfaceSizeAndAlignment(&c);
    if (!fine) { if (c.imageSize < 1u << 28 && c.mipSize < 1u << 28) printf("refused: shape %u %ux%ux%u format %X mode %u\n", unsigned(s.shape), s.width, s.height, s.depth, s.format, asked), bad++; continue; }
    if (s.mode == 16 && uint64_t(s.width) * s.height * s.depth * bitsOf(s.format) >= 1ull << 32) continue;  // Cemu counts these in bits and runs over
    sizes++;
    bool same = l.size == c.imageSize && l.smallerSize == c.mipSize && l.align == c.alignment && l.pitch == c.pitch && s.swizzle == c.swizzle && s.mode == uint32_t(c.tileMode) && s.levels == c.numLevels;
    for (uint32_t k = 0; k + 1 < s.levels; k++) same = same && l.offsets[k] == c.mipOffset[k];
    if (!same) {
      printf("sizes: shape %u %ux%ux%u levels %u format %X mode %u smooth %u use %u: %X %X %X %u %X %u, Cemu %X %X %X %u %X %u\n", unsigned(s.shape), s.width, s.height, s.depth, s.levels, s.format, asked, s.smooth, use,
             l.size, l.smallerSize, l.align, l.pitch, s.swizzle, s.mode, c.imageSize, c.mipSize, c.alignment, c.pitch, c.swizzle, unsigned(c.tileMode));
      bad++; continue;
    }
    for (uint32_t level = 1; level < s.levels && s.mode < 16; level++) {
      const uint32_t a = offsetOfLevel(s, level, s.swizzle), b = LatteAddrLib::CalculateMipOffset(c.format, c.width, c.height, c.depth, c.dim, Latte::E_HWTILEMODE(c.tileMode), c.swizzle, c.aa, level);
      if (a != b && !s.forDepth && !s.forScreen) { printf("level %u starts at %X, Cemu %X\n", level, a, b); bad++; }
    }
    if (n % 8 || s.smooth || s.mode == 16) continue;
    // Every point of one size and one layer, or of four layers for decaf.
    const uint32_t level = pick(s.levels), turn = pick(8) << 8;
    Level v;
    levelOf(s, level, v);
    if (v.size > 1 << 22) continue;
    const uint32_t layer = pick(v.depth), bytes = v.bits / 8;
    const bool isDepth = s.forDepth && v.mode > 1;
    for (uint32_t y = 0; y < v.height && bad < 10; y++) for (uint32_t x = 0; x < v.pitch; x++) {
      const auto m = Latte::E_HWTILEMODE(v.mode);
      const uint32_t a = elementAt(v, x, y, layer, turn, isDepth), b = v.mode < 2 ? LatteAddrLib::ComputeSurfaceAddrFromCoordLinear(x, y, layer, 0, v.bits, v.pitch, v.height, v.depth)
        : v.mode < 4 ? LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(x, y, layer, v.bits, v.pitch, v.height, m, isDepth) : LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiled(x, y, layer, 0, v.bits, v.pitch, v.height, 1, m, isDepth, turn >> 8 & 1, turn >> 9 & 3);
      points++;
      if (a != b) { printf("point %u %u %u of mode %u with %u bits, pitch %u, swizzle %X: %X, Cemu %X\n", x, y, layer, v.mode, v.bits, v.pitch, turn, a, b); bad++; break; }
    }
    // decaf differs from Cemu twice, and we follow Cemu:
    // decaf adds swizzle and layer without carrying from pipe to bank (modes 12-15), and its 64-bit depth does not jump to the next 256 bytes.
    if (v.mode < 2 || (v.mode >= 12 && turn & 0x100) || (isDepth && v.bits == 64 && isMacro(v.mode))) continue;
    others++;
    namespace d = gpu7::tiling;
    const uint32_t thick = isThick(v.mode) ? 4 : 1, slice = v.pitch * v.height * bytes, first = layer / thick * thick;
    const auto dm = d::TileMode(v.mode);
    d::RetileInfo i{dm, v.bits, isDepth, slice, true, isMacro(v.mode), uint32_t(d::getMacroTileWidth(dm)), uint32_t(d::getMacroTileHeight(dm)), thick, 64 * thick * bytes, v.pitch / 8, v.pitch / 8 * (v.height / 8),
                    turn >> 9 & 3, turn >> 8 & 1, uint32_t(LatteAddrLib::ComputeSurfaceBankSwappedWidth(Latte::E_HWTILEMODE(v.mode), v.bits, 1, v.pitch))};
    std::vector<uint8_t> memory(v.size + 2048 * 8), theirs(slice * 4), ours(slice);
    for (uint8_t& b : memory) b = uint8_t(rnd());
    d::cpu::untile(i, theirs.data(), memory.data() + slice * first, layer, 1);
    if (!unshuffle(v, v.pitch, v.height, layer, turn, isDepth, memory.data(), memory.size(), ours.data())) { printf("outside\n"); bad++; }
    if (memcmp(ours.data(), theirs.data(), slice)) { printf("decaf: other points: mode %u, %u bits, pitch %u, height %u, layer %u, swizzle %X%s\n", v.mode, v.bits, v.pitch, v.height, layer, turn, isDepth ? ", depth" : ""); bad++; }
  }
  printf("%d pictures and %llu points compared with Cemu, %llu layers with decaf-emu, %d differences\n", sizes, (unsigned long long)points, (unsigned long long)others, bad);
  return bad != 0;
}
