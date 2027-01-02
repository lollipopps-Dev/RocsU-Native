#include "gpu.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include "../../core/ppc/state.h"
#include "../../core/timing.h"
#include "../../core/translator/sha256.h"
#include "registers.h"
#include "tiling.h"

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

static constexpr ColorFormat COLORS[] = {{}, {0x1A, Points::Rgba8, Form::Unorm, 4, "rgba8"}, {0x41A, Points::Rgba8, Form::Srgb, 4, "rgba8-srgb"}, {0x21A, Points::Rgba8, Form::Snorm, 4, "rgba8-signed"},
  {0x01, Points::R8, Form::Unorm, 1, "r8"}, {0x201, Points::R8, Form::Snorm, 1, "r8-signed"}, {0x07, Points::Rg8, Form::Unorm, 2, "rg8"}, {0x207, Points::Rg8, Form::Snorm, 2, "rg8-signed"},
  {0x08, Points::Rgb565, Form::Unorm, 2, "rgb565"}, {0x0A, Points::Rgb5A1, Form::Unorm, 2, "rgb5a1"}, {0x19, Points::Rgb10A2, Form::Unorm, 4, "rgb10a2"},
  {0x05, Points::R16, Form::Unorm, 2, "r16"}, {0x0F, Points::Rg16, Form::Unorm, 4, "rg16"}, {0x20F, Points::Rg16, Form::Snorm, 4, "rg16-signed"}, {0x1F, Points::Rgba16, Form::Unorm, 8, "rgba16"}, {0x21F, Points::Rgba16, Form::Snorm, 8, "rgba16-signed"},
  {0x806, Points::R16, Form::Float, 2, "r16-float"}, {0x810, Points::Rg16, Form::Float, 4, "rg16-float"}, {0x820, Points::Rgba16, Form::Float, 8, "rgba16-float"},
  {0x80E, Points::R32, Form::Float, 4, "r32-float"}, {0x81E, Points::Rg32, Form::Float, 8, "rg32-float"}, {0x823, Points::Rgba32, Form::Float, 16, "rgba32-float"}, {0x816, Points::Rg11B10, Form::Float, 4, "rg11b10-float"}};
static_assert(std::size(COLORS) == size_t(Pixels::Depth16));
const ColorFormat* colorFormat(Pixels p) { return p > Pixels::None && p < Pixels::Depth16 ? &COLORS[size_t(p)] : nullptr; }
Pixels colorPixels(uint32_t f) { for (size_t n = 1; n < std::size(COLORS); n++) if (COLORS[n].gx2 == f) return Pixels(n); return Pixels::None; }
Pixels depthPixels(uint32_t f) { return f == 0x5 ? Pixels::Depth16 : f == 0x11 ? Pixels::Depth24Stencil8 : f == 0x80E ? Pixels::Depth32 : f == 0x81C ? Pixels::Depth32Stencil8 : Pixels::None; }
const char* name(Pixels p) {
  if (const ColorFormat* c = colorFormat(p)) return c->name;
  switch (p) {
    case Pixels::None: return "none"; case Pixels::Depth16: return "d16";
    case Pixels::Depth24Stencil8: return "d24s8"; case Pixels::Depth32: return "d32"; case Pixels::Depth32Stencil8: return "d32s8"; default: break;
  }
  return "?";
}

// Why we cannot draw on it.
static std::string badTarget(const Target& t, bool depth) {
  return notYet(std::string("a ") + (depth ? "depth" : "color") + (t.kind & (PART << 16 | SMOOTH << 16) ? t.kind & SMOOTH << 16 ? " buffer with smoothed edges (AA)" : " buffer that is a part of a larger picture" : " buffer of format " + hex(t.kind)));
}
// Smoothed edges need several values for every point. We draw one, and say so: the picture is right, but its edges have steps.
void Gpu::smoothed(Target& t) {
  if (!(t.kind & SMOOTH << 16)) return;
  if (!skips) { t.pixels = Pixels::None; return; }
  if (t.pixels == Pixels::None) return;
  t.kind = 0;
  rougher("pictures with smoothed edges (AA) are drawn without the smoothing");
}
Target Gpu::color(int n) const {
  const uint32_t info = regs_[CB_COLOR0_INFO + n], size = regs_[OUR_COLOR0_EXTENT + n], number = info >> 12 & 7;
  Target t{regs_[CB_COLOR0_BASE + n], (size & 0x1FFF) + 1, (size >> 16) + 1, Pixels::None};
  const uint32_t format = (info >> 2 & 0x3F) | (number == 6 ? 0x400 : number == 7 ? 0x800 : number == 4 ? 0x100 : number == 5 ? 0x300 : number == 1 ? 0x200 : 0), why = (size & (PART | SMOOTH)) << 16;
  if (!(why & PART << 16)) t.pixels = colorPixels(format);
  t.kind = why | (t.pixels == Pixels::None ? format : 0);
  return t;
}
Target Gpu::depth() const {
  const uint32_t size = regs_[OUR_DEPTH_EXTENT];
  Target t{regs_[DB_DEPTH_BASE], (size & 0x1FFF) + 1, (size >> 16) + 1, Pixels::None};
  t.kind = (size & (PART | SMOOTH)) << 16;
  if (t.kind & PART << 16) return t;
  switch (regs_[DB_DEPTH_INFO] & 7) {
    case 1: t.pixels = Pixels::Depth16; break;
    case 3: t.pixels = Pixels::Depth24Stencil8; break;
    case 6: t.pixels = Pixels::Depth32; break;
    case 7: t.pixels = Pixels::Depth32Stencil8; break;
  }
  return t;
}

// The registers of a state that the program keeps in its memory. From now on, every change of them goes there too.
std::string Gpu::load(const uint32_t* a, size_t n, uint32_t base) {
  for (size_t k = 2; k + 2 <= n; k += 2) {
    const uint32_t first = a[k], count = a[k + 1];
    if (base + uint64_t(first) + count > regs_.size() || a[0] + 4 * (uint64_t(first) + count) > 1ull << 32) return "a graphics register that does not exist";
    // Two simple loops, so that the compiler can take several at a time: programs load thousands of registers for every picture.
    uint32_t *keep = &kept_[base + first], *to = &regs_[base + first];
    const uint32_t at = a[0] + 4 * first;
    for (uint32_t r = 0; r < count; r++) keep[r] = at + 4 * r;
    memcpy(to, mem_ + at, 4 * size_t(count));
    for (uint32_t r = 0; r < count; r++) to[r] = __builtin_bswap32(to[r]);
  }
  return "";
}

bool Gpu::rougher(const std::string& what) {
  if (!skips) return false;
  std::string e = ROUGHER + what;
  if (leaveOut(e)) leftOut--;  // only a line in the list
  return true;
}
void Gpu::note(const char* what) {
  if (!skips) return;
  std::string e = std::string(REMARK) + what;
  if (leaveOut(e)) leftOut--;
}
bool Gpu::leaveOut(std::string& error) {
  if (!skips || error.empty()) return false;
  if (error.rfind("this program cannot draw yet", 0) != 0 && error.rfind("graphics: ", 0) == 0 && error.rfind("graphics: this chip cannot", 0) != 0) return false;  // a broken graphics driver is not something to go on with
  leftOut++;
  bool first;
  {
    std::lock_guard hold(skippedLock_);
    if (skipped_.size() >= 300 && !skipped_.count(error)) error = "(more than 300 different things)";
    first = !skipped_[error]++;
  }
  if (first && firstSkip) firstSkip(error);
  error.clear();
  return true;
}
std::string Gpu::lastFlat() {
  std::vector<Flat> all;
  { std::lock_guard hold(flatLock_); all = lastFlat_; }
  std::string s;
  char line[80];
  for (const Flat& f : all) { snprintf(line, sizeof line, " %ux%u/%u/%08x", f.width, f.height, f.count, uint32_t(f.print >> 32)); s += line; }
  return s;
}
std::string Gpu::skipped() const {
  std::lock_guard hold(skippedLock_);
  std::vector<std::pair<uint64_t, std::string>> all;
  for (const auto& [what, times] : skipped_) all.push_back({times, what});
  std::sort(all.rbegin(), all.rend());
  std::string s;
  for (const auto& [times, what] : all) s += "\n  " + std::to_string(times) + " x " + what;
  return s;
}

