// Textures: pictures that the Wii U shuffles in memory, and shaders that read them.
//   test_texture layouts        without a graphics chip: where every point is (fingerprints; the same code is compared with Cemu and decaf-emu by
//                               scripts/compare_tiling.sh), whole pictures through registers and memory, and damaged registers.
//   test_texture draw [strict]  on a graphics chip: every format, shape and way of reading. The right answers are worked out here in C++.
#include <bit>
#include <map>
#include <random>
#include "../core/translator/sha256.h"
#include "../runtime/gfx/texture.h"
#include "../runtime/gfx/tiling.h"
#include "shader_stage.h"

static std::mt19937 rnd(11);
static uint32_t pick(uint32_t n) { return rnd() % n; }

// --- one picture in the program's memory ---------------------------------------------------------------
struct Picture {
  Surface s;
  Layout l;
  uint32_t address = 0, smaller = 0;
  std::vector<std::vector<uint8_t>> rows;  // for each size: layer after layer, row after row of elements
  uint32_t unit() const { return bitsOf(s.format) / 8; }
  static uint32_t half(uint32_t v, uint32_t level) { return std::max(1u, v >> level); }
  uint32_t width(uint32_t level) const { return half(s.width, level); }
  uint32_t height(uint32_t level) const { return half(s.height, level); }
  uint32_t layers(uint32_t level) const { return s.shape == Shape::Solid ? half(s.depth, level) : s.shape == Shape::Flats || s.shape == Shape::Cube ? s.depth : 1; }
  uint32_t across(uint32_t level) const { return isPacked(s.format) ? (width(level) + 3) / 4 : width(level); }
  uint32_t down(uint32_t level) const { return isPacked(s.format) ? (height(level) + 3) / 4 : height(level); }
  const uint8_t* at(uint32_t level, uint32_t layer, uint32_t x, uint32_t y) const { return &rows[level][size_t(unit()) * ((size_t(layer) * down(level) + y) * across(level) + x)]; }
};
static uint16_t half16(uint16_t v) { return (v & 0x7C00) == 0x7C00 ? v ^ 0x4000 : v; }  // no endless numbers
// Fills a picture with chance and puts it into memory, shuffled.
static void write(uint8_t* mem, Picture& p) {
  const uint32_t turn = isMacro(p.s.mode) ? p.s.swizzle & 0x700 : 0, until = p.s.swizzle >> 16 & 0xFF, unit = p.unit();
  p.rows.assign(p.s.levels, {});
  for (uint32_t n = 0; n < p.s.levels; n++) {
    std::vector<uint8_t>& r = p.rows[n];
    r.resize(size_t(p.across(n)) * p.down(n) * p.layers(n) * unit);
    for (uint8_t& b : r) b = uint8_t(rnd());
    if (const uint32_t f = p.s.format & 0x3F; p.s.format & 0x800) for (size_t k = 0; k + 4 <= r.size(); k += 4) {
      uint32_t v; memcpy(&v, &r[k], 4);
      if (f == 0x06 || f == 0x10 || f == 0x20) v = half16(uint16_t(v)) | uint32_t(half16(uint16_t(v >> 16))) << 16;
      else if (f == 0x16) { for (int at : {6, 17, 27}) if ((v >> at & 31) == 31) v ^= 1u << at; }
      else if (f != 0x11 && !(f == 0x1C && k % 8)) v = B(float(int(v % 200001) - 100000) / 100000);  // between -1 and 1
      if (f == 0x1C && !(k % 8)) v &= 0x7FFFFFFF;
      memcpy(&r[k], &v, 4);
    }
    Level l;
    CHECK(levelOf(p.s, n, l));
    const uint32_t swizzle = n < until ? turn : 0, start = n ? p.smaller + offsetOfLevel(p.s, n, until > 1 ? turn : 0) : p.address;
    for (uint32_t z = 0; z < p.layers(n); z++) for (uint32_t y = 0; y < p.down(n); y++) for (uint32_t x = 0; x < p.across(n); x++) memcpy(mem + start + elementAt(l, x, y, z, swizzle, p.s.forDepth), p.at(n, z, x, y), unit);
  }
}
// The registers, as GX2 would set them.
struct View { uint32_t firstLevel = 0, levels = 0, firstLayer = 0, layers = 0; std::array<uint8_t, 4> order{0, 1, 2, 3}; };
static std::vector<uint32_t> registers(const Picture& p, View v = {}) {
  const Surface& s = p.s;
  if (!v.levels) v.levels = s.levels - v.firstLevel;
  if (!v.layers) v.layers = p.layers(0) - v.firstLayer;
  const uint32_t until = s.swizzle >> 16 & 0xFF, turn = isMacro(s.mode) ? s.swizzle & 0xFFFF : 0, pitch = p.l.pitch * (isPacked(s.format) ? 4 : 1), deep = s.shape == Shape::Cube ? 0 : s.shape == Shape::Solid || s.shape == Shape::Flats ? s.depth - 1 : 0;
  const uint32_t form = s.format & 0x800 ? 2 : s.format & 0x100 ? 1 : 0;
  return {uint32_t(s.shape) | (s.mode & 15) << 3 | uint32_t(s.forDepth) << 7 | (pitch / 8 - 1) << 8 | (s.width - 1) << 19, (s.height - 1) | deep << 13 | (s.format & 0x3F) << 26, (until > 0 ? p.address ^ turn : p.address) >> 8, (until > 1 ? p.smaller ^ turn : p.smaller) >> 8,
          (s.format & 0x200 ? 0x55u : 0) | form << 8 | (s.format & 0x400 ? 1u << 11 : 0) | 2 << 14 | uint32_t(v.order[0]) << 16 | uint32_t(v.order[1]) << 19 | uint32_t(v.order[2]) << 22 | uint32_t(v.order[3]) << 25 | v.firstLevel << 28,
          (v.firstLevel + v.levels - 1) | v.firstLayer << 4 | (v.firstLayer + v.layers - 1) << 17, 2u << 30};
}
static Picture makePicture(Shape shape, uint32_t width, uint32_t height, uint32_t depth, uint32_t levels, uint32_t format, uint32_t mode, uint32_t swizzle, bool forDepth = false) {
  Picture p;
  p.s.shape = shape; p.s.width = width; p.s.height = height; p.s.depth = depth; p.s.levels = levels; p.s.format = format; p.s.mode = mode; p.s.swizzle = swizzle << 8; p.s.forDepth = forDepth;
  if (!layoutOf(p.s, p.l)) { printf("no layout for %ux%ux%u format %X mode %u\n", width, height, depth, format, mode); exit(1); }
  return p;
}

// --- what a point of a format means --------------------------------------------------------------------
struct Seen { double v[4]{0, 0, 0, 1}; uint32_t whole[4]{0, 0, 0, 1}; double close[4]{}; };
static double linear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
static double small(uint32_t v, int fraction) { const uint32_t e = v >> fraction & 31, m = v & ((1u << fraction) - 1); return e ? std::ldexp(double(m) / (1 << fraction) + 1, int(e) - 15) : std::ldexp(double(m) / (1 << fraction), -14); }
struct Format { uint32_t number; std::vector<uint8_t> sizes; };  // how many bits each part has, from the lowest
static const std::map<uint32_t, std::vector<uint8_t>> PARTS{{1, {8}}, {2, {4, 4}}, {5, {16}}, {6, {16}}, {7, {8, 8}}, {8, {5, 6, 5}}, {0xA, {5, 5, 5, 1}}, {0xB, {4, 4, 4, 4}}, {0xD, {32}}, {0xE, {32}}, {0xF, {16, 16}}, {0x10, {16, 16}}, {0x11, {24}},
  {0x16, {11, 11, 10}}, {0x19, {10, 10, 10, 2}}, {0x1A, {8, 8, 8, 8}}, {0x1C, {32}}, {0x1D, {32, 32}}, {0x1E, {32, 32}}, {0x1F, {16, 16, 16, 16}}, {0x20, {16, 16, 16, 16}}, {0x22, {32, 32, 32, 32}}, {0x23, {32, 32, 32, 32}}};
static void alphaBlock(const uint8_t* b, int at, bool isSigned, double& out) {
  uint64_t bits = 0; for (int k = 0; k < 6; k++) bits |= uint64_t(b[2 + k]) << 8 * k;
  const uint32_t which = bits >> 3 * at & 7;
  auto one = [&](uint8_t v) { return isSigned ? std::max(-1.0, int8_t(v) / 127.0) : v / 255.0; };
  const double a = one(b[0]), z = one(b[1]);
  const bool eight = isSigned ? int8_t(b[0]) > int8_t(b[1]) : b[0] > b[1];
  if (which < 2) out = which ? z : a;
  else if (eight) out = ((8 - which) * a + (which - 1) * z) / 7;
  else out = which == 6 ? (isSigned ? -1 : 0) : which == 7 ? 1 : ((6 - which) * a + (which - 1) * z) / 5;
}
static Seen pointOf(uint32_t format, const uint8_t* e, uint32_t x, uint32_t y) {  // x, y: inside of a packed block
  const uint32_t f = format & 0x3F;
  const bool isSigned = format & 0x200, whole = format & 0x100, srgb = format & 0x400;
  Seen o;
  if (isPacked(f)) {
    const int at = int(4 * (y & 3) + (x & 3));
    for (double& c : o.close) c = 0.012;  // chips may mix the colors of a block a little differently
    if (f >= 0x34) { o.v[1] = 0; alphaBlock(e, at, isSigned, o.v[0]); if (f == 0x35) alphaBlock(e + 8, at, isSigned, o.v[1]); return o; }
    const uint8_t* c = f == 0x31 ? e : e + 8;
    const uint32_t c0 = c[0] | c[1] << 8, c1 = c[2] | c[3] << 8, which = c[4 + (at >> 2)] >> 2 * (at & 3) & 3;
    const double a[3] = {(c0 >> 11) / 31.0, (c0 >> 5 & 63) / 63.0, (c0 & 31) / 31.0}, z[3] = {(c1 >> 11) / 31.0, (c1 >> 5 & 63) / 63.0, (c1 & 31) / 31.0};
    for (int k = 0; k < 3; k++) o.v[k] = which == 0 ? a[k] : which == 1 ? z[k] : c0 > c1 || f != 0x31 ? (which == 2 ? 2 * a[k] + z[k] : a[k] + 2 * z[k]) / 3 : which == 2 ? (a[k] + z[k]) / 2 : 0;
    if (f == 0x31 && c0 <= c1 && which == 3) o.v[3] = 0;
    if (f == 0x32) o.v[3] = (e[at / 2] >> 4 * (at & 1) & 15) / 15.0;
    if (f == 0x33) alphaBlock(e, at, false, o.v[3]);
    if (srgb) for (int k = 0; k < 3; k++) o.v[k] = linear(o.v[k]), o.close[k] = 0.025;
    return o;
  }
  uint32_t w[4]{}; memcpy(w, e, bitsOf(f) / 8);
  if (f == 0xC) {  // the only one with alpha in the lowest place
    o.v[3] = w[0] & 1; for (int k = 0; k < 3; k++) o.v[2 - k] = (w[0] >> (1 + 5 * k) & 31) / 31.0, o.close[k] = 0.4 / 31;
    o.close[3] = 0.1;
    return o;
  }
  const std::vector<uint8_t>& sizes = PARTS.at(f);
  uint32_t at = 0;
  for (size_t k = 0; k < sizes.size(); at += sizes[k++]) {
    const uint32_t n = sizes[k], v = n == 32 ? w[at / 32] : w[at / 32] >> at % 32 & ((1u << n) - 1);
    const int32_t s = int32_t(v << (32 - n)) >> (32 - n);
    o.whole[k] = isSigned ? uint32_t(s) : v;
    if (whole) continue;
    if (format & 0x800 && f != 0x11) { o.v[k] = n == 32 ? F(v) : n == 16 ? small(v & 0x7FFF, 10) * (v >> 15 ? -1 : 1) : small(v, int(n) - 5); o.close[k] = std::max(std::fabs(o.v[k]) * 1e-3 / (n == 32 ? 100 : 1), 1e-6); }
    else if (isSigned) o.v[k] = std::max(-1.0, s / double((1u << (n - 1)) - 1)), o.close[k] = 0.4 / double((1u << (n - 1)) - 1);
    else o.v[k] = v / double((1ull << n) - 1), o.close[k] = std::max(0.4 / double((1ull << n) - 1), 1e-6);
    if (srgb && k < 3) o.v[k] = linear(o.v[k]), o.close[k] = 0.004;
  }
  return o;
}

