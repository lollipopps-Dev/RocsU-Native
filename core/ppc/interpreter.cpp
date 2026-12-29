#include "interpreter.h"
#include <atomic>
#include <cfenv>
#include <cmath>
#include <initializer_list>
#include <cstring>
#include "decode.h"
#include "estimate.h"

namespace rocsu {
namespace {

double D(uint64_t v) { double d; memcpy(&d, &v, 8); return d; }
uint64_t U(double d) { uint64_t v; memcpy(&v, &d, 8); return v; }
bool isNan(uint64_t v) { return (v & 0x7FFFFFFFFFFFFFFF) > 0x7FF0000000000000; }
constexpr uint64_t QUIET = 0x0008000000000000, DEFAULT_NAN = 0x7FF8000000000000, SIGN = 1ull << 63;
constexpr uint64_t SINGLE_BITS = 0xFFFFFFFFE0000000;

void setHostRounding(uint32_t fpscr) {
  static const int modes[4] = {FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD};
  fesetround(modes[fpscr & 3]);
}

// ---- Loads and stores of singles: exact bit moves, see 750CL manual ----
uint64_t singleToDouble(uint32_t x) {
  uint64_t sign = uint64_t(x & 0x80000000) << 32;
  uint32_t exp = (x >> 23) & 255, frac = x & 0x7FFFFF;
  if (exp == 255) return sign | 0x7FF0000000000000 | uint64_t(frac) << 29;
  if (exp) return sign | uint64_t(exp + 896) << 52 | uint64_t(frac) << 29;
  if (!frac) return sign;
  int shift = __builtin_clz(frac) - 8;  // denormal: normalize
  return sign | uint64_t(897 - shift) << 52 | (uint64_t(frac << shift) & 0x7FFFFF) << 29;
}
uint32_t doubleToSingleBits(uint64_t x) {
  uint32_t exp = (x >> 52) & 0x7FF;
  if (exp > 896 || (x & ~SIGN) == 0) return uint32_t((x >> 32) & 0xC0000000) | uint32_t((x >> 29) & 0x3FFFFFFF);
  if (exp >= 874) {
    uint32_t t = uint32_t(0x80000000u | ((x & 0xFFFFFFFFFFFFF) >> 21));
    return (t >> (905 - exp)) | uint32_t((x >> 32) & 0x80000000);
  }
  return uint32_t((x >> 32) & 0x80000000);  // too small: signed zero
}

// ---- Arithmetic ----
enum class Ar { Add, Sub, Mul, Div, Madd };

double raw(Ar op, double a, double b, double c) {
  volatile double x = a, y = b, z = c, r = 0;  // volatile: keep the compiler from moving it across rounding changes
  switch (op) {
    case Ar::Add: r = x + y; break;
    case Ar::Sub: r = x - y; break;
    case Ar::Mul: r = x * z; break;
    case Ar::Div: r = x / y; break;
    case Ar::Madd: r = std::fma(x, z, y); break;
  }
  return r;
}

// Which NaN comes out: the first input that is one (A, B, C), else the standard one.
uint64_t pickNan(uint64_t a, uint64_t b, uint64_t c) {
  for (uint64_t v : {a, b, c}) if (isNan(v)) return v | QUIET;
  return DEFAULT_NAN;
}

// a*c rounds c to 25 bits first when working in single precision, as the real chip does.
uint64_t round25(uint64_t v) {
  if (((v >> 52) & 0x7FF) == 0x7FF) return v;
  return (v & 0xFFFFFFFFF8000000) + (v & 0x8000000);
}

uint64_t toSingle(double exactish) {
  volatile double d = exactish;
  volatile float f = float(d);
  return U(double(f));
}

// Unused inputs must be passed as 0.
uint64_t arith(Ar op, uint64_t a, uint64_t b, uint64_t c, bool single, uint32_t fpscr) {
  if (isNan(a) || isNan(b) || isNan(c)) {
    uint64_t n = pickNan(a, b, c);
    return single ? n & SINGLE_BITS : n;
  }
  if (!single) {
    double r = raw(op, D(a), D(b), D(c));
    return std::isnan(r) ? DEFAULT_NAN : U(r);
  }
  if (op == Ar::Mul || op == Ar::Madd) c = round25(c);
  // Round once, not twice: compute in double toward zero, mark "there was more" in the last bit, then round.
  fesetround(FE_TOWARDZERO);
  feclearexcept(FE_INEXACT);
  double r = raw(op, D(a), D(b), D(c));
  bool inexact = fetestexcept(FE_INEXACT);
  setHostRounding(fpscr);
  if (std::isnan(r)) return DEFAULT_NAN;
  // An exact zero from a sum has a sign that depends on the rounding mode; redo it in the right one.
  if (r == 0 && !inexact) return U(raw(op, D(a), D(b), D(c)));
  uint64_t v = U(r) | (inexact ? 1 : 0);
  return toSingle(D(v));
}
uint64_t negate(uint64_t v) { return isNan(v) ? v : v ^ SIGN; }

// ---- psq_l / psq_st ----
float scaleBy(uint32_t s6) { int s = int32_t(s6 << 26) >> 26; return std::ldexp(1.0f, s); }

uint64_t loadQuant(const State& s, uint32_t ea, uint32_t type, uint32_t scale, uint32_t& size) {
  int32_t v;
  switch (type) {
    case 4: v = rd8(s.mem, ea); size = 1; break;
    case 5: v = rd16(s.mem, ea); size = 2; break;
    case 6: v = int8_t(rd8(s.mem, ea)); size = 1; break;
    case 7: v = int16_t(rd16(s.mem, ea)); size = 2; break;
    default: size = 4; return singleToDouble(rd32(s.mem, ea));
  }
  return U(double(v) / scaleBy(scale));
}
void storeQuant(const State& s, uint32_t ea, uint64_t bits, uint32_t type, uint32_t scale, uint32_t& size) {
  if (type < 4) {
    size = 4;
    uint32_t v = doubleToSingleBits(bits);
    if (!(v & 0x7F800000)) v &= 0x80000000;  // psq_st stores zero instead of a denormal
    wr32(s.mem, ea, v);
    return;
  }
  static const int32_t lo[4] = {0, 0, -128, -32768}, hi[4] = {255, 65535, 127, 32767};
  int k = type - 4;
  double v = D(bits) * scaleBy(scale);
  int32_t r = isNan(bits) ? ((bits & SIGN) ? lo[k] : hi[k]) : v <= lo[k] ? lo[k] : v >= hi[k] ? hi[k] : int32_t(v);
  if (type & 1) { wr16(s.mem, ea, r); size = 2; } else { wr8(s.mem, ea, r); size = 1; }
}

uint64_t toInt(uint64_t v, bool towardZero) {
  uint32_t r;
  double d = D(v);
  if (isNan(v)) r = 0x80000000;
  else {
    double t = towardZero ? std::trunc(d) : std::nearbyint(d);
    r = t >= 2147483647.0 ? 0x7FFFFFFF : t <= -2147483648.0 ? 0x80000000 : uint32_t(int32_t(t));
  }
  uint64_t out = 0xFFF8000000000000 | r;
  if (r == 0 && (v & SIGN)) out |= 1ull << 32;
  return out;
}

}  // namespace

HostRounding::HostRounding(const State& s) : old_(fegetround()) { setHostRounding(s.fpscr); }
HostRounding::~HostRounding() { fesetround(old_); }

Stop step(State& s, uint32_t word) {
  const Insn i{word};
  const Op op = decode(word);
  uint32_t* g = s.gpr;
  uint8_t* m = s.mem;
  const uint32_t rA = g[i.a()], rB = g[i.b()], rD = g[i.d()];
  const uint32_t baseA = i.a() ? rA : 0;
  const uint32_t eaD = baseA + i.simm(), eaX = baseA + rB;
  auto& f = s.fpr;
  const uint64_t *fA = f[i.a()], *fB = f[i.b()], *fC = f[i.c()];
  uint64_t* fD = f[i.d()];

  auto cr0 = [&](uint32_t v) {
    s.cr = (s.cr & 0x0FFFFFFF) | (int32_t(v) < 0 ? 8u : v ? 4u : 2u) << 28 | (s.xer >> 31) << 28;
  };
  auto setCrf = [&](uint32_t n, uint32_t v) { uint32_t sh = 28 - 4 * n; s.cr = (s.cr & ~(15u << sh)) | v << sh; };
  auto logic = [&](uint32_t v) { g[i.a()] = v; if (i.rc()) cr0(v); };
  auto overflow = [&](bool ov) { s.xer = ov ? s.xer | XER_SO | XER_OV : s.xer & ~XER_OV; };
  auto ca = [&](bool c) { s.xer = c ? s.xer | XER_CA : s.xer & ~XER_CA; };
  // x + y + carry; every add and subtract is one of these.
  auto sum = [&](uint32_t x, uint32_t y, uint32_t carry, bool setCa) {
    uint64_t r = uint64_t(x) + y + carry;
    uint32_t v = uint32_t(r);
    if (setCa) ca(r >> 32);
    if (i.oe()) overflow((~(x ^ y) & (x ^ v)) >> 31);
    g[i.d()] = v;
    if (i.rc()) cr0(v);
  };
  const uint32_t carry = (s.xer >> 29) & 1;
  auto res = [&](uint32_t v) { g[i.d()] = v; if (i.rc()) cr0(v); };
  auto cmp = [&](auto x, auto y) { setCrf(i.crf(), (x < y ? 8 : x > y ? 4 : 2) | s.xer >> 31); };
  auto crbit = [&](uint32_t n) { return (s.cr >> (31 - n)) & 1; };
  auto crop = [&](uint32_t v) { uint32_t sh = 31 - i.d(); s.cr = (s.cr & ~(1u << sh)) | (v & 1) << sh; };
  auto single = [&](uint64_t v) { fD[0] = fD[1] = v; };  // single-precision results fill both halves
  auto ar1 = [&](Ar o, uint64_t a, uint64_t b, uint64_t c, bool sg) { return arith(o, a, b, c, sg, s.fpscr); };
  auto ps2 = [&](uint64_t p0, uint64_t p1) { fD[0] = p0; fD[1] = p1; };
  auto fcmp = [&](uint64_t a, uint64_t b) {
    double x = D(a), y = D(b);
    uint32_t c = isNan(a) || isNan(b) ? 1 : x < y ? 8 : x > y ? 4 : 2;
    s.fpscr = (s.fpscr & ~0xF000u) | c << 12;
    setCrf(i.crf(), c);
  };
  auto string = [&](uint32_t ea, uint32_t n, bool load) {  // lswi, lswx, stswi, stswx
    uint32_t r = i.d();
    for (uint32_t k = 0; k < n; k++) {
      uint32_t sh = 24 - 8 * (k & 3);
      if (load) { if (!(k & 3)) g[r] = 0; g[r] |= uint32_t(rd8(m, ea + k)) << sh; }
      else wr8(m, ea + k, g[r] >> sh);
      if ((k & 3) == 3) r = (r + 1) & 31;
    }
  };
  auto psq = [&](uint32_t ea, bool w, uint32_t q, bool load, bool update) {
    uint32_t gqr = s.gqr[q], n = 4;
    if (load) {
      uint64_t p0 = loadQuant(s, ea, gqr >> 16 & 7, gqr >> 24 & 63, n);
      uint64_t p1 = w ? U(1.0) : loadQuant(s, ea + n, gqr >> 16 & 7, gqr >> 24 & 63, n);
      ps2(p0, p1);
    } else {
      storeQuant(s, ea, fD[0], gqr & 7, gqr >> 8 & 63, n);
      if (!w) storeQuant(s, ea + n, fD[1], gqr & 7, gqr >> 8 & 63, n);
    }
    if (update) g[i.a()] = ea;
  };
  const uint32_t psqD = baseA + (int32_t(word << 20) >> 20);
  const uint32_t next = s.pc + 4;
  uint32_t to = next;

  switch (op) {
    // ---- whole numbers ----
    case Op::ADDI: g[i.d()] = eaD; break;
    case Op::ADDIS: g[i.d()] = baseA + (word << 16); break;
    case Op::ADDIC: case Op::ADDIC_RC: {
      uint64_t r = uint64_t(rA) + uint32_t(i.simm());
      ca(r >> 32); g[i.d()] = uint32_t(r);
      if (op == Op::ADDIC_RC) cr0(uint32_t(r));
      break;
    }
    case Op::SUBFIC: { uint64_t r = uint64_t(~rA) + uint32_t(i.simm()) + 1; ca(r >> 32); g[i.d()] = uint32_t(r); break; }
    case Op::MULLI: g[i.d()] = rA * uint32_t(i.simm()); break;
    case Op::ORI: g[i.a()] = rD | i.uimm(); break;
    case Op::ORIS: g[i.a()] = rD | i.uimm() << 16; break;
    case Op::XORI: g[i.a()] = rD ^ i.uimm(); break;
    case Op::XORIS: g[i.a()] = rD ^ i.uimm() << 16; break;
    case Op::ANDI_RC: cr0(g[i.a()] = rD & i.uimm()); break;
    case Op::ANDIS_RC: cr0(g[i.a()] = rD & i.uimm() << 16); break;
    case Op::CMPI: cmp(int32_t(rA), i.simm()); break;
    case Op::CMPLI: cmp(rA, i.uimm()); break;
    case Op::CMP: cmp(int32_t(rA), int32_t(rB)); break;
    case Op::CMPL: cmp(rA, rB); break;
    case Op::ADD: sum(rA, rB, 0, false); break;
    case Op::ADDC: sum(rA, rB, 0, true); break;
    case Op::ADDE: sum(rA, rB, carry, true); break;
    case Op::ADDZE: sum(rA, 0, carry, true); break;
    case Op::ADDME: sum(rA, ~0u, carry, true); break;
    case Op::SUBF: sum(~rA, rB, 1, false); break;
    case Op::SUBFC: sum(~rA, rB, 1, true); break;
    case Op::SUBFE: sum(~rA, rB, carry, true); break;
    case Op::SUBFZE: sum(~rA, 0, carry, true); break;
    case Op::SUBFME: sum(~rA, ~0u, carry, true); break;
    case Op::NEG: sum(~rA, 0, 1, false); break;
    case Op::MULLW: {
      int64_t r = int64_t(int32_t(rA)) * int32_t(rB);
      if (i.oe()) overflow(r != int32_t(r));
      res(uint32_t(r));
      break;
    }
    case Op::MULHW: res(uint32_t((int64_t(int32_t(rA)) * int32_t(rB)) >> 32)); break;
    case Op::MULHWU: res(uint32_t((uint64_t(rA) * rB) >> 32)); break;
    case Op::DIVW: {
      bool ov = rB == 0 || (rA == 0x80000000 && rB == 0xFFFFFFFF);
      if (i.oe()) overflow(ov);
      res(ov ? (int32_t(rA) < 0 ? ~0u : 0) : uint32_t(int32_t(rA) / int32_t(rB)));  // overflow: undefined in the manual
      break;
    }
    case Op::DIVWU: if (i.oe()) overflow(rB == 0); res(rB ? rA / rB : 0); break;
    case Op::AND: logic(rD & rB); break;
    case Op::ANDC: logic(rD & ~rB); break;
    case Op::OR: logic(rD | rB); break;
    case Op::ORC: logic(rD | ~rB); break;
    case Op::XOR: logic(rD ^ rB); break;
    case Op::NOR: logic(~(rD | rB)); break;
    case Op::NAND: logic(~(rD & rB)); break;
    case Op::EQV: logic(~(rD ^ rB)); break;
    case Op::SLW: logic(rB & 32 ? 0 : rD << (rB & 31)); break;
    case Op::SRW: logic(rB & 32 ? 0 : rD >> (rB & 31)); break;
    case Op::SRAW: case Op::SRAWI: {
      uint32_t n = op == Op::SRAWI ? i.b() : rB & 63;
      int64_t v = int32_t(rD), r = v >> n;
      ca(v < 0 && uint64_t(r) << n != uint64_t(v));
      logic(uint32_t(r));
      break;
    }
    case Op::CNTLZW: logic(rD ? __builtin_clz(rD) : 32); break;
    case Op::EXTSB: logic(uint32_t(int8_t(rD))); break;
    case Op::EXTSH: logic(uint32_t(int16_t(rD))); break;
    case Op::RLWINM: case Op::RLWNM: case Op::RLWIMI: {
      uint32_t n = op == Op::RLWNM ? rB & 31 : i.b(), k = maskMbMe(i.mb(), i.me());
      uint32_t v = n ? rD << n | rD >> (32 - n) : rD;
      logic(op == Op::RLWIMI ? (v & k) | (rA & ~k) : v & k);
      break;
    }
    case Op::MFCR: g[i.d()] = s.cr; break;
    case Op::MTCRF: {
      uint32_t k = 0;
      for (int n = 0; n < 8; n++) if (word >> (12 + n) & 1) k |= 15u << (4 * n);
      s.cr = (s.cr & ~k) | (rD & k);
      break;
    }
    case Op::MCRXR: setCrf(i.crf(), s.xer >> 28); s.xer &= 0x0FFFFFFF; break;
    case Op::MCRF: setCrf(i.crf(), s.cr >> (28 - 4 * (i.a() >> 2)) & 15); break;
    case Op::CRAND: crop(crbit(i.a()) & crbit(i.b())); break;
    case Op::CROR: crop(crbit(i.a()) | crbit(i.b())); break;
    case Op::CRXOR: crop(crbit(i.a()) ^ crbit(i.b())); break;
    case Op::CRNAND: crop(~(crbit(i.a()) & crbit(i.b()))); break;
    case Op::CRNOR: crop(~(crbit(i.a()) | crbit(i.b()))); break;
    case Op::CREQV: crop(~(crbit(i.a()) ^ crbit(i.b()))); break;
    case Op::CRANDC: crop(crbit(i.a()) & ~crbit(i.b())); break;
    case Op::CRORC: crop(crbit(i.a()) | ~crbit(i.b())); break;

    // ---- special registers ----
    case Op::MFSPR: switch (uint32_t n = i.spr()) {
      case 1: g[i.d()] = s.xer; break;
      case 8: g[i.d()] = s.lr; break;
      case 9: g[i.d()] = s.ctr; break;
      case 1007: g[i.d()] = s.coreId; break;  // which of the three cores
      default:
        if (n >= 896 && n < 904) g[i.d()] = s.gqr[n - 896];
        else if (n >= 912 && n < 920) g[i.d()] = s.gqr[n - 912];
        else return Stop::Unknown;
    } break;
    case Op::MTSPR: switch (uint32_t n = i.spr()) {
      case 1: s.xer = rD & 0xE000007F; break;
      case 8: s.lr = rD; break;
      case 9: s.ctr = rD; break;
      default:
        if (n >= 896 && n < 904) s.gqr[n - 896] = rD;
        else if (n >= 912 && n < 920) s.gqr[n - 912] = rD;
        else return Stop::Unknown;
    } break;
    case Op::MFTB:
      if (s.clock && (i.spr() == 268 || i.spr() == 269)) s.timeBase = s.clock(s.clockOwner);
      if (i.spr() == 268) g[i.d()] = uint32_t(s.timeBase);
      else if (i.spr() == 269) g[i.d()] = uint32_t(s.timeBase >> 32);
      else return Stop::Unknown;
      break;

    // ---- loads ----
    case Op::LWZ: g[i.d()] = rd32(m, eaD); break;
    case Op::LWZU: g[i.d()] = rd32(m, eaD); g[i.a()] = eaD; break;
    case Op::LWZX: g[i.d()] = rd32(m, eaX); break;
    case Op::LWZUX: g[i.d()] = rd32(m, eaX); g[i.a()] = eaX; break;
    case Op::LBZ: g[i.d()] = rd8(m, eaD); break;
    case Op::LBZU: g[i.d()] = rd8(m, eaD); g[i.a()] = eaD; break;
    case Op::LBZX: g[i.d()] = rd8(m, eaX); break;
    case Op::LBZUX: g[i.d()] = rd8(m, eaX); g[i.a()] = eaX; break;
    case Op::LHZ: g[i.d()] = rd16(m, eaD); break;
    case Op::LHZU: g[i.d()] = rd16(m, eaD); g[i.a()] = eaD; break;
    case Op::LHZX: g[i.d()] = rd16(m, eaX); break;
    case Op::LHZUX: g[i.d()] = rd16(m, eaX); g[i.a()] = eaX; break;
    case Op::LHA: g[i.d()] = int16_t(rd16(m, eaD)); break;
    case Op::LHAU: g[i.d()] = int16_t(rd16(m, eaD)); g[i.a()] = eaD; break;
    case Op::LHAX: g[i.d()] = int16_t(rd16(m, eaX)); break;
    case Op::LHAUX: g[i.d()] = int16_t(rd16(m, eaX)); g[i.a()] = eaX; break;
    case Op::LWBRX: g[i.d()] = __builtin_bswap32(rd32(m, eaX)); break;
    case Op::LHBRX: g[i.d()] = __builtin_bswap16(rd16(m, eaX)); break;
    case Op::LMW: for (uint32_t r = i.d(), a = eaD; r < 32; r++, a += 4) g[r] = rd32(m, a); break;
    case Op::LSWI: string(baseA, i.b() ? i.b() : 32, true); break;
    case Op::LSWX: string(eaX, s.xer & 127, true); break;
    case Op::LWARX:
      s.reserveValid = 1; s.reserveAddr = eaX;
      s.reserveValue = g[i.d()] = rd32(m, eaX);
      break;

    // ---- stores ----
    case Op::STW: wr32(m, eaD, rD); break;
    case Op::STWU: wr32(m, eaD, rD); g[i.a()] = eaD; break;
    case Op::STWX: wr32(m, eaX, rD); break;
    case Op::STWUX: wr32(m, eaX, rD); g[i.a()] = eaX; break;
    case Op::STB: wr8(m, eaD, rD); break;
    case Op::STBU: wr8(m, eaD, rD); g[i.a()] = eaD; break;
    case Op::STBX: wr8(m, eaX, rD); break;
    case Op::STBUX: wr8(m, eaX, rD); g[i.a()] = eaX; break;
    case Op::STH: wr16(m, eaD, rD); break;
    case Op::STHU: wr16(m, eaD, rD); g[i.a()] = eaD; break;
    case Op::STHX: wr16(m, eaX, rD); break;
    case Op::STHUX: wr16(m, eaX, rD); g[i.a()] = eaX; break;
    case Op::STWBRX: wr32(m, eaX, __builtin_bswap32(rD)); break;
    case Op::STHBRX: wr16(m, eaX, __builtin_bswap16(uint16_t(rD))); break;
    case Op::STMW: for (uint32_t r = i.d(), a = eaD; r < 32; r++, a += 4) wr32(m, a, g[r]); break;
    case Op::STSWI: string(baseA, i.b() ? i.b() : 32, false); break;
    case Op::STSWX: string(eaX, s.xer & 127, false); break;
    case Op::STWCX_RC: {
      bool ok = false;
      if (s.reserveValid && s.reserveAddr == eaX && !(eaX & 3)) {
        uint32_t expect = __builtin_bswap32(s.reserveValue);
        ok = __atomic_compare_exchange_n(reinterpret_cast<uint32_t*>(m + eaX), &expect, __builtin_bswap32(rD), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
      }
      s.reserveValid = 0;
      setCrf(0, (ok ? 2 : 0) | s.xer >> 31);
      break;
    }
    case Op::DCBZ: case Op::DCBZ_L: memset(m + (eaX & ~31u), 0, 32); break;

    // Cache hints: nothing to do, our memory has no guest-visible cache.
    case Op::DCBST: case Op::DCBF: case Op::DCBTST: case Op::DCBT: case Op::DCBI: case Op::ICBI: break;
    case Op::SYNC: case Op::EIEIO: case Op::ISYNC: std::atomic_thread_fence(std::memory_order_seq_cst); break;

    // ---- jumps ----
    case Op::B:
      to = (word & 2 ? 0 : s.pc) + i.li();
      if (i.rc()) s.lr = next;
      break;
    case Op::BC: case Op::BCLR: case Op::BCCTR: {
      uint32_t bo = i.d();
      uint32_t target = op == Op::BC ? (word & 2 ? 0 : s.pc) + i.bd() : (op == Op::BCLR ? s.lr : s.ctr) & ~3u;
      bool ok = true;
      if (!(bo & 4)) { s.ctr--; ok = (s.ctr != 0) != bool(bo & 2); }
      if (!(bo & 16)) ok = ok && crbit(i.a()) == (bo >> 3 & 1);
      if (i.rc()) s.lr = next;
      if (ok) to = target;
      break;
    }
    case Op::TW: case Op::TWI: {
      int32_t x = int32_t(rA), y = op == Op::TW ? int32_t(rB) : i.simm();
      uint32_t t = i.d();
      if ((t & 16 && x < y) || (t & 8 && x > y) || (t & 4 && x == y) || (t & 2 && uint32_t(x) < uint32_t(y)) ||
          (t & 1 && uint32_t(x) > uint32_t(y))) return Stop::Trap;
      break;
    }
    case Op::SC: return Stop::Trap;

    // ---- float loads and stores ----
    case Op::LFS: single(singleToDouble(rd32(m, eaD))); break;
    case Op::LFSU: single(singleToDouble(rd32(m, eaD))); g[i.a()] = eaD; break;
    case Op::LFSX: single(singleToDouble(rd32(m, eaX))); break;
    case Op::LFSUX: single(singleToDouble(rd32(m, eaX))); g[i.a()] = eaX; break;
    case Op::LFD: fD[0] = rd64(m, eaD); break;
    case Op::LFDU: fD[0] = rd64(m, eaD); g[i.a()] = eaD; break;
    case Op::LFDX: fD[0] = rd64(m, eaX); break;
    case Op::LFDUX: fD[0] = rd64(m, eaX); g[i.a()] = eaX; break;
    case Op::STFS: wr32(m, eaD, doubleToSingleBits(fD[0])); break;
    case Op::STFSU: wr32(m, eaD, doubleToSingleBits(fD[0])); g[i.a()] = eaD; break;
    case Op::STFSX: wr32(m, eaX, doubleToSingleBits(fD[0])); break;
    case Op::STFSUX: wr32(m, eaX, doubleToSingleBits(fD[0])); g[i.a()] = eaX; break;
    case Op::STFD: wr64(m, eaD, fD[0]); break;
    case Op::STFDU: wr64(m, eaD, fD[0]); g[i.a()] = eaD; break;
    case Op::STFDX: wr64(m, eaX, fD[0]); break;
    case Op::STFDUX: wr64(m, eaX, fD[0]); g[i.a()] = eaX; break;
    case Op::STFIWX: wr32(m, eaX, uint32_t(fD[0])); break;

    // ---- float arithmetic ----
    case Op::FADD: fD[0] = ar1(Ar::Add, fA[0], fB[0], 0, false); break;
    case Op::FSUB: fD[0] = ar1(Ar::Sub, fA[0], fB[0], 0, false); break;
    case Op::FMUL: fD[0] = ar1(Ar::Mul, fA[0], 0, fC[0], false); break;
    case Op::FDIV: fD[0] = ar1(Ar::Div, fA[0], fB[0], 0, false); break;
    case Op::FMADD: fD[0] = ar1(Ar::Madd, fA[0], fB[0], fC[0], false); break;
    case Op::FMSUB: fD[0] = ar1(Ar::Madd, fA[0], negate(fB[0]), fC[0], false); break;
    case Op::FNMADD: fD[0] = negate(ar1(Ar::Madd, fA[0], fB[0], fC[0], false)); break;
    case Op::FNMSUB: fD[0] = negate(ar1(Ar::Madd, fA[0], negate(fB[0]), fC[0], false)); break;
    case Op::FADDS: single(ar1(Ar::Add, fA[0], fB[0], 0, true)); break;
    case Op::FSUBS: single(ar1(Ar::Sub, fA[0], fB[0], 0, true)); break;
    case Op::FMULS: single(ar1(Ar::Mul, fA[0], 0, fC[0], true)); break;
    case Op::FDIVS: single(ar1(Ar::Div, fA[0], fB[0], 0, true)); break;
    case Op::FMADDS: single(ar1(Ar::Madd, fA[0], fB[0], fC[0], true)); break;
    case Op::FMSUBS: single(ar1(Ar::Madd, fA[0], negate(fB[0]), fC[0], true)); break;
    case Op::FNMADDS: single(negate(ar1(Ar::Madd, fA[0], fB[0], fC[0], true))); break;
    case Op::FNMSUBS: single(negate(ar1(Ar::Madd, fA[0], negate(fB[0]), fC[0], true))); break;
    case Op::FRES: single(toSingle(fres_espresso(D(fB[0])))); break;
    case Op::FRSQRTE: fD[0] = U(frsqrte_espresso(D(fB[0]))); break;
    case Op::FSEL: fD[0] = !isNan(fA[0]) && D(fA[0]) >= 0 ? fC[0] : fB[0]; break;
    case Op::FMR: fD[0] = fB[0]; break;
    case Op::FNEG: fD[0] = fB[0] ^ SIGN; break;
    case Op::FABS: fD[0] = fB[0] & ~SIGN; break;
    case Op::FNABS: fD[0] = fB[0] | SIGN; break;
    case Op::FRSP: single(isNan(fB[0]) ? (fB[0] | QUIET) & SINGLE_BITS : toSingle(D(fB[0]))); break;
    case Op::FCTIW: fD[0] = toInt(fB[0], false); break;
    case Op::FCTIWZ: fD[0] = toInt(fB[0], true); break;
    case Op::FCMPU: case Op::FCMPO: fcmp(fA[0], fB[0]); break;
    case Op::MFFS: fD[0] = 0xFFF8000000000000 | s.fpscr; break;
    case Op::MTFSF: {
      uint32_t k = 0;
      for (int n = 0; n < 8; n++) if (word >> (17 + n) & 1) k |= 15u << (4 * n);
      s.fpscr = (s.fpscr & ~k) | (uint32_t(fB[0]) & k);
      setHostRounding(s.fpscr);
      break;
    }
    case Op::MTFSFI: {
      uint32_t sh = 28 - 4 * i.crf();
      s.fpscr = (s.fpscr & ~(15u << sh)) | (word >> 12 & 15) << sh;
      setHostRounding(s.fpscr);
      break;
    }
    case Op::MTFSB0: s.fpscr &= ~(0x80000000u >> i.d()); setHostRounding(s.fpscr); break;
    case Op::MTFSB1: s.fpscr |= 0x80000000u >> i.d(); setHostRounding(s.fpscr); break;
    case Op::MCRFS: {
      uint32_t sh = 28 - 4 * (i.a() >> 2);
      setCrf(i.crf(), s.fpscr >> sh & 15);
      s.fpscr &= ~((15u << sh) & 0x9FF80700u);  // reading clears the "it happened" bits
      break;
    }

    // ---- paired singles ----
    case Op::PS_ADD: ps2(ar1(Ar::Add, fA[0], fB[0], 0, true), ar1(Ar::Add, fA[1], fB[1], 0, true)); break;
    case Op::PS_SUB: ps2(ar1(Ar::Sub, fA[0], fB[0], 0, true), ar1(Ar::Sub, fA[1], fB[1], 0, true)); break;
    case Op::PS_MUL: ps2(ar1(Ar::Mul, fA[0], 0, fC[0], true), ar1(Ar::Mul, fA[1], 0, fC[1], true)); break;
    case Op::PS_DIV: ps2(ar1(Ar::Div, fA[0], fB[0], 0, true), ar1(Ar::Div, fA[1], fB[1], 0, true)); break;
    case Op::PS_MADD: ps2(ar1(Ar::Madd, fA[0], fB[0], fC[0], true), ar1(Ar::Madd, fA[1], fB[1], fC[1], true)); break;
    case Op::PS_MSUB: ps2(ar1(Ar::Madd, fA[0], negate(fB[0]), fC[0], true), ar1(Ar::Madd, fA[1], negate(fB[1]), fC[1], true)); break;
    case Op::PS_NMADD: ps2(negate(ar1(Ar::Madd, fA[0], fB[0], fC[0], true)), negate(ar1(Ar::Madd, fA[1], fB[1], fC[1], true))); break;
    case Op::PS_NMSUB: ps2(negate(ar1(Ar::Madd, fA[0], negate(fB[0]), fC[0], true)), negate(ar1(Ar::Madd, fA[1], negate(fB[1]), fC[1], true))); break;
    case Op::PS_MULS0: ps2(ar1(Ar::Mul, fA[0], 0, fC[0], true), ar1(Ar::Mul, fA[1], 0, fC[0], true)); break;
    case Op::PS_MULS1: ps2(ar1(Ar::Mul, fA[0], 0, fC[1], true), ar1(Ar::Mul, fA[1], 0, fC[1], true)); break;
    case Op::PS_MADDS0: ps2(ar1(Ar::Madd, fA[0], fB[0], fC[0], true), ar1(Ar::Madd, fA[1], fB[1], fC[0], true)); break;
    case Op::PS_MADDS1: ps2(ar1(Ar::Madd, fA[0], fB[0], fC[1], true), ar1(Ar::Madd, fA[1], fB[1], fC[1], true)); break;
    case Op::PS_SUM0: ps2(ar1(Ar::Add, fA[0], fB[1], 0, true), isNan(fC[1]) ? (fC[1] | QUIET) & SINGLE_BITS : toSingle(D(fC[1]))); break;
    case Op::PS_SUM1: ps2(isNan(fC[0]) ? (fC[0] | QUIET) & SINGLE_BITS : toSingle(D(fC[0])), ar1(Ar::Add, fA[0], fB[1], 0, true)); break;
    case Op::PS_SEL: ps2(!isNan(fA[0]) && D(fA[0]) >= 0 ? fC[0] : fB[0], !isNan(fA[1]) && D(fA[1]) >= 0 ? fC[1] : fB[1]); break;
    case Op::PS_RES: ps2(toSingle(fres_espresso(D(fB[0]))), toSingle(fres_espresso(D(fB[1])))); break;
    case Op::PS_RSQRTE: ps2(toSingle(frsqrte_espresso(D(fB[0]))), toSingle(frsqrte_espresso(D(fB[1])))); break;
    case Op::PS_MR: ps2(fB[0], fB[1]); break;
    case Op::PS_NEG: ps2(fB[0] ^ SIGN, fB[1] ^ SIGN); break;
    case Op::PS_ABS: ps2(fB[0] & ~SIGN, fB[1] & ~SIGN); break;
    case Op::PS_NABS: ps2(fB[0] | SIGN, fB[1] | SIGN); break;
    case Op::PS_MERGE00: ps2(fA[0], fB[0]); break;
    case Op::PS_MERGE01: ps2(fA[0], fB[1]); break;
    case Op::PS_MERGE10: ps2(fA[1], fB[0]); break;
    case Op::PS_MERGE11: ps2(fA[1], fB[1]); break;
    case Op::PS_CMPU0: case Op::PS_CMPO0: fcmp(fA[0], fB[0]); break;
    case Op::PS_CMPU1: case Op::PS_CMPO1: fcmp(fA[1], fB[1]); break;
    case Op::PSQ_L: psq(psqD, word >> 15 & 1, word >> 12 & 7, true, false); break;
    case Op::PSQ_LU: psq(psqD, word >> 15 & 1, word >> 12 & 7, true, true); break;
    case Op::PSQ_ST: psq(psqD, word >> 15 & 1, word >> 12 & 7, false, false); break;
    case Op::PSQ_STU: psq(psqD, word >> 15 & 1, word >> 12 & 7, false, true); break;
    case Op::PSQ_LX: psq(eaX, word >> 10 & 1, word >> 7 & 7, true, false); break;
    case Op::PSQ_LUX: psq(eaX, word >> 10 & 1, word >> 7 & 7, true, true); break;
    case Op::PSQ_STX: psq(eaX, word >> 10 & 1, word >> 7 & 7, false, false); break;
    case Op::PSQ_STUX: psq(eaX, word >> 10 & 1, word >> 7 & 7, false, true); break;

    case Op::Unknown: case Op::Count: return Stop::Unknown;
  }
  s.pc = to;
  return Stop::None;
}

Stop interpret(State& s, uint32_t end, uint64_t limit) {
  HostRounding rounding(s);
  while (s.pc != end) {
    if (limit-- == 0) return Stop::Limit;
    if (Stop r = step(s, rd32(s.mem, s.pc)); r != Stop::None) return r;
  }
  return Stop::None;
}

}  // namespace rocsu