// If a game looks blurry or wrong, this says from which sizes of its textures it reads. Sizes, formats and settings only, no points.
void Gpu::writeTextures() {
  std::map<std::string, int> all;
  for (const auto& [r, k] : textures_) if (k.texture && k.usedAt == swaps_) {
    const Sampler& s = k.read;
    char b[120];
    snprintf(b, sizeof b, ", may read %.1f to %.1f moved by %.2f, slanted %u, %s/%s/%s%s", s.lowest, s.highest, s.moved, s.slanted, s.larger ? "mixed" : "near", s.smaller ? "mixed" : "near", s.levels == 2 ? "mixed" : s.levels ? "near" : "none", k.empty ? ", EMPTY" : "");
    all[k.about + b]++;
  }
  std::vector<std::pair<int, std::string>> most;
  for (const auto& [what, times] : all) most.push_back({times, what});
  std::stable_sort(most.begin(), most.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::string s;
  for (size_t n = 0; n < most.size() && n < 40; n++) s += "\n  " + std::to_string(most[n].first) + " x " + most[n].second;
  if (most.size() > 40) s += "\n  and " + std::to_string(most.size() - 40) + " other kinds";
  std::lock_guard hold(skippedLock_);
  lastTextures_ = std::move(s);
}

std::string Gpu::run(const uint32_t* p, size_t left, int depth) {
  const Doing doing(Work::Commands);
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
      case CONTEXT_CONTROL: case LOAD_CONFIG_REG: case LOAD_CONTEXT_REG: case LOAD_ALU_CONST: case LOAD_LOOP_CONST: case LOAD_RESOURCE: case LOAD_SAMPLER: need = 2; break;
      case OUR_SHOW: need = 6; break;
      case OUR_TOUCH: case OUR_COUNT: need = 2; break;
      case OUR_TIME: need = 4; break;
      case STRMOUT_BUFFER_UPDATE: need = 5; break;
      case OUR_CLEAR: need = 17; break;
      case OUR_COPY: need = 26; break;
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
      case CONTEXT_CONTROL: keeping_ = a[1] == KEEPING_ON; break;
      case LOAD_CONFIG_REG: e = load(a, n, CONFIG_BASE); break;
      case LOAD_CONTEXT_REG: e = load(a, n, CONTEXT_BASE); break;
      case LOAD_ALU_CONST: e = load(a, n, ALU_BASE); break;
      case LOAD_LOOP_CONST: e = load(a, n, LOOP_BASE); break;
      case LOAD_RESOURCE: e = load(a, n, RESOURCE_BASE); break;
      case LOAD_SAMPLER: e = load(a, n, SAMPLER_BASE); break;
      case INDEX_TYPE: indexType_ = a[0]; break;
      case NUM_INSTANCES: instances_ = a[0]; break;
      case STRMOUT_BUFFER_UPDATE: {
        uint32_t& bytes = streamed_[a[0] >> 8 & 3];
        const uint32_t from = a[0] >> 1 & 3;
        if (from == 0) bytes = 0;
        else if (from == 2 && a[3]) bytes = rd32(mem_, a[3] & ~3u);
        if (a[0] & 1 && a[1]) { wr32(mem_, a[1] & ~3u, bytes); touched(a[1] & ~3u, 4); }
        break;
      }
      case DRAW_INDEX_2: e = draw(a[3], true, a[1]); leaveOut(e); break;
      case DRAW_INDEX_AUTO: e = draw(a[0], false, 0); leaveOut(e); break;
      case INDIRECT_BUFFER: {
        if (a[2] > 1 << 22 || a[0] + uint64_t(a[2]) * 4 > 1ull << 32) return "a display list is too large";
        std::vector<uint32_t>& list = lists_[depth + 1];  // its room stays
        list.resize(a[2]);
        for (uint32_t k = 0; k < a[2]; k++) list[k] = rd32(mem_, a[0] + 4 * k);
        e = run(list.data(), a[2], depth + 1);
        break;
      }
      case OUR_SWAP:
        e = renderer_.swap();
        { std::lock_guard hold(flatLock_); flat_.swap(lastFlat_); }
        flat_.clear();
        if (swaps_ % 128 == 100) writeTextures();
        swaps_++;
        samples_++;
        if (swaps_ % 64 == 0) for (auto* all : {&looks_, &rareLooks_}) std::erase_if(*all, [&](const auto& l) { return l.second.usedAt + 600 < swaps_; });
        if (swaps_ % 64 == 0) for (auto& [registers, kept] : textures_) kept.look = kept.smallerLook = nullptr;
        if (swaps_ % 64 == 32) std::erase_if(meshes_, [&](auto& m) { const bool old = m.second.usedAt + 300 < swaps_; if (old) drop(m.second); return old; });
        if (std::erase_if(textures_, [&](const auto& t) { const bool old = t.second.usedAt + 120 < swaps_; if (old && t.second.texture) renderer_.forget(t.second.texture->id); return old; })) keptTextures_++;  // not used for two seconds
        break;
      case OUR_SHOW: {
        const Target t{a[0], a[1], a[2], Pixels(a[3]), a[5]};
        if (a[4] & ~5u) e = notYet("a scan target of number " + hex(a[4]));
        else if (t.pixels == Pixels::None) e = badTarget(t, false);
        else if (a[4] & 1) shown = int(t.pixels), e = renderer_.show(t, false, tvWidth, tvHeight, tvSrgb);
        if (e.empty() && a[4] & 4) e = renderer_.show(t, true, 854, 480, gamepadSrgb);
        leaveOut(e);
        break;
      }
      case OUR_CLEAR: {
        Target color{a[1], a[2], a[3], Pixels(a[4]), a[15]}, depthTarget{a[5], a[6], a[7], Pixels(a[8]), a[16]};
        uint32_t what = a[0];
        smoothed(color); smoothed(depthTarget);
        if (what & 1 && color.pixels == Pixels::None) { e = badTarget(color, false); if (!leaveOut(e)) return e; what &= ~1u; color = {}; }
        if (what & 6 && depthTarget.pixels == Pixels::None) { e = badTarget(depthTarget, true); if (!leaveOut(e)) return e; what &= 1; depthTarget = {}; }
        if (!what) break;
        const float rgba[4] = {asFloat(a[9]), asFloat(a[10]), asFloat(a[11]), asFloat(a[12])}, z = asFloat(a[13]);
        e = renderer_.clear(color, what & 1 ? rgba : nullptr, depthTarget, what & 2 ? &z : nullptr, what & 4 ? &a[14] : nullptr);
        if (e.empty() && what & 1) drawnOn(color);
        if (e.empty() && what & 6) drawnOn(depthTarget);
        leaveOut(e);
        break;
      }
      case OUR_COPY: e = copy(a); leaveOut(e); break;
      case OUR_TOUCH: touched(a[0], a[1]); break;
      case OUR_FINISH:
        e = renderer_.finish();
        if (e.empty() && a[0] && answers_->missing) { e = renderer_.counts(true); if (e.empty()) e = renderer_.settle(); }  // a program that we do not see asking may look at the answers at once
        break;
      case OUR_COUNT:  // the answer: 8 numbers with 64 bits, little end first
        if (a[1] == 1) for (uint32_t k = 0; k < 8; k++) { const uint64_t v = k < 4 ? 0 : 1ull << 63; memcpy(mem_ + a[0] + 8 * k, &v, 8); }
        e = renderer_.startCount();
        break;
      case OUR_COUNTED:
        answers_->missing++;
        e = renderer_.endCount([answers = std::weak_ptr(answers_), at = a[0]](uint64_t points) {
          const auto still = answers.lock();
          if (!still) return;  // the program has ended
          const uint64_t v[2] = {0, points}, done = 0;  // at the start, and at the end
          memcpy(still->memory + at, v, 16);
          std::atomic_thread_fence(std::memory_order_release);
          memcpy(still->memory + at + 32, &done, 8);
          still->missing--;
        });
        break;
      case OUR_COUNTS: e = renderer_.counts(false); break;
      case OUR_TIME:  // a number of the program, to know how far we are
        if (a[0]) wr64(mem_, a[0], uint64_t(a[1]) << 32 | a[2]);
        if (a[3]) (a[3] == 1 ? tops : bottoms)++;
        break;
      default: return notYet("graphics command " + hex(command));
    }
    if (!e.empty()) return e;
    if (!base) continue;
    if (base + uint64_t(a[0]) + n - 1 > regs_.size()) return "a graphics register that does not exist";
    std::copy(a + 1, a + n, regs_.begin() + base + a[0]);
    if (keeping_) for (size_t k = 1; k < n; k++) if (const uint32_t to = kept_[base + a[0] + k - 1]) wr32(mem_, to, a[k]);
  }
  return "";
}

// The program for reading vertices ("fetch shader") says where each input comes from. We read it and do the work ourselves.
std::string Gpu::readFetchShader(VertexState& state, std::vector<Input>& inputs) {
  const uint32_t code = regs_[SQ_PGM_START_FS] << 8, size = regs_[SQ_PGM_START_FS + 1] << 3;
  if (!code || size < 8 || size > 4096 || uint64_t(code) + size > 1ull << 32) return "a draw without a description of its vertices";
  if (fetches_.size() > 4096) fetches_.clear();
  Fetch& f = fetches_[uint64_t(code) << 32 | size];
  std::array<uint32_t, 34> with;
  std::copy_n(&regs_[SQ_VTX_SEMANTIC_0], 32, with.begin());
  with[32] = regs_[VGT_INSTANCE_STEP_RATE_0]; with[33] = regs_[VGT_INSTANCE_STEP_RATE_0 + 1];
  if (f.sample != samples_ || f.with != with || changedSince(code, size, f.seen)) {
    f.sample = 0;
    const uint32_t now = touch_;
    f.state = {}; f.inputs.clear();
    if (std::string e = readFetchCode(code, size, f.state, f.inputs); !e.empty()) return e;
    f.with = with; f.seen = now; f.sample = samples_;
  } else f.seen = touch_;
  state = f.state; inputs = f.inputs;
  for (Input& in : inputs) { const uint32_t* r = &regs_[VERTEX_BUFFERS + 7 * in.number]; in.buffer = r[0]; in.size = r[1] + 1; in.stride = r[2] >> 11 & 0xFFFF; }
  return "";
}
std::string Gpu::readFetchCode(uint32_t code, uint32_t size, VertexState& state, std::vector<Input>& inputs) {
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
      in.number = buffer;
      inputs.push_back(in);
    }
  }
}
void Gpu::describe(Draw& d, const std::vector<Input>& inputs) {
  for (const Input& in : inputs) {
    uint32_t& stride = in.to.perInstance ? d.instanceStride : d.stride;
    d.attributes.push_back(in.to);
    d.attributes.back().offset = stride;
    stride += (in.bytes + 3) & ~3u;
  }
}
// Programs say how large a buffer with vertices is, but some say too little and read on behind it. As in Cemu, they get what is there.
uint64_t Gpu::roomOf(const Input& in) { return in.buffer ? (1ull << 32) - in.buffer : in.size; }
void Gpu::collect(Draw& d, const std::vector<Input>& inputs, uint32_t lowest, uint32_t number) {
  const Doing doing(Work::Vertices);
  describe(d, inputs);
  bool whole = true;  // are all bytes written?
  for (const Input& in : inputs) whole &= !(in.bytes & 3) && !in.to.perInstance;
  for (const Input& in : inputs) {
    const uint64_t end = uint64_t(lowest + uint64_t(number) - 1) * in.stride + in.offset + in.bytes;
    whole &= end <= roomOf(in) && lowest + uint64_t(number) <= 1ull << 32;
    if (!in.to.perInstance && end > in.size) note("vertices are read behind the end of their buffer");
  }
  if (whole) d.vertices.resize(size_t(d.stride) * number);
  else d.vertices.assign(size_t(d.stride) * number, 0);
  d.perInstance.assign(size_t(d.instanceStride) * d.instances, 0);
  for (size_t n = 0; n < inputs.size(); n++) {
    const Input& in = inputs[n];
    const Attribute& a = d.attributes[n];
    const uint32_t unit = in.swap == 1 ? 2 : in.swap == 2 ? 4 : 1, stride = a.perInstance ? d.instanceStride : d.stride;
    std::vector<uint8_t>& all = a.perInstance ? d.perInstance : d.vertices;
    if (whole && (in.swap == 1 || in.swap == 2)) {  // the usual kind, without questions for every single one
      const uint8_t* from = mem_ + in.buffer + uint64_t(lowest) * in.stride + in.offset;
      uint8_t* to = all.data() + a.offset;
      auto each = [&](auto words) {
        const bool halves = in.swap == 1;
        for (uint32_t v = 0; v < number; v++, from += in.stride, to += stride) for (uint32_t k = 0; k < words(); k++) {
          uint32_t w;
          memcpy(&w, from + 4 * k, 4);
          w = halves ? (w & 0xFF00FF) << 8 | (w >> 8 & 0xFF00FF) : __builtin_bswap32(w);
          memcpy(to + 4 * k, &w, 4);
        }
      };
      switch (in.bytes) {
        case 4: each(std::integral_constant<uint32_t, 1>()); continue;
        case 8: each(std::integral_constant<uint32_t, 2>()); continue;
        case 12: each(std::integral_constant<uint32_t, 3>()); continue;
        case 16: each(std::integral_constant<uint32_t, 4>()); continue;
      }
    }
    for (uint32_t v = 0, count = a.perInstance ? d.instances : number; v < count; v++) {
      const uint64_t from = uint64_t(a.perInstance ? v / in.every : lowest + v) * in.stride + in.offset;
      if (from + in.bytes > roomOf(in)) continue;  // outside of the memory: zero
      uint8_t* to = &all[size_t(v) * stride + a.offset];
      const uint8_t* p = mem_ + in.buffer + from;
      if (unit == 4) for (uint32_t k = 0; k + 4 <= in.bytes; k += 4) { uint32_t w; memcpy(&w, p + k, 4); w = __builtin_bswap32(w); memcpy(to + k, &w, 4); }
      else if (unit == 2) for (uint32_t k = 0; k + 2 <= in.bytes; k += 2) { uint16_t w; memcpy(&w, p + k, 2); w = __builtin_bswap16(w); memcpy(to + k, &w, 2); }
      if (const uint32_t done = unit == 1 ? 0 : in.bytes / unit * unit; done < in.bytes) memcpy(to + done, p + done, in.bytes - done);
    }
  }
}