// --- without a graphics chip ------------------------------------------------------------------------------
// Whole layers to rows and back. They are copied tile by tile, and must be the same as point by point.
static int tiles() {
  int bad = 0, done = 0;
  for (const uint32_t bits : {8, 16, 32, 64, 128}) for (const uint32_t mode : {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 14}) for (int round = 0; round < 12; round++) {
    Surface s;
    s.shape = Shape::Flats; s.width = 1 + pick(200); s.height = 1 + pick(200); s.depth = 1 + pick(6); s.mode = mode;
    s.format = bits == 8 ? 1 : bits == 16 ? 7 : bits == 32 ? 0x1A : bits == 64 ? 0x1F : 0x22;
    s.forDepth = bits <= 64 && bits != 8 && pick(3) == 0;
    Level l;
    if (!levelOf(s, 0, l) || l.bits != bits) continue;
    const uint32_t layer = pick(s.depth), turn = isMacro(l.mode) ? pick(8) << 8 : 0, bytes = bits / 8;
    std::vector<uint8_t> memory(l.size + (isMacro(l.mode) ? 2048 : 0)), rows(size_t(s.width) * s.height * bytes), again(memory.size(), 7), expected = again;
    for (uint8_t& b : memory) b = uint8_t(rnd());
    bool same = unshuffle(l, s.width, s.height, layer, turn, s.forDepth, memory.data(), memory.size(), rows.data()) && shuffle(l, s.width, s.height, layer, turn, s.forDepth, rows.data(), again.data(), again.size());
    uint64_t most = 0;
    for (uint32_t y = 0; y < s.height && same; y++) for (uint32_t x = 0; x < s.width && same; x++) {
      const uint64_t at = elementAt(l, x, y, layer, turn, s.forDepth);
      most = std::max(most, at + bytes);
      same = at + bytes <= memory.size() && !memcmp(&memory[at], &rows[(size_t(y) * s.width + x) * bytes], bytes);
      if (same) memcpy(&expected[at], &memory[at], bytes);
    }
    same = same && again == expected && unshuffle(l, s.width, s.height, layer, turn, s.forDepth, memory.data(), most, rows.data()) && !unshuffle(l, s.width, s.height, layer, turn, s.forDepth, memory.data(), most - 1, rows.data());
    if (!same) printf("other points: %u bits, layout %u, %u x %u, layer %u\n", bits, l.mode, s.width, s.height, layer), bad++;
    done++;
  }
  printf("%d layers to rows and back, %d wrong\n", done, bad);
  return bad || done < 500;
}
static int layouts() {
  uint8_t* mem = guestMemory();
  std::string prints;
  uint64_t points = 0;
  // Where everything is: a fingerprint for each way of shuffling.
  static const uint32_t FORMATS[] = {1, 7, 0x1A, 0x1F, 0x22, 0x31, 0x33};
  for (uint32_t mode = 1; mode < 16; mode++) {
    std::string all;
    auto add = [&](uint32_t v) { all.append(reinterpret_cast<const char*>(&v), 4); };
    for (uint32_t format : FORMATS) for (Shape shape : {Shape::Flat, Shape::Solid, Shape::Cube, Shape::Flats}) for (uint32_t turn : {0u, 5u}) {
      Picture p = makePicture(shape, 100, 50, shape == Shape::Flat ? 1 : shape == Shape::Cube ? 6 : 5, 7, format, mode, turn);
      for (uint32_t v : {p.l.size, p.l.smallerSize, p.l.align, p.l.pitch, p.s.levels, p.s.mode, p.s.swizzle}) add(v);
      for (uint32_t v : p.l.offsets) add(v);
      for (uint32_t n = 0; n < p.s.levels; n++) {
        Level l;
        CHECK(levelOf(p.s, n, l));
        for (uint32_t z = 0; z < p.layers(n); z++) for (uint32_t y = 0; y < p.down(n); y++) for (uint32_t x = 0; x < p.across(n); x++) add(elementAt(l, x, y, z, isMacro(l.mode) ? turn << 8 : 0, false)), points++;
      }
    }
    uint8_t print[32];
    rocsu::sha256(all.data(), all.size(), print);
    char t[16]; snprintf(t, sizeof t, "%02x%02x%02x%02x ", print[0], print[1], print[2], print[3]);
    prints += t;
  }
  static const char* RIGHT = "0458785b 494b7ea6 295c0d37 a485a063 db21c41f 3bf5e0e4 901871da caef6d76 95fac0c8 94df448f 5f5d8f81 5a6bb588 edacb77d 1308c114 67302675 ";
  if (prints != RIGHT) { g_failed++; printf("FAILED: points are in other places than before. Now:\n%s\n", prints.c_str()); }

  // Whole pictures, through registers and memory. Every point must be the one that was written.
  static const uint32_t ALL[] = {1, 2, 5, 0x806, 7, 8, 0xA, 0xB, 0xC, 0x10D, 0x80E, 0xF, 0x810, 0x11, 0x816, 0x19, 0x1A, 0x41A, 0x81C, 0x11D, 0x81E, 0x1F, 0x820, 0x122, 0x823, 0x31, 0x32, 0x33, 0x34, 0x35};
  int pictures = 0;
  for (int k = 0; k < 900; k++) {
    const uint32_t format = ALL[k % std::size(ALL)], f = format & 0x3F;
    static const Shape SHAPES[] = {Shape::Line, Shape::Flat, Shape::Flat, Shape::Solid, Shape::Cube, Shape::Flats};
    const Shape shape = SHAPES[pick(6)];
    const bool depth = (f == 5 || f == 0xE || f == 0x11 || f == 0x1C) && pick(2);
    auto side = [] { return pick(2) ? 1u << pick(8) : 1 + pick(200); };
    const uint32_t width = side();
    Picture p = makePicture(shape, width, shape == Shape::Line ? 1 : shape == Shape::Cube ? width : side(), shape == Shape::Cube ? 6 : shape == Shape::Solid || shape == Shape::Flats ? 1 + pick(12) : 1, 1 + pick(9), format, pick(3) ? pick(16) : 0, pick(8), depth);
    p.address = 0x10000000; p.smaller = p.address + ((p.l.size + p.l.align - 1) & ~(p.l.align - 1));
    write(mem, p);
    View v;
    v.firstLevel = pick(p.s.levels); v.levels = 1 + pick(p.s.levels - v.firstLevel);
    if (shape == Shape::Flats) v.firstLayer = pick(p.s.depth), v.layers = 1 + pick(p.s.depth - v.firstLayer);
    TextureInfo info; Texture t;
    std::string e = readTextureRegisters(registers(p, v).data(), info);
    if (e.empty()) e = loadTexture(mem, info, false, t);
    CHECK(e.empty());
    if (!e.empty()) { printf("  %s\n", e.c_str()); continue; }
    pictures++;
    CHECK_EQ(t.levels.size(), v.levels);
    bool good = true;
    static const std::map<uint32_t, uint32_t> OTHER{{2, 2}, {8, 0}, {0xA, 0}, {0xB, 0}, {0xC, 0}, {0x11, 4}, {0x1C, 4}};  // these change their form on the way
    const auto o = OTHER.find(f);
    for (uint32_t n = 0; n < v.levels && good; n++) {
      const uint32_t from = v.firstLevel + n, layers = shape == Shape::Solid ? p.layers(from) : v.layers ? v.layers : p.layers(from);
      const size_t size = size_t(p.across(from)) * p.down(from), unit = p.unit();
      for (uint32_t z = 0; z < layers && good; z++) for (size_t q = 0; q < size && good; q++) {
        const uint8_t* right = p.at(from, v.firstLayer + z, uint32_t(q % p.across(from)), uint32_t(q / p.across(from)));
        const uint8_t* got = &t.bytes[t.levels[n] + (z * size + q) * (o != OTHER.end() && o->second ? o->second : unit)];
        if (o == OTHER.end()) good = !memcmp(got, right, unit);
        else {
          const Seen s = pointOf(format, right, 0, 0);
          uint32_t g = 0; memcpy(&g, got, f == 0x11 || f == 0x1C ? 4 : 2);
          double is[4] = {0, 0, 0, 1};
          if (f == 2) is[0] = (g & 255) / 255.0, is[1] = (g >> 8) / 255.0;
          else if (f == 8) is[0] = (g >> 11) / 31.0, is[1] = (g >> 5 & 63) / 63.0, is[2] = (g & 31) / 31.0;                               // R5G6B5
          else if (f == 0xB) is[2] = (g >> 12) / 15.0, is[1] = (g >> 8 & 15) / 15.0, is[0] = (g >> 4 & 15) / 15.0, is[3] = (g & 15) / 15.0;  // B4G4R4A4
          else if (f == 0xA || f == 0xC) is[3] = g >> 15, is[0] = (g >> 10 & 31) / 31.0, is[1] = (g >> 5 & 31) / 31.0, is[2] = (g & 31) / 31.0;  // A1R5G5B5
          else is[0] = F(g);
          for (int c = 0; c < 4; c++) good = good && std::fabs(is[c] - s.v[c]) < 1e-6;
        }
        points++;
      }
    }
    if (!good) { g_failed++; printf("FAILED: shape %u %ux%ux%u format %X mode %u swizzle %X, sizes %u-%u\n", unsigned(shape), p.s.width, p.s.height, p.s.depth, format, p.s.mode, p.s.swizzle, v.firstLevel, v.firstLevel + v.levels - 1); }
  }

  // Damaged registers must be refused or give a picture, and never crash.
  int refused = 0, accepted = 0;
  for (int k = 0; k < 20000; k++) {
    Picture p = makePicture(Shape(pick(2) ? 1 : pick(4)), 1 + pick(64), 1 + pick(64), 6, 1 + pick(7), ALL[pick(std::size(ALL))], pick(16), pick(8));
    p.address = 0x10000000; p.smaller = 0x10100000;
    std::vector<uint32_t> r = registers(p);
    for (uint32_t n = pick(4); n-- > 0;) if (pick(4)) r[pick(6)] ^= 1u << pick(32); else r[pick(6)] = uint32_t(rnd());
    TextureInfo info; Texture t;
    std::string e = readTextureRegisters(r.data(), info);
    if (e.empty() && info.shape && info.bytes + uint64_t(info.smallerBytes) < 1 << 20) e = loadTexture(mem, info, pick(8) == 0, t);
    e.empty() ? accepted++ : refused++;
    Sampler s; const float border[4] = {0, 0, 0, float(pick(3))}; const uint32_t words[3] = {uint32_t(rnd()), uint32_t(rnd()), 0};
    readSamplerRegisters(words, border, false, s);
  }
  CHECK(refused > 2000 && accepted > 2000);
  printf("%d whole pictures, %llu points looked at; damaged: %d refused, %d still a picture\n", pictures, static_cast<unsigned long long>(points), refused, accepted);
  return done("layouts of textures");
}

