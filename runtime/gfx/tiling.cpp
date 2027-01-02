// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
// Adapted from Cemu, see tiling.h.
#include "tiling.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <type_traits>

namespace rocsu::gfx {
namespace {

// The Wii U's chip: 2 pipes and 4 banks (ways to the memory), 256 bytes in one go, tiles are cut at 2048 bytes.
constexpr uint32_t BANKS = 4, PIPES = 2, INTERLEAVE = 256, SPLIT = 2048, ROW = 2048, SWAP = 256;
enum Mode : uint32_t { General, Aligned, Micro, MicroThick, D2, D2Thin2, D2Thin4, D2Thick, B2, B2Thin2, B2Thin4, B2Thick, D3, D3Thick, B3, B3Thick };

uint32_t up(uint32_t x, uint32_t align) { return (x + align - 1) / align * align; }
uint32_t thickness(uint32_t mode) { return isThick(mode) ? 4 : 1; }
bool swapsBanks(uint32_t mode) { return (mode >= B2 && mode <= B2Thick) || mode >= B3; }
uint32_t withoutSwap(uint32_t mode) { return mode >= B2 && mode <= B2Thick ? mode - 4 : mode >= B3 ? mode - 2 : mode; }
uint32_t aspect(uint32_t mode) { return mode == D2Thin2 || mode == B2Thin2 ? 2 : mode == D2Thin4 || mode == B2Thin4 ? 4 : 1; }
uint32_t rotation(uint32_t mode) { return mode >= D3 ? 1 : mode >= D2 ? PIPES * (BANKS / 2 - 1) : 0; }

uint32_t cutTiles(uint32_t mode, uint32_t bits, uint32_t samples) {  // into how many parts a tile is cut
  if (isThick(mode)) samples = 4;
  const uint32_t fit = SPLIT / (8 * bits);
  return fit ? std::max(1u, samples / fit) : 1;
}
uint32_t thinner(uint32_t mode, uint32_t bits, uint32_t samples, bool depth) {  // some modes do not fit some pictures
  const bool cut = samples > 1 || cutTiles(mode, bits, samples) > 1 || depth;
  switch (mode) {
    case Micro: return samples > 1 ? uint32_t(D2) : mode;
    case MicroThick: return samples == 2 || samples == 4 ? uint32_t(D2Thick) : samples > 1 || depth ? uint32_t(Micro) : mode;
    case D2Thick: case B2Thick: return cut ? mode - 3 : mode;
    case D3Thick: case B3Thick: return cut ? mode - 1 : mode;
  }
  return mode;
}
// The smaller sizes of a picture use simpler modes when a tile of tiles no longer fits.
uint32_t modeOfLevel(uint32_t mode, uint32_t bits, uint32_t level, uint32_t width, uint32_t height, uint32_t layers, uint32_t samples, bool depth) {
  mode = thinner(mode, bits, samples, depth);
  if (!level) return mode;
  width = std::bit_ceil(width); height = std::bit_ceil(height); layers = std::bit_ceil(layers);
  mode = withoutSwap(mode);
  if (isMacro(mode)) {
    const uint32_t bytes = samples * bits * thickness(mode) * 8, factor = bytes >= INTERLEAVE ? 1 : INTERLEAVE / bytes;
    if (width < factor * 8 * BANKS / aspect(mode) || height < 8 * PIPES * aspect(mode)) mode = isThick(mode) ? MicroThick : Micro;
  }
  if (layers < 4) mode = mode == MicroThick ? uint32_t(Micro) : mode == D2Thick ? uint32_t(D2) : mode == D3Thick ? uint32_t(D3) : mode;
  return thinner(mode, bits, samples, depth);
}

uint32_t swapWidth(uint32_t mode, uint32_t bits, uint32_t samples, uint32_t pitch) {
  if (!swapsBanks(mode) || !pitch) return 0;
  const uint32_t tile = 8 * bits, fit = SPLIT / tile, slices = fit ? std::max(1u, samples / fit) : 1;
  if (isThick(mode)) samples = 4;
  const uint32_t wide = std::max(SWAP / 2 / bits, 1u) * 8 * BANKS, most = PIPES * BANKS * ROW / std::max(1u, samples * aspect(mode) * PIPES * bits / slices), least = INTERLEAVE * 8 * BANKS / std::max(1u, samples * tile / slices);
  uint32_t w = most >= wide ? std::max(wide, least) : most;
  while (w >= 2 * pitch) w /= 2;
  return w;
}

struct Align { uint32_t base, pitch, height; };
Align macroAlign(uint32_t mode, uint32_t bits, uint32_t samples) {
  const uint32_t thick = thickness(mode), wide = 8 * BANKS / aspect(mode), high = 8 * PIPES * aspect(mode);
  Align a{0, std::max(wide, wide * (INTERLEAVE / bits / (8 * thick) / samples)), high};
  a.base = thick == 1 ? std::max(samples * bits * high * wide / 8, samples * bits * high * a.pitch / 8) : std::max(INTERLEAVE, 4 * bits * high * a.pitch / 8);
  a.base /= std::max(1u, thick * samples * bits * 8 / SPLIT);
  return a;
}
Align microAlign(uint32_t mode, uint32_t bits, uint32_t samples, bool screen) {
  const uint32_t pitch = std::max(8u, INTERLEAVE / bits / samples / thickness(mode));
  return {INTERLEAVE, screen ? up(pitch, 32) : pitch, 8};
}

bool sizeOf(Level& l, uint32_t samples) {
  const uint64_t n = uint64_t(l.height) * l.pitch * l.depth * l.bits * samples / 8;
  l.size = uint32_t(n);
  return n < 1ull << 31;
}
bool fill(Level& l, const Align& a, uint32_t width, uint32_t height, uint32_t layers, uint32_t samples) {
  l.align = a.base; l.pitchAlign = a.pitch; l.heightAlign = a.height;
  l.pitch = up(width, a.pitch); l.height = up(height, a.height);
  l.depth = up(layers, thickness(l.mode));
  return sizeOf(l, samples);
}

}  // namespace

uint32_t bitsOf(uint32_t format) {
  switch (format & 0x3F) {
    case 0x01: case 0x02: case 0x03: return 8;
    case 0x05: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: return 16;
    case 0x0D: case 0x0E: case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1A: case 0x1B: return 32;
    case 0x1C: case 0x1D: case 0x1E: case 0x1F: case 0x20: case 0x31: case 0x34: return 64;
    case 0x22: case 0x23: case 0x32: case 0x33: case 0x35: return 128;
  }
  return 0;
}

bool levelOf(const Surface& s, uint32_t level, Level& l) {
  l = {};
  l.bits = bitsOf(s.format);
  if (!l.bits || level > 13 || s.width > 8192 || s.height > 8192 || s.depth > 8192 || s.smooth > 3 || uint32_t(s.shape) > 7 || s.mode > 16) return false;
  const uint32_t samples = 1u << s.smooth;
  const bool flat = s.shape != Shape::Line && s.shape != Shape::Lines;
  uint32_t width = std::max(1u, s.width >> level), height = flat ? std::max(1u, s.height >> level) : 1, layers = 1;
  switch (s.shape) {
    case Shape::Line: case Shape::Flat: case Shape::FlatSmooth: break;
    case Shape::Solid: layers = std::max(1u, s.depth >> level); break;
    case Shape::Cube: layers = std::max(6u, s.depth); break;
    case Shape::Lines: case Shape::Flats: case Shape::FlatsSmooth: layers = std::max(1u, s.depth); break;
  }
  if (s.mode == 16) {  // rows without any space between them
    l.mode = General;
    l.pitch = isPacked(s.format) ? (width + 3) / 4 : width; l.height = isPacked(s.format) ? (height + 3) / 4 : height; l.depth = layers;
    return sizeOf(l, samples);
  }
  if (isPacked(s.format)) {
    if (level) width = std::bit_ceil(width), height = std::bit_ceil(height);
    else width = up(width, 4), height = up(height, 4);
    width = std::max(1u, width / 4); height = std::max(1u, height / 4);
  }
  l.mode = modeOfLevel(s.mode, l.bits, level, width, height, layers, samples, s.forDepth);
  if (level) {  // the smaller sizes are powers of two, also the number of layers (8 for a cube)
    width = std::bit_ceil(width); height = std::bit_ceil(height);
    layers = std::bit_ceil(layers);
  }
  if (l.mode == General) return fill(l, {1, s.forScreen ? 32u : 1u, 1}, width, height, layers, samples);
  if (l.mode == Aligned) return fill(l, {INTERLEAVE, std::max(64u, 8 * INTERLEAVE / l.bits), 1}, width, height, layers, samples);
  if (isMacro(l.mode)) {
    const uint32_t first = s.mode;
    if (level && l.mode != first && isThick(first) && isMacro(first) && !isThick(l.mode)) {
      const Align a = macroAlign(first, l.bits, samples);
      if (width < a.pitch * std::max(INTERLEAVE / 8 / l.bits, 1u) || height < a.height) l.mode = Micro;
    }
  }
  if (!isMacro(l.mode)) return fill(l, microAlign(l.mode, l.bits, samples, s.forScreen), width, height, layers, samples);
  Align a = macroAlign(l.mode, l.bits, samples);
  a.pitch = std::max(a.pitch, swapWidth(l.mode, l.bits, samples, width));
  return fill(l, a, width, height, layers, samples);
}

bool layoutOf(Surface& s, Layout& out) {
  out = {};
  bool chosen = false;  // by us
  const uint32_t packed = s.mode == 32 && isPacked(s.format) ? 2 : 0;
  if (s.mode == General || s.mode == 32) {
    chosen = s.shape != Shape::Line || s.forDepth || s.smooth;
    s.mode = !chosen ? Aligned : s.shape == Shape::Solid && !s.forColor ? D2Thick : D2;
  }
  auto sizes = [](uint32_t n) { return uint32_t(std::bit_width(n)); };
  s.levels = std::clamp(s.levels, 1u, std::max(1u, std::max({sizes(s.width), sizes(s.height), s.shape == Shape::Solid ? sizes(s.depth) : 0})));
  if (s.levels > 13) return false;
  auto stop = [&](uint32_t level) { s.swizzle = (s.swizzle & 0xFF00FFFF) | level << 16; };  // from this size on, the swizzle is not used
  stop(isMacro(s.mode) ? 13 : 0);
  uint32_t last = s.mode, before = 0;
  for (uint32_t n = 0; n < s.levels; n++) {
    Level l;
    if (!levelOf(s, n, l)) return false;
    if (n) {
      uint32_t space = 0;
      if (isMacro(last) && !isMacro(l.mode)) { stop(n); last = l.mode; if (n > 1) space = s.swizzle & 0xFFFF; }
      space += (l.align - before % l.align) % l.align;
      out.offsets[n - 1] = n == 1 ? 0 : space + before + out.offsets[n - 2];
      if (n == 1) out.smallerSize = space + before;  // GX2 keeps this one in the first place: where the smaller sizes could start right behind the picture
    } else {
      if (chosen) {
        if (s.mode != l.mode) { s.mode = l.mode; if (!levelOf(s, 0, l)) return false; if (!isMacro(s.mode)) stop(0); }
        if (s.width < l.pitchAlign << packed && s.height < l.heightAlign << packed) { s.mode = s.mode == D2Thick ? MicroThick : Micro; if (!levelOf(s, 0, l)) return false; stop(0); }
        last = s.mode;
      }
      out.size = l.size; out.align = l.align; out.pitch = l.pitch;
    }
    before = l.size;
  }
  const uint32_t first = out.smallerSize;
  out.smallerSize = s.levels > 1 ? before + out.offsets[s.levels - 2] : 0;
  out.offsets[0] = first;
  return true;
}

uint32_t offsetOfLevel(const Surface& s, uint32_t level, uint32_t swizzle) {
  uint32_t at = 0, last = s.mode, before = 0;
  for (uint32_t n = 1; n <= level; n++) {
    Level l;
    if (!levelOf(s, n, l)) return 0;
    uint32_t space = isMacro(last) && !isMacro(l.mode) && n > 1 ? swizzle & 0xFFFF : 0;
    space += (l.align - before % l.align) % l.align;
    at += before + space;
    last = l.mode; before = l.size;
  }
  return at;
}

uint32_t partOf(const Surface& s, uint32_t image, uint32_t smaller, uint32_t level, uint32_t layer, uint32_t swizzle) {
  Level l;
  if (!levelOf(s, level, l) || layer >= std::max(1u, l.depth) || !(level ? smaller : image)) return 0;
  uint32_t at = level ? smaller + offsetOfLevel(s, level, swizzle) : image;
  if (isMacro(l.mode)) at &= ~0x700u;
  const uint32_t thick = thickness(l.mode), slice = l.pitch * l.height * (l.bits / 8) << s.smooth;
  return at + layer / thick * thick * slice + layer % thick * 4;  // in thick layouts, the points of four layers are mixed
}

static uint32_t insideTile(uint32_t x, uint32_t y, uint32_t z, uint32_t bits, bool thick, bool depth) {
  auto at = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f) { return a | b << 1 | c << 2 | d << 3 | e << 4 | f << 5; };
  const uint32_t x0 = x & 1, x1 = x >> 1 & 1, x2 = x >> 2 & 1, y0 = y & 1, y1 = y >> 1 & 1, y2 = y >> 2 & 1;
  uint32_t n;
  if (depth) n = at(x0, y0, x1, y1, x2, y2);
  else if (bits == 8) n = at(x0, x1, x2, y1, y0, y2);
  else if (bits == 16) n = at(x0, x1, x2, y0, y1, y2);
  else if (bits == 64) n = at(x0, y0, x1, x2, y1, y2);
  else if (bits == 128) n = at(y0, x0, x1, x2, y1, y2);
  else n = at(x0, x1, y0, x2, y1, y2);
  return thick ? n | (z & 3) << 6 : n;
}