void Gpu::remember(const std::string& file) {
  for (std::string& piece : notes_.open(file)) {
    Unpack get{piece};
    std::string key;
    get(key);
    if (get.good) remembered_[key] = piece.substr(get.at);
  }
  shadersRemembered = uint32_t(remembered_.size());
  notes_.trust();  // nothing in here goes to a driver by itself
}

std::string Gpu::program(uint32_t start, const char* kind, Program*& out) {
  const uint32_t at = regs_[start] << 8, size = regs_[start + 1] << 3;
  if (!at || !size || size > 1 << 20 || uint64_t(at) + size > 1ull << 32) return std::string("a draw without a ") + kind + " shader";
  Place& place = places_[uint64_t(at) << 32 | size];
  Program*& p = place.program;
  const bool look = !p || place.sample != samples_ || changedSince(at, size, place.seen);  // once for every picture, and when the program says so
  place.sample = samples_; place.seen = touch_;
  if (look && (!p || memcmp(p->code.data(), mem_ + at, size))) {
    const std::string print = sha(mem_ + at, size);
    p = &programs_[print];
    if (p->code.empty()) p->code.assign(mem_ + at, mem_ + at + size), p->name = print.substr(0, 16), p->textures = texturesOf(p->code.data(), size);
  }
  out = p;
  return "";
}
std::string Gpu::shader(uint32_t start, const char* kind, VertexState* vertex, PixelState* pixel, const Shader*& out) {
  Program* p = nullptr;
  if (std::string e = program(start, kind, p); !e.empty()) return e;
  const uint32_t size = uint32_t(p->code.size());
  // The translation depends on what kind of texture the program has set, but only for those that this shader reads.
  for (uint32_t left = p->textures; left; left &= left - 1) {
    const uint32_t n = uint32_t(std::countr_zero(left));
    const SeenTexture& t = seenTexture(&regs_[(vertex ? VERTEX_TEXTURES : PIXEL_TEXTURES) + 7 * n]);
    if (!t.error.empty()) return t.error;
    (vertex ? vertex->textures : pixel->textures)[n] = t.info.kind();
  }
  const void* const state = vertex ? static_cast<const void*>(vertex) : pixel;
  const size_t stateSize = vertex ? sizeof *vertex : sizeof *pixel;
  for (const Program::Recent& x : p->recent) if (x.form && x.key.size() == 1 + stateSize && x.key[0] == (vertex ? 'v' : 'p') && !memcmp(x.key.data() + 1, state, stateSize)) { out = x.form; return ""; }
  const auto found = [&](const Shader* form, const std::string& key) { out = form; p->recent[p->oldest++ % p->recent.size()] = {key, form}; };
  std::string key(vertex ? "v" : "p");
  if (vertex) key.append(reinterpret_cast<const char*>(vertex), sizeof *vertex); else key.append(reinterpret_cast<const char*>(pixel), sizeof *pixel);
  std::unique_ptr<Shader>& s = p->forms[key];
  if (const auto known = p->errors.empty() ? p->errors.end() : p->errors.find(key); known != p->errors.end()) return known->second;
  if (!s) {
    const Doing doing(Work::Shaders);
    s = std::make_unique<Shader>();
    const std::string full = p->name + key;
    if (const auto known = remembered_.find(full); known != remembered_.end()) {
      Unpack get{known->second};
      each(get, *s);
      const bool good = get.all();
      remembered_.erase(known);
      if (good) { found(s.get(), key); return ""; }
      *s = {};
    }
    shadersMade++;
    s->name = p->name;
    if (std::string e = vertex ? translateVertexShader(p->code.data(), size, *vertex, *s) : translatePixelShader(p->code.data(), size, *pixel, *s); !e.empty()) { s.reset(); return p->errors[key] = e + ". It is the " + kind + " shader " + p->name; }
    Pack put;
    put(full);
    each(put, *s);
    notes_.add(std::move(put.out));
  }
  found(s.get(), key);
  return "";
}