// --- on a graphics chip -------------------------------------------------------------------------------------
enum : uint32_t { LD = 3, SIZE = 4, LOD = 6, ACROSS = 7, DOWN = 8, BY_X = 11, BY_Y = 12, FOUR = 15, READ = 16, READ_L, READ_LB, READ_LZ, READ_G, READ_C = 24, READ_C_L, READ_C_LB, READ_C_LZ };
struct Way { std::array<uint32_t, 3> outside{2, 2, 2}; uint32_t larger = 0, smaller = 0, levels = 1, border = 0, compare = 0; float lowest = 0, highest = 15, moved = 0; };
static std::vector<uint32_t> words(const Way& w) {
  return {w.outside[0] | w.outside[1] << 3 | w.outside[2] << 6 | w.larger << 9 | w.smaller << 12 | w.levels << 17 | w.border << 22 | 1 << 25 | w.compare << 26, uint32_t(w.lowest * 64) | uint32_t(w.highest * 64) << 10 | uint32_t(int(w.moved * 64)) << 20, 1u << 31};
}
struct Check { uint32_t right = 0; double value = 0, close = 0; bool whole = false; };
struct Drawer {
  Stage stage;
  bool strict;
  struct Row { std::string name; uint32_t y; std::vector<Check> right; };
  std::vector<Row> done;
  int skipped = 0;
  uint32_t y = 0, room = 0x10000000;
  explicit Drawer(bool strict) : stage(1024), strict(strict) { stage.maySkip = !strict; }
  using In8 = std::array<float, 8>;
  void put(Picture& p) {
    p.address = room; p.smaller = (p.address + p.l.size + 0xFFFF) & ~0xFFFFu; room = (p.smaller + p.l.smallerSize + 0xFFFF) & ~0xFFFFu;
    write(stage.mem, p);
  }
  void texture(const Picture& p, View v = {}, uint32_t number = 0) { stage.set(PIXEL_TEXTURES + 7 * number, registers(p, v)); }
  void sampler(const Way& w, uint32_t number = 0) { stage.set(PIXEL_SAMPLERS + 3 * number, words(w)); }
  // One row: 256 points with 8 numbers each in R0 and R1. `make` puts the answer into a register and says into which part.
  void row(const std::string& name, const std::vector<In8>& in, std::vector<Check> right, const std::function<In(Asm&)>& make, uint32_t wide = 1) {
    if (y == stage.height) { printf("FAILED: too many rows\n"); exit(1); }
    Asm s;
    const In answer = make(s);
    if (s.code.size() > s.from) s.clause();
    paint(s, answer); s.clause();
    s.output(0, 0, 10, true);
    stage.now = name;
    stage.row(y, s.finish(), in, wide);
    if (!stage.refused.empty()) { skipped++; printf("note: %s: %s\n", name.c_str(), stage.refused.c_str()); right.clear(); }
    done.push_back({name, y++, std::move(right)});
  }
  void judge() {
    const std::vector<uint8_t> seen = stage.look();
    for (const Row& r : done) for (size_t x = 0; x < r.right.size(); x++) {
      uint32_t got; memcpy(&got, &seen[4 * (size_t(r.y) * WIDTH + x)], 4);
      const Check& c = r.right[x];
      g_checks++;
      if (c.whole ? got == c.right : std::fabs(double(F(got)) - c.value) <= c.close) continue;
      if (++g_failed > 25) continue;
      if (c.whole) printf("FAILED: %s, point %zu: %08x, right is %08x\n", r.name.c_str(), x, got, c.right); else printf("FAILED: %s, point %zu: %g, right is %g (to %g)\n", r.name.c_str(), x, F(got), c.value, c.close);
    }
  }
};
static Check checkOf(const Seen& s, uint32_t format, uint32_t part) {
  if (part > 3) return format & 0x100 ? Check{part == 5, 0, 0, true} : Check{0, part == 5 ? 1.0 : 0, 1e-6, false};
  return format & 0x100 ? Check{s.whole[part], 0, 0, true} : Check{0, s.v[part], std::max(s.close[part], 1e-6), false};
}
static Seen pointAt(const Picture& p, uint32_t level, uint32_t layer, uint32_t x, uint32_t y) { const uint32_t n = isPacked(p.s.format) ? 4 : 1; return pointOf(p.s.format, p.at(level, layer, x / n, y / n), x, y); }
static uint32_t mode() { static const uint32_t ALL[] = {1, 2, 3, 4, 4, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}; return ALL[pick(std::size(ALL))]; }

