// The calculations are the same as in shader.cpp, which makes them for the graphics chip, and are tested against the same rules. Here, 16 vertices go through the
// shader together, as on the real chip: who should not take part is masked out.
// Learned from Cemu's LatteDecompilerEmitGLSL.cpp and LatteStreamoutGPU.cpp: where in memory each value goes. The code is our own.
#include "evaluate.h"
#include <algorithm>
#include <cmath>
#include "shader_read.h"

namespace rocsu::gfx {
namespace {
using namespace reading;

constexpr uint32_t LANES = 16;
struct alignas(64) Lanes {
  uint32_t v[LANES];
  uint32_t& operator[](uint32_t k) { return v[k]; }
  uint32_t operator[](uint32_t k) const { return v[k]; }
};
float real(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
uint32_t bits(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
template <class F> Lanes each(F f) { Lanes r; for (uint32_t k = 0; k < LANES; k++) r.v[k] = f(k); return r; }
Lanes all(uint32_t v) { return each([=](uint32_t) { return v; }); }
Lanes both(const Lanes& a, const Lanes& b) { return each([&](uint32_t k) { return a[k] & b[k]; }); }
Lanes without(const Lanes& a, const Lanes& b) { return each([&](uint32_t k) { return a[k] & ~b[k]; }); }
bool any(const Lanes& a) { uint32_t x = 0; for (uint32_t v : a.v) x |= v; return x; }
uint32_t yes(bool b) { return b ? ~0u : 0; }
float zeroWins(float a, float b) { return a == 0 || b == 0 ? 0.0f : a * b; }
uint32_t endless(uint32_t v, uint32_t becomes) { return (v & 0x7FFFFFFF) == 0x7F800000 ? (v & 0x80000000) | becomes : v; }  // other numbers stay
constexpr uint32_t LARGEST = 0x7F7FFFFF;

class Runner : public Evaluator, Reader {
 public:
  Runner(const uint8_t* code, size_t size) : Reader(code, size, true) {}
  std::string prepare() {
    if (std::string e = read(); !e.empty()) return e;
    std::vector<size_t> open;
    end_.resize(steps_.size());
    for (size_t k = 0; k < steps_.size(); k++) {
      const Step& s = steps_[k];
      if (s.kind == Step::Write) writes |= 1u << s.type;
      if (s.kind == Step::LoopStart) open.push_back(k);
      if (s.kind == Step::LoopEnd) end_[open.back()] = k, open.pop_back();
      for (const Look& l : s.looks) if (l.op) return unknown("reading a texture and writing the results to memory");
    }
    code_ = nullptr;  // it is not ours, and not needed any more
    return "";
  }
  std::string run(const Evaluation& e) override {
    e_ = &e;
    std::string error;
    const uint64_t number = uint64_t(e.vertices) * e.instances;
    for (uint64_t at = 0; at < number && error.empty(); at += LANES) error = batch(at, uint32_t(std::min<uint64_t>(LANES, number - at)));
    return error;
  }

 private:
  std::string batch(uint64_t from, uint32_t many);
  std::string clause(const Step& s);
  std::string group(const Step& s, const Group& g);
  std::string calculate(const Alu& a, const Lanes* in, Lanes& r, bool& isReal);
  std::string input(const Step& s, const Group& g, const Alu& a, uint32_t n, Lanes& r);
  std::string uniform(uint32_t binding, uint32_t index, uint32_t part, const Lanes* offset, Lanes& r);
  static uint32_t registerOf(uint32_t n, uint32_t part, uint32_t offset) { return ((offset << 2) + 4 * n + part) & 511; }
  void store(uint32_t n, uint32_t part, const Lanes* offset, const Lanes& v, const Lanes& who) {
    if (!offset) { Lanes& r = r_[4 * n + part]; for (uint32_t k = 0; k < LANES; k++) r.v[k] = (r.v[k] & ~who.v[k]) | (v.v[k] & who.v[k]); return; }
    for (uint32_t k = 0; k < LANES; k++) if (who[k]) r_[registerOf(n, part, (*offset)[k])][k] = v[k];
  }

  std::vector<size_t> end_;  // of each loop
  const Evaluation* e_ = nullptr;
  Lanes r_[512], address_[4], last_[5], predicate_, active_, alive_;
  Lanes now_;                // who takes part in this clause
  Lanes passed_; bool decides_ = false;  // who passed the conditions of this clause, if it has one
};

std::string Runner::uniform(uint32_t binding, uint32_t index, uint32_t part, const Lanes* offset, Lanes& r) {
  const bool registers = binding == REGISTER_BINDING;
  const uint32_t size = registers ? 256 : 4096;
  if (index >= size) { r = all(0); return ""; }
  const uint8_t* data = registers ? reinterpret_cast<const uint8_t*>(e_->registers) : e_->blocks[binding].data;
  const uint32_t bytes = registers ? 4096 : e_->blocks[binding].size;
  if (!data) return "a shader needs uniform block " + std::to_string(binding) + ", but the program did not set it";
  const auto entry = [&](uint32_t n) { uint32_t v = 0; if (16 * n + 4 * part + 4 <= bytes) memcpy(&v, data + 16 * n + 4 * part, 4); return v; };
  if (!offset) r = all(entry(index));
  else r = each([&](uint32_t k) { return entry(std::min(index + (*offset)[k], size - 1)); });
  return "";
}

// The bits of an input, before its sign rules.
std::string Runner::input(const Step& s, const Group& g, const Alu& a, uint32_t n, Lanes& r) {
  const Source& in = a.in[n];
  const uint32_t sel = in.select;
  const Lanes* offset = in.relative && (sel < 192 || sel >= 256) ? &address_[a.index] : nullptr;
  if (sel < 128) { if (offset) r = each([&](uint32_t k) { return r_[registerOf(sel, in.part, (*offset)[k])][k]; }); else r = r_[4 * sel + in.part]; return ""; }
  if (sel < 192) {
    const int k = sel >= 160;
    if (!s.locked[k]) return "damaged shader: a uniform block that was not prepared";
    return uniform(s.bank[k], s.first[k] + (sel & 31), in.part, offset, r);
  }
  if (sel >= 256) return uniform(REGISTER_BINDING, sel - 256, in.part, offset, r);
  switch (sel) {
    case 248: r = all(0); break;
    case 249: r = all(0x3F800000); break;
    case 250: r = all(1); break;
    case 251: r = all(~0u); break;
    case 252: r = all(0x3F000000); break;
    case 253: r = all(g.literal[in.part]); break;
    case 254: r = last_[in.part]; break;
    case 255: r = last_[4]; break;
    default: return unknown("input " + hex(sel) + " of " + a.name);
  }
  return "";
}

// in: bits, without the sign rules. Most calculations are with numbers that have a point: those look at `f`.
std::string Runner::calculate(const Alu& a, const Lanes* in, Lanes& r, bool& isReal) {
  Lanes f[3];
  for (uint32_t n = 0; n < a.inputs; n++) {
    const uint32_t keep = a.in[n].absolute ? 0x7FFFFFFF : ~0u, turn = a.in[n].negative ? 0x80000000 : 0;
    f[n] = each([&](uint32_t k) { return (in[n].v[k] & keep) ^ turn; });
  }
  const auto one = [&](auto how) { isReal = true; r = each([&](uint32_t k) { return bits(how(real(f[0].v[k]))); }); };
  const auto two = [&](auto how) { isReal = true; r = each([&](uint32_t k) { return bits(how(real(f[0].v[k]), real(f[1].v[k]))); }); };
  const auto ask = [&](auto how) { r = each([&](uint32_t k) { return yes(how(real(f[0].v[k]), real(f[1].v[k]))); }); };
  const auto whole = [&](auto how) { r = each([&](uint32_t k) { return uint32_t(how(in[0].v[k], in[1].v[k])); }); };
  const auto whole1 = [&](auto how) { r = each([&](uint32_t k) { return uint32_t(how(in[0].v[k])); }); };
  const auto limit = [&](uint32_t becomes) { r = each([&](uint32_t k) { return endless(r.v[k], becomes); }); };
  if (a.three) {
    const uint32_t op = a.op;
    if (op >= OP3_MULADD && op <= OP3_MULADD_IEEE_D2) {
      static constexpr float BY[] = {1, 2, 4, .5f};
      const float by = BY[op & 3];
      isReal = true;
      if (op < OP3_MULADD_IEEE) r = each([&](uint32_t k) { return bits((zeroWins(real(f[0].v[k]), real(f[1].v[k])) + real(f[2].v[k])) * by); });
      else r = each([&](uint32_t k) { return bits((real(f[0].v[k]) * real(f[1].v[k]) + real(f[2].v[k])) * by); });
      return "";
    }
    const auto pick = [&](auto how) { r = each([&](uint32_t k) { return how(k) ? f[1].v[k] : f[2].v[k]; }); };
    switch (op) {
      case OP3_CNDE: pick([&](uint32_t k) { return real(f[0].v[k]) == 0; }); return "";
      case OP3_CNDGT: pick([&](uint32_t k) { return real(f[0].v[k]) > 0; }); return "";
      case OP3_CNDGE: pick([&](uint32_t k) { return real(f[0].v[k]) >= 0; }); return "";
      case OP3_CNDE_INT: pick([&](uint32_t k) { return in[0].v[k] == 0; }); return "";
      case OP3_CNDGT_INT: pick([&](uint32_t k) { return int32_t(in[0].v[k]) > 0; }); return "";
      case OP3_CNDGE_INT: pick([&](uint32_t k) { return int32_t(in[0].v[k]) >= 0; }); return "";
    }
    return unknown(a.name);
  }
  switch (a.op) {
    case OP2_ADD: two([](float x, float y) { return x + y; }); break;
    case OP2_MUL: two(zeroWins); break;
    case OP2_MUL_IEEE: two([](float x, float y) { return x * y; }); break;
    case OP2_MAX: two([](float x, float y) { return x >= y ? x : y; }); break;
    case OP2_MIN: two([](float x, float y) { return x < y ? x : y; }); break;
    case OP2_MAX_DX10: two([](float x, float y) { return std::fmax(x, y); }); break;
    case OP2_MIN_DX10: two([](float x, float y) { return std::fmin(x, y); }); break;
    case OP2_SETE: two([](float x, float y) { return x == y ? 1.0f : 0.0f; }); break;
    case OP2_SETGT: two([](float x, float y) { return x > y ? 1.0f : 0.0f; }); break;
    case OP2_SETGE: two([](float x, float y) { return x >= y ? 1.0f : 0.0f; }); break;
    case OP2_SETNE: two([](float x, float y) { return x != y ? 1.0f : 0.0f; }); break;
    case OP2_SETE_DX10: ask([](float x, float y) { return x == y; }); break;
    case OP2_SETGT_DX10: ask([](float x, float y) { return x > y; }); break;
    case OP2_SETGE_DX10: ask([](float x, float y) { return x >= y; }); break;
    case OP2_SETNE_DX10: ask([](float x, float y) { return x != y; }); break;
    case OP2_FRACT: one([](float x) { return x - std::floor(x); }); break;
    case OP2_TRUNC: one([](float x) { return std::trunc(x); }); break;
    case OP2_CEIL: one([](float x) { return std::ceil(x); }); break;
    case OP2_RNDNE: one([](float x) { return std::nearbyint(x); }); break;
    case OP2_FLOOR: one([](float x) { return std::floor(x); }); break;
    case OP2_MOV: isReal = a.in[0].absolute || a.in[0].negative || a.scale || a.clamp; r = f[0]; break;
    case OP2_AND_INT: whole([](uint32_t x, uint32_t y) { return x & y; }); break;
    case OP2_OR_INT: whole([](uint32_t x, uint32_t y) { return x | y; }); break;
    case OP2_XOR_INT: whole([](uint32_t x, uint32_t y) { return x ^ y; }); break;
    case OP2_NOT_INT: whole1([](uint32_t x) { return ~x; }); break;
    case OP2_ADD_INT: whole([](uint32_t x, uint32_t y) { return x + y; }); break;
    case OP2_SUB_INT: whole([](uint32_t x, uint32_t y) { return x - y; }); break;
    case OP2_MAX_INT: whole([](uint32_t x, uint32_t y) { return std::max(int32_t(x), int32_t(y)); }); break;
    case OP2_MIN_INT: whole([](uint32_t x, uint32_t y) { return std::min(int32_t(x), int32_t(y)); }); break;
    case OP2_MAX_UINT: whole([](uint32_t x, uint32_t y) { return std::max(x, y); }); break;
    case OP2_MIN_UINT: whole([](uint32_t x, uint32_t y) { return std::min(x, y); }); break;
    case OP2_SETE_INT: whole([](uint32_t x, uint32_t y) { return yes(x == y); }); break;
    case OP2_SETGT_INT: whole([](uint32_t x, uint32_t y) { return yes(int32_t(x) > int32_t(y)); }); break;
    case OP2_SETGE_INT: whole([](uint32_t x, uint32_t y) { return yes(int32_t(x) >= int32_t(y)); }); break;
    case OP2_SETNE_INT: whole([](uint32_t x, uint32_t y) { return yes(x != y); }); break;
    case OP2_SETGT_UINT: whole([](uint32_t x, uint32_t y) { return yes(x > y); }); break;
    case OP2_SETGE_UINT: whole([](uint32_t x, uint32_t y) { return yes(x >= y); }); break;
    case OP2_EXP_IEEE: one([](float x) { return std::exp2(x); }); break;
    case OP2_LOG_IEEE: one([](float x) { return std::log2(std::fmax(x, 0.0f)); }); break;
    case OP2_LOG_CLAMPED: one([](float x) { return std::log2(std::fmax(x, 0.0f)); }); limit(LARGEST); break;
    case OP2_RECIP_IEEE: one([](float x) { return 1 / x; }); break;
    case OP2_RECIP_CLAMPED: one([](float x) { return 1 / x; }); limit(LARGEST); break;
    case OP2_RECIP_FF: one([](float x) { return 1 / x; }); limit(0); break;
    case OP2_RECIPSQRT_IEEE: one([](float x) { return 1 / std::sqrt(x); }); break;
    case OP2_RECIPSQRT_CLAMPED: one([](float x) { return 1 / std::sqrt(x); }); limit(LARGEST); break;
    case OP2_RECIPSQRT_FF: one([](float x) { return 1 / std::sqrt(x); }); limit(0); break;
    case OP2_SQRT_IEEE: one([](float x) { return std::sqrt(x); }); break;
    case OP2_SIN: one([](float x) { return std::sin(x * 6.2831853071795865f); }); break;  // counts whole turns
    case OP2_COS: one([](float x) { return std::cos(x * 6.2831853071795865f); }); break;
    case OP2_FLT_TO_INT: r = each([&](uint32_t k) { const float x = real(f[0].v[k]); return x != x ? 0u : x >= 2147483648.0f ? 0x7FFFFFFFu : x <= -2147483648.0f ? 0x80000000u : uint32_t(int32_t(x)); }); break;
    case OP2_FLT_TO_UINT: r = each([&](uint32_t k) { const float x = real(f[0].v[k]); return !(x > 0) ? 0u : x >= 4294967296.0f ? ~0u : uint32_t(x); }); break;
    case OP2_INT_TO_FLT: isReal = true; whole1([](uint32_t x) { return bits(float(int32_t(x))); }); break;
    case OP2_UINT_TO_FLT: isReal = true; whole1([](uint32_t x) { return bits(float(x)); }); break;
    case OP2_ASHR_INT: whole([](uint32_t x, uint32_t y) { return int32_t(x) >> (y & 31); }); break;
    case OP2_LSHR_INT: whole([](uint32_t x, uint32_t y) { return x >> (y & 31); }); break;
    case OP2_LSHL_INT: whole([](uint32_t x, uint32_t y) { return x << (y & 31); }); break;
    case OP2_MULLO_INT: case OP2_MULLO_UINT: whole([](uint32_t x, uint32_t y) { return x * y; }); break;
    case OP2_MULHI_INT: whole([](uint32_t x, uint32_t y) { return uint64_t(int64_t(int32_t(x)) * int32_t(y)) >> 32; }); break;
    case OP2_MULHI_UINT: whole([](uint32_t x, uint32_t y) { return uint64_t(x) * y >> 32; }); break;
    default: return unknown(a.name);
  }
  return "";
}

std::string Runner::group(const Step& s, const Group& g) {
  // Every instruction of a group sees the registers as they were before it. So first calculate everything, then write.
  struct Result { const Alu* op; Lanes value, who; } results[5];
  struct Place { uint32_t part; Lanes value; } places[5];
  uint32_t many = 0, moved = 0, newLast = 0;
  Lanes last[5], dot, predicate;
  bool dotted = false, predicated = false;
  for (const Alu& a : g.ops) {
    Lanes in[3], r;
    for (uint32_t n = 0; n < a.inputs; n++) if (std::string e = input(s, g, a, n, in[n]); !e.empty()) return e;
    const auto number = [&](const Alu& o, const Lanes& v, uint32_t n) {
      return each([&](uint32_t k) { return (v[k] & (o.in[n].absolute ? 0x7FFFFFFF : ~0u)) ^ (o.in[n].negative ? 0x80000000 : 0); });
    };
    const Lanes applies = a.onlyIf ? each([&](uint32_t k) { return yes((predicate_[k] == 0) == (a.onlyIf == 2)); }) : all(~0u);
    bool isReal = false;
    if (!a.three && isPredicate(a.op)) {
      if (a.write) return unknown(std::string(a.name) + " that also writes a register");
      if (a.onlyIf) return unknown(std::string(a.name) + " that depends on another");
      char kind = 'f';
      uint32_t how = a.op & 3;
      if (a.op == OP2_PRED_SETGT_UINT || a.op == OP2_PRED_SETGE_UINT) kind = 'u', how = a.op == OP2_PRED_SETGT_UINT ? 1 : 2;
      else if (a.op >= OP2_PRED_SETE_INT && a.op <= OP2_PRED_SETNE_INT) kind = 'i', how = a.op - OP2_PRED_SETE_INT;
      else if (a.op < OP2_PRED_SETE || a.op > OP2_PRED_SETNE) return unknown(a.name);  // the others count conditions in a register
      const auto compare = [&](auto x, auto y) { return yes(how == 0 ? x == y : how == 1 ? x > y : how == 2 ? x >= y : x != y); };
      const Lanes x = kind == 'f' ? number(a, in[0], 0) : in[0], y = kind == 'f' ? number(a, in[1], 1) : in[1];
      r = each([&](uint32_t k) { return kind == 'f' ? compare(real(x[k]), real(y[k])) : kind == 'i' ? compare(int32_t(x[k]), int32_t(y[k])) : compare(x[k], y[k]); });
      if (a.setsPredicate) predicate = r, predicated = true;
      if (a.setsActive) passed_ = decides_ ? both(passed_, r) : r, decides_ = true;
      continue;
    }
    if (!a.three && isKill(a.op)) return "damaged shader: a vertex shader that throws points away";
    if (!a.three && isMova(a.op)) {
      if (a.write || a.onlyIf) return unknown(std::string(a.name) + " that also writes a register");
      const Lanes x = number(a, in[0], 0);
      places[moved++] = {a.part, each([&](uint32_t k) {
        int32_t v = int32_t(in[0][k]);
        if (a.op != OP2_MOVA_INT) { const float f = a.op == OP2_MOVA ? std::nearbyint(real(x[k])) : std::floor(real(x[k])); v = f >= -256 && f <= 255 ? int32_t(f) : -256; }
        return uint32_t(v >= -256 && v <= 255 ? v : -256);
      })};
      continue;
    }
    if (!a.three && a.op == OP2_NOP) continue;
    if (!a.three && op2(a.op)->unit == 'R') {  // all four units work on one answer
      if (a.op == OP2_CUBE) return unknown("CUBE in a shader that writes to memory");
      if (!dotted) {
        for (uint32_t c = 0; c < 4; c++) {
          const Alu* o = nullptr;
          for (const Alu& x : g.ops) if (!x.fifth && !x.three && x.op == a.op && x.part == c) o = &x;
          if (!o) return "damaged shader: " + std::string(a.name) + " without all four parts";
          Lanes x, y = all(0);
          if (std::string e = input(s, g, *o, 0, x); !e.empty()) return e;
          if (o->inputs > 1) if (std::string e = input(s, g, *o, 1, y); !e.empty()) return e;
          x = number(*o, x, 0); y = number(*o, y, 1);
          dot = each([&](uint32_t k) {
            const float p = real(x[k]), q = real(y[k]);
            if (a.op == OP2_MAX4) return c && real(dot[k]) >= p ? dot[k] : x[k];
            const float product = a.op == OP2_DOT4 ? zeroWins(p, q) : p * q;
            return bits(c ? real(dot[k]) + product : product);
          });
        }
        dotted = true;
      } else if (g.ops[0].op != a.op) return "damaged shader: two different instructions for all four units";
      r = dot; isReal = true;
    } else if (std::string e = calculate(a, in, r, isReal); !e.empty()) return e;
    static constexpr float BY[] = {1, 2, 4, .5f};
    if (a.scale) { if (!isReal) return unknown(std::string(a.name) + " with a factor"); r = each([&](uint32_t k) { return bits(real(r[k]) * BY[a.scale]); }); }
    if (a.clamp) r = each([&](uint32_t k) { const float x = real(r[k]); return bits(x > 0 ? x < 1 ? x : 1.0f : 0.0f); });
    const uint32_t unit = a.fifth ? 4 : a.part;
    last[unit] = r; newLast |= 1u << unit;
    if (a.write) results[many++] = {&a, r, both(now_, applies)};
  }
  for (uint32_t k = 0; k < many; k++) store(results[k].op->to, results[k].op->part, results[k].op->toRelative ? &address_[results[k].op->index] : nullptr, results[k].value, results[k].who);
  for (uint32_t k = 0; k < moved; k++) { Lanes& to = address_[places[k].part]; to = each([&](uint32_t n) { return now_[n] ? places[k].value[n] : to[n]; }); }
  if (predicated) predicate_ = each([&](uint32_t n) { return now_[n] ? predicate[n] : predicate_[n]; });
  for (uint32_t k = 0; k < 5; k++) if (newLast >> k & 1) last_[k] = last[k];
  return "";
}

std::string Runner::clause(const Step& s) {
  now_ = both(active_, alive_);
  decides_ = false;
  for (Lanes& l : last_) l = all(0);
  if (any(now_)) for (const Group& g : s.groups) if (std::string e = group(s, g); !e.empty()) return e;
  return "";
}

std::string Runner::batch(uint64_t from, uint32_t many) {
  const Evaluation& e = *e_;
  uint32_t vertex[LANES]{}, instance[LANES]{};
  for (uint32_t k = 0; k < many; k++) {
    const uint32_t n = uint32_t((from + k) % e.vertices);
    instance[k] = uint32_t((from + k) / e.vertices);
    vertex[k] = e.indices ? e.indices[n] : n;
  }
  memset(r_, 0, sizeof r_); memset(address_, 0, sizeof address_); predicate_ = all(0);
  active_ = each([&](uint32_t k) { return yes(k < many); }); alive_ = all(~0u);
  r_[0] = each([&](uint32_t k) { return vertex[k] + e.first; });
  r_[3] = each([&](uint32_t k) { return instance[k]; });

  std::vector<Lanes> stack;
  size_t depth = 0;
  struct Loop { size_t start; Lanes active, alive, inside, broke; };  // the last two: who is still going round, and who has left
  std::vector<Loop> loops;
  const auto place = [&](size_t n) -> Lanes& { if (stack.size() <= n) stack.resize(n + 1); return stack[n]; };
  const auto push = [&] { place(depth) = active_; depth++; };
  const auto pop = [&](uint32_t n) { if (n) { depth -= n; active_ = place(depth); } };
  const auto turn = [&] { active_ = without(place(depth - 1), active_); };  // else
  uint32_t steps = 0;
  for (size_t at = 0; at < steps_.size(); at++) {
    if (++steps > 1 << 20) return "a shader with a loop that does not end";
    const Step& s = steps_[at];
    switch (s.kind) {
      case Step::Nothing: case Step::End: case Step::Export: break;  // what it hands over is for drawing. If the program also draws, the graphics chip does that
      case Step::Push: push(); break;
      case Step::Pop: pop(s.pop); break;
      case Step::Else: turn(); break;
      case Step::Calculate: {
        if (s.op == 9) push();
        if (std::string error = clause(s); !error.empty()) return error;
        if (decides_) {
          const Lanes failed = without(now_, passed_);
          if (s.op == 13 || s.op == 14) { if (s.op == 14) loops.back().broke = each([&](uint32_t k) { return loops.back().broke[k] | failed[k]; }); alive_ = without(alive_, failed); }
          else active_ = without(active_, failed);
        }
        if (s.op == 15) turn();
        pop(s.pop);
        break;
      }
      case Step::Read: {
        const Lanes who = both(active_, alive_);
        for (const Look& l : s.looks) {
          const Lanes offset = r_[4 * l.from + l.in[0]];
          Lanes answer[4];
          for (uint32_t c = 0; c < 4; c++) if (l.out[c] < 4) { if (std::string error = uniform(l.texture, l.further, l.out[c], &offset, answer[c]); !error.empty()) return error; } else answer[c] = all(l.out[c] == 5 ? 0x3F800000 : 0);
          for (uint32_t c = 0; c < 4; c++) if (l.out[c] != 7) store(l.to, c, nullptr, answer[c], who);
        }
        break;
      }
      case Step::Fetch: {
        const Lanes who = both(active_, alive_);
        for (uint32_t k = 0; k < many; k++) {
          if (!who[k]) continue;
          uint32_t in[32][4];
          for (uint32_t n = 0; n < 32; n++) if (e.inputs >> n & 1) for (uint32_t c = 0; c < 4; c++) in[n][c] = r_[4 * (n + 1) + c][k];
          e.fetch(vertex[k], instance[k], in);
          for (uint32_t n = 0; n < 32; n++) if (e.inputs >> n & 1) for (uint32_t c = 0; c < 4; c++) r_[4 * (n + 1) + c][k] = in[n][c];
        }
        break;
      }
      case Step::Write: {
        const Evaluation::Out& to = e.out[s.type];
        if (!to.at || !to.stride) break;
        const Lanes who = both(active_, alive_);
        for (uint32_t k = 0; k < many; k++) {
          if (!who[k] || (from + k + 1) * to.stride > to.room) continue;
          for (uint32_t c = 0; c < s.count; c++) {
            const uint64_t where = (from + k) * to.stride + 4 * (s.base + c);
            if (s.mask >> c & 1 && where + 4 <= to.room) memcpy(to.at + where, &r_[4 * s.source + c].v[k], 4);
          }
        }
        break;
      }
      case Step::LoopStart: {
        const Lanes who = both(active_, alive_);
        if (!any(who)) { at = end_[at]; break; }
        loops.push_back({at, active_, alive_, who, all(0)});
        active_ = who; alive_ = all(~0u);
        break;
      }
      case Step::LoopEnd: {
        Loop& l = loops.back();
        l.inside = each([&](uint32_t k) { return l.inside[k] & ~l.broke[k] & (active_[k] | ~alive_[k]); });
        if (any(l.inside)) { active_ = l.inside; alive_ = all(~0u); at = l.start; break; }
        active_ = l.active; alive_ = l.alive;
        loops.pop_back();
        break;
      }
      case Step::Break: case Step::Continue: {
        const Lanes who = both(active_, alive_);
        if (s.kind == Step::Break) loops.back().broke = each([&](uint32_t k) { return loops.back().broke[k] | who[k]; });
        alive_ = without(alive_, who);
        break;
      }
    }
  }
  return "";
}

}  // namespace

std::unique_ptr<Evaluator> makeEvaluator(const uint8_t* code, size_t size, std::string& error) {
  auto r = std::make_unique<Runner>(code, size);
  error = r->prepare();
  if (!error.empty()) return nullptr;
  return r;
}

}  // namespace rocsu::gfx
