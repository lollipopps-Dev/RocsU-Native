#include "gpu.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "../../core/ppc/state.h"
#include "../../core/translator/sha256.h"
#include "registers.h"

namespace rocsu::gfx {

static float asFloat(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static std::string hex(uint32_t v) { char b[16]; snprintf(b, sizeof b, "%X", v); return b; }
static std::string notYet(const std::string& what) { return "this program cannot draw yet: " + what; }
static std::string sha(const void* p, size_t n) {
  uint8_t h[32]; char s[65];
  sha256(static_cast<const uint8_t*>(p), n, h);
  for (int k = 0; k < 32; k++) snprintf(s + 2 * k, 3, "%02x", h[k]);
  return s;
}

Pixels colorPixels(uint32_t f) { return f == 0x1A ? Pixels::Rgba8 : f == 0x41A ? Pixels::Rgba8Srgb : Pixels::None; }
Pixels depthPixels(uint32_t f) { return f == 0x5 ? Pixels::Depth16 : f == 0x11 ? Pixels::Depth24Stencil8 : f == 0x80E ? Pixels::Depth32 : f == 0x81C ? Pixels::Depth32Stencil8 : Pixels::None; }
const char* name(Pixels p) {
  switch (p) {
    case Pixels::None: return "none"; case Pixels::Rgba8: return "rgba8"; case Pixels::Rgba8Srgb: return "rgba8-srgb"; case Pixels::Depth16: return "d16";
    case Pixels::Depth24Stencil8: return "d24s8"; case Pixels::Depth32: return "d32"; case Pixels::Depth32Stencil8: return "d32s8";
  }
  return "?";
}

Target Gpu::color(int n) const {
  const uint32_t info = regs_[CB_COLOR0_INFO + n], size = regs_[OUR_COLOR0_EXTENT + n], number = info >> 12 & 7;
  Target t{regs_[CB_COLOR0_BASE + n], (size & 0xFFFF) + 1, (size >> 16) + 1, Pixels::None};
  if ((info >> 2 & 0x3F) == 0x1A) t.pixels = number == 0 ? Pixels::Rgba8 : number == 6 ? Pixels::Rgba8Srgb : Pixels::None;
  return t;
}
Target Gpu::depth() const {
  const uint32_t size = regs_[OUR_DEPTH_EXTENT];
  Target t{regs_[DB_DEPTH_BASE], (size & 0xFFFF) + 1, (size >> 16) + 1, Pixels::None};
  switch (regs_[DB_DEPTH_INFO] & 7) {
    case 1: t.pixels = Pixels::Depth16; break;
    case 3: t.pixels = Pixels::Depth24Stencil8; break;
    case 6: t.pixels = Pixels::Depth32; break;
    case 7: t.pixels = Pixels::Depth32Stencil8; break;
  }
  return t;
}

std::string Gpu::run(const uint32_t* p, size_t left, int depth) {
  if (!depth) batch_++;
  if (depth > 8) return "display lists call each other without an end";
  while (left) {
    if (*p == FILLER) { p++; left--; continue; }
    if (*p >> 30 != 3) return "damaged graphics command " + hex(*p);
    const uint32_t command = *p >> 8 & 0xFF, n = (*p >> 16 & 0x3FFF) + 1;
    if (n >= left) return "a graphics command is cut off";
    const uint32_t* a = p + 1;
    p += n + 1; left -= n + 1;
    uint32_t base = 0;
    size_t need = 1;
    switch (command) {
      case DRAW_INDEX_2: need = 4; break;
      case DRAW_INDEX_AUTO: break;
      case INDIRECT_BUFFER: need = 3; break;
      case OUR_SHOW: need = 5; break;
      case OUR_CLEAR: need = 15; break;
    }
    if (n < need) return "a graphics command is too short";
    std::string e;
    switch (command) {
      case SET_CONFIG_REG: base = CONFIG_BASE; break;
      case SET_CONTEXT_REG: base = CONTEXT_BASE; break;
      case SET_ALU_CONST: base = ALU_BASE; break;
      case SET_RESOURCE: base = RESOURCE_BASE; break;
      case SET_SAMPLER: base = SAMPLER_BASE; break;
      case SET_CTL_CONST: base = CTL_BASE; break;
      case INDEX_TYPE: indexType_ = a[0]; break;
      case NUM_INSTANCES: instances_ = a[0]; break;
      case DRAW_INDEX_2: e = draw(a[3], true, a[1]); break;
      case DRAW_INDEX_AUTO: e = draw(a[0], false, 0); break;
      case INDIRECT_BUFFER: {
        if (a[2] > 1 << 22 || a[0] + uint64_t(a[2]) * 4 > 1ull << 32) return "a display list is too large";
        std::vector<uint32_t> list(a[2]);
        for (uint32_t k = 0; k < a[2]; k++) list[k] = rd32(mem_, a[0] + 4 * k);
        e = run(list.data(), list.size(), depth + 1);
        break;
      }
      case OUR_SWAP:
        e = renderer_.swap();
        swaps_++;
        std::erase_if(textures_, [&](const auto& t) { const bool old = t.second.usedAt + 120 < swaps_; if (old && t.second.texture) renderer_.forget(t.second.texture->id); return old; });  // not used for two seconds
        break;
      case OUR_SHOW: {
        const Target t{a[0], a[1], a[2], Pixels(a[3])};
        if (a[4] & ~5u) return notYet("a scan target of number " + hex(a[4]));
        if (a[4] & 1) e = renderer_.show(t, false, tvWidth, tvHeight);
        if (e.empty() && a[4] & 4) e = renderer_.show(t, true, 854, 480);
        break;
      }
      case OUR_CLEAR: {
        const Target color{a[1], a[2], a[3], Pixels(a[4])}, depthTarget{a[5], a[6], a[7], Pixels(a[8])};
        const float rgba[4] = {asFloat(a[9]), asFloat(a[10]), asFloat(a[11]), asFloat(a[12])}, z = asFloat(a[13]);
        e = renderer_.clear(color, a[0] & 1 ? rgba : nullptr, depthTarget, a[0] & 2 ? &z : nullptr, a[0] & 4 ? &a[14] : nullptr);
        if (a[0] & 1) drawnOn(color);
        if (a[0] & 6) drawnOn(depthTarget);
        break;
      }
      default: return notYet("graphics command " + hex(command));
    }
    if (!e.empty()) return e;
    if (!base) continue;
    if (base + uint64_t(a[0]) + n - 1 > regs_.size()) return "a graphics register that does not exist";
    std::copy(a + 1, a + n, regs_.begin() + base + a[0]);
  }
  return "";
}

// The program for reading vertices ("fetch shader") says where each input comes from. We read it and do the work ourselves.
std::string Gpu::readFetchShader(VertexState& state, std::vector<Input>& inputs) {
  const uint32_t code = regs_[SQ_PGM_START_FS] << 8, size = regs_[SQ_PGM_START_FS + 1] << 3;
  if (!code || size < 8 || size > 4096 || uint64_t(code) + size > 1ull << 32) return "a draw without a description of its vertices";
  auto word = [&](uint32_t at) { uint32_t v = 0; if (at + 4 <= size) memcpy(&v, mem_ + code + at, 4); return v; };  // these programs are little-endian
  for (uint32_t cf = 0;; cf += 8) {
    if (cf + 8 > size) return "the description of the vertices has no end";
    const uint32_t kind = word(cf + 4) >> 23 & 0x7F, at = word(cf) * 8;
    if (kind == 0x14) return "";  // return
    if (kind != 2 && kind != 3) return notYet("a fetch shader with step " + hex(kind));
    for (uint32_t k = 0; k <= ((word(cf + 4) >> 10 & 7) | (word(cf + 4) >> 16 & 8)); k++) {
      const uint32_t w0 = word(at + 16 * k), w1 = word(at + 16 * k + 4), w2 = word(at + 16 * k + 8);
      if ((w0 & 31) != 1) return notYet("a fetch shader with instruction " + hex(w0 & 31));
      Input in{};
      const uint32_t type = w0 >> 5 & 3, step = w0 >> 24 & 3, location = w1 & 0xFF, format = w1 >> 22 & 0x3F, numbers = w1 >> 28 & 3, isSigned = w1 >> 30 & 1;
      if (type > 1 || (type == 0) != (step == 0)) return notYet("vertices that are counted in another way");
      if (type) in.every = step == 3 ? 1 : std::max(1u, regs_[VGT_INSTANCE_STEP_RATE_0 + step - 1]);  // the same data for this many instances
      uint32_t slot = 0;
      while (slot < 32 && regs_[SQ_VTX_SEMANTIC_0 + slot] != location) slot++;
      if (slot == 32) continue;  // the shader does not use it
      VertexInput& v = state.inputs[slot];
      if (v.kind) continue;
      Attribute& a = in.to;
      switch (format) {
        case 0x01: a.bits = 8; a.parts = 1; break;   case 0x07: a.bits = 8; a.parts = 2; break;   case 0x1A: a.bits = 8; a.parts = 4; break;
        case 0x05: a.bits = 16; a.parts = 1; break;  case 0x0F: a.bits = 16; a.parts = 2; break;  case 0x1F: a.bits = 16; a.parts = 4; break;
        case 0x06: a.bits = 16; a.parts = 1; a.kind = Attribute::Float; break; case 0x10: a.bits = 16; a.parts = 2; a.kind = Attribute::Float; break; case 0x20: a.bits = 16; a.parts = 4; a.kind = Attribute::Float; break;
        case 0x0D: a.bits = 32; a.parts = 1; break;  case 0x1D: a.bits = 32; a.parts = 2; break;  case 0x2F: a.bits = 32; a.parts = 3; break;  case 0x22: a.bits = 32; a.parts = 4; break;
        case 0x0E: a.bits = 32; a.parts = 1; a.kind = Attribute::Float; break; case 0x1E: a.bits = 32; a.parts = 2; a.kind = Attribute::Float; break;
        case 0x30: a.bits = 32; a.parts = 3; a.kind = Attribute::Float; break; case 0x23: a.bits = 32; a.parts = 4; a.kind = Attribute::Float; break;
        case 0x19: a.bits = 10; a.parts = 4; break;
      }
      if (!a.parts || numbers == 3 || (a.bits == 32 && a.kind != Attribute::Float && numbers == 0)) return notYet("vertex format " + hex(format) + "/" + hex(numbers));
      if (a.bits == 10) {
        v.kind = VertexInput::Packed + (numbers == 1 ? (isSigned ? VertexInput::Sint : VertexInput::Uint) : numbers == 2 ? (isSigned ? VertexInput::SintToFloat : VertexInput::UintToFloat) : isSigned ? PACKED_SIGNED_ONE - VertexInput::Packed : VertexInput::Float);
        a.bits = 32; a.parts = 1; a.kind = Attribute::Uint;
        in.bytes = 4;
      } else {
        in.bytes = a.bits / 8 * a.parts;
        if (a.kind == Attribute::Float || numbers == 0) v.kind = VertexInput::Float;
        else if (numbers == 1) v.kind = isSigned ? VertexInput::Sint : VertexInput::Uint;
        else v.kind = isSigned ? VertexInput::SintToFloat : VertexInput::UintToFloat;
        if (a.kind != Attribute::Float) a.kind = numbers == 0 ? (isSigned ? Attribute::Snorm : Attribute::Unorm) : isSigned ? Attribute::Sint : Attribute::Uint;
      }
      const uint32_t parts = format == 0x19 ? 4 : a.parts;
      for (uint32_t c = 0; c < 4; c++) {
        const uint32_t from = w1 >> (9 + 3 * c) & 7;
        if (from == 6) return "a part of a vertex that does not exist";
        v.order[c] = from < 4 && from >= parts ? (from == 3 ? 5 : 4) : from;  // missing parts are 0, 0, 1
      }
      a.slot = slot;
      a.perInstance = type;
      in.offset = w2 & 0xFFFF;
      in.swap = w2 >> 16 & 3;
      const uint32_t buffer = (w0 >> 8 & 0xFF) - 0xA0;
      if (buffer > 15) return "a vertex buffer that does not exist";
      const uint32_t* r = &regs_[VERTEX_BUFFERS + 7 * buffer];
      in.buffer = r[0]; in.size = r[1] + 1; in.stride = r[2] >> 11 & 0xFFFF;
      inputs.push_back(in);
    }
  }
}
void Gpu::collect(Draw& d, const std::vector<Input>& inputs, uint32_t lowest, uint32_t number) {
  for (const Input& in : inputs) {
    uint32_t& stride = in.to.perInstance ? d.instanceStride : d.stride;
    d.attributes.push_back(in.to);
    d.attributes.back().offset = stride;
    stride += (in.bytes + 3) & ~3u;
  }
  d.vertices.assign(size_t(d.stride) * number, 0);
  d.perInstance.assign(size_t(d.instanceStride) * d.instances, 0);
  for (size_t n = 0; n < inputs.size(); n++) {
    const Input& in = inputs[n];
    const Attribute& a = d.attributes[n];
    const uint32_t unit = in.swap == 1 ? 2 : in.swap == 2 ? 4 : 1, stride = a.perInstance ? d.instanceStride : d.stride;
    std::vector<uint8_t>& all = a.perInstance ? d.perInstance : d.vertices;
    for (uint32_t v = 0, count = a.perInstance ? d.instances : number; v < count; v++) {
      const uint64_t from = uint64_t(a.perInstance ? v / in.every : lowest + v) * in.stride + in.offset;
      if (from + in.bytes > in.size || in.buffer + from + in.bytes > 1ull << 32) continue;  // outside of the buffer: zero
      uint8_t* to = &all[size_t(v) * stride + a.offset];
      memcpy(to, mem_ + in.buffer + from, in.bytes);
      for (uint32_t k = 0; k + unit <= in.bytes; k += unit) std::reverse(to + k, to + k + unit);
    }
  }
}

std::string Gpu::shader(uint32_t start, const char* kind, VertexState* vertex, PixelState* pixel, const Shader*& out) {
  const uint32_t at = regs_[start] << 8, size = regs_[start + 1] << 3;
  if (!at || !size || size > 1 << 20 || uint64_t(at) + size > 1ull << 32) return std::string("a draw without a ") + kind + " shader";
  Program*& p = places_[uint64_t(at) << 32 | size];
  if (!p || memcmp(p->code.data(), mem_ + at, size)) {
    const std::string print = sha(mem_ + at, size);
    p = &programs_[print];
    if (p->code.empty()) p->code.assign(mem_ + at, mem_ + at + size), p->name = print.substr(0, 16), p->textures = texturesOf(p->code.data(), size);
  }
  // The translation depends on what kind of texture the program has set, but only for those that this shader reads.
  for (uint32_t n = 0; n < TEXTURES; n++) {
    if (!(p->textures >> n & 1)) continue;
    TextureInfo info;
    if (std::string e = readTextureRegisters(&regs_[(vertex ? VERTEX_TEXTURES : PIXEL_TEXTURES) + 7 * n], info); !e.empty()) return e;
    (vertex ? vertex->textures : pixel->textures)[n] = info.kind();
  }
  std::string key(vertex ? "v" : "p");
  if (vertex) key.append(reinterpret_cast<const char*>(vertex), sizeof *vertex); else key.append(reinterpret_cast<const char*>(pixel), sizeof *pixel);
  std::unique_ptr<Shader>& s = p->forms[key];
  if (!s) {
    s = std::make_unique<Shader>();
    s->name = p->name;
    if (std::string e = vertex ? translateVertexShader(p->code.data(), size, *vertex, *s) : translatePixelShader(p->code.data(), size, *pixel, *s); !e.empty()) { s.reset(); return e + ". It is the " + kind + " shader " + p->name; }
  }
  out = s.get();
  return "";
}

// A quick fingerprint of memory, only to see whether it changed.
uint64_t Gpu::printOf(uint32_t address, uint32_t bytes) {
  uint64_t h[4] = {1, 2, 3, 4};
  const uint8_t* p = mem_ + address;
  auto mix = [](uint64_t& to, uint64_t v) { to = (to ^ v) * 0x9E3779B97F4A7C15ull; to ^= to >> 29; };
  uint32_t k = 0;
  for (; k + 32 <= bytes; k += 32) for (int n = 0; n < 4; n++) { uint64_t v; memcpy(&v, p + k + 8 * n, 8); mix(h[n], v); }
  for (; k < bytes; k++) mix(h[0], p[k]);
  mix(h[0], h[1]); mix(h[2], h[3]); mix(h[0], h[2]);
  return h[0];
}
static uint32_t bytesOf(const Target& t) { return uint32_t(std::min<uint64_t>(uint64_t(t.width) * t.height * (t.pixels == Pixels::Depth16 ? 2 : t.pixels == Pixels::Depth32Stencil8 ? 8 : 4), (1ull << 32) - t.address)); }
void Gpu::drawnOn(const Target& t) {
  Drawn& d = drawn_[t.address];
  if (d.target == t && d.lookedAt == batch_) return;
  const uint64_t print = printOf(t.address, bytesOf(t));
  d = {t, print, batch_};
}
// Did the program draw the picture that it wants to read now?
const Target* Gpu::drawnAt(const TextureInfo& i, std::string& error) {
  for (auto it = drawn_.lower_bound(i.address > 1u << 26 ? i.address - (1u << 26) : 0); it != drawn_.end() && it->first < uint64_t(i.address) + i.bytes;) {
    Drawn& d = it->second;
    if (uint64_t(it->first) + bytesOf(d.target) <= i.address) { ++it; continue; }
    if (d.lookedAt != batch_) {
      if (printOf(it->first, bytesOf(d.target)) != d.print) { it = drawn_.erase(it); continue; }  // something else is there now
      d.lookedAt = batch_;
    }
    const Target& t = d.target;
    const bool color = t.pixels == Pixels::Rgba8 || t.pixels == Pixels::Rgba8Srgb;
    const bool fits = color ? i.format == 0x1A && (i.numbers == Form::Unorm || i.numbers == Form::Srgb) : i.format == (t.pixels == Pixels::Depth16 ? 5u : t.pixels == Pixels::Depth24Stencil8 ? 0x11u : t.pixels == Pixels::Depth32 ? 0xEu : 0x1Cu) && i.numbers != Form::Uint && i.numbers != Form::Snorm;
    if (t.address != i.address || t.width != i.width || t.height != i.height || i.shape != TextureKind::Flat || i.firstLevel || !fits) error = notYet("reading a picture of " + std::to_string(t.width) + "x" + std::to_string(t.height) + " " + name(t.pixels) + " that it drew as a texture of " + std::to_string(i.width) + "x" + std::to_string(i.height) + ", format " + hex(i.format));
    else if (i.levels > 1) error = notYet("reading the smaller sizes of a picture that it drew");
    return &t;
  }
  return nullptr;
}

std::string Gpu::texture(uint32_t stage, const Sampling& s, TextureUse& use) {
  const uint32_t* r = &regs_[(stage ? PIXEL_TEXTURES : VERTEX_TEXTURES) + 7 * s.texture];
  TextureInfo info;
  if (std::string e = readTextureRegisters(r, info); !e.empty()) return e;
  use.order = info.order;
  use.compares = s.compares;
  if (s.sampler != NO_SAMPLER) {
    float border[4];
    for (int k = 0; k < 4; k++) border[k] = asFloat(regs_[(stage ? PIXEL_BORDER_COLORS : VERTEX_BORDER_COLORS) + 4 * s.sampler + k]);
    if (std::string e = readSamplerRegisters(&regs_[(stage ? PIXEL_SAMPLERS : VERTEX_SAMPLERS) + 3 * s.sampler], border, s.compares, use.sampler); !e.empty()) return e;
  } else use.sampler.levels = 1, use.sampler.highest = 16;
  std::string error;
  if (const Target* t = drawnAt(info, error)) { use.drawn = *t; use.srgb = info.numbers == Form::Srgb; return error; }
  Kept& k = textures_[{r[0], r[1], r[2], r[3], r[4] & 0xF000FFFF, r[5] & 0x3FFFFFFF, s.compares, 0}];
  k.usedAt = swaps_;
  if (k.lookedAt != batch_ || !k.texture) {
    k.lookedAt = batch_;
    const uint64_t print = printOf(info.address, info.bytes), smaller = printOf(info.smaller, info.smallerBytes);
    if (!k.texture || print != k.print || smaller != k.smallerPrint) {
      if (k.texture) renderer_.forget(k.texture->id);
      k.texture = std::make_unique<Texture>();
      k.texture->id = nextTexture_++;
      k.print = print; k.smallerPrint = smaller;
      if (std::string e = loadTexture(mem_, info, s.compares, *k.texture); !e.empty()) { k.texture.reset(); return e; }
    }
  }
  use.texture = k.texture.get();
  return "";
}

std::string Gpu::shaders(Draw& d, VertexState& state) {
  static_assert(sizeof(VertexState) == 32 * 5 + 36 && sizeof(PixelInput) == 5 && sizeof(PixelState) == 1 + 32 * 5 + 8 + 4 + 36, "they are compared byte by byte");
  const uint32_t outside = regs_[PA_CL_VS_OUT_CNTL], z = regs_[DB_SHADER_CONTROL], in0 = regs_[SPI_PS_IN_CONTROL_0], in1 = regs_[SPI_PS_IN_CONTROL_1], alpha = regs_[SX_ALPHA_TEST_CONTROL];
  if (regs_[PA_CL_VTE_CNTL] != 0x43F) return notYet("positions that are already points of the screen");
  if (outside & 0xFFFF) return notYet("planes that cut off a drawing");
  if (outside & 7 << 18) return notYet("vertices that choose their picture");
  if (z & 0x102) return notYet("a stencil value for every point");
  if (in0 >> 15 & 15) return notYet("points with a place inside of them");
  if (std::string e = shader(SQ_PGM_START_VS, "vertex", &state, nullptr, d.vertexShader); !e.empty()) return e;

  PixelState p;
  p.inputs = std::min(32u, in0 & 0x3F);
  const uint32_t given = (regs_[SPI_VS_OUT_CONFIG] >> 1 & 31) + 1;
  for (uint32_t n = 0; n < p.inputs; n++) {
    const uint32_t c = regs_[SPI_PS_INPUT_CNTL_0 + n];
    PixelInput& in = p.input[n];
    in.otherwise = c >> 8 & 3;
    for (uint32_t k = 0; k < given && in.from == PixelInput::Nothing; k++) if ((regs_[SPI_VS_OUT_ID_0 + k / 4] >> 8 * (k & 3) & 0xFF) == (c & 0xFF) && d.vertexShader->outputs >> k & 1) in.from = uint8_t(k);
    if (in.from != PixelInput::Nothing) in.flat = c >> 10 & 1, in.linear = c >> 12 & 1, in.centroid = c >> 11 & 1, in.otherwise = 0;
  }
  if (in0 & 1 << 8) {
    const uint32_t n = in0 >> 10 & 31;
    p.inputs = std::max<uint8_t>(p.inputs, uint8_t(n + 1));
    p.input[n] = {PixelInput::Position};
  }
  if (in1 & 1 << 8) p.face = in1 >> 11 & 1 ? 2 : 1, p.facePart = in1 >> 9 & 3, p.faceRegister = in1 >> 12 & 31;
  p.color.fill(0xFF);  // the first color of the shader goes to the first picture that takes one, and so on
  for (uint32_t n = 0, next = 0; n < 8; n++) if (regs_[CB_SHADER_MASK] >> 4 * n & 15) p.color[next++] = n ? 0xFF : 0;  // there is only one picture so far
  if (alpha & 8) p.alphaTest = alpha & 7, d.alphaReference = asFloat(regs_[SX_ALPHA_REF]);
  if (std::string e = shader(SQ_PGM_START_PS, "pixel", nullptr, &p, d.pixelShader); !e.empty()) return e;

  for (uint32_t stage = 0; stage < 2; stage++) {
    const Shader& s = stage ? *d.pixelShader : *d.vertexShader;
    if (s.registers) d.uniforms.push_back({stage, REGISTER_BINDING, reinterpret_cast<const uint8_t*>(&regs_[stage ? PIXEL_CONSTANTS_START : VERTEX_CONSTANTS_START]), 16 * s.registers});
    for (uint32_t n = 0; n < 16; n++) {
      if (!(s.blocks >> n & 1)) continue;
      const uint32_t* r = &regs_[(stage ? PIXEL_BLOCKS : VERTEX_BLOCKS) + 7 * n];
      const uint32_t size = std::min(r[1], 0xFFFFu) + 1;
      if (!r[0]) return "a shader needs uniform block " + std::to_string(n) + ", but the program did not set it";
      if (uint64_t(r[0]) + size > 1ull << 32) return "a uniform block outside of the memory";
      d.uniforms.push_back({stage, n, mem_ + r[0], size});  // the program has already put these numbers in the chip's byte order
    }
    for (uint32_t n = 0; n < s.samplings.size(); n++) {
      TextureUse use;
      use.stage = stage; use.binding = TEXTURE_BINDING + n;
      if (std::string e = texture(stage, s.samplings[n], use); !e.empty()) return e + ". It is for the " + (stage ? "pixel" : "vertex") + " shader " + s.name;
      d.textures.push_back(use);
    }
  }
  return "";
}

std::string Gpu::draw(uint32_t count, bool indexed, uint32_t indices) {
  if (!count || !instances_) return "";
  if (count > 1 << 24) return "a draw with too many vertices";
  Draw d{};
  const uint32_t clip = regs_[PA_CL_CLIP_CNTL], mode = regs_[PA_SU_SC_MODE_CNTL], z = regs_[DB_DEPTH_CONTROL], control = regs_[CB_COLOR_CONTROL], mask = regs_[CB_TARGET_MASK];
  // Say no to everything that would change the picture and that we do not do yet.
  if (z & 1) return notYet("stencil test");
  if ((control >> 16 & 0xFF) != 0xCC) return notYet("logic operation " + hex(control >> 16 & 0xFF));
  if (mode & 0x3800) return notYet("polygon offset");
  if (mode >> 3 & 3) return notYet("polygons drawn as lines or points");
  if (clip & 1 << 22) return notYet("drawing with the rasterizer switched off");
  if (clip & 3 << 26) return notYet("drawing without a depth limit");
  if (regs_[VGT_GS_MODE] & 3) return notYet("geometry shaders");
  for (int n = 1; n < 8; n++) if ((mask >> 4 * n & 15) && regs_[CB_COLOR0_BASE + n] && regs_[CB_COLOR0_INFO + n]) return notYet("more than one color buffer at a time");
  d.primitive = regs_[VGT_PRIMITIVE_TYPE];
  if (d.primitive != 4 && d.primitive != 6) return notYet("primitive type " + std::to_string(d.primitive));

  VertexState state;
  std::vector<Input> inputs;
  if (regs_[SQ_PGM_START_FS]) if (std::string e = readFetchShader(state, inputs); !e.empty()) return e;
  if (std::string e = shaders(d, state); !e.empty()) return e;
  if (d.vertexShader->readsVertices && !regs_[SQ_PGM_START_FS]) return "a draw without a description of its vertices";
  if (!d.vertexShader->readsVertices) inputs.clear();

  d.color = color(0);
  if (!d.color.address) return notYet("a draw without a color buffer");
  if (d.color.pixels == Pixels::None) return notYet("a color buffer of format " + hex(regs_[CB_COLOR0_INFO] >> 2 & 0x3F));
  d.depth = depth();
  if (!d.depth.address) d.depth = {};
  if (d.depth.address && d.depth.pixels == Pixels::None) return notYet("a depth buffer of format " + hex(regs_[DB_DEPTH_INFO] & 7));
  d.count = count;
  d.instances = instances_;

  const uint32_t first = regs_[BASE_VERTEX];
  uint32_t lowest = 0, number = count;
  if (indexed) {
    const bool wide = indexType_ == 9;
    if (!wide && indexType_ != 4) return notYet("index type " + hex(indexType_));
    if (uint64_t(indices) + uint64_t(count) * (wide ? 4 : 2) > 1ull << 32) return "indices outside of the memory";
    d.indices.resize(count);
    uint32_t highest = 0;
    lowest = ~0u;
    for (uint32_t k = 0; k < count; k++) {
      const uint32_t i = d.indices[k] = wide ? rd32(mem_, indices + 4 * k) : rd16(mem_, indices + 2 * k);
      if (d.primitive == 6 && i == (wide ? ~0u : 0xFFFFu)) return notYet("strips that are cut by an index");
      lowest = std::min(lowest, i); highest = std::max(highest, i);
    }
    number = highest - lowest + 1;
    if (number > 1 << 24 || !number) return "indices that are too far apart";
    for (uint32_t& i : d.indices) i -= lowest;
  }
  d.firstVertex = first + lowest;
  collect(d, inputs, d.firstVertex, number);

  const float xs = asFloat(regs_[PA_CL_VPORT_XSCALE]), xo = asFloat(regs_[PA_CL_VPORT_XSCALE + 1]), ys = asFloat(regs_[PA_CL_VPORT_XSCALE + 2]), yo = asFloat(regs_[PA_CL_VPORT_XSCALE + 3]),
              zs = asFloat(regs_[PA_CL_VPORT_XSCALE + 4]), zo = asFloat(regs_[PA_CL_VPORT_XSCALE + 5]);
  d.halfZ = clip & 1 << 19;
  d.viewport = {xo - xs, yo - ys, 2 * xs, 2 * ys, d.halfZ ? zo : zo - zs, zo + zs};
  if (!(xs > 0) || ys == 0) return "";  // nothing can be seen
  const uint32_t tl = regs_[PA_SC_GENERIC_SCISSOR_TL], br = regs_[PA_SC_GENERIC_SCISSOR_BR];
  const int32_t left = tl & 0x7FFF, top = tl >> 16 & 0x7FFF, right = std::min<int32_t>(br & 0x7FFF, d.color.width), bottom = std::min<int32_t>(br >> 16 & 0x7FFF, d.color.height);
  if (right <= left || bottom <= top) return "";
  d.scissor = {left, top, right - left, bottom - top};

  d.channels = (control >> 4 & 7) == 1 ? 0 : mask & 15;
  d.blend = control >> 8 & 1;
  d.blendControl = regs_[CB_BLEND0_CONTROL];
  for (int k = 0; k < 4; k++) d.blendColor[k] = asFloat(regs_[CB_BLEND_RED + k]);
  if (d.depth.address) { d.depthTest = z & 2; d.depthWrite = d.depthTest && z & 4; d.depthCompare = z >> 4 & 7; }
  d.cullFront = mode & 1; d.cullBack = mode & 2; d.clockwise = mode & 4;
  for (const TextureUse& u : d.textures) if (!u.texture && (u.drawn.address == d.color.address || u.drawn.address == d.depth.address)) return notYet("reading the picture that it is drawing on");
  if (std::string e = renderer_.draw(d); !e.empty()) return e;
  drawnOn(d.color);
  if (d.depth.address) drawnOn(d.depth);
  return "";
}

namespace {
class Recorder : public Renderer {
 public:
  explicit Recorder(std::function<void(const std::string&)> line) : line_(std::move(line)) {}
  std::string clear(const Target& c, const float* rgba, const Target& z, const float* depth, const uint32_t* stencil) override {
    std::string s = "clear";
    if (rgba) s += " " + text(c) + " to" + numbers(rgba, 4);
    if (depth || stencil) s += " " + text(z);
    if (depth) s += " depth" + numbers(depth, 1);
    if (stencil) s += " stencil " + std::to_string(*stencil);
    line_(s);
    return "";
  }
  std::string draw(const Draw& d) override {
    std::string s = std::string("draw ") + d.vertexShader->name + " " + d.pixelShader->name + " primitive " + std::to_string(d.primitive) + " count " + std::to_string(d.count) + " x" + std::to_string(d.instances) + " on " + text(d.color);
    if (d.depth.address) s += " with " + text(d.depth);
    s += "\n  vertices " + sha(d.vertices.data(), d.vertices.size()).substr(0, 16) + " size " + std::to_string(d.stride) + ":";
    for (const Attribute& a : d.attributes) s += " " + std::to_string(a.slot) + "/" + std::to_string(a.offset) + "/" + std::to_string(a.bits) + "x" + std::to_string(a.parts) + "bBuif"[a.kind] + (a.perInstance ? "*" : "");
    if (d.instanceStride) s += ", for each instance " + sha(d.perInstance.data(), d.perInstance.size()).substr(0, 16) + " size " + std::to_string(d.instanceStride);
    if (!d.uniforms.empty()) s += "\n  uniforms";
    for (const Uniform& u : d.uniforms) s += std::string(u.stage ? " p" : " v") + std::to_string(u.binding) + "/" + std::to_string(u.size) + "/" + sha(u.data, u.size).substr(0, 16);
    for (const TextureUse& u : d.textures) {
      const Sampler& a = u.sampler;
      s += std::string("\n  texture ") + (u.stage ? "p" : "v") + std::to_string(u.binding - TEXTURE_BINDING) + " ";
      if (u.texture) s += std::to_string(u.texture->shape) + " " + std::to_string(u.texture->width) + "x" + std::to_string(u.texture->height) + "x" + std::to_string(u.texture->depth * u.texture->layers) + " in " + std::to_string(u.texture->levels.size()) + " sizes, format " + std::to_string(int(u.texture->points)) + "/" + std::to_string(int(u.texture->numbers)) + " " + sha(u.texture->bytes.data(), u.texture->bytes.size()).substr(0, 16);
      else s += "drawn " + text(u.drawn) + (u.srgb ? " as srgb" : "");
      s += ", order " + std::to_string(u.order[0]) + std::to_string(u.order[1]) + std::to_string(u.order[2]) + std::to_string(u.order[3]) + ", outside " + std::to_string(a.outside[0]) + std::to_string(a.outside[1]) + std::to_string(a.outside[2]) + "/" + std::to_string(a.border)
         + ", mixed " + std::to_string(a.larger) + std::to_string(a.smaller) + std::to_string(a.levels) + std::to_string(a.slanted) + (a.compares ? ", compares " + std::to_string(a.compare) : "") + numbers(&a.lowest, 3);
    }
    if (!d.indices.empty()) { s += ", indices"; for (size_t k = 0; k < std::min<size_t>(12, d.indices.size()); k++) s += " " + std::to_string(d.indices[k]); }
    s += "\n  viewport" + numbers(d.viewport.data(), 6) + (d.halfZ ? " halfZ" : "") + ", scissor";
    for (int32_t v : d.scissor) s += " " + std::to_string(v);
    s += "\n  channels " + std::to_string(d.channels) + ", blend " + (d.blend ? hex(d.blendControl) + numbers(d.blendColor.data(), 4) : "off") + ", depth " + (d.depthTest ? "test " + std::to_string(d.depthCompare) : "off")
       + (d.depthWrite ? " write" : "") + ", cull" + (d.cullFront ? " front" : "") + (d.cullBack ? " back" : "") + (d.clockwise ? ", clockwise is front" : "");
    line_(s);
    return "";
  }
  std::string show(const Target& c, bool gamepad, uint32_t w, uint32_t h) override { line_("show " + text(c) + (gamepad ? " on the GamePad " : " on the TV ") + std::to_string(w) + "x" + std::to_string(h)); return ""; }
  void forget(uint64_t) override {}
  std::string swap() override { line_("swap"); return ""; }
  std::string finish() override { return ""; }

 private:
  static std::string numbers(const float* v, int n) { std::string s; for (int k = 0; k < n; k++) { char b[32]; snprintf(b, sizeof b, " %.6g", double(v[k])); s += b; } return s; }
  static std::string text(const Target& t) { return hex(t.address) + " " + std::to_string(t.width) + "x" + std::to_string(t.height) + " " + name(t.pixels); }
  std::function<void(const std::string&)> line_;
};
}  // namespace
std::unique_ptr<Renderer> makeRecorder(std::function<void(const std::string&)> line) { return std::make_unique<Recorder>(std::move(line)); }

}  // namespace rocsu::gfx