static int drawAll(bool strict) {
  Drawer d(strict);
  if (std::string e = d.stage.begin(strict); !e.empty()) { printf("FAILED: %s\n", e.c_str()); return 1; }
  d.stage.set(SPI_PS_IN_CONTROL_0, {2});
  auto asWhole = [](uint32_t v) { return F(v); };  // whole numbers travel as the bits of a number with a point: the inputs do not change along a point
  const std::vector<Drawer::In8> none(256);

  // Every format, read by place (0 to 1) and by point, one part of the color at a time.
  static const uint32_t FORMATS[] = {1, 0x201, 0x101, 0x301, 2, 5, 0x205, 0x105, 0x305, 0x806, 7, 0x207, 0x107, 0x307, 8, 0xA, 0xB, 0xC, 0x10D, 0x30D, 0x80E, 0xF, 0x20F, 0x10F, 0x30F, 0x810, 0x11, 0x816, 0x19, 0x119, 0x1A, 0x21A, 0x11A, 0x31A, 0x41A,
    0x81C, 0x11D, 0x31D, 0x81E, 0x1F, 0x21F, 0x11F, 0x31F, 0x820, 0x122, 0x322, 0x823, 0x31, 0x431, 0x32, 0x432, 0x33, 0x433, 0x34, 0x234, 0x35, 0x235};
  d.sampler({});
  for (uint32_t format : FORMATS) for (int form = 0; form < 3; form++) {
    Picture p = makePicture(Shape::Flat, 40 + pick(100), 20 + pick(60), 1, 1, format, mode(), pick(8), (format == 0x11 || format == 0x81C) && pick(2));
    d.put(p);
    View v;
    if (form == 2) for (uint8_t& o : v.order) o = uint8_t(pick(6));
    d.texture(p, v);
    std::vector<Drawer::In8> in; std::vector<Check> right;
    const uint32_t part = form == 2 ? pick(4) : pick(isPacked(format) ? (format & 0x3F) < 0x34 ? 4 : (format & 0x3F) - 0x33 : (format & 0x3F) == 0xC ? 4 : uint32_t(PARTS.at(format & 0x3F).size()));
    for (int k = 0; k < 256; k++) {
      const uint32_t x = pick(p.s.width), y = pick(p.s.height);
      if (form == 1) in.push_back({F(x), F(y), 0, 0}); else in.push_back({(float(x) + .5f) / float(p.s.width), (float(y) + .5f) / float(p.s.height)});
      right.push_back(checkOf(pointAt(p, 0, 0, x, y), format, v.order[part]));
    }
    char name[64]; snprintf(name, sizeof name, "format %X, %s, part %u", format, form == 1 ? "by point" : form == 2 ? "mixed parts" : "by place", part);
    d.row(name, in, right, [&](Asm& s) { s.look(form == 1 ? LD : READ, 0, 0, 0, {0, 1, 2, 3}, 3, {0, 1, 2, 3}, form == 1); s.lookClause(); return R(3, part); });
  }

  // Shapes, with smaller sizes and with only a part of the picture.
  for (int k = 0; k < 40; k++) {
    static const Shape SHAPES[] = {Shape::Line, Shape::Flat, Shape::Solid, Shape::Flats};
    static const uint32_t SOME[] = {1, 0x1A, 0x31, 0x820, 0x33, 0x10D, 0x823};
    const Shape shape = SHAPES[k % 4];
    const uint32_t format = SOME[pick(std::size(SOME))];
    const bool byPoint = k % 8 >= 4;
    const uint32_t width = isPacked(format) ? 16 + 4 * pick(30) : 9 + pick(120), height = shape == Shape::Line ? 1 : 16 + 4 * pick(20);
    if (shape == Shape::Line && isPacked(format)) continue;
    Picture p = makePicture(shape, width, height, shape == Shape::Solid || shape == Shape::Flats ? 5 + pick(20) : 1, 1 + pick(5), format, mode(), pick(8));
    d.put(p);
    View v;
    v.firstLevel = pick(p.s.levels); v.levels = 1 + pick(p.s.levels - v.firstLevel);
    if (shape == Shape::Flats) v.firstLayer = pick(p.s.depth), v.layers = 1 + pick(p.s.depth - v.firstLayer);
    d.texture(p, v);
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int n = 0; n < 256; n++) {
      const uint32_t level = pick(v.levels), from = v.firstLevel + level, w = p.width(from), h = p.height(from), layers = shape == Shape::Flats ? v.layers : p.layers(from);
      const uint32_t x = pick(w), y = pick(h), z = pick(layers);
      if (byPoint) in.push_back({asWhole(x), asWhole(y), asWhole(z), asWhole(level)});
      else in.push_back({(float(x) + .5f) / float(w), (float(y) + .5f) / float(h), shape == Shape::Solid ? (float(z) + .5f) / float(layers) : float(z), float(level)});
      right.push_back(checkOf(pointAt(p, from, v.firstLayer + z, x, y), format, 0));
    }
    char name[96]; snprintf(name, sizeof name, "shape %u, %ux%ux%u, format %X, sizes %u+%u%s", unsigned(shape), width, height, p.s.depth, format, v.firstLevel, v.levels, byPoint ? ", by point" : "");
    d.row(name, in, right, [&](Asm& s) { s.look(byPoint ? LD : READ_L, 0, 0, 0, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); });
    // How large is it?
    const uint32_t part = pick(4);
    in.clear(); right.clear();
    for (int n = 0; n < 256; n++) {
      const uint32_t level = pick(v.levels), from = v.firstLevel + level;
      in.push_back({0, 0, 0, asWhole(level)});
      const uint32_t is[4] = {p.width(from), shape == Shape::Line ? 0 : p.height(from), shape == Shape::Solid ? p.layers(from) : shape == Shape::Flats ? v.layers : 0, v.levels};
      right.push_back({is[part], 0, 0, true});
    }
    d.row(std::string(name) + ": its size", in, right, [&](Asm& s) { s.look(SIZE, 0, 0, 0, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, part); });
  }

  // Ways of reading outside of a picture, a few points further, and with places counted in points.
  for (uint32_t outside : {0u, 1u, 2u, 3u, 4u, 6u}) for (uint32_t border = 0; border < (outside == 6 ? 4u : 1u); border++) {
    Picture p = makePicture(Shape::Flat, 16, 8, 1, 1, 0x1A, 4, 3);
    d.put(p); d.texture(p);
    d.sampler({.outside = {outside, 2, 2}, .border = border});
    if (border == 3) d.stage.set(PIXEL_BORDER_COLORS, {B(1), B(1), B(1), B(1)});
    if (outside == 3 && d.stage.chip->about().find("mirror") != std::string::npos) continue;
    for (int form = 0; form < 2; form++) {
      std::vector<Drawer::In8> in; std::vector<Check> right;
      const int shift = form ? 3 : 0;
      for (int k = 0; k < 256; k++) {
        const int x = int(pick(100)) - 50, y = int(pick(8)), at = x + shift;
        if (form) in.push_back({float(x) + .5f, float(y) + .5f}); else in.push_back({(float(x) + .5f) / 16, (float(y) + .5f) / 8});
        const int around = ((at % 32) + 32) % 32, mirrored = around < 16 ? around : 31 - around, once = at < 0 ? -1 - at : at;
        const int real = outside == 0 ? around % 16 : outside == 1 ? mirrored : outside == 3 ? std::min(once, 15) : std::clamp(at, 0, 15);
        Check c = checkOf(pointAt(p, 0, 0, uint32_t(real), uint32_t(y)), 0x1A, 3);
        if (outside == 6 && (at < 0 || at > 15)) c = {0, border ? 1.0 : 0.0, 1e-6, false};
        right.push_back(c);
      }
      d.row("outside " + std::to_string(outside) + ", border " + std::to_string(border) + (form ? ", 3 points further" : ""), in, right, [&](Asm& s) { s.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3, {0, 1, 2, 3}, form, {shift, 0, 0}); s.lookClause(); return R(3, 3); });
    }
  }

  // Four points mixed, and two sizes.
  for (int form = 0; form < 3; form++) {
    Picture p = makePicture(Shape::Flat, 32, 16, 1, 4, 0x1A, 4, 1);
    d.put(p); d.texture(p);
    d.sampler({.outside = {0, 2, 2}, .larger = 1, .smaller = 1, .levels = form == 2 ? 2u : 1u});
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) {
      const float u = float(pick(4096)) / 4096, v = float(pick(4096)) / 4096, level = form == 0 ? 0 : form == 1 ? float(pick(4)) : float(pick(12)) / 4;
      auto mixed = [&](uint32_t n) {
        const int w = int(p.width(n)), h = int(p.height(n));
        const double x = double(u) * w - .5, y = double(v) * h - .5, fx = x - std::floor(x), fy = y - std::floor(y);
        const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
        auto one = [&](int a, int b) { return pointAt(p, n, 0, uint32_t((a + w) % w), uint32_t(std::clamp(b, 0, h - 1))).v[1]; };
        return (one(x0, y0) * (1 - fx) + one(x0 + 1, y0) * fx) * (1 - fy) + (one(x0, y0 + 1) * (1 - fx) + one(x0 + 1, y0 + 1) * fx) * fy;
      };
      const uint32_t low = uint32_t(level);
      const double part = level - float(low);
      in.push_back({u, v, 0, level});
      right.push_back({0, mixed(low) * (1 - part) + (part > 0 ? mixed(low + 1) * part : 0), 0.02, false});  // a chip mixes in steps of 1/256
    }
    d.row(form == 0 ? "mixed points" : form == 1 ? "mixed points of the smaller sizes" : "mixed points and sizes", in, right, [&](Asm& s) { s.look(form ? READ_L : READ_LZ, 0, 0, 0, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 1); });
  }

  // Comparing with depth. Every rule: never, less, equal, not greater, greater, not equal, not less, always.
  for (uint32_t compare = 0; compare < 8; compare++) for (uint32_t format : {5u, 0x80Eu, 0x11u}) {
    Picture p = makePicture(Shape::Flat, 64, 32, 1, 1, format, 4, pick(8), true);
    d.put(p);
    if (format == 0x80E) { Level l; levelOf(p.s, 0, l); for (uint32_t y = 0; y < 32; y++) for (uint32_t x = 0; x < 64; x++) { uint8_t* q = d.stage.mem + p.address + elementAt(l, x, y, 0, p.s.swizzle & 0x700, true); q[3] &= 0x7F; const_cast<uint8_t*>(p.at(0, 0, x, y))[3] &= 0x7F; } }
    d.texture(p); d.sampler({.compare = compare});
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) {
      const uint32_t x = pick(64), y = pick(32);
      const float is = float(pointAt(p, 0, 0, x, y).v[0]);
      float with = pick(2) ? is : float(pick(1000)) / 999;
      if (with != is && std::fabs(with - is) < 1e-3f) with = is < .5f ? 1 : 0;
      if (with == is && format != 0x80E) with = is < .5f ? 1 : 0;  // the depth that a chip makes of 16 bits may differ in the last place
      in.push_back({(float(x) + .5f) / 64, (float(y) + .5f) / 32, 0, with});
      const bool yes[8] = {false, with < is, with == is, with <= is, with > is, with != is, with >= is, true};
      right.push_back({0, yes[compare] ? 1.0 : 0.0, 1e-6, false});
    }
    char name[64]; snprintf(name, sizeof name, "comparing, rule %u, format %X", compare, format);
    d.row(name, in, right, [&](Asm& s) { s.look(READ_C_LZ, 0, 0, 0, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); });
  }
  d.sampler({});

  // Four neighbours at once.
  for (int form = 0; form < 2; form++) for (uint32_t part = 0; part < 4; part++) {
    Picture p = makePicture(Shape::Flat, 32, 32, 1, 1, 0x1A, 4, 2);
    d.put(p); d.texture(p);
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) {
      const uint32_t x = pick(31), y = pick(31);  // the corner between x, y and x+1, y+1
      const float off = form ? 0.25f : 0;
      in.push_back({(float(x) + 1 + off) / 32, (float(y) + 1 - off + (form ? 0.05f : 0)) / 32});
      static const uint32_t DX[] = {1, 0, 1, 0}, DY[] = {0, 1, 1, 0};
      right.push_back(checkOf(pointAt(p, 0, 0, x + DX[part], y + DY[part]), 0x1A, 0));
    }
    d.row("four neighbours, part " + std::to_string(part) + (form ? "" : ", exactly between them"), in, right, [&](Asm& s) { s.look(FOUR, 0, 0, 0, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, part); });
  }

  // A cube: from a direction to one of its six sides and a point on it.
  for (int form = 0; form < 4; form++) {
    const uint32_t format = form & 1 ? 0x31 : 0x1A;
    Picture p = makePicture(Shape::Cube, 32, 32, 6, 3, format, form < 2 ? 4 : 2, pick(8));
    d.put(p); d.texture(p);
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) {
      const uint32_t side = pick(6), level = pick(3), n = 32 >> level, x = pick(n), y = pick(n);
      const float a = (float(x) + .5f) / float(n) * 2 - 1, b = (float(y) + .5f) / float(n) * 2 - 1, far = .25f + float(pick(100)) / 20;
      const float DIRECTIONS[6][3] = {{1, -b, -a}, {-1, -b, a}, {a, 1, b}, {a, -1, -b}, {a, -b, 1}, {-a, -b, -1}};
      in.push_back({DIRECTIONS[side][0] * far, DIRECTIONS[side][1] * far, DIRECTIONS[side][2] * far, float(level)});
      right.push_back(checkOf(pointAt(p, level, side, x, y), format, 0));
    }
    d.row("cube, format " + std::to_string(format), in, right, [&](Asm& s) {
      const In x = R(0, 0), y = R(0, 1), z = R(0, 2);
      s.group({{false, CUBE, 4, 0, z, y}, {false, CUBE, 4, 1, z, x}, {false, CUBE, 4, 2, x, z}, {false, CUBE, 4, 3, y, z}});
      In size = R(4, 2); size.absolute = true;
      s.group({{false, RECIP_IEEE, 5, 0, size}});
      s.group({{true, MULADD, 4, 0, R(4, 0), R(5, 0), L0}, {true, MULADD, 4, 1, R(4, 1), R(5, 0), L0}, {false, MOV, 4, 2, x}}, {B(1.5f)});
      s.group({{false, MOV, 4, 2, R(0, 3)}});
      s.clause();
      s.look(READ_L, 0, 0, 4, {1, 0, 3, 2}, 3); s.lookClause();
      return R(3, 0);
    });
  }

  // How detailed: found out from the neighbours, moved, and from given distances. Every size of this picture has one color.
  Picture sizes = makePicture(Shape::Flat, 256, 256, 1, 9, 0x80E, 4, 0);
  d.put(sizes);
  for (uint32_t n = 0; n < 9; n++) {
    Level l; levelOf(sizes.s, n, l);
    for (uint32_t y = 0; y < sizes.height(n); y++) for (uint32_t x = 0; x < sizes.width(n); x++) { const uint32_t v = B(float(n)); memcpy(d.stage.mem + (n ? sizes.smaller + offsetOfLevel(sizes.s, n, 0) : sizes.address) + elementAt(l, x, y, 0, 0, false), &v, 4); }
  }
  d.texture(sizes); d.sampler({.outside = {0, 0, 2}});
  const std::vector<Drawer::In8> square(1);
  auto all = [](double v, double close = 1e-4) { return std::vector<Check>(256, Check{0, v, close, false}); };
  d.stage.set(SPI_PS_IN_CONTROL_0, {1 | 1 << 8});  // R0: the place of the point
  for (uint32_t level = 0; level < 6; level++) {
    // u grows by 2^level points from one point to the next
    auto place = [&](Asm& s) { s.group({{false, MUL_IEEE, 1, 0, R(0, 0), L0}, {false, MUL_IEEE, 1, 1, R(0, 1), L0}, {false, MOV, 1, 3, L1}}, {B(float(1 << level) / 256), B(2)}); s.clause(); };
    d.row("the size that fits, " + std::to_string(level), square, all(level), [&](Asm& s) { place(s); s.look(READ, 0, 0, 1, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); }, 256);
    d.row("two sizes smaller, " + std::to_string(level), square, all(level + 2), [&](Asm& s) { place(s); s.look(READ_LB, 0, 0, 1, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); }, 256);
    d.row("which size, " + std::to_string(level), square, all(level, 0.01), [&](Asm& s) { place(s); s.look(LOD, 0, 0, 1, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); }, 256);
    d.row("how far apart, " + std::to_string(level), square, all((1 << level) / 256.0), [&](Asm& s) { place(s); s.look(level & 1 ? ACROSS : DOWN, 0, 0, 1, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, level & 1 ? 0 : 1); }, 256);
    d.row("given distances, " + std::to_string(level), square, all(level), [&](Asm& s) {
      s.group({{false, MOV, 1, 0, L0}, {false, MOV, 1, 1, ZERO}}, {B(float(1 << level) / 256)}); s.group({{false, MOV, 2, 0, ZERO}, {false, MOV, 2, 1, L0}}, {B(float(1 << level) / 256)}); s.clause();
      s.look(BY_X, 0, 0, 1, {0, 1, 4, 4}, 9, {7, 7, 7, 7}); s.look(BY_Y, 0, 0, 2, {0, 1, 4, 4}, 9, {7, 7, 7, 7}); s.look(READ_G, 0, 0, 0, {4, 4, 4, 4}, 3); s.lookClause(); return R(3, 0); }, 256);
  }
  d.sampler({.lowest = 2, .highest = 3, .moved = 1});
  d.row("not larger than size 2", square, all(2), [&](Asm& s) { s.group({{false, MUL_IEEE, 1, 0, R(0, 0), L0}, {false, MOV, 1, 1, ZERO}}, {B(1 / 512.0f)}); s.clause(); s.look(READ, 0, 0, 1, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); }, 256);
  d.row("not smaller than size 3", square, all(3), [&](Asm& s) { s.group({{false, MOV, 1, 0, R(0, 0)}, {false, MOV, 1, 1, ZERO}}); s.clause(); s.look(READ, 0, 0, 1, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); }, 256);
  d.stage.set(SPI_PS_IN_CONTROL_0, {2});
  d.sampler({}); d.sampler({}, 7);

  // Inside of an `if`, only those who take part get the answer. Also: another texture and another sampler, and an answer in another order.
  {
    Picture a = makePicture(Shape::Flat, 32, 32, 1, 1, 0x10D, 4, 2), b = makePicture(Shape::Flat, 32, 32, 1, 1, 0x1A, 2, 0);
    d.put(a); d.put(b); d.texture(a, {}, 17); d.texture(b, {}, 3);
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) {
      const uint32_t x = pick(32), y = pick(32), yes = pick(2);
      in.push_back({asWhole(x), asWhole(y), 0, 0, (float(x) + .5f) / 32, (float(y) + .5f) / 32, 0, asWhole(yes)});
      right.push_back(yes ? checkOf(pointAt(a, 0, 0, x, y), 0x10D, 0) : checkOf(pointAt(b, 0, 0, x, y), 0x1A, 2));
    }
    d.row("reading inside of an `if`", in, right, [&](Asm& s) {
      s.look(READ, 3, 7, 1, {0, 1, 2, 3}, 3, {2, 1, 0, 3}); s.lookClause();
      Op o{false, PRED_SETNE_INT, 0, 0, R(1, 3), ZERO, {}, false}; o.active = o.predicate = true; s.group({o}); s.clause(9);
      s.look(LD, 17, 0, 0, {0, 1, 4, 4}, 3, {0, 7, 7, 7}, true); s.lookClause();
      s.step(POP_, 1);
      return R(3, 0);
    });
    d.stage.set(PIXEL_TEXTURES + 7 * 17, {0, 0, 0, 0, 0, 0, 0});
  }

  // The program changes a picture in memory: the next drawing must show it.
  {
    Picture p = makePicture(Shape::Flat, 64, 64, 1, 2, 0x10D, 4, 5);
    d.put(p); d.texture(p);
    for (int turn = 0; turn < 3; turn++) {
      if (turn) write(d.stage.mem, p);
      if (turn == 1) d.stage.gpu->touched(p.address, 4096);  // the program says so, as it must
      if (turn == 2) { const uint32_t swap[] = {header(OUR_SWAP, 1), 0}; CHECK(d.stage.gpu->run(swap, 2).empty()); }  // it does not: the next picture must still show it
      std::vector<Drawer::In8> in; std::vector<Check> right;
      for (int k = 0; k < 256; k++) { const uint32_t level = pick(2), x = pick(64 >> level), y = pick(64 >> level); in.push_back({asWhole(x), asWhole(y), 0, asWhole(level)}); right.push_back(checkOf(pointAt(p, level, 0, x, y), 0x10D, 0)); }
      d.row("a picture that changes, " + std::to_string(turn), in, right, [&](Asm& s) { s.look(LD, 0, 0, 0, {0, 1, 2, 3}, 3, {0, 1, 2, 3}, true); s.lookClause(); return R(3, 0); });
    }
  }

  // A large picture that does not change: it is read once, and then only looked at here and there.
  {
    Picture p = makePicture(Shape::Flat, 512, 512, 1, 1, 0x1A, 4, 0);
    d.put(p); d.texture(p);
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) { const uint32_t x = pick(512), y = pick(512); in.push_back({asWhole(x), asWhole(y), 0, 0}); right.push_back(checkOf(pointAt(p, 0, 0, x, y), 0x1A, 0)); }
    auto once = [&](const char* name) { d.row(name, in, right, [&](Asm& s) { s.look(LD, 0, 0, 0, {0, 1, 2, 3}, 3, {0, 1, 2, 3}, true); s.lookClause(); return R(3, 0); }); };
    once("a large picture");
    const uint64_t before = d.stage.gpu->looked;
    for (int k = 0; k < 40; k++) { if (k % 4 == 3) { const uint32_t swap[] = {header(OUR_SWAP, 1), 0}; CHECK(d.stage.gpu->run(swap, 2).empty()); } once("a large picture again"); }
    CHECK(d.stage.gpu->looked - before < 3u << 20);  // it has 1 MB. Reading it for every drawing would be 40
  }

  // The program draws a picture and then reads it. Then it writes over it.
  {
    const uint32_t place = 0x5000000;
    float color[4] = {.2f, .4f, .6f, .8f};
    const uint32_t clear[] = {header(OUR_CLEAR, 17), 1, place, 64, 32, uint32_t(Pixels::Rgba8), 0, 0, 0, 0, B(color[0]), B(color[1]), B(color[2]), B(color[3]), 0, 0, 0, 0};
    d.stage.list.insert(d.stage.list.end(), std::begin(clear), std::end(clear));
    Picture p = makePicture(Shape::Flat, 64, 32, 1, 1, 0x1A, 4, 0);
    p.address = place;
    std::vector<Drawer::In8> in(256, {.5f, .5f});
    d.texture(p, {.order = {3, 2, 1, 0}});
    d.row("a picture that was drawn", in, all(.8, .003), [&](Asm& s) { s.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); });
    write(d.stage.mem, p); d.stage.gpu->touched(p.address, 64 * 32 * 4); d.texture(p);
    d.row("something else in its place", in, std::vector<Check>(256, checkOf(pointAt(p, 0, 0, 32, 16), 0x1A, 0)), [&](Asm& s) { s.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3); s.lookClause(); return R(3, 0); });
  }

  // Every format that can be drawn on: a cleared picture, then points drawn on it and mixed with it, then all of it read as a texture.
  static const uint32_t CANVAS[] = {0x1A, 0x41A, 0x21A, 1, 0x201, 7, 0x207, 8, 0xA, 0x19, 5, 0xF, 0x20F, 0x1F, 0x21F, 0x806, 0x810, 0x820, 0x80E, 0x81E, 0x823, 0x816};
  uint32_t canvas = 0x6000000;
  for (uint32_t format : CANVAS) {
    const uint32_t f = format & 0x3F, extent = (WIDTH - 1) | (d.stage.height - 1) << 16;
    const std::vector<uint8_t>& sizes = PARTS.at(f);
    const bool point = format & 0x800, isSigned = format & 0x200 || (point && f != 0x16);
    canvas += 0x800000;
    // What the format makes of a number, and how exactly.
    auto kept = [&](double v, uint32_t part) { if (part >= sizes.size()) return part == 3 ? 1.0 : 0.0; v = std::max(v, isSigned ? point ? -1e9 : -1.0 : 0.0); return point ? v : std::min(v, 1.0); };
    auto close = [&](uint32_t part) { const int n = part < sizes.size() ? sizes[part] : 32; return point ? n < 16 ? 0.05 : 0.004 : (format & 0x400 && part < 3 ? 0.012 : 0) + 1.05 / double((1ull << (n - (isSigned ? 1 : 0))) - 1) + 1e-6; };
    const float ground[4] = {.75f, .25f, .5f, 1};
    std::vector<Drawer::In8> in; std::vector<std::array<double, 4>> is;
    for (int k = 0; k < 256; k++) {
      Drawer::In8 v{};
      for (int c = 0; c < 4; c++) v[size_t(c)] = float(int(pick(513)) - (k & 1 ? 128 : 0)) / (k & 2 ? 128.0f : 512.0f);
      in.push_back(v); is.push_back({v[0], v[1], v[2], v[3]});
    }
    char name[64]; snprintf(name, sizeof name, "drawing on format %X", format);
    d.stage.now = name;
    std::vector<uint32_t>& list = d.stage.list;
    for (uint32_t w : {header(OUR_CLEAR, 17), 1u, canvas, WIDTH, d.stage.height, uint32_t(colorPixels(format)), 0u, 0u, 0u, 0u, B(ground[0]), B(ground[1]), B(ground[2]), B(ground[3]), 0u, 0u, 0u, 0u}) list.push_back(w);
    d.stage.run();
    if (!d.stage.refused.empty()) { d.skipped++; printf("note: %s: %s\n", name, d.stage.refused.c_str()); continue; }
    d.stage.set(CB_COLOR0_BASE, {canvas}); d.stage.set(CB_COLOR0_INFO, {f << 2 | (point ? 7u : format & 0x400 ? 6u : format & 0x200 ? 1u : 0u) << 12}); d.stage.set(OUR_COLOR0_EXTENT, {extent});
    Asm s; s.output(0, 0, 0, true);
    d.stage.row(0, s.finish(), in);
    d.stage.set(CB_COLOR_CONTROL, {0xCC0100}); d.stage.set(CB_BLEND0_CONTROL, {4 | 5 << 8 | 1u << 29 | 1 << 16});  // color: by how much alpha, the rest stays. Alpha: the new one
    d.stage.maySkip = !d.strict || format & 0x200 || sizes[0] == 32 || f == 5 || f == 0xF || f == 0x1F;  // Vulkan does not promise mixing for these
    d.stage.row(1, s.finish(), in);
    d.stage.maySkip = !d.strict;
    const bool mixes = d.stage.refused.empty();
    if (!mixes) d.skipped++, printf("note: %s, mixed: %s\n", name, d.stage.refused.c_str());
    d.stage.set(CB_COLOR_CONTROL, {0xCC0000}); d.stage.set(CB_COLOR0_BASE, {Stage::COLOR}); d.stage.set(CB_COLOR0_INFO, {0x1A << 2}); d.stage.set(OUR_COLOR0_EXTENT, {extent});
    Picture p = makePicture(Shape::Flat, WIDTH, d.stage.height, 1, 1, format, 4, 0);
    p.address = canvas; d.texture(p);
    // On the screen
    std::vector<uint8_t> seen; uint32_t w = 0, h = 0;
    for (const bool srgb : {false, true}) {  // what the screen's buffer holds
      std::string e = d.stage.chip->show({canvas, WIDTH, d.stage.height, colorPixels(format)}, false, WIDTH, d.stage.height, srgb);
      if (e.empty()) e = d.stage.chip->read(seen, w, h);
      CHECK(e.empty() && w == WIDTH && h == d.stage.height);
      auto packed = [&](double v, uint32_t part) { v = std::clamp(v, 0.0, 1.0); return !srgb || part == 3 ? v : v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; };
      for (uint32_t x = 0; x < 256; x++) for (uint32_t part = 0; part < 4; part++) {
        const double v = kept(is[x][part], part), c = close(part) + (format & 0x400 && part < 3 ? 0.005 : 0), it = seen[4 * x + part] / 255.0;
        CHECK(it >= packed(v - c, part) - 0.005 && it <= packed(v + c, part) + 0.005);
      }
    }
    for (uint32_t row = 0; row < 3; row++) for (uint32_t part = 0; part < 4; part++) {
      if (row == 1 && !mixes) continue;
      std::vector<Drawer::In8> from; std::vector<Check> right;
      for (uint32_t x = 0; x < 256; x++) {
        from.push_back({(float(x) + .5f) / WIDTH, (float(row) + .5f) / float(d.stage.height)});
        double v = is[x][part], c = close(part);
        if (row == 2) v = ground[part];
        // A chip limits a color to what the format can hold before it mixes, unless the format has a point. The last part of a 4-part number says how much.
        if (row == 1 && part < 3) { const double a = point ? is[x][3] : std::clamp(is[x][3], isSigned ? -1.0 : 0.0, 1.0); v = (point && part < sizes.size() ? v : kept(v, part)) * a + kept(ground[part], part) * (1 - a); c = 2 * c + (point ? std::fabs(v) * 0.01 + 0.01 : 0); if (format & 0x400) c += 0.01; }
        v = kept(v, part);
        if (part >= sizes.size()) c = 1e-6;
        right.push_back({0, v, c + (point && f == 0x16 ? std::fabs(v) * 0.04 : 0), false});
      }
      d.row(std::string(name) + (row == 2 ? ", cleared" : row ? ", mixed" : "") + ", part " + std::to_string(part), from, right, [&](Asm& a) { a.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3); a.lookClause(); return R(3, part); });
    }
  }

  // A vertex shader can read one too.
  {
    Picture p = makePicture(Shape::Flat, 64, 32, 1, 1, 0x823, 4, 3);
    d.put(p);
    d.stage.set(VERTEX_TEXTURES + 7 * 2, registers(p)); d.stage.set(VERTEX_SAMPLERS + 3, words({}));
    Asm v; v.step(FETCH_); v.look(READ, 2, 1, 2, {0, 1, 2, 3}, 2); v.lookClause(); v.output(1, 60, 1, false); v.output(2, 0, 2, true, 0x688, 2);
    d.stage.shader(SQ_PGM_START_VS, v.finish());
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) { const uint32_t x = pick(64), y = pick(32); in.push_back({(float(x) + .5f) / 64, (float(y) + .5f) / 32}); right.push_back(checkOf(pointAt(p, 0, 0, x, y), 0x823, 2)); }
    d.row("in a vertex shader", in, right, [](Asm&) { return R(0, 2); });
  }

  d.judge();
  printf("%s\n%zu rows of 256 points: %d answers, %d wrong%s\n", d.stage.chip->about().c_str(), d.done.size(), g_checks, g_failed, d.skipped ? (", " + std::to_string(d.skipped) + " rows that this chip cannot read").c_str() : "");
  return g_failed ? 1 : 0;
}

