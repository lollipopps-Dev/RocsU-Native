// Our own code. What the registers mean is from AMD's public R600/R700 register guides and Cemu; how a picture is shuffled is in tiling.cpp.
#include "texture.h"
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include "tiling.h"

namespace rocsu::gfx {
namespace {
std::string hex(uint32_t v) { char b[16]; snprintf(b, sizeof b, "%X", v); return b; }
std::string notYet(const std::string& what) { return "this program cannot draw yet: " + what; }

// How the points of a format are kept for Vulkan. None: not yet.
Points pointsOf(uint32_t format, bool& isFloat) {
  isFloat = false;
  switch (format) {
    case 0x01: return Points::R8; case 0x02: return Points::Rg8; case 0x07: return Points::Rg8; case 0x1A: return Points::Rgba8;
    case 0x08: return Points::Rgb565; case 0x0A: case 0x0C: return Points::Rgb5A1; case 0x0B: return Points::Rgba4;
    case 0x05: return Points::R16; case 0x0F: return Points::Rg16; case 0x1F: return Points::Rgba16;
    case 0x0D: return Points::R32; case 0x1D: return Points::Rg32; case 0x22: return Points::Rgba32; case 0x19: return Points::Rgb10A2;
    case 0x31: return Points::Bc1; case 0x32: return Points::Bc2; case 0x33: return Points::Bc3; case 0x34: return Points::Bc4; case 0x35: return Points::Bc5;
  }
  isFloat = true;
  switch (format) {
    case 0x06: return Points::R16; case 0x10: return Points::Rg16; case 0x20: return Points::Rgba16; case 0x0E: return Points::R32; case 0x1E: return Points::Rg32; case 0x23: return Points::Rgba32; case 0x16: return Points::Rg11B10;
    case 0x11: case 0x1C: return Points::R32;  // depth together with a stencil: we give the depth
  }
  return Points::None;
}
bool knownTogether(Points p, Form n) {
  switch (p) {
    case Points::Rgba8: return n != Form::Float;
    case Points::R8: case Points::Rg8: return n < Form::Float;
    case Points::R16: case Points::Rg16: case Points::Rgba16: return n != Form::Srgb;
    case Points::R32: case Points::Rg32: case Points::Rgba32: return n == Form::Uint || n == Form::Sint || n == Form::Float;
    case Points::Rgb10A2: return n == Form::Unorm || n == Form::Uint;
    case Points::Rgb565: case Points::Rgb5A1: case Points::Rgba4: return n == Form::Unorm;
    case Points::Bc1: case Points::Bc2: case Points::Bc3: return n == Form::Unorm || n == Form::Srgb;
    case Points::Bc4: case Points::Bc5: return n == Form::Unorm || n == Form::Snorm;
    case Points::Rg11B10: return n == Form::Float;
    default: return false;
  }
}
Surface surfaceOf(const TextureInfo& i) {
  Surface s;
  s.shape = i.shape == TextureKind::Line ? Shape::Line : i.shape == TextureKind::Flat ? Shape::Flat : i.shape == TextureKind::Solid ? Shape::Solid : i.shape == TextureKind::Cube ? Shape::Cube : Shape::Flats;
  s.width = i.width; s.height = i.height; s.depth = i.depth; s.format = i.format; s.mode = i.mode; s.levels = i.firstLevel + i.levels; s.forDepth = i.isDepth;
  return s;
}
bool level(const TextureInfo& i, uint32_t n, Level& l) {
  if (!levelOf(surfaceOf(i), n, l)) return false;
  if (!n && i.pitch != l.pitch) l.pitch = i.pitch;  // the registers know better
  l.size = l.pitch * l.height * l.depth * (l.bits / 8);
  return true;
}
uint32_t size(uint32_t full, uint32_t level) { return std::max(1u, full >> level); }
}  // namespace

std::string readTextureRegisters(const uint32_t* r, TextureInfo& out) {
  out = {};
  if (r[6] >> 30 != 2) return "";
  TextureInfo i;
  const uint32_t shape = r[0] & 7, signs = r[4] & 0xFF, form = r[4] >> 8 & 3;
  switch (shape) {
    case 0: i.shape = TextureKind::Line; break; case 1: i.shape = TextureKind::Flat; break; case 2: i.shape = TextureKind::Solid; break;
    case 3: i.shape = TextureKind::Cube; break; case 5: i.shape = TextureKind::Flats; break;
    case 4: return notYet("a list of 1D textures");
    default: return notYet("reading a picture with smoothed edges (AA)");
  }
  i.mode = r[0] >> 3 & 15; i.isDepth = r[0] >> 7 & 1;
  i.width = (r[0] >> 19) + 1; i.height = shape ? (r[1] & 0x1FFF) + 1 : 1; i.depth = (r[1] >> 13 & 0x1FFF) + 1; i.format = r[1] >> 26;
  i.pitch = ((r[0] >> 8 & 0x7FF) + 1) * 8;
  i.packed = isPacked(i.format);
  if (i.packed) i.pitch /= 4;
  if (shape == 3) { if (i.depth > 1) return notYet("a list of cube textures"); i.depth = 6; }
  if (shape < 2) i.depth = 1;
  bool isFloat = false;
  i.points = pointsOf(i.format, isFloat);
  const auto name = [&] { return "texture format " + hex(i.format) + "/" + hex(form) + "/" + hex(signs) + (r[4] >> 11 & 1 ? "/srgb" : ""); };
  const bool isSigned = signs == 0x55;
  if (i.points == Points::None || (signs && !isSigned) || form == 3 || (form == 2 && !isFloat)) return notYet(name());
  if (i.format == 0x11 && form) return notYet(name());  // the stencil, or depth with a point
  i.numbers = isFloat ? Form::Float : form == 1 ? (isSigned ? Form::Sint : Form::Uint) : isSigned ? Form::Snorm : r[4] >> 11 & 1 ? Form::Srgb : Form::Unorm;
  if (!knownTogether(i.points, i.numbers) || (i.format == 2 && i.numbers != Form::Unorm)) return notYet(name());
  if (r[4] >> 12 & 3) return notYet("a texture in another byte order");
  for (int c = 0; c < 4; c++) if (i.order[c] = r[4] >> (16 + 3 * c) & 7; i.order[c] > 5) return "a texture with a part that does not exist";
  const uint32_t largest = std::max({i.width, i.height, shape == 2 ? i.depth : 1}), last = std::min({r[5] & 15, uint32_t(std::bit_width(largest)) - 1, 13u});
  i.firstLevel = std::min(r[4] >> 28, last);
  i.levels = last - i.firstLevel + 1;
  if (shape == 5) {
    i.firstLayer = std::min(r[5] >> 4 & 0x1FFF, i.depth - 1);
    i.layers = std::clamp(r[5] >> 17 & 0x1FFF, i.firstLayer, i.depth - 1) - i.firstLayer + 1;
  } else if (shape == 3) i.layers = 6;
  i.address = r[2] << 8; i.smaller = r[3] << 8;
  Level l;
  if (!level(i, 0, l) || i.pitch < (i.packed ? (i.width + 3) / 4 : i.width)) return "a texture of a size that does not exist";
  if (uint64_t(l.pitch) * l.height * l.depth * l.bits / 8 > 1u << 29) return "a texture that is too large";
  if (isMacro(l.mode)) { i.swizzle = i.address & 0x700; i.address -= i.swizzle; }
  i.bytes = l.size;
  if (last) {
    if (!level(i, 1, l)) return "a texture of a size that does not exist";
    if (isMacro(l.mode)) { i.smallerSwizzle = i.smaller & 0x700; i.smaller -= i.smallerSwizzle; }
    if (!level(i, last, l)) return "a texture of a size that does not exist";
    i.smallerBytes = offsetOfLevel(surfaceOf(i), last, i.smallerSwizzle) + l.size;
  }
  if (!i.address || uint64_t(i.address) + i.bytes > 1ull << 32 || uint64_t(i.smaller) + i.smallerBytes > 1ull << 32) return "a texture outside of the memory";
  out = i;
  return "";
}

uint32_t partOf(const TextureInfo& i, uint32_t level, uint32_t layer) { return partOf(surfaceOf(i), i.address, i.smaller, level, layer, i.smallerSwizzle); }

std::string loadTexture(const uint8_t* mem, const TextureInfo& i, bool compares, Texture& out) {
  out.shape = i.shape; out.points = i.points; out.numbers = i.numbers;
  if (compares) {
    if (i.points == Points::R16 && i.numbers == Form::Unorm) out.points = Points::Depth16;
    else if (i.points == Points::R32 && i.numbers == Form::Float) out.points = Points::Depth32;
    else return notYet("comparing with a texture of format " + hex(i.format));
  }
  out.width = size(i.width, i.firstLevel); out.height = size(i.height, i.firstLevel);
  out.depth = i.shape == TextureKind::Solid ? size(i.depth, i.firstLevel) : 1;
  out.layers = i.layers;
  out.levels.clear(); out.bytes.clear();
  const uint32_t unit = bitsOf(i.format) / 8;
  for (uint32_t n = i.firstLevel; n < i.firstLevel + i.levels; n++) {
    Level l;
    if (!level(i, n, l)) return "a texture of a size that does not exist";
    const uint32_t w = i.packed ? (size(i.width, n) + 3) / 4 : size(i.width, n), h = i.packed ? (size(i.height, n) + 3) / 4 : size(i.height, n), deep = i.shape == TextureKind::Solid ? size(i.depth, n) : i.layers;
    const uint32_t from = n ? i.smaller + offsetOfLevel(surfaceOf(i), n, i.smallerSwizzle) : i.address;
    const size_t start = (out.bytes.size() + 15) & ~size_t(15), part = size_t(w) * h * unit;
    out.levels.push_back(start);
    out.bytes.resize(start + part * deep);
    for (uint32_t z = 0; z < deep; z++) if (!unshuffle(l, w, h, i.firstLayer + z, n ? i.smallerSwizzle : i.swizzle, i.isDepth, mem + from, std::min<uint64_t>(l.size, (1ull << 32) - from), &out.bytes[start + part * z])) return "a texture with points outside of it";
  }

  // Formats that Vulkan does not have in this form
  std::vector<uint8_t>& b = out.bytes;
  auto each16 = [&](auto f) { for (size_t k = 0; k + 2 <= b.size(); k += 2) { uint16_t v; memcpy(&v, &b[k], 2); v = uint16_t(f(uint32_t(v))); memcpy(&b[k], &v, 2); } };
  auto shrink = [&](auto f) {  // from 64 or 32 bits to one number of 32 bits
    size_t to = 0;
    std::vector<uint8_t> all;
    for (size_t n = 0; n < out.levels.size(); n++) {
      const size_t end = n + 1 < out.levels.size() ? out.levels[n + 1] : b.size(), start = out.levels[n];
      out.levels[n] = to = (to + 15) & ~size_t(15);
      all.resize(to + (end - start) / unit * 4);
      for (size_t k = start; k + unit <= end; k += unit, to += 4) { uint32_t v; memcpy(&v, &b[k], 4); v = f(v); memcpy(&all[to], &v, 4); }
    }
    b.swap(all);
  };
  switch (i.format) {
    case 0x02: {  // two times 4 bits
      std::vector<uint8_t> all(2 * b.size());
      for (size_t k = 0; k < b.size(); k++) all[2 * k] = uint8_t((b[k] & 15) * 17), all[2 * k + 1] = uint8_t((b[k] >> 4) * 17);
      for (size_t& l : out.levels) l *= 2;
      b.swap(all);
      break;
    }
    case 0x08: each16([](uint32_t v) { return v >> 11 | (v & 0x07E0) | v << 11; }); break;                         // red and blue change places
    case 0x0A: each16([](uint32_t v) { return (v >> 10 & 31) | (v & 0x83E0) | (v & 31) << 10; }); break;
    case 0x0C: each16([](uint32_t v) { return (v >> 1 & 0x7FFF) | v << 15; }); break;                              // alpha moves from the lowest to the highest place
    case 0x0B: each16([](uint32_t v) { return v << 4 | v >> 12; }); break;
    case 0x11: shrink([](uint32_t v) { return std::bit_cast<uint32_t>(float(double(v & 0xFFFFFF) / 0xFFFFFF)); }); break;
    case 0x1C: shrink([](uint32_t v) { return v; }); break;
  }
  return "";
}

std::string readSamplerRegisters(const uint32_t* r, const float* borderColor, bool compares, Sampler& out) {
  Sampler s;
  const uint32_t larger = r[0] >> 9 & 7, smaller = r[0] >> 12 & 7;
  bool usesBorder = false;
  for (int k = 0; k < 3; k++) {
    s.outside[k] = r[0] >> 3 * k & 7;
    if (s.outside[k] == 4 && !(larger & 1) && !(smaller & 1)) s.outside[k] = 2;  // half of the border only shows when points are mixed
    if (s.outside[k] == 4 || s.outside[k] == 5 || s.outside[k] == 7) return notYet("way " + std::to_string(s.outside[k]) + " of reading outside of a texture");
    usesBorder |= s.outside[k] == 6;
  }
  if (larger > 5 || smaller > 5 || larger == 2 || larger == 3 || smaller == 2 || smaller == 3) return notYet("way " + std::to_string(larger) + "/" + std::to_string(smaller) + " of mixing the points of a texture");
  s.larger = larger & 1; s.smaller = smaller & 1;
  if (larger >= 4 || smaller >= 4) s.slanted = std::min(r[0] >> 19 & 7, 4u);
  s.levels = r[0] >> 17 & 3;
  if (s.levels == 3) return notYet("way 3 of mixing the sizes of a texture");
  if (compares) s.compares = 1, s.compare = r[0] >> 26 & 7;
  if (s.levels) s.lowest = float(r[1] & 0x3FF) / 64, s.highest = float(r[1] >> 10 & 0x3FF) / 64;
  s.moved = float(int32_t(r[1]) >> 20) / 64;
  if (s.highest < s.lowest) s.highest = s.lowest;
  if (usesBorder) {
    s.border = r[0] >> 22 & 3;
    if (s.border == 3) {  // a color of the program
      const float* c = borderColor;
      const bool black = c[0] == 0 && c[1] == 0 && c[2] == 0;
      if (black && c[3] == 0) s.border = 0;
      else if (black && c[3] == 1) s.border = 1;
      else if (c[0] == 1 && c[1] == 1 && c[2] == 1 && c[3] == 1) s.border = 2;
      else return notYet("a texture with a border of another color than black or white");
    }
  }
  out = s;
  return "";
}

}  // namespace rocsu::gfx