uint32_t elementAt(const Level& l, uint32_t x, uint32_t y, uint32_t layer, uint32_t swizzle, bool isDepth) {
  const uint32_t bytes = l.bits / 8, thick = thickness(l.mode);
  if (l.mode < Micro) return (x + l.pitch * (y + layer * l.height)) * bytes;
  const uint32_t inside = bytes * insideTile(x, y, layer, l.bits, isThick(l.mode), isDepth), slice = l.height * l.pitch * thick * bytes * (layer / thick);
  if (l.mode < D2) return inside + thick * 64 * bytes * (x / 8 + l.pitch / 8 * (y / 8)) + slice;
  const uint32_t wide = 8 * BANKS / aspect(l.mode), high = 8 * PIPES * aspect(l.mode), column = x / wide;
  const uint32_t way = ((x >> 3 ^ y >> 3) & 1) | ((x >> 3 ^ y >> 5) & 1) << 1 | ((x >> 4 ^ y >> 4) & 1) << 2;  // which pipe (1 bit) and bank (2 bits)
  const uint32_t turned = (way ^ ((swizzle >> 8 & 7) + layer / thick * rotation(l.mode))) & 7, pipe = turned & 1;
  uint32_t bank = turned >> 1;
  if (const uint32_t w = swapWidth(l.mode, l.bits, 1, l.pitch)) { static constexpr uint32_t ORDER[] = {0, 1, 3, 2}; bank ^= ORDER[wide * column / w & 3]; }
  const uint32_t tile = (column + l.pitch / wide * (y / high)) * (thick * bytes * high * wide);
  const uint32_t at = ((tile + slice) >> 3) + inside;
  return (at & ~(INTERLEAVE - 1)) << 3 | bank << 9 | pipe << 8 | (at & (INTERLEAVE - 1));
}