// Several pictures at a time, only depth, the stencil, an offset and no limit of the depth. Every point is compared with a calculation.
static int targets(bool strict) {
  Drawer d(strict);
  Stage& s = d.stage;
  if (std::string e = s.begin(strict); !e.empty()) { printf("FAILED: %s\n", e.c_str()); return 1; }
  s.set(SPI_PS_IN_CONTROL_0, {2});
  const uint32_t extent = (WIDTH - 1) | (s.height - 1) << 16;
  uint32_t place = 0x6000000;
  auto clear = [&](uint32_t color, uint32_t format, float value, uint32_t depth, float z, uint32_t stencil) {
    for (uint32_t w : {header(OUR_CLEAR, 17), (color ? 1u : 0u) | (depth ? 6u : 0u), color, WIDTH, s.height, uint32_t(colorPixels(format)), depth, WIDTH, s.height, uint32_t(Pixels::Depth32Stencil8), B(value), B(value), B(value), B(value), B(z), stencil, 0u, 0u}) s.list.push_back(w);
  };
  auto canvas = [&](uint32_t n, uint32_t at, uint32_t format) { s.set(CB_COLOR0_BASE + n, {at}); s.set(CB_COLOR0_INFO + n, {(format & 0x3F) << 2 | (format & 0x800 ? 7u << 12 : 0)}); s.set(OUR_COLOR0_EXTENT + n, {extent}); };
  auto depth = [&](uint32_t at) { s.set(DB_DEPTH_BASE, {at, 7}); s.set(OUR_DEPTH_EXTENT, {extent}); };
  auto usual = [&] {
    for (uint32_t n = 1; n < 8; n++) canvas(n, 0, 0);
    canvas(0, Stage::COLOR, 0x1A); s.set(CB_SHADER_MASK, {15}); s.set(CB_TARGET_MASK, {15}); s.set(CB_COLOR_CONTROL, {0xCC0000}); s.set(DB_DEPTH_BASE, {0}); s.set(DB_DEPTH_CONTROL, {0});
    s.set(PA_SU_SC_MODE_CNTL, {0}); s.set(SX_ALPHA_TEST_CONTROL, {0}); s.set(PA_CL_CLIP_CNTL, {1 << 19}); s.set(PA_SC_GENERIC_SCISSOR_TL, {0, WIDTH | s.height << 16});
    s.set(PA_CL_VPORT_XSCALE + 4, {B(1), B(0)});
  };
  auto see = [&](const std::string& name, uint32_t at, uint32_t format, uint32_t part, const std::vector<double>& right, double close) {  // row 0 of a picture
    usual();
    Picture p = makePicture(Shape::Flat, WIDTH, s.height, 1, 1, format, 4, 0);
    p.address = at; d.texture(p); d.sampler({});
    std::vector<Drawer::In8> in; std::vector<Check> all;
    for (uint32_t x = 0; x < 256; x++) in.push_back({(float(x) + .5f) / WIDTH, .5f / float(s.height)}), all.push_back({0, right[x], close, false});
    d.row(name, in, all, [&](Asm& a) { a.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3); a.lookClause(); return R(3, part); });
  };

  // The shader's first three colors go to pictures 0, 2 and 5, each with other channels and another way of mixing.
  {
    static const uint32_t NUMBER[] = {0, 2, 5}, FORMAT[] = {0x1A, 0x820, 0x19};
    uint32_t at[3], mask = 0, both = 0;
    for (int k = 0; k < 3; k++) { at[k] = place += 0x800000; clear(at[k], FORMAT[k], .25f, 0, 0, 0); mask |= 15u << 4 * NUMBER[k]; }
    both = 15 | 5 << 8 | 15 << 20 | 15 << 12;  // number 3 may be written, but the shader does not
    s.run(); usual();
    for (int k = 0; k < 3; k++) canvas(NUMBER[k], at[k], FORMAT[k]);
    s.set(CB_SHADER_MASK, {mask}); s.set(CB_TARGET_MASK, {both}); s.set(CB_COLOR_CONTROL, {0xCC0000 | (1 << 2 | 1 << 5) << 8});
    s.set(CB_BLEND0_CONTROL + 2, {1 | 1 << 8});  // the sum
    s.set(CB_BLEND0_CONTROL + 5, {1 | 1 << 8 | 4 << 5});  // what was there, minus the new
    std::vector<Drawer::In8> in; std::vector<double> right[4];
    for (int k = 0; k < 256; k++) {
      Drawer::In8 v{}; for (float& f : v) f = float(pick(257)) / 1024;
      in.push_back(v); right[0].push_back(v[0]); right[1].push_back(.25 + v[4]); right[2].push_back(.25); right[3].push_back(.25 - v[1]);
    }
    Asm a;
    a.group({{false, MOV, 2, 0, R(0, 1)}, {false, MOV, 2, 1, R(0, 1)}, {false, MOV, 2, 2, R(0, 1)}, {false, MOV, 2, 3, R(0, 1)}}); a.clause();
    a.output(0, 0, 0, true, 0x688, 3);
    s.now = "three pictures"; s.row(0, a.finish(), in);
    see("three pictures, the first", at[0], 0x1A, 0, right[0], .004); see("three pictures, the second", at[1], 0x820, 0, right[1], .001);
    see("three pictures, a channel that stays", at[1], 0x820, 1, right[2], .001); see("three pictures, the third", at[2], 0x19, 2, right[3], .002);
  }

  // Only depth, with an alpha test: as for shadows. Then an offset, and points behind the farthest depth.
  for (int form = 0; form < 4; form++) {
    const uint32_t z = place += 0x800000;
    clear(0, 0, 0, z, 1, 0); s.run(); usual();
    depth(z); s.set(CB_TARGET_MASK, {0}); s.set(DB_DEPTH_CONTROL, {2 | 4 | 7 << 4}); s.depth = form == 3 ? 1.3f : .5f;
    std::vector<Drawer::In8> in; std::vector<double> right;
    for (int k = 0; k < 256; k++) in.push_back({0, 0, 0, float(pick(100)) / 100}), right.push_back(form == 0 && in.back()[3] <= .5f ? 1 : form == 3 ? 1 : .5);
    if (form == 0) s.set(SX_ALPHA_TEST_CONTROL, {8 | 4}), s.set(SX_ALPHA_REF, {B(.5f)});
    if (form == 1) { s.set(PA_SU_SC_MODE_CNTL, {1 << 11 | 1 << 12}); s.set(PA_SU_POLY_OFFSET_FRONT_SCALE, {B(0), B(1 << 20), B(0), B(1 << 20)}); s.set(PA_SU_POLY_OFFSET_CLAMP, {B(0)}); for (double& r : right) r = .5 + std::ldexp(1.0, 20 - 24); }
    if (form == 2) { s.set(PA_SU_SC_MODE_CNTL, {1 << 11 | 1 << 12}); s.set(PA_SU_POLY_OFFSET_CLAMP, {B(.01f)}); for (double& r : right) r = .51; }
    if (form == 3) { s.set(PA_CL_CLIP_CNTL, {1 << 19 | 3 << 26}); clear(0, 0, 0, z, .125f, 0); s.run(); }
    Asm a; a.output(0, 0, 0, true);
    static const char* NAMES[] = {"only depth, with an alpha test", "an offset", "an offset with a limit", "no limit of the depth"};
    s.now = NAMES[form]; s.row(0, a.finish(), in); s.depth = .5f;
    usual();
    Picture p = makePicture(Shape::Flat, WIDTH, s.height, 1, 1, 0x81C, 4, 0, true);
    p.address = z; d.texture(p); d.sampler({});
    std::vector<Drawer::In8> from; std::vector<Check> all;
    for (uint32_t x = 0; x < 256; x++) from.push_back({(float(x) + .5f) / WIDTH, .5f / float(s.height)}), all.push_back({0, right[x], 1e-5, false});
    d.row(NAMES[form], from, all, [&](Asm& b) { b.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3); b.lookClause(); return R(3, 0); });
  }

  // Shadows for near and far things: three depth pictures one below the other, later read as one tall texture, with and without comparing. The fourth quarter is in memory.
  for (int compares = 0; compares < 2; compares++) for (int time = 0; time < 2; time++) {
    static Picture p;
    if (!time) { p = makePicture(Shape::Flat, 128, 512, 1, 1, 0x80E, 4, 0, true); d.put(p); }
    for (uint32_t n = 0; n < 3; n++) if (!time || n == 1) for (uint32_t x : {header(OUR_CLEAR, 17), 2u, 0u, 0u, 0u, 0u, p.address + n * 128 * 128 * 4, 128u, 128u, uint32_t(Pixels::Depth32), 0u, 0u, 0u, 0u, B(.25f * float(n + 1 - time)), 0u, 0u, 0u}) s.list.push_back(x);
    s.run(); usual(); d.texture(p);
    Way w; if (compares) w.compare = 1;  // less
    d.sampler(w);
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) {
      const uint32_t x = pick(128), y = pick(compares ? 384 : 512), n = y / 128;
      const double there = n == 3 ? pointAt(p, 0, 0, x, y).v[0] : .25 * (n + 1 - (time && n == 1)), ask = pick(1000) / 1000.;
      if (std::fabs(there - ask) < .01) { k--; continue; }
      in.push_back({(float(x) + .5f) / 128, (float(y) + .5f) / 512, 0, float(ask)}); right.push_back({0, compares ? ask < there : there, 1e-6, false});
    }
    d.row(std::string("three depth pictures in one tall texture") + (compares ? ", compared" : "") + (time ? ", later" : ""), in, right, [&](Asm& a) { a.look(compares ? READ_C_LZ : READ_LZ, 0, 0, 0, {0, 1, 2, 3}, 3); a.lookClause(); return R(3, 0); });
  }

  // The depth goes into a picture of colors by way of a special state, and a shader reads it there. Later the same again, with another depth.
  for (int time = 0; time < 2; time++) {
    static uint32_t from, to;
    if (!time) { from = place += 0x800000; to = place += 0x800000; }
    clear(0, 0, 0, from, time ? .25f : .75f, 0); clear(to, 0x80E, 1, 1, 1, 1); s.run(); usual();
    canvas(0, to, 0x80E); depth(from); s.set(DB_RENDER_CONTROL, {5u << 24});
    std::vector<Drawer::In8> nothing(256);
    Asm a; a.output(0, 0, 0, true);
    s.now = "depth to color"; s.row(0, a.finish(), nothing);
    s.set(DB_RENDER_CONTROL, {0}); usual();
    Picture p = makePicture(Shape::Flat, WIDTH, s.height, 1, 1, 0x80E, 4, 0, false);
    p.address = to; d.texture(p); d.sampler({});
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (uint32_t x = 0; x < 256; x++) in.push_back({(float(x) + .5f) / WIDTH, .5f / float(s.height)}), right.push_back({0, time ? .25 : .75, 1e-5, false});
    d.row(time ? "depth copied to a picture of colors, later" : "depth copied to a picture of colors", in, right, [&](Asm& b) { b.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3); b.lookClause(); return R(3, 0); });
  }

  // Some sizes and layers of a picture are drawn, the others are in memory. Then more of them, and then the program writes over all of it.
  for (int k = 0; k < 36; k++) {
    static const Shape SHAPES[] = {Shape::Flat, Shape::Flats, Shape::Solid};
    static const uint32_t SOME[] = {0x1A, 0x823, 0x80E, 0x820, 0x41A, 0x80E};
    static const Pixels PIXELS[] = {Pixels::Rgba8, Pixels::Rgba32f, Pixels::R32f, Pixels::Rgba16f, Pixels::Rgba8Srgb, Pixels::Depth32};
    const int which = k / 3 % 6;
    const bool isDepth = which == 5;
    const Shape shape = SHAPES[k % 3];
    Picture p = makePicture(shape, 9 + pick(150), 9 + pick(90), shape == Shape::Flat ? 1 : 2 + pick(9), 1 + pick(5), SOME[which], isDepth ? 4 : mode(), pick(8), isDepth);
    d.put(p);
    View v;
    if (k >= 18) { v.firstLevel = pick(p.s.levels); if (shape == Shape::Flats) v.firstLayer = pick(p.s.depth), v.layers = 1 + pick(2) % (p.s.depth - v.firstLayer); if (k & 1) v.levels = 1; }
    const uint32_t levels = v.levels ? v.levels : p.s.levels - v.firstLevel;
    std::map<std::pair<uint32_t, uint32_t>, float> drawn;
    TextureInfo info;
    CHECK(readTextureRegisters(registers(p, v).data(), info).empty());
    for (int time = 0; time < 3; time++) {
      usual();
      if (time == 2) {  // all of its memory, also the bytes between the points. A change that leaves the first bytes of a part as they were is not seen: we do not know there how the part is laid out
        for (uint32_t at = p.address; at < p.smaller + p.l.smallerSize; at += 4) { const uint32_t v = uint32_t(rnd()); memcpy(s.mem + at, &v, 4); }
        write(s.mem, p); s.gpu->touched(p.address, 32u << 20); drawn.clear();
      }
      else for (uint32_t n = 0; n < p.s.levels; n++) for (uint32_t z = 0; z < p.layers(n); z++) if (pick(2)) {
        const float value = float(1 + pick(250)) / 255;
        drawn[{n, z}] = value;
        const uint32_t at = partOf(p.s, p.address, p.smaller, n, z, info.smallerSwizzle), pixels = uint32_t(PIXELS[which]), w = p.width(n), h = p.height(n);
        CHECK(at);
        if (isDepth) for (uint32_t x : {header(OUR_CLEAR, 17), 2u, 0u, 0u, 0u, 0u, at, w, h, pixels, 0u, 0u, 0u, 0u, B(value), 0u, 0u, 0u}) s.list.push_back(x);
        else for (uint32_t x : {header(OUR_CLEAR, 17), 1u, at, w, h, pixels, 0u, 0u, 0u, 0u, B(value), B(value), B(value), B(value), 0u, 0u, 0u, 0u}) s.list.push_back(x);
      }
      s.run(); d.texture(p, v); d.sampler({});
      std::vector<Drawer::In8> in; std::vector<Check> right;
      for (int n = 0; n < 256; n++) {
        const uint32_t level = pick(levels), from = v.firstLevel + level, x = pick(p.width(from)), y = pick(p.height(from)), z = pick(shape == Shape::Flats && v.layers ? v.layers : p.layers(from));
        in.push_back({F(x), F(y), F(z), F(level)});
        const auto it = drawn.find({from, v.firstLayer + z});
        right.push_back(it == drawn.end() ? checkOf(pointAt(p, from, v.firstLayer + z, x, y), SOME[which], 0) : Check{0, it->second, which == 4 ? .01 : .002, false});
      }
      char name[96]; snprintf(name, sizeof name, "drawn parts, shape %u, %ux%ux%u, format %X, layout %u, sizes %u+%u, time %d", unsigned(shape), p.s.width, p.s.height, p.s.depth, p.s.format, p.s.mode, v.firstLevel, levels, time);
      d.row(name, in, right, [&](Asm& a) { a.look(LD, 0, 0, 0, {0, 1, 2, 3}, 3); a.lookClause(); return R(3, 0); });
    }
  }

  // Two pictures take turns in the same memory: a large one, and a small one in its middle. The newest one counts.
  {
    const uint32_t large = place += 0x800000, small = large + 0x40000, copied = place += 0x800000;
    auto put = [&](uint32_t at, uint32_t w, uint32_t h, float v) { for (uint32_t x : {header(OUR_CLEAR, 17), 1u, at, w, h, uint32_t(Pixels::Rgba32f), 0u, 0u, 0u, 0u, B(v), B(v), B(v), B(v), 0u, 0u, 0u, 0u}) s.list.push_back(x); };
    std::vector<Drawer::In8> in(256, {.5f, .5f});
    auto look = [&](const char* name, uint32_t at, uint32_t w, uint32_t h, double right) {
      s.run(); usual();
      Picture p = makePicture(Shape::Flat, w, h, 1, 1, 0x823, 4, 0);
      p.address = at; d.texture(p); d.sampler({});
      d.row(name, in, std::vector<Check>(256, {0, right, 1e-6, false}), [&](Asm& a) { a.look(READ_LZ, 0, 0, 0, {0, 1, 2, 3}, 3); a.lookClause(); return R(3, 0); });
    };
    for (int turn = 0; turn < 3; turn++) {
      put(large, 256, 128, float(turn) + 1); look("the large one of two in the same memory", large, 256, 128, turn + 1);
      put(small, 1, 1, float(turn) + 11); look("the small one of two in the same memory", small, 1, 1, turn + 11);
      const uint32_t one[] = {small, 1, 1, 1, 1, 1, 0x823, 4, 0, 0, 0, 0, 0}, two[] = {copied, 1, 1, 1, 1, 1, 0x823, 4, 0, 0, 0, 0, 0};
      s.list.push_back(header(OUR_COPY, 26)); s.list.insert(s.list.end(), one, one + 13); s.list.insert(s.list.end(), two, two + 13);
      look("a copy of the small one", copied, 1, 1, turn + 11);
    }
    // Once the large one is painted again, the small one is gone: its old points must not come back.
    put(large, 256, 128, 7); s.run();
    const uint32_t one[] = {small, 1, 1, 1, 1, 1, 0x823, 4, 0, 0, 0, 0, 0}, two[] = {copied, 1, 1, 1, 1, 1, 0x823, 4, 0, 0, 0, 0, 0};
    s.list.push_back(header(OUR_COPY, 26)); s.list.insert(s.list.end(), one, one + 13); s.list.insert(s.list.end(), two, two + 13);
    const std::string e = s.gpu->run(s.list.data(), s.list.size());
    s.list.clear();
    if (e.find("cannot draw yet") == std::string::npos) { printf("FAILED: a picture that was painted over is still used: %s\n", e.c_str()); exit(1); }
  }

  // Reading the picture that it paints on, and the depth that it compares with.
  {
    const uint32_t color = place += 0x800000, z = place += 0x800000;
    clear(color, 0x820, .125f, z, .75f, 0); s.run();
    std::vector<Drawer::In8> in;
    for (uint32_t x = 0; x < 256; x++) in.push_back({(float(x) + .5f) / WIDTH, .5f / float(s.height), 0, 0, float(x) / 256});
    std::vector<double> right(256, .125);
    for (int time = 0; time < 3; time++) {
      usual(); canvas(0, color, 0x820); depth(z); s.set(DB_DEPTH_CONTROL, {2 | 1 << 4});
      Picture p = makePicture(Shape::Flat, WIDTH, s.height, 1, 1, 0x820, 4, 0), q = makePicture(Shape::Flat, WIDTH, s.height, 1, 1, 0x81C, 4, 0, true);
      p.address = color; q.address = z; d.texture(p); d.texture(q, {}, 1); d.sampler({});
      Asm a; a.look(READ, 0, 0, 0, {0, 1, 2, 3}, 3); a.look(READ, 1, 0, 0, {0, 1, 2, 3}, 4); a.lookClause();
      a.group({{false, ADD, 3, 0, R(3, 0), R(1, 0)}}); a.group({{false, ADD, 3, 0, R(3, 0), R(4, 0)}}); a.clause(); a.output(0, 0, 3, true);
      s.now = "reading what it paints on"; s.row(0, a.finish(), in);
      for (uint32_t x = 0; x < 256; x++) right[x] += double(x) / 256 + .75;
    }
    see("reading what it paints on", color, 0x820, 0, right, .01);
  }

  // Entries of a uniform block at places that the pixel shader, and then the vertex shader, calculates. Some are outside of the block: they must not crash.
  for (int form = 0; form < 2; form++) {
    std::vector<float> table(4 * 200);
    for (float& f : table) f = float(int(pick(20001)) - 10000) / 64;
    const uint32_t at = s.place(table.data(), 4 * table.size()), part = pick(4), further = form ? 0 : 5;
    usual(); s.set((form ? VERTEX_BLOCKS : PIXEL_BLOCKS) + 7 * 9, {at, uint32_t(4 * table.size() - 1)});
    std::vector<Drawer::In8> in; std::vector<Check> right;
    for (int k = 0; k < 256; k++) {
      const bool outside = k % 32 == 31;
      const uint32_t n = outside ? uint32_t(rnd()) | 1u << 20 : pick(200 - further);
      in.push_back({0, 0, F(n)}); right.push_back({0, outside ? 0 : table[4 * (n + further) + part], outside ? 1e30 : 0, false});
    }
    if (form) { Asm v; v.step(FETCH_); v.entry(9, 2, 2, 2); v.lookClause(); v.output(1, 60, 1, false); v.output(2, 0, 2, true, 0x688, 2); s.shader(SQ_PGM_START_VS, v.finish()); }
    d.row(form ? "a table in a vertex shader" : "a table in a pixel shader", in, right, [&](Asm& a) { if (form) return R(0, part); a.entry(9, 0, 2, 3, {0, 1, 2, 3}, further); a.lookClause(); return R(3, part); });
    if (form) { Asm v; v.step(FETCH_); v.output(1, 60, 1, false); v.output(2, 0, 2, true, 0x688, 2); s.shader(SQ_PGM_START_VS, v.finish()); }
  }

  // Points: of one size, and with a size that the vertex shader gives.
  for (int form = 0; form < 3; form++) {
    const uint32_t color = place += 0x800000, across = form == 0 ? 1 : form == 1 ? 5 : 3;
    clear(color, 0x820, 0, 0, 0, 0); s.run(); usual(); canvas(0, color, 0x820);
    std::vector<double> right(256, 0); std::vector<float> all;
    for (uint32_t x = 4; x < 250; x += 9) {
      const float value = float(x) / 256;
      for (float f : {(float(x) + .5f) / WIDTH * 2 - 1, 1 - .5f / float(s.height) * 2, .5f, 1.0f, value, 0.0f, 0.0f, 0.0f, 3.0f, 0.0f, 0.0f, 0.0f}) all.push_back(f);
      for (uint32_t k = x - across / 2; k <= x + across / 2; k++) right[k] = value;
    }
    Asm v; v.step(FETCH_); v.output(1, 60, 1, false); if (form == 2) v.output(1, 61, 3, false); v.output(2, 0, 2, true, 0x688, 2); s.shader(SQ_PGM_START_VS, v.finish());
    Asm a; a.output(0, 0, 0, true); s.shader(SQ_PGM_START_PS, a.finish());
    s.set(PA_SU_POINT_SIZE, {8u | 8 * across << 16}); if (form == 2) s.set(PA_SU_POINT_SIZE, {8 | 8 << 16}); s.set(PA_CL_VS_OUT_CNTL, {form == 2 ? 1u << 16 | 1u << 21 : 0u});
    s.set(VERTEX_BUFFERS, {s.place(all.data(), 4 * all.size()), uint32_t(4 * all.size() - 1), 48 << 11}); s.set(VGT_PRIMITIVE_TYPE, {1});
    for (uint32_t w : {header(NUM_INSTANCES, 1), 1u, header(DRAW_INDEX_AUTO, 1), uint32_t(all.size() / 12)}) s.list.push_back(w);
    s.now = "points"; s.run();
    s.set(VGT_PRIMITIVE_TYPE, {4}); s.set(PA_CL_VS_OUT_CNTL, {0});
    Asm back; back.step(FETCH_); back.output(1, 60, 1, false); back.output(2, 0, 2, true, 0x688, 2); s.shader(SQ_PGM_START_VS, back.finish());
    see("points, form " + std::to_string(form), color, 0x820, 0, right, .001);
  }

  // The stencil: many draws with rules by chance, for both sides of triangles.
  {
    const uint32_t color = place += 0x800000, z = place += 0x800000;
    clear(color, 0x1A, 0, z, .5f, 0x5A); s.run(); usual();
    std::vector<uint8_t> stencil(256, 0x5A); std::vector<double> seen(256, 0);
    canvas(0, color, 0x1A); depth(z);
    int passed = 0, stopped = 0;
    for (int n = 0; n < 160; n++) {
      const uint32_t left = pick(180), width = 20 + pick(56), one = uint32_t(rnd()) & 0xFFFFFF, two = uint32_t(rnd()) & 0xFFFFFF, rules = uint32_t(rnd());
      const bool hasBack = pick(2), clockwise = pick(2), nearer = pick(2);  // our squares go around against the clock
      const uint32_t control = (rules & 0xFFFFFF00) | 1 | 2 | 1 << 4 | (hasBack ? 0x80u : 0);
      s.set(DB_DEPTH_CONTROL, {control}); s.set(DB_STENCILREFMASK, {one, two}); s.set(PA_SU_SC_MODE_CNTL, {clockwise ? 4u : 0u});
      s.set(PA_SC_GENERIC_SCISSOR_TL, {left, (left + width) | s.height << 16}); s.set(PA_CL_VPORT_XSCALE + 4, {B(nearer ? .5f : 1.5f), B(0)});  // depth .25 or .75 against .5
      const float value = float(n + 1) / 200;
      const uint32_t how = clockwise && hasBack ? rules >> 20 : rules >> 8, with = clockwise && hasBack ? two : one, ref = with & 0xFF, mask = with >> 8 & 0xFF, writes = with >> 16 & 0xFF;
      for (uint32_t x = left; x < left + width; x++) {
        const uint32_t was = stencil[x], a = ref & mask, b = was & mask;
        const bool rule[8] = {false, a < b, a == b, a <= b, a > b, a != b, a >= b, true}, fits = rule[how & 7], good = fits && nearer;
        const uint32_t what = !fits ? how >> 3 & 7 : nearer ? how >> 6 & 7 : how >> 9 & 7;
        const uint32_t to[8] = {was, 0, ref, std::min(255u, was + 1), was ? was - 1 : 0, ~was, was + 1, was - 1};
        stencil[x] = uint8_t((was & ~writes) | (to[what] & writes));
        if (good) seen[x] = value, passed++; else stopped++;
      }
      Asm a; a.output(0, 0, 0, true);
      s.now = "the stencil"; s.row(0, a.finish(), std::vector<Drawer::In8>(256, {value, value, value, value}));
    }
    CHECK(passed > 1000 && stopped > 1000);
    see("the stencil", color, 0x1A, 0, seen, .003);
  }
  d.judge();
  printf("%zu rows of 256 points: %d answers, %d wrong\n", d.done.size(), g_checks, g_failed);
  return g_failed ? 1 : 0;
}

int main(int argc, char** argv) {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "layouts") { const int a = tiles(); return layouts() | a; }
  if (what == "draw") { const int all = drawAll(argc > 2); exit(targets(argc > 2) | all); }
  return 2;
}