// A quick fingerprint of memory, only to see whether it changed.
uint64_t Gpu::printOf(uint32_t address, uint32_t bytes) {
  looked += bytes;
  uint64_t h[4] = {1, 2, 3, 4};
  const uint8_t* p = mem_ + address;
  auto mix = [](uint64_t& to, uint64_t v) { to = (to ^ v) * 0x9E3779B97F4A7C15ull; to ^= to >> 29; };
  uint32_t k = 0;
  for (; k + 32 <= bytes; k += 32) for (int n = 0; n < 4; n++) { uint64_t v; memcpy(&v, p + k + 8 * n, 8); mix(h[n], v); }
  for (; k < bytes; k++) mix(h[0], p[k]);
  mix(h[0], h[1]); mix(h[2], h[3]); mix(h[0], h[2]);
  return h[0];
}
void Gpu::touched(uint32_t address, uint64_t bytes) {
  if (!bytes) return;
  if (bytes >= 64u << 20) { samples_++; everything++; return; }  // "everything": that says nothing. Look at a part of each picture again
  if (touches_.empty()) touches_.resize(1 << 20), rough_.resize(1 << 15);
  touch_++;
  for (uint64_t k = address >> 12, end = std::min<uint64_t>((address + bytes - 1) >> 12, (1 << 20) - 1); k <= end; k++) touches_[k] = rough_[k >> 5] = touch_;
}
bool Gpu::changedSince(uint32_t address, uint32_t bytes, uint32_t seen) const {
  if (seen == touch_ || touches_.empty() || !bytes) return false;
  for (uint64_t k = address >> 12, end = (uint64_t(address) + bytes - 1) >> 12; k <= end;) {
    if (rough_[k >> 5] <= seen) k = (k | 31) + 1;  // nothing in all of these
    else if (touches_[k++] > seen) return true;
  }
  return false;
}
// `rarely`: the program always says when it changes such memory, so look for changes that it did not tell us only a few times in a second.
uint64_t Gpu::memoryVersion(Look& l, uint32_t address, uint32_t bytes, bool rarely) {
  constexpr uint32_t SMALL = 4096, PLACES = 64;
  if (!bytes) return 0;
  l.usedAt = swaps_;
  bool all = !l.version;
  if (rarely && l.everything != everything && l.sampledAt != swaps_ + 1) all = true;  // it tells us nothing more exact: then all of it, but once for a picture
  if (rarely && all) l.everything = everything;
  all = all || changedSince(address, bytes, l.seen);
  const bool look = all || (rarely ? (swaps_ + (address >> 8)) % 16 == 0 && l.sampledAt != swaps_ + 1 : l.sampledAt != samples_);
  l.seen = touch_;
  if (!look) return l.version;
  l.sampledAt = rarely ? swaps_ + 1 : samples_;
  const Doing doing(Work::Memory);
  uint64_t few = 0;
  if (bytes > SMALL) for (uint32_t k = 0; k < PLACES; k++) few = few * 31 + printOf(address + (uint32_t(uint64_t(bytes - 32) * k / (PLACES - 1)) & ~7u), 32);
  all |= bytes <= SMALL || few != l.few || (swaps_ + (address >> 8)) % 64 == 0;  // all of it once a second, but not everything in the same picture
  if (!all) return l.version;
  const uint64_t print = printOf(address, bytes);
  if (!l.version || print != l.print) l.version = ++memoryVersions_;
  l.print = print; l.few = few;
  return l.version;
}
static uint32_t bytesOf(const Target& t) { const ColorFormat* c = colorFormat(t.pixels); return uint32_t(std::min<uint64_t>(uint64_t(t.width) * t.height * (c ? c->bytes : t.pixels == Pixels::Depth16 ? 2 : t.pixels == Pixels::Depth32Stencil8 ? 8 : 4), (1ull << 32) - t.address)); }
void Gpu::drawnOn(const Target& t) {
  auto at = drawn_.find(t.address);
  if (at == drawn_.end() || !(at->second.target == t)) {
    drawnPlaces_++;
    // Games use the same memory for several pictures, one after the other. The newest one counts, and what it covers is gone.
    // So two entries never cover each other, except for layers whose points are mixed: their names are only a few bytes apart.
    const uint64_t end = uint64_t(t.address) + bytesOf(t);
    for (auto it = drawn_.lower_bound(t.address > 1u << 26 ? t.address - (1u << 26) : 0); it != drawn_.end() && it->first < end;) {
      const uint32_t apart = it->first > t.address ? it->first - t.address : t.address - it->first;
      if (apart >= 16 && uint64_t(it->first) + bytesOf(it->second.target) > t.address) it = drawn_.erase(it); else ++it;
    }
  }
  Drawn& d = at != drawn_.end() && at->second.target == t ? at->second : drawn_[t.address];
  d.version = ++versions_;
  if (d.target == t && d.touch == touch_ && d.sample == samples_) return;  // nothing has happened to the memory since the last drawing
  d.touch = touch_; d.sample = samples_;
  d.target = t; d.memory = memoryVersion(t.address, bytesOf(t));
}
// What the program drew in this part of the memory, and what is still valid.
std::vector<Gpu::Drawn*> Gpu::drawnIn(uint32_t address, uint32_t bytes) {
  std::vector<Drawn*> all;
  for (auto it = drawn_.lower_bound(address > 1u << 26 ? address - (1u << 26) : 0); bytes && it != drawn_.end() && it->first < uint64_t(address) + bytes;) {
    Drawn& d = it->second;
    if (uint64_t(it->first) + bytesOf(d.target) <= address) { ++it; continue; }
    if (memoryVersion(it->first, bytesOf(d.target)) != d.memory) { it = drawn_.erase(it); continue; }  // something else is there now
    all.push_back(&d);
    ++it;
  }
  return all;
}
// Programs draw a picture with four bytes for each point and then read the same memory as one with four times as many points of one byte: a quick way to
// make a large picture. The bytes stay, only their places in the picture change. For each 4 bytes of the new one: where they are in the old one. Null: not so.
std::shared_ptr<const std::vector<uint32_t>> Gpu::sameBytes(const Target& t, const TextureInfo& i) {
  const ColorFormat* c = colorFormat(t.pixels);
  const auto bytes = [](Points p) { return p == Points::R8 ? 1u : p == Points::Rg8 ? 2u : p == Points::Rgba8 ? 4u : 0u; };  // larger numbers have their bytes in another order
  const uint32_t a = c ? bytes(c->points) : 0, b = bytes(i.points);
  if (!a || !b || a == b || (t.width * a) % 4 || (i.width * b) % 4) return nullptr;
  auto [known, fresh] = sameBytes_.try_emplace({t.width, t.height, a, i.width, i.height, b, i.mode, i.swizzle});
  if (!fresh) return known->second;
  Level from, to;
  Surface s;
  s.width = t.width; s.height = t.height; s.format = c->gx2; s.mode = i.mode;
  if (!levelOf(s, 0, from)) return nullptr;
  s.width = i.width; s.height = i.height; s.format = i.format;
  if (!levelOf(s, 0, to) || from.mode != to.mode || from.size != to.size || to.pitch != i.pitch) return nullptr;
  const uint32_t swizzle = isMacro(to.mode) ? i.swizzle : 0;
  // Goes over all words of a picture: its number, and where it is in memory. False: a word is not in one piece.
  const auto each = [&](const Level& l, uint32_t width, uint32_t height, uint32_t unit, auto with) {
    for (uint32_t y = 0, n = 0; y < height; y++) for (uint32_t x = 0; x < width; x += 4 / unit, n++) {
      const uint32_t at = elementAt(l, x, y, 0, swizzle, false);
      if (at % 4 || at + 4 > l.size) return false;
      for (uint32_t k = 1; k < 4 / unit; k++) if (elementAt(l, x + k, y, 0, swizzle, false) != at + k * unit) return false;
      with(n, at / 4);
    }
    return true;
  };
  std::vector<uint32_t> places(from.size / 4);
  auto words = std::make_shared<std::vector<uint32_t>>(size_t(i.width) * i.height * b / 4);
  if (each(from, t.width, t.height, a, [&](uint32_t n, uint32_t at) { places[at] = n; }) && each(to, i.width, i.height, b, [&](uint32_t n, uint32_t at) { (*words)[n] = places[at]; })) known->second = words;
  return known->second;
}
// What the chip drew is not in the program's memory. If a texture there has nothing in common with the drawing, the program most likely wants what was there before.
// Cemu does the same. Leaving out the whole drawing would be worse: everything that it shows would be gone for a moment.
static constexpr const char* FROM_MEMORY = "a texture gets what is in the memory, ";
// Did the program draw the picture that it wants to read now, or parts of it?
std::string Gpu::drawnParts(const TextureInfo& i, const Draw& d, TextureUse& use, Kept& kept) {
  std::vector<Drawn*> all = drawnIn(i.address, i.bytes);
  for (Drawn* x : drawnIn(i.smaller, i.smallerBytes)) if (std::find(all.begin(), all.end(), x) == all.end()) all.push_back(x);
  if (all.empty()) { kept.notDrawn = drawnPlaces_; return ""; }
  auto paintedNow = [&](uint32_t address) {
    if (address == d.depth.address && (regs_[DB_DEPTH_CONTROL] & 3 || d.colors.empty())) return true;
    return std::any_of(d.colors.begin(), d.colors.end(), [&](const Canvas& c) { return c.target.address == address; });
  };
  auto size = [](uint32_t v, uint32_t level) { return std::max(1u, v >> level); };
  auto odd = [](Points p) { return p == Points::Rgb565 || p == Points::Rgb5A1 || p == Points::Rgba4; };  // Vulkan has these in another order
  const bool one = i.levels == 1 && i.layers == 1 && (i.shape == TextureKind::Flat || i.shape == TextureKind::Flats);
  const Target* stranger = nullptr;
  const uint32_t last = i.firstLevel + i.levels, only = one ? partOf(i, i.firstLevel, i.firstLayer) : 0;
  for (const Drawn* x : all) {
    const Target& t = x->target;
    const ColorFormat* c = colorFormat(t.pixels);
    if (one && t.address == only && t.width == size(i.width, i.firstLevel) && t.height == size(i.height, i.firstLevel) && !paintedNow(only)) {
      const bool rgba8 = t.pixels == Pixels::Rgba8 || t.pixels == Pixels::Rgba8Srgb;  // these two may be read as each other
      const bool fits = rgba8 ? i.format == 0x1A && (i.numbers == Form::Unorm || i.numbers == Form::Srgb) : c ? i.format == (c->gx2 & 0x3F) && i.numbers == c->form : i.format == (t.pixels == Pixels::Depth16 ? 5u : t.pixels == Pixels::Depth24Stencil8 ? 0x11u : t.pixels == Pixels::Depth32 ? 0xEu : 0x1Cu) && i.numbers != Form::Uint && i.numbers != Form::Snorm;
      if (fits) { use.drawn = t; use.srgb = i.numbers == Form::Srgb; use.list = i.shape == TextureKind::Flats; use.parts.clear(); return ""; }
    }
    // Which part of it is this?
    bool found = false, seen = false;
    uint32_t level = 0, layer = 0;
    if (kept.places.empty()) for (uint32_t n = 0; n < last; n++) for (uint32_t z = 0, deep = i.shape == TextureKind::Solid ? size(i.depth, n) : i.depth; z < deep; z++) kept.places.try_emplace(partOf(i, n, z), n, z);
    if (const auto place = kept.places.find(t.address); place != kept.places.end()) {
      found = true; level = place->second.first; layer = place->second.second;
      seen = level >= i.firstLevel && (i.shape == TextureKind::Solid || (layer >= i.firstLayer && layer < i.firstLayer + i.layers));
    }
    // Several drawn pictures, one below the other, can be one tall picture: games do that with the shadows for near and far things.
    uint32_t y = 0;
    if (one && !i.firstLevel && !i.firstLayer && t.width == i.width && t.height < i.height) {
      const uint32_t from = isMacro(i.mode) ? t.address & ~0x700u : t.address, row = i.pitch * bitsOf(i.format) / 8, rows = isMacro(i.mode) ? 32 : i.mode < 2 ? 1 : 8;
      if (!i.packed && row && from >= i.address && (from - i.address) % (uint64_t(row) * rows) == 0 && (from - i.address) / row + t.height <= i.height) found = seen = true, level = layer = 0, y = (from - i.address) / row;
    }
    const bool fits = c ? c->points == i.points || (c->bytes == bitsOf(i.format) / 8 && !odd(c->points) && !odd(i.points)) : t.pixels == Pixels::Depth16 ? i.format == 5 : i.format == (t.pixels == Pixels::Depth24Stencil8 ? 0x11u : t.pixels == Pixels::Depth32 ? 0xEu : 0x1Cu);
    if (found && !seen) continue;
    // Not a part of it, but in the same memory: something from before, or its neighbour. If the program drew nothing else here, we do not know what it wants to see.
    if (!found) { if (!stranger) stranger = &t; continue; }
    const bool tall = found && one && t.width == i.width && t.height < i.height && !level;
    if (one && !i.firstLevel && !i.firstLayer && t.address == only && !tall) if (const auto words = sameBytes(t, i)) { use.parts.push_back({t, 0, 0, 0, x->version, words}); continue; }
    if (!fits || (!tall && (t.width != size(i.width, level) || t.height != size(i.height, level)))) {
      if (rougher(std::string(FROM_MEMORY) + "reading a picture of " + std::to_string(t.width) + "x" + std::to_string(t.height) + " " + name(t.pixels) + " that it drew as a texture of " + std::to_string(i.width) + "x" + std::to_string(i.height) + ", format " + hex(i.format) + ", size " + std::to_string(level) + ", layer " + std::to_string(layer))) { use.parts.clear(); return ""; }
      return notYet("reading a picture of " + std::to_string(t.width) + "x" + std::to_string(t.height) + " " + name(t.pixels) + " that it drew as a texture of " + std::to_string(i.width) + "x" + std::to_string(i.height) + ", format " + hex(i.format) + ", size " + std::to_string(level) + ", layer " + std::to_string(layer));
    }
    use.parts.push_back({t, level - i.firstLevel, i.shape == TextureKind::Solid ? layer : layer - i.firstLayer, y, x->version});
  }
  if (use.parts.empty() && stranger) {
    const Target& t = *stranger;
    const std::string what = std::string("reading memory where it drew something else: ") + std::to_string(t.width) + "x" + std::to_string(t.height) + " " + name(t.pixels) + " at " + hex(t.address) + ", now read as " + std::to_string(i.width) + "x" + std::to_string(i.height) + "x" + std::to_string(i.depth) + ", format " + hex(i.format) + ", " + std::to_string(last) + " sizes, layout " + std::to_string(i.mode) + ", at " + hex(i.address) + " and " + hex(i.smaller);
    if (rougher(FROM_MEMORY + what)) return "";
    return notYet(what);
  }
  return "";
}

Gpu::SeenTexture& Gpu::seenTexture(const uint32_t* r) {
  uint32_t h = 0;
  for (int k = 0; k < 7; k++) h = (h ^ r[k]) * 0x9E3779B1u, h ^= h >> 15;
  SeenTexture& t = seenTextures_[h % seenTextures_.size()];
  if (t.known && !memcmp(t.registers.data(), r, sizeof t.registers)) return t;
  std::copy_n(r, 7, t.registers.begin());
  t.error = readTextureRegisters(r, t.info);
  t.known = true; t.kept[0] = t.kept[1] = nullptr;
  return t;
}
std::string Gpu::texture(uint32_t stage, const Sampling& s, const Draw& d, TextureUse& use) {
  const uint32_t* r = &regs_[(stage ? PIXEL_TEXTURES : VERTEX_TEXTURES) + 7 * s.texture];
  SeenTexture& seen = seenTexture(r);
  if (!seen.error.empty()) return seen.error;
  const TextureInfo& info = seen.info;
  use.order = info.order;
  use.compares = s.compares;
  if (s.sampler != NO_SAMPLER) {
    float border[4];
    for (int k = 0; k < 4; k++) border[k] = asFloat(regs_[(stage ? PIXEL_BORDER_COLORS : VERTEX_BORDER_COLORS) + 4 * s.sampler + k]);
    if (std::string e = readSamplerRegisters(&regs_[(stage ? PIXEL_SAMPLERS : VERTEX_SAMPLERS) + 3 * s.sampler], border, s.compares, use.sampler); !e.empty()) return e;
  } else use.sampler.levels = 1, use.sampler.highest = 16;
  if (seen.keptAt != keptTextures_) seen.kept[0] = seen.kept[1] = nullptr, seen.keptAt = keptTextures_;
  Kept*& known = seen.kept[s.compares ? 1 : 0];
  if (!known) known = &textures_[{r[0], r[1], r[2], r[3], r[4] & 0xF000FFFF, r[5] & 0x3FFFFFFF, s.compares, 0}];
  Kept& k = *known;
  k.usedAt = swaps_;
  if (k.notDrawn != drawnPlaces_) {
    if (std::string e = drawnParts(info, d, use, k); !e.empty() || use.drawn.address) return e;
  }
  k.read = use.sampler;
  if (k.texture && k.touch == touch_ && k.sample == samples_) { use.texture = k.texture; return ""; }  // nothing has happened since
  k.touch = touch_; k.sample = samples_;
  if (!k.look) k.look = &looks_[{info.address, info.bytes}], k.smallerLook = &looks_[{info.smaller, info.smallerBytes}];
  const uint64_t memory = memoryVersion(*k.look, info.address, info.bytes, false), smaller = memoryVersion(*k.smallerLook, info.smaller, info.smallerBytes, false);
  if (!k.texture || memory != k.memory || smaller != k.smallerMemory) {
    const Doing doing(Work::Textures);
    if (k.texture) renderer_.forget(k.texture->id);
    k.texture = std::make_shared<Texture>();
    k.texture->id = nextTexture_++;
    k.memory = memory; k.smallerMemory = smaller;
    if (std::string e = loadTexture(mem_, info, s.compares, *k.texture); !e.empty()) { k.texture.reset(); return e; }
    k.texture->print = printOf(info.address, std::min(info.bytes, 16384u));
    const Texture& x = *k.texture;
    const size_t end = x.levels.size() > 1 ? x.levels[1] : x.bytes.size();
    k.empty = end > 32 && !memcmp(&x.bytes[0], &x.bytes[16], (end - 16) & ~size_t(15));
    k.about = std::to_string(info.width) + "x" + std::to_string(info.height) + (info.depth > 1 ? "x" + std::to_string(info.depth) : "") + " format " + hex(info.format) + " layout " + std::to_string(info.mode) + ", sizes " + std::to_string(info.firstLevel) + " to " + std::to_string(info.firstLevel + info.levels - 1);
  }
  use.texture = k.texture;
  return "";
}