// Inside of a tile of 8x8 elements, every element has a fixed place. So we only calculate where each tile is, and not each of its elements.
template <bool BACK, uint32_t BYTES> static bool walk(const Level& l, uint32_t width, uint32_t height, uint32_t layer, uint32_t swizzle, bool isDepth, std::conditional_t<BACK, uint8_t, const uint8_t>* tiles, uint64_t size, std::conditional_t<BACK, const uint8_t, uint8_t>* rows) {
  const bool macro = isMacro(l.mode);
  uint32_t places[64], farthest = 0;
  for (uint32_t k = 0; k < 64; k++) {
    const uint32_t inside = BYTES * insideTile(k & 7, k >> 3, layer, l.bits, isThick(l.mode), isDepth);
    places[k] = macro ? (inside & ~(INTERLEAVE - 1)) << 3 | (inside & (INTERLEAVE - 1)) : inside;
    farthest = std::max(farthest, places[k] + BYTES);
  }
  constexpr uint32_t TOGETHER = BYTES == 16 ? 1 : 2;  // two neighbours are always next to each other in memory
  for (uint32_t y = 0; y < height; y += 8) for (uint32_t x = 0; x < width; x += 8) {
    const uint64_t tile = elementAt(l, x, y, layer, swizzle, isDepth) - places[0];
    const uint32_t high = std::min(8u, height - y), wide = std::min(8u, width - x);
    const bool whole = tile + farthest <= size;
    auto* row = rows + (size_t(y) * width + x) * BYTES;
    for (uint32_t b = 0; b < high; b++, row += size_t(width) * BYTES) for (uint32_t a = 0; a < wide; a += TOGETHER) {
      const uint64_t at = tile + places[b * 8 + a];
      const uint32_t n = std::min(TOGETHER, wide - a) * BYTES;
      if (!whole && at + n > size) return false;
      if constexpr (BACK) { if (n == TOGETHER * BYTES) memcpy(tiles + at, row + a * BYTES, TOGETHER * BYTES); else memcpy(tiles + at, row + a * BYTES, BYTES); }
      else if (n == TOGETHER * BYTES) memcpy(row + a * BYTES, tiles + at, TOGETHER * BYTES); else memcpy(row + a * BYTES, tiles + at, BYTES);
    }
  }
  return true;
}
template <bool BACK> static bool walkAll(const Level& l, uint32_t width, uint32_t height, uint32_t layer, uint32_t swizzle, bool isDepth, std::conditional_t<BACK, uint8_t, const uint8_t>* tiles, uint64_t size, std::conditional_t<BACK, const uint8_t, uint8_t>* rows) {
  if (!width || !height) return true;
  const uint32_t bytes = l.bits / 8;
  if (l.mode < Micro) {  // rows already
    for (uint32_t y = 0; y < height; y++, rows += size_t(width) * bytes) {
      const uint64_t at = (l.pitch * (y + uint64_t(layer) * l.height)) * bytes;
      if (at + uint64_t(width) * bytes > size) return false;
      if constexpr (BACK) memcpy(tiles + at, rows, size_t(width) * bytes); else memcpy(rows, tiles + at, size_t(width) * bytes);
    }
    return true;
  }
  switch (bytes) {
    case 1: return walk<BACK, 1>(l, width, height, layer, swizzle, isDepth, tiles, size, rows);
    case 2: return walk<BACK, 2>(l, width, height, layer, swizzle, isDepth, tiles, size, rows);
    case 4: return walk<BACK, 4>(l, width, height, layer, swizzle, isDepth, tiles, size, rows);
    case 8: return walk<BACK, 8>(l, width, height, layer, swizzle, isDepth, tiles, size, rows);
    case 16: return walk<BACK, 16>(l, width, height, layer, swizzle, isDepth, tiles, size, rows);
  }
  return false;
}
bool unshuffle(const Level& l, uint32_t width, uint32_t height, uint32_t layer, uint32_t swizzle, bool isDepth, const uint8_t* from, uint64_t size, uint8_t* to) { return walkAll<false>(l, width, height, layer, swizzle, isDepth, from, size, to); }
bool shuffle(const Level& l, uint32_t width, uint32_t height, uint32_t layer, uint32_t swizzle, bool isDepth, const uint8_t* from, uint8_t* to, uint64_t size) { return walkAll<true>(l, width, height, layer, swizzle, isDepth, to, size, from); }

}  // namespace rocsu::gfx