// How large a uniform block is. The console counts them in pieces of 256 bytes, so a program may read a little behind the end that it gave.
static uint32_t blockSize(const uint32_t* r) { return std::min((std::min(r[1], 0xFFFFu) + 256) & ~255u, 0x10000u); }

std::string Gpu::shaders(Draw& d, VertexState& state) {
  static_assert(sizeof(VertexState) == 32 * 5 + 36 + 1 && sizeof(PixelInput) == 5 && sizeof(PixelState) == 1 + 32 * 5 + 8 + 4 + 36, "they are compared byte by byte");
  const uint32_t outside = regs_[PA_CL_VS_OUT_CNTL], z = regs_[DB_SHADER_CONTROL], in0 = regs_[SPI_PS_IN_CONTROL_0], in1 = regs_[SPI_PS_IN_CONTROL_1], alpha = regs_[SX_ALPHA_TEST_CONTROL];
  const Doing doing(Work::FindShaders);
  if (regs_[PA_CL_VTE_CNTL] != 0x43F) return notYet("positions that are already points of the screen");
  if (outside & 0xFFFF) return notYet("planes that cut off a drawing");
  if (outside & 7 << 18) return notYet("vertices that choose their picture");
  if (z & 0x102) return notYet("a stencil value for every point");
  if (in0 >> 15 & 15) return notYet("points with a place inside of them");
  if (d.primitive == 1) {  // points
    const uint32_t size = regs_[PA_SU_POINT_SIZE] >> 16;  // the width, in eighths
    state.points = outside >> 16 & 1 ? VertexState::OWN_SIZE : uint8_t(std::clamp((size + 4) / 8, 1u, 64u));
    for (uint32_t n = 0; n < std::min(32u, in0 & 0x3F); n++) if (regs_[SPI_PS_INPUT_CNTL_0 + n] >> 17 & 1) return notYet("pictures on points");
  }
  if (std::string e = shader(SQ_PGM_START_VS, "vertex", &state, nullptr, d.vertexShader); !e.empty()) return e;

  PixelState p;
  p.inputs = std::min(32u, in0 & 0x3F);
  const uint32_t given = (regs_[SPI_VS_OUT_CONFIG] >> 1 & 31) + 1;
  std::array<uint8_t, 256> outputOf;  // by the name of an output: its number
  outputOf.fill(PixelInput::Nothing);
  for (uint32_t k = given; k-- > 0;) if (d.vertexShader->outputs >> k & 1) outputOf[regs_[SPI_VS_OUT_ID_0 + k / 4] >> 8 * (k & 3) & 0xFF] = uint8_t(k);
  for (uint32_t n = 0; n < p.inputs; n++) {
    const uint32_t c = regs_[SPI_PS_INPUT_CNTL_0 + n];
    PixelInput& in = p.input[n];
    in.otherwise = c >> 8 & 3;
    in.from = outputOf[c & 0xFF];
    if (in.from != PixelInput::Nothing) in.flat = c >> 10 & 1, in.linear = c >> 12 & 1, in.centroid = c >> 11 & 1, in.otherwise = 0;
  }
  if (in0 & 1 << 8) {
    const uint32_t n = in0 >> 10 & 31;
    p.inputs = std::max<uint8_t>(p.inputs, uint8_t(n + 1));
    p.input[n] = {PixelInput::Position};
  }
  if (in1 & 1 << 8) p.face = in1 >> 11 & 1 ? 2 : 1, p.facePart = in1 >> 9 & 3, p.faceRegister = in1 >> 12 & 31;
  p.color.fill(0xFF);  // the first color of the shader goes to the first picture that takes one, and so on
  for (uint32_t n = 0, next = 0; n < 8; n++) if (regs_[CB_SHADER_MASK] >> 4 * n & 15) p.color[next++] = n < d.colors.size() && d.colors[n].target.address ? uint8_t(n) : 0xFF;
  if (alpha & 8) p.alphaTest = alpha & 7, d.alphaReference = asFloat(regs_[SX_ALPHA_REF]);
  if (std::string e = shader(SQ_PGM_START_PS, "pixel", nullptr, &p, d.pixelShader); !e.empty()) return e;

  for (uint32_t stage = 0; stage < 2; stage++) {
    const Shader& s = stage ? *d.pixelShader : *d.vertexShader;
    if (s.registers) d.uniforms.push_back({stage, REGISTER_BINDING, reinterpret_cast<const uint8_t*>(&regs_[stage ? PIXEL_CONSTANTS_START : VERTEX_CONSTANTS_START]), 16 * s.registers});
    for (uint32_t n = 0; n < 16; n++) {
      if (!(s.blocks >> n & 1)) continue;
      const uint32_t* r = &regs_[(stage ? PIXEL_BLOCKS : VERTEX_BLOCKS) + 7 * n];
      const uint32_t size = blockSize(r);
      if (!r[0]) return "a shader needs uniform block " + std::to_string(n) + ", but the program did not set it";
      if (uint64_t(r[0]) + size > 1ull << 32) return "a uniform block outside of the memory";
      d.uniforms.push_back({stage, n, mem_ + r[0], size});  // the program has already put these numbers in the chip's byte order
    }
    const Doing doing(Work::FindTextures);
    for (uint32_t n = 0; n < s.samplings.size(); n++) {
      TextureUse& use = d.textures.emplace_back();
      use.stage = stage; use.binding = TEXTURE_BINDING + n;
      if (std::string e = texture(stage, s.samplings[n], d, use); !e.empty()) return e + ". It is for the " + (stage ? "pixel" : "vertex") + " shader " + s.name;
    }
  }
  return "";
}

// Copies one size and layer of a picture to another one. Two times: address, shape, width, height, depth, sizes, format, layout, swizzle, for depth, address of the smaller sizes, which size, which layer.
namespace {
struct CopySide { Surface s; Level l; uint32_t image, smaller, level, layer, at, size, swizzle, part; };
std::string copySides(const uint32_t* a, CopySide* side) {
  for (int k = 0; k < 2; k++, a += 13) {
    CopySide& x = side[k];
    x.image = a[0]; x.smaller = a[10]; x.level = a[11]; x.layer = a[12];
    x.s.shape = Shape(a[1]); x.s.width = a[2]; x.s.height = a[3]; x.s.depth = a[4]; x.s.levels = a[5]; x.s.format = a[6]; x.s.mode = a[7]; x.s.swizzle = a[8]; x.s.forDepth = a[9];
    if (!levelOf(x.s, x.level, x.l) || x.layer >= std::max(1u, x.l.depth)) return "a copy of a part of a picture that does not exist";
    x.swizzle = isMacro(x.l.mode) ? a[8] & 0x700 : 0;
    x.at = x.level ? x.smaller + offsetOfLevel(x.s, x.level, x.swizzle) : x.image;
    if (isMacro(x.l.mode)) x.at &= ~0x700u;
    x.size = x.l.size;
    x.part = partOf(x.s, x.image, x.smaller, x.level, x.layer, x.swizzle);
    if (!x.at || uint64_t(x.at) + x.size > 1ull << 32) return "a copy outside of the memory";
  }
  return "";
}
// What the console's processor does: the points, one after the other. Both sides have points of the same size.
std::string copyPoints(uint8_t* mem, const CopySide& from, const CopySide& to) {
  const uint32_t block = isPacked(to.s.format) ? 4 : 1, width = std::max(1u, to.s.width >> to.level), height = std::max(1u, to.s.height >> to.level);
  const uint32_t w = std::min({(width + block - 1) / block, from.l.pitch, to.l.pitch}), h = std::min({(height + block - 1) / block, from.l.height, to.l.height}), unit = from.l.bits / 8;
  static thread_local std::vector<uint8_t> all;  // games do this hundreds of times for one picture while they load a part of their world
  if (all.size() < size_t(w) * h * unit) all.resize(size_t(w) * h * unit);
  if (!unshuffle(from.l, w, h, from.layer, from.swizzle, from.s.forDepth, mem + from.at, from.size, all.data())) return "a copy of points outside of the picture";
  if (!shuffle(to.l, w, h, to.layer, to.swizzle, to.s.forDepth, all.data(), mem + to.at, to.size)) return "a copy to points outside of the picture";
  if (all.size() > 16 << 20) all = {};
  return "";
}
}  // namespace
std::string Gpu::copyInMemory(uint8_t* mem, const uint32_t* a, Places& where, bool check) {
  CopySide side[2];
  if (std::string e = copySides(a, side); !e.empty()) return e;
  where = {side[0].at, side[0].size, side[1].at, side[1].size};
  return check || side[0].l.bits != side[1].l.bits ? "" : copyPoints(mem, side[0], side[1]);
}
std::string Gpu::copy(const uint32_t* a) {
  CopySide side[2];
  if (std::string e = copySides(a, side); !e.empty()) return e;
  const CopySide &from = side[0], &to = side[1];
  if (from.l.bits != to.l.bits) return "";  // the console does nothing either
  const uint32_t width = std::max(1u, to.s.width >> to.level), height = std::max(1u, to.s.height >> to.level);

  // Did the program draw the source? Then it is in the graphics chip's memory.
  std::vector<Drawn*> there = drawnIn(from.at, from.size);
  std::stable_partition(there.begin(), there.end(), [&](const Drawn* x) { return x->target.address == from.part; });  // the picture itself before anything else in its memory
  for (const Drawn* x : there) {
    const Target t = x->target;
    Target into{to.part, width, height, from.s.forDepth || t.pixels >= Pixels::Depth16 ? depthPixels(to.s.format) : colorPixels(to.s.format)};
    bool other = false;
    if (t.address != from.part) { for (uint32_t z = 0; z < from.l.depth && !other; z++) other = partOf(from.s, from.image, from.smaller, from.level, z, from.swizzle) == t.address; if (other) continue; }  // another layer
    if (t.address != from.part || t.width != std::max(1u, from.s.width >> from.level) || t.height != std::max(1u, from.s.height >> from.level) || width != t.width || height != t.height || into.pixels == Pixels::None || (into.pixels != t.pixels && (t.pixels > Pixels::Rgba8Srgb || into.pixels > Pixels::Rgba8Srgb))) {
      const std::string what = std::string("copying a picture of ") + std::to_string(t.width) + "x" + std::to_string(t.height) + " " + name(t.pixels) + " that it drew to one of " + std::to_string(to.s.width) + "x" + std::to_string(to.s.height) + ", format " + hex(to.s.format) + ", size " + std::to_string(to.level) + ", layer " + std::to_string(to.layer);
      if (rougher(what + ": what is in the memory is copied")) break;
      return notYet(what);
    }
    if (std::string e = renderer_.copy(t, into); !e.empty()) return e;
    drawnOn(into);
    return "";
  }
  if (std::string e = copyPoints(mem_, from, to); !e.empty()) return e;
  touched(to.at, to.size);
  return "";
}
// Programs copy the depth into a picture of colors, to read it in a shader: they draw over all of it in a special state. As in Cemu, this is one copy for us.
// Into a picture of single numbers, the depth itself is copied. The other formats exist for depth, too: then it stays a depth picture, and a shader finds it as one.
std::string Gpu::depthToColor() {
  const Target c = color(0), z = depth();
  if (!c.address || !z.address || z.pixels == Pixels::None) return notYet("copying a depth that is not there");
  if (c.address == z.address) return "";  // the console only changes the order of the points
  if (c.width != z.width || c.height != z.height) return notYet("copying a depth of " + std::to_string(z.width) + "x" + std::to_string(z.height) + " to a picture of " + std::to_string(c.width) + "x" + std::to_string(c.height));
  Target from = z;
  smoothed(from);
  const uint32_t format = regs_[CB_COLOR0_INFO] >> 2 & 0x3F;
  const bool numbers = c.pixels == Pixels::R32f && z.pixels != Pixels::Depth16;
  if (!numbers && format != (z.pixels == Pixels::Depth16 ? 5u : z.pixels == Pixels::Depth24Stencil8 ? 0x11u : z.pixels == Pixels::Depth32 ? 0xEu : 0x1Cu)) return notYet(std::string("copying a depth in ") + name(z.pixels) + " to colors of format " + hex(format));
  const Target into{c.address, z.width, z.height, numbers ? Pixels::R32f : z.pixels};
  if (std::string e = renderer_.copy(from, into); !e.empty()) return e;
  drawnOn(into);
  return "";
}

// Shapes that Vulkan does not have, or not on every chip, become triangles or lines. False: we cannot do that yet.
bool Gpu::assemble(Draw& d, bool cuts) {  // cuts: ~0 in the indices starts a new strip
  std::vector<uint32_t> from;
  auto listed = [&] {
    if (!d.indices.empty()) return from.swap(d.indices);
    from.resize(d.count);
    for (uint32_t k = 0; k < d.count; k++) from[k] = k;
  };
  std::vector<uint32_t>& to = d.indices;
  switch (d.primitive) {
    case 1: case 2: case 3: case 4: case 6: if (!cuts) return true; break;
    case 5: case 0x12: case 0x13: case 0x14: break;
    default: return false;
  }
  listed();
  const uint32_t kind = d.primitive;
  for (size_t start = 0; start < from.size();) {  // from one cut to the next
    size_t end = start;
    while (end < from.size() && !(cuts && from[end] == ~0u)) end++;
    const uint32_t* v = &from[start];
    const size_t n = end - start;
    auto triangle = [&](uint32_t a, uint32_t b, uint32_t c) { to.insert(to.end(), {a, b, c}); };
    switch (kind) {
      case 2: for (size_t k = 0; k + 2 <= n; k++) to.push_back(v[k]); break;
      case 3: case 0x12: for (size_t k = 0; k + 2 <= n; k++) to.insert(to.end(), {v[k], v[k + 1]}); if (kind == 0x12 && n > 2) to.insert(to.end(), {v[n - 1], v[0]}); break;
      case 4: for (size_t k = 0; k + 3 <= n; k += 3) triangle(v[k], v[k + 1], v[k + 2]); break;
      case 5: for (size_t k = 1; k + 2 <= n; k++) triangle(v[0], v[k], v[k + 1]); break;
      case 6: for (size_t k = 0; k + 3 <= n; k++) if (k & 1) triangle(v[k + 1], v[k], v[k + 2]); else triangle(v[k], v[k + 1], v[k + 2]); break;
      case 0x13: for (size_t k = 0; k + 4 <= n; k += 4) triangle(v[k], v[k + 1], v[k + 2]), triangle(v[k], v[k + 2], v[k + 3]); break;
      case 0x14: for (size_t k = 0; k + 4 <= n; k += 2) triangle(v[k], v[k + 1], v[k + 2]), triangle(v[k + 2], v[k + 1], v[k + 3]); break;
    }
    start = end + 1;
  }
  d.primitive = kind == 2 || kind == 3 || kind == 0x12 ? 2 : 4;
  d.count = uint32_t(to.size());
  return true;
}

// The indices and vertices of a draw, in the order that our graphics chip wants. d.count = 0: there is nothing to draw.
std::string Gpu::gather(Draw& d, const std::vector<Input>& inputs, uint32_t count, bool indexed, uint32_t indices, uint32_t& number) {
  d.count = count;

  const uint32_t first = regs_[BASE_VERTEX];
  uint32_t lowest = 0;
  number = count;
  bool cuts = false;
  if (indexed) {
    const bool wide = indexType_ == 9;
    if (!wide && indexType_ != 4) return notYet("index type " + hex(indexType_));
    if (uint64_t(indices) + uint64_t(count) * (wide ? 4 : 2) > 1ull << 32) return "indices outside of the memory";
    d.indices.resize(count);
    uint32_t highest = 0;
    lowest = ~0u;
    const uint32_t cut = regs_[VGT_MULTI_PRIM_IB_RESET_INDX] & (wide ? ~0u : 0xFFFFu);  // in a strip, this number starts a new one
    const bool strip = d.primitive == 3 || d.primitive == 5 || d.primitive == 6;
    if (!strip && !wide) for (uint32_t k = 0; k < count; k++) {
      uint16_t i;
      memcpy(&i, mem_ + indices + 2 * k, 2);
      i = __builtin_bswap16(i);
      d.indices[k] = i; lowest = std::min<uint32_t>(lowest, i); highest = std::max<uint32_t>(highest, i);
    } else for (uint32_t k = 0; k < count; k++) {
      const uint32_t i = d.indices[k] = wide ? rd32(mem_, indices + 4 * k) : rd16(mem_, indices + 2 * k);
      if (i == cut && strip) { cuts = true; d.indices[k] = ~0u; continue; }
      lowest = std::min(lowest, i); highest = std::max(highest, i);
    }
    if (lowest > highest) { d.count = 0; return ""; }  // nothing but cuts
    number = highest - lowest + 1;
    if (number > 1 << 24 || !number) return "indices that are too far apart";
    if (!cuts) { if (lowest) for (uint32_t& i : d.indices) i -= lowest; }
    else for (uint32_t& i : d.indices) if (i != ~0u) i -= lowest;
  }
  if (!assemble(d, cuts)) return notYet("primitive type " + std::to_string(d.primitive));
  if (!d.count) return "";
  d.firstVertex = first + lowest;
  collect(d, inputs, d.firstVertex, number);
  return "";
}
std::string Gpu::mesh(Draw& d, const std::vector<Input>& inputs, uint32_t count, bool indexed, uint32_t indices) {
  uint32_t number = 0;
  bool usual = renderer_.keepsMeshes() && !inputs.empty() && (!indexed || indexType_ == 4 || indexType_ == 9);
  for (const Input& in : inputs) usual &= !in.to.perInstance && !(in.bytes & 3) && in.stride;
  if (!usual) return gather(d, inputs, count, indexed, indices, number);
  std::vector<uint32_t>& key = meshKey_;
  key.assign({count, indexed ? indices : 0, indexed ? indexType_ : 0, d.primitive, regs_[VGT_MULTI_PRIM_IB_RESET_INDX], regs_[BASE_VERTEX]});
  for (const Input& in : inputs) key.insert(key.end(), {in.buffer, in.offset, in.size, in.stride, in.bytes, in.swap, in.to.slot, uint32_t(in.to.bits) << 24 | uint32_t(in.to.parts) << 16 | uint32_t(in.to.kind) << 8});
  uint64_t print = key.size();
  for (uint32_t w : key) print = (print ^ w) * 0x9E3779B97F4A7C15ull, print ^= print >> 29;
  Mesh& m = meshes_[print];
  if (m.key != key) { drop(m); m = {}; m.key = key; }
  const bool today = m.usedAt == swaps_;
  m.usedAt = swaps_;
  if (m.strange || swaps_ < m.restUntil) return gather(d, inputs, count, indexed, indices, number);
  const auto contents = [](const Draw& x) {
    uint64_t h = x.count;
    for (uint8_t b : x.vertices) h = (h ^ b) * 0x100000001B3ull;
    for (uint32_t w : x.indices) h = (h ^ w) * 0x100000001B3ull;
    return h;
  };
  if (m.id && !m.given) drop(m), m.restUntil = swaps_ + 8;  // it was never drawn
  if (m.id) {
    bool same = true;
    for (Range& r : m.ranges) if (versionOf(r) != r.version) { same = false; break; }
    if (same) {
      if (doubts) {
        Draw again{};
        again.primitive = d.primitive;
        if (std::string e = gather(again, inputs, count, indexed, indices, number); !e.empty()) return e;
        if (contents(again) != m.print || again.count != m.count || again.primitive != m.primitive || again.firstVertex != m.first) return "graphics: a kept mesh is not what the program has in its memory now";
      }
      describe(d, inputs);
      d.count = m.count; d.primitive = m.primitive; d.firstVertex = m.first;
      d.mesh = m.id; d.meshKept = true;
      meshesUsedAgain++;
      return "";
    }
    drop(m);
    if (++m.changes >= 3) m.changes = 0, m.restUntil = swaps_ + 60 + print % 64;  // it moves: looking for changes would only take time
  } else if (!today && m.count == 0) {  // the first time: perhaps it is never used again
    m.count = 1;
    return gather(d, inputs, count, indexed, indices, number);
  }
  if (swaps_ < m.restUntil) return gather(d, inputs, count, indexed, indices, number);
  // First the state of the memory, then its contents: a change in between shows the next time.
  m.ranges.clear();
  if (indexed) {
    const uint32_t bytes = count * (indexType_ == 9 ? 4 : 2);
    if (uint64_t(indices) + bytes > 1ull << 32) return gather(d, inputs, count, indexed, indices, number);
    m.ranges.push_back({indices, bytes, 0});
    m.ranges[0].version = versionOf(m.ranges[0]);
  }
  const uint32_t was = d.primitive;
  if (std::string e = gather(d, inputs, count, indexed, indices, number); !e.empty() || !d.count) return e;
  const size_t ofIndices = m.ranges.size();
  for (const Input& in : inputs) {
    const uint64_t from = in.buffer + uint64_t(d.firstVertex) * in.stride + in.offset, to = from + uint64_t(number - 1) * in.stride + in.bytes;
    if (to > in.buffer + roomOf(in)) { m.strange = true; return ""; }  // partly outside of its buffer
    bool joined = false;  // with the other parts of the same vertices
    for (size_t k = ofIndices; k < m.ranges.size() && !joined; k++) {
      Range& r = m.ranges[k];
      const uint64_t low = std::min<uint64_t>(r.address, from), high = std::max<uint64_t>(uint64_t(r.address) + r.bytes, to);
      if (high - low <= std::max<uint64_t>(r.bytes, to - from) + in.stride) r.address = uint32_t(low), r.bytes = uint32_t(high - low), joined = true;
    }
    if (!joined) m.ranges.push_back({uint32_t(from), uint32_t(to - from), 0});
  }
  for (size_t k = ofIndices; k < m.ranges.size(); k++) m.ranges[k].version = versionOf(m.ranges[k]);
  d.primitive = was;
  d.vertices.clear(); d.perInstance.clear(); d.indices.clear(); d.attributes.clear(); d.stride = d.instanceStride = 0;
  if (std::string e = gather(d, inputs, count, indexed, indices, number); !e.empty() || !d.count) return e;
  m.count = d.count; m.primitive = d.primitive; m.first = d.firstVertex;
  if (doubts) m.print = contents(d);
  m.bytes = d.vertices.size() + 4 * d.indices.size();
  if (keptBytes_ + m.bytes > MOST_KEPT) return "";  // no room: it is drawn, but not kept
  keptBytes_ += m.bytes;
  m.id = d.mesh = nextMesh_++;
  fresh_ = &m;
  return "";
}

namespace {
float halfToFloat(uint32_t h) {
  const uint32_t power = h >> 10 & 31, rest = h & 1023;
  const float v = power == 31 ? (rest ? NAN : INFINITY) : power ? std::ldexp(float(1024 + rest), int(power) - 25) : std::ldexp(float(rest), -24);
  return h & 0x8000 ? -v : v;
}
// One input of a vertex, as the graphics chip reads it and our shaders then change it (see Translator::run).
void readInput(const Attribute& a, const VertexInput& in, const uint8_t* from, uint32_t* to) {
  const auto bits = [](float f) { uint32_t b; memcpy(&b, &f, 4); return b; };
  uint32_t parts[4]{};
  const bool isSigned = in.kind == VertexInput::Sint || in.kind == VertexInput::SintToFloat || a.kind == Attribute::Snorm || a.kind == Attribute::Sint;
  const auto cut = [&](uint32_t v, uint32_t size, bool s) { return size == 32 ? v : s ? uint32_t(int32_t(v << (32 - size)) >> (32 - size)) : v & ((1u << size) - 1); };
  if (in.kind >= VertexInput::Packed) {
    uint32_t all;
    memcpy(&all, from, 4);
    const uint32_t how = in.kind & 15;
    for (uint32_t c = 0; c < 4; c++) {
      const uint32_t size = c == 3 ? 2 : 10;
      const bool s = how == VertexInput::Sint || how >= VertexInput::SintToFloat;
      const uint32_t v = cut(all >> 10 * c, size, s);
      parts[c] = how == VertexInput::Float ? bits(float(v) / float((1 << size) - 1)) : how == VertexInput::SintToFloat + 1 ? bits(std::max(float(int32_t(v)) / float((1 << (size - 1)) - 1), -1.0f))
               : how == VertexInput::UintToFloat ? bits(float(v)) : how == VertexInput::SintToFloat ? bits(float(int32_t(v))) : v;
    }
  } else for (uint32_t c = 0; c < a.parts; c++) {
    uint32_t v = 0;
    memcpy(&v, from + a.bits / 8 * c, a.bits / 8);
    v = cut(v, a.bits, isSigned);
    if (a.kind == Attribute::Float) parts[c] = a.bits == 32 ? v : bits(halfToFloat(uint16_t(v)));
    else if (a.kind == Attribute::Unorm) parts[c] = bits(float(v) / float((1u << a.bits) - 1));
    else if (a.kind == Attribute::Snorm) parts[c] = bits(std::max(float(int32_t(v)) / float((1u << (a.bits - 1)) - 1), -1.0f));
    else parts[c] = in.kind == VertexInput::UintToFloat ? bits(float(v)) : in.kind == VertexInput::SintToFloat ? bits(float(int32_t(v))) : v;
  }
  for (uint32_t c = 0; c < 4; c++) if (in.order[c] <= 5) to[c] = in.order[c] < 4 ? parts[in.order[c]] : in.order[c] == 5 ? 0x3F800000 : 0;
}
}  // namespace

// The results of the vertex shader go into the program's memory. Which registers say where: as in Cemu's LatteStreamoutGPU.cpp.
std::string Gpu::streamOut(uint32_t count, bool indexed, uint32_t indices) {
  const Doing doing(Work::Vertices);
  Draw d{};
  d.primitive = regs_[VGT_PRIMITIVE_TYPE];
  const uint32_t corners = d.primitive == 1 ? 1 : d.primitive == 2 ? 2 : d.primitive == 4 ? 3 : d.primitive == 0x13 ? 4 : 0;
  if (!corners) return notYet("stream out of primitive type " + std::to_string(d.primitive));
  Program* p = nullptr;
  if (std::string e = program(SQ_PGM_START_VS, "vertex", p); !e.empty()) return e;
  if (!p->evaluator) {
    std::string e;
    p->evaluator = makeEvaluator(p->code.data(), p->code.size(), e);
    if (!p->evaluator) return e + ". It is for stream out, in vertex shader " + p->name;
  }
  if (corners == 4) d.primitive = 1;  // squares are not taken apart: each corner is written once, in the program's order
  if (!p->evaluator->writes) return "";
  VertexState state;
  std::vector<Input> inputs;
  if (regs_[SQ_PGM_START_FS]) if (std::string e = readFetchShader(state, inputs); !e.empty()) return e;
  d.instances = instances_;
  uint32_t number = 0;
  if (std::string e = gather(d, inputs, count - count % corners, indexed, indices, number); !e.empty() || !d.count) return e;
  Evaluation go;
  go.vertices = d.count; go.instances = d.instances; go.first = d.firstVertex;
  go.indices = d.indices.empty() ? nullptr : d.indices.data();
  go.registers = &regs_[VERTEX_CONSTANTS_START];
  for (uint32_t n = 0; n < 16; n++) {
    const uint32_t *r = &regs_[VERTEX_BLOCKS + 7 * n], size = blockSize(r);
    if (r[0] && uint64_t(r[0]) + size <= 1ull << 32) go.blocks[n] = {mem_ + r[0], size};
  }
  for (const Attribute& a : d.attributes) go.inputs |= 1u << a.slot;
  go.fetch = [&](uint32_t vertex, uint32_t instance, uint32_t (*to)[4]) {
    for (const Attribute& a : d.attributes) readInput(a, state.inputs[a.slot], a.perInstance ? &d.perInstance[size_t(instance) * d.instanceStride + a.offset] : &d.vertices[size_t(vertex) * d.stride + a.offset], to[a.slot]);
  };
  uint64_t written[4]{};
  for (uint32_t n = 0; n < 4; n++) {
    if (!(p->evaluator->writes >> n & 1)) continue;
    const uint32_t start = regs_[VGT_STRMOUT_BUFFER_BASE_0 + 4 * n] << 8, size = regs_[VGT_STRMOUT_BUFFER_SIZE_0 + 4 * n] << 2, stride = regs_[VGT_STRMOUT_VTX_STRIDE_0 + 4 * n] << 2;
    if (!start || uint64_t(start) + size > 1ull << 32) return "stream out into a buffer that the program did not set";
    if (!stride) return "stream out without the size of a vertex";
    if (streamed_[n] >= size) continue;  // it is full
    const uint32_t room = (size - streamed_[n]) / (stride * corners) * (stride * corners);  // only whole triangles
    go.out[n] = {mem_ + start + streamed_[n], room, stride};
    written[n] = std::min<uint64_t>(room, uint64_t(go.vertices) * go.instances * stride);
  }
  if (std::string e = p->evaluator->run(go); !e.empty()) return e + ". It is for stream out, in vertex shader " + p->name;
  for (uint32_t n = 0; n < 4; n++) if (written[n]) {
    touched((regs_[VGT_STRMOUT_BUFFER_BASE_0 + 4 * n] << 8) + streamed_[n], written[n]);
    streamed_[n] += uint32_t(written[n]);
  }
  streams++;
  return "";
}

std::string Gpu::draw(uint32_t count, bool indexed, uint32_t indices) {
  if (!count || !instances_) return "";
  if (count > 1 << 24) return "a draw with too many vertices";
  Draw& d = now_;
  d.startAgain();
  fresh_ = nullptr;
  const uint32_t clip = regs_[PA_CL_CLIP_CNTL], mode = regs_[PA_SU_SC_MODE_CNTL], z = regs_[DB_DEPTH_CONTROL], control = regs_[CB_COLOR_CONTROL], mask = regs_[CB_TARGET_MASK];
  if (regs_[VGT_GS_MODE] & 3) return notYet("geometry shaders");
  if (regs_[VGT_STRMOUT_EN] & 1) if (std::string e = streamOut(count, indexed, indices); !e.empty()) return e;
  if (clip & 1 << 22) return "";  // the rasterizer is switched off: nothing can be seen of it
  // Say no to everything that would change the picture and that we do not do yet.
  if (regs_[DB_ALPHA_TO_MASK] & 1 && !rougher("transparency made of small dots (alpha to mask) is drawn without the dots")) return notYet("alpha to mask");
  if (control & 2) return notYet("one color for several pictures");
  if ((control >> 16 & 0xFF) != 0xCC) return notYet("logic operation " + hex(control >> 16 & 0xFF));
  if (const uint32_t state = regs_[DB_RENDER_CONTROL] >> 24) return state == 5 ? depthToColor() : notYet("drawing in the special state " + std::to_string(state));
  // Each side of a triangle may be filled, or drawn as lines or points. What is left out anyway does not matter.
  if (mode >> 3 & 3 && ((!(mode & 1) && (mode >> 5 & 7) != 2) || (!(mode & 2) && (mode >> 8 & 7) != 2)) && (d.primitive = regs_[VGT_PRIMITIVE_TYPE]) >= 4) return notYet("polygons drawn as lines or points");
  d.primitive = regs_[VGT_PRIMITIVE_TYPE];
  if (d.primitive == 2 || d.primitive == 3 || d.primitive == 0x12) { if ((regs_[PA_SU_LINE_CNTL] & 0xFFFF) > 8) return notYet("lines wider than a point"); }
  else if (d.primitive != 1 && (d.primitive < 4 || d.primitive > 6) && d.primitive != 0x13 && d.primitive != 0x14) return notYet("primitive type " + std::to_string(d.primitive));

  VertexState state;
  std::vector<Input>& inputs = inputs_;
  inputs.clear();
  for (uint32_t n = 0; n < 8; n++) {
    if ((control >> 4 & 7) == 1 || !(mask >> 4 * n & 15) || !(regs_[CB_SHADER_MASK] >> 4 * n & 15) || !regs_[CB_COLOR0_BASE + n] || !regs_[CB_COLOR0_INFO + n]) continue;
    d.colors.resize(n + 1);
    d.colors[n] = {color(int(n)), mask >> 4 * n & 15, bool(control >> (8 + n) & 1), regs_[CB_BLEND0_CONTROL + n]};
    smoothed(d.colors[n].target);
    if (d.colors[n].target.pixels == Pixels::None) return badTarget(d.colors[n].target, false);
  }
  d.depth = depth();
  smoothed(d.depth);
  if (!d.depth.address) d.depth = {};
  if (d.depth.address && d.depth.pixels == Pixels::None) return badTarget(d.depth, true);
  if (regs_[SQ_PGM_START_FS]) if (std::string e = readFetchShader(state, inputs); !e.empty()) return e;
  if (std::string e = shaders(d, state); !e.empty()) return e;
  if (d.vertexShader->readsVertices && !regs_[SQ_PGM_START_FS]) return "a draw without a description of its vertices";
  if (!d.vertexShader->readsVertices) inputs.clear();

  if (d.colors.empty() && !d.depth.address) return "";  // nothing to paint on
  d.instances = instances_;
  if (std::string e = mesh(d, inputs, count, indexed, indices); !e.empty()) return e;
  if (!d.count) return "";

  const float xs = asFloat(regs_[PA_CL_VPORT_XSCALE]), xo = asFloat(regs_[PA_CL_VPORT_XSCALE + 1]), ys = asFloat(regs_[PA_CL_VPORT_XSCALE + 2]), yo = asFloat(regs_[PA_CL_VPORT_XSCALE + 3]),
              zs = asFloat(regs_[PA_CL_VPORT_XSCALE + 4]), zo = asFloat(regs_[PA_CL_VPORT_XSCALE + 5]);
  d.halfZ = clip & 1 << 19;
  d.viewport = {xo - xs, yo - ys, 2 * xs, 2 * ys, d.halfZ ? zo : zo - zs, zo + zs};
  if (!(xs > 0) || ys == 0) return "";  // nothing can be seen
  const uint32_t tl = regs_[PA_SC_GENERIC_SCISSOR_TL], br = regs_[PA_SC_GENERIC_SCISSOR_BR];
  const int32_t left = tl & 0x7FFF, top = tl >> 16 & 0x7FFF, most = 0x7FFF;
  int32_t right = br & most, bottom = br >> 16 & most;  // never outside of the smallest picture
  for (const Canvas& c : d.colors) if (c.target.address) right = std::min<int32_t>(right, c.target.width), bottom = std::min<int32_t>(bottom, c.target.height);
  if (d.depth.address) right = std::min<int32_t>(right, d.depth.width), bottom = std::min<int32_t>(bottom, d.depth.height);
  if (right <= left || bottom <= top) return "";
  d.scissor = {left, top, right - left, bottom - top};

  for (int k = 0; k < 4; k++) d.blendColor[k] = asFloat(regs_[CB_BLEND_RED + k]);
  if (z & 1 && (d.depth.pixels == Pixels::Depth24Stencil8 || d.depth.pixels == Pixels::Depth32Stencil8)) {
    auto side = [&](uint32_t how, uint32_t with) { return StencilSide{how & 7, how >> 3 & 7, how >> 9 & 7, how >> 6 & 7, with & 0xFF, with >> 8 & 0xFF, with >> 16 & 0xFF}; };
    d.stencil = true;
    d.front = side(z >> 8, regs_[DB_STENCILREFMASK]);
    d.back = z & 0x80 ? side(z >> 20, regs_[DB_STENCILREFMASK_BF]) : d.front;
  }
  bool sides = false;  // the back of the triangles gets a drawing of its own
  float backSteep = 0, backSteps = 0;
  bool backOffset = false;
  if (mode & 0x3800 && d.depth.address) {  // Vulkan has one offset for both sides of a triangle
    const bool lines = d.primitive < 4, front = mode & 0x800, back = mode & 0x1000;
    const uint32_t* r = &regs_[PA_SU_POLY_OFFSET_FRONT_SCALE];
    if (lines && mode & 0x2000) return notYet("points or lines with an offset");
    sides = !lines && !(mode & 3) && (front != back || (front && (r[0] != r[2] || r[1] != r[3])));
    backOffset = back; backSteep = asFloat(r[2]) / 16; backSteps = asFloat(r[3]);
    if (!lines && mode & 1) r += 2;
    d.offset = !lines && (mode & 1 ? back : front);
    d.offsetSteep = asFloat(r[0]) / 16; d.offsetSteps = asFloat(r[1]); d.offsetMost = asFloat(regs_[PA_SU_POLY_OFFSET_CLAMP]);
  }
  d.anyDepth = clip & 3 << 26;
  if (d.depth.address) { d.depthTest = z & 2; d.depthWrite = d.depthTest && z & 4; d.depthCompare = z >> 4 & 7; }
  d.cullFront = mode & 1; d.cullBack = mode & 2; d.clockwise = mode & 4;
  for (const TextureUse& u : d.textures) {
    if (u.texture) continue;
    if (u.drawn.address == d.depth.address && !d.depthTest && !d.stencil && !d.colors.empty()) d.depth = {};  // set, but not used
    if (u.drawn.address == d.depth.address) return notYet("reading the depth that it is drawing on");
    for (const Canvas& c : d.colors) if (u.drawn.address == c.target.address) return notYet("reading the picture that it is drawing on");
  }
  Target on[9];  // the renderer may take the draw apart
  size_t targets = 0;
  for (const Canvas& c : d.colors) if (c.target.address) on[targets++] = c.target;
  if (d.depth.address && (d.depthWrite || d.stencil)) on[targets++] = d.depth;
  std::optional<Draw> other;
  if (sides) {
    if (d.mesh && !d.meshKept) {  // the first drawing gives it to the renderer
      std::vector<uint8_t> vertices; std::vector<uint32_t> indices;
      vertices.swap(d.vertices); indices.swap(d.indices);
      other = d;
      vertices.swap(d.vertices); indices.swap(d.indices);
      other->meshKept = true;
    } else other = d;
    d.cullBack = true;
    other->cullFront = true; other->offset = backOffset; other->offsetSteep = backSteep; other->offsetSteps = backSteps;
  }
  const auto give = [&](Draw& x) -> std::string {
    const Doing doing(Work::Drawing);
    draws++;
    std::string e = renderer_.draw(x);
    if (!e.empty()) draws--;
    return e;
  };
  if (!d.depthTest && d.count <= 600 && !d.colors.empty() && flat_.size() < 400) for (const TextureUse& u : d.textures) if (u.texture) { flat_.push_back({u.texture->print, u.texture->width, u.texture->height, d.count}); break; }
  if (std::string e = give(d); !e.empty()) return e;
  if (fresh_) fresh_->given = true;
  if (other) if (std::string e = give(*other); !e.empty()) return e;
  for (size_t k = 0; k < targets; k++) drawnOn(on[k]);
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
  std::string draw(Draw& d) override {
    std::string s = std::string("draw ") + d.vertexShader->name + " " + d.pixelShader->name + " primitive " + std::to_string(d.primitive) + " count " + std::to_string(d.count) + " x" + std::to_string(d.instances) + " on" + (d.colors.empty() ? " nothing" : "");
    for (size_t n = 0; n < d.colors.size(); n++) if (d.colors[n].target.address) s += (n ? " and " + std::to_string(n) + ": " : " ") + text(d.colors[n].target);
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
      else s += "drawn " + text(u.drawn) + (u.srgb ? " as srgb" : "") + (u.list ? " as a list" : "");
      for (const TextureUse::Part& p : u.parts) s += ", size " + std::to_string(p.level) + " layer " + std::to_string(p.layer) + " drawn on " + text(p.target);
      s += ", order " + std::to_string(u.order[0]) + std::to_string(u.order[1]) + std::to_string(u.order[2]) + std::to_string(u.order[3]) + ", outside " + std::to_string(a.outside[0]) + std::to_string(a.outside[1]) + std::to_string(a.outside[2]) + "/" + std::to_string(a.border)
         + ", mixed " + std::to_string(a.larger) + std::to_string(a.smaller) + std::to_string(a.levels) + std::to_string(a.slanted) + (a.compares ? ", compares " + std::to_string(a.compare) : "") + numbers(&a.lowest, 3);
    }
    if (!d.indices.empty()) { s += ", indices"; for (size_t k = 0; k < std::min<size_t>(12, d.indices.size()); k++) s += " " + std::to_string(d.indices[k]); }
    s += "\n  viewport" + numbers(d.viewport.data(), 6) + (d.halfZ ? " halfZ" : "") + ", scissor";
    for (int32_t v : d.scissor) s += " " + std::to_string(v);
    s += "\n  channels";
    for (const Canvas& c : d.colors) if (c.target.address) s += " " + std::to_string(c.channels) + ", blend " + (c.blend ? hex(c.blendControl) + numbers(d.blendColor.data(), 4) : "off") + ",";
    if (d.colors.empty()) s += " none,";
    s += std::string(" depth ") + (d.depthTest ? "test " + std::to_string(d.depthCompare) : "off")
       + (d.depthWrite ? " write" : "") + ", cull" + (d.cullFront ? " front" : "") + (d.cullBack ? " back" : "") + (d.clockwise ? ", clockwise is front" : "");
    if (d.stencil) for (const StencilSide* x : {&d.front, &d.back}) { s += x == &d.front ? "\n  stencil" : ", back"; for (uint32_t v : {x->compare, x->fail, x->depthFail, x->pass, x->reference, x->mask, x->writeMask}) s += " " + std::to_string(v); }
    if (d.offset) { const float o[] = {d.offsetSteps, d.offsetSteep, d.offsetMost}; s += "\n  offset" + numbers(o, 3); }
    if (d.anyDepth) s += "\n  any depth";
    line_(s);
    return "";
  }
  std::string show(const Target& c, bool gamepad, uint32_t w, uint32_t h, bool srgb) override { line_("show " + text(c) + (gamepad ? " on the GamePad " : " on the TV ") + std::to_string(w) + "x" + std::to_string(h) + (srgb ? " as sRGB" : "")); return ""; }
  std::string copy(const Target& from, const Target& to) override { line_("copy " + text(from) + " to " + text(to)); return ""; }
  void forget(uint64_t) override {}
  std::string swap() override { line_("swap"); return ""; }
  std::string finish() override { return ""; }
  std::string startCount() override { line_("count"); return ""; }
  std::string endCount(std::function<void(uint64_t)> then) override { line_("counted"); then(0); return ""; }  // nobody draws here

 private:
  static std::string numbers(const float* v, int n) { std::string s; for (int k = 0; k < n; k++) { char b[32]; snprintf(b, sizeof b, " %.6g", double(v[k])); s += b; } return s; }
  static std::string text(const Target& t) { return hex(t.address) + " " + std::to_string(t.width) + "x" + std::to_string(t.height) + " " + name(t.pixels); }
  std::function<void(const std::string&)> line_;
};
}  // namespace
namespace {
struct Nothing : Renderer {
  std::string clear(const Target&, const float*, const Target&, const float*, const uint32_t*) override { return ""; }
  std::string draw(Draw&) override { return ""; }
  std::string show(const Target&, bool, uint32_t, uint32_t, bool) override { return ""; }
  std::string copy(const Target&, const Target&) override { return ""; }
  void forget(uint64_t) override {}
  bool keepsMeshes() const override { return true; }
  std::string swap() override { return ""; }
  std::string finish() override { return ""; }
  std::string endCount(std::function<void(uint64_t)> then) override { then(0); return ""; }
  std::string startCount() override { return ""; }
};
}  // namespace
std::unique_ptr<Renderer> makeNothing() { return std::make_unique<Nothing>(); }
std::unique_ptr<Renderer> makeRecorder(std::function<void(const std::string&)> line) { return std::make_unique<Recorder>(std::move(line)); }

}  // namespace rocsu::gfx
