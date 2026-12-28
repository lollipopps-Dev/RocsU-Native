// Checks for what QEMU cannot check: paired singles, estimates, packed loads and stores, reservations.
#include <cmath>
#include "../core/ppc/interpreter.h"
#include "cases.h"
#include "check.h"
using namespace rocsu;

static uint64_t U(double d) { return std::bit_cast<uint64_t>(d); }
static double D(uint64_t v) { return std::bit_cast<double>(v); }
static uint32_t word(Op op, uint32_t d, uint32_t a, uint32_t b, uint32_t c = 0) { return info(op).match | d << 21 | a << 16 | b << 11 | c << 6; }
static bool run(State& s, uint32_t w) { HostRounding hr(s); return step(s, w) == Stop::None; }

int main() {
  uint8_t* mem = guestMemory();

  // The table: no instruction may match two entries, and each entry decodes to itself.
  for (size_t i = 1; i < size_t(Op::Count); i++) CHECK(decode(info(Op(i)).match) == Op(i));

  // ---- Paired singles, worked out by hand from the 750CL manual ----
  // A = (1.5, -2), B = (0.25, 8), C = (4, 0.5)
  struct Row { Op op; double r0, r1; };
  const Row rows[] = {
      {Op::PS_ADD, 1.75, 6},        {Op::PS_SUB, 1.25, -10},      {Op::PS_MUL, 6, -1},          {Op::PS_DIV, 6, -0.25},
      {Op::PS_MADD, 6.25, 7},       {Op::PS_MSUB, 5.75, -9},      {Op::PS_NMADD, -6.25, -7},    {Op::PS_NMSUB, -5.75, 9},
      {Op::PS_MULS0, 6, -8},        {Op::PS_MULS1, 0.75, -1},     {Op::PS_MADDS0, 6.25, 0},     {Op::PS_MADDS1, 1, 7},
      {Op::PS_SUM0, 9.5, 0.5},      {Op::PS_SUM1, 4, 9.5},        {Op::PS_SEL, 4, 8},           {Op::PS_MERGE00, 1.5, 0.25},
      {Op::PS_MERGE01, 1.5, 8},     {Op::PS_MERGE10, -2, 0.25},   {Op::PS_MERGE11, -2, 8},      {Op::PS_NEG, -0.25, -8},
      {Op::PS_MR, 0.25, 8},         {Op::PS_ABS, 0.25, 8},        {Op::PS_NABS, -0.25, -8},
  };
  for (const Row& r : rows) {
    State s{};
    s.fpr[1][0] = U(1.5); s.fpr[1][1] = U(-2); s.fpr[2][0] = U(0.25); s.fpr[2][1] = U(8); s.fpr[3][0] = U(4); s.fpr[3][1] = U(0.5);
    uint32_t w = (info(r.op).match | 5 << 21 | 1 << 16 | 2 << 11 | 3 << 6) & ~(info(r.op).mask & ~info(r.op).match);
    CHECK(decode(w) == r.op); CHECK(run(s, w));
    CHECK_EQ(s.fpr[5][0], U(r.r0)); CHECK_EQ(s.fpr[5][1], U(r.r1));
  }

  // ---- Each half of a paired single equals the matching ordinary instruction (which QEMU has checked) ----
  struct Pair { Op ps, one; int a0, b0, c0, a1, b1, c1; };  // which half each side reads
  const Pair pairs[] = {
      {Op::PS_ADD, Op::FADDS, 0, 0, 0, 1, 1, 1},     {Op::PS_SUB, Op::FSUBS, 0, 0, 0, 1, 1, 1},     {Op::PS_MUL, Op::FMULS, 0, 0, 0, 1, 1, 1},
      {Op::PS_DIV, Op::FDIVS, 0, 0, 0, 1, 1, 1},     {Op::PS_MADD, Op::FMADDS, 0, 0, 0, 1, 1, 1},   {Op::PS_MSUB, Op::FMSUBS, 0, 0, 0, 1, 1, 1},
      {Op::PS_NMADD, Op::FNMADDS, 0, 0, 0, 1, 1, 1}, {Op::PS_NMSUB, Op::FNMSUBS, 0, 0, 0, 1, 1, 1}, {Op::PS_MULS0, Op::FMULS, 0, 0, 0, 1, 1, 0},
      {Op::PS_MULS1, Op::FMULS, 0, 0, 1, 1, 1, 1},   {Op::PS_MADDS0, Op::FMADDS, 0, 0, 0, 1, 1, 0}, {Op::PS_MADDS1, Op::FMADDS, 0, 0, 1, 1, 1, 1},
      {Op::PS_SEL, Op::FSEL, 0, 0, 0, 1, 1, 1},      {Op::PS_NEG, Op::FNEG, 0, 0, 0, 1, 1, 1},      {Op::PS_ABS, Op::FABS, 0, 0, 0, 1, 1, 1},
      {Op::PS_NABS, Op::FNABS, 0, 0, 0, 1, 1, 1},    {Op::PS_MR, Op::FMR, 0, 0, 0, 1, 1, 1},        {Op::PS_RES, Op::FRES, 0, 0, 0, 1, 1, 1},
  };
  CaseMaker rnd(99);
  for (const Pair& p : pairs) for (int k = 0; k < 1000; k++) {
    Case c = rnd.make(p.ps, 0);
    Insn i{c.insn};
    State s{}, one{};
    toState(c, s);
    CHECK(run(s, c.insn));
    for (int half = 0; half < 2; half++) {
      one = {}; one.fpscr = c.fpscr;
      one.fpr[1][0] = c.fpr[i.a()][half ? p.a1 : p.a0]; one.fpr[2][0] = c.fpr[i.b()][half ? p.b1 : p.b0]; one.fpr[3][0] = c.fpr[i.c()][half ? p.c1 : p.c0];
      CHECK(run(one, word(p.one, 5, 1, 2, 3) & ~(info(p.one).mask & ~info(p.one).match)));
      CHECK_EQ(s.fpr[i.d()][half], one.fpr[5][0]);
    }
  }

  // The manual's rule QEMU breaks: fnmadd is fmadd with the sign flipped afterwards, in every rounding mode.
  const Op neg[][2] = {{Op::FNMADD, Op::FMADD}, {Op::FNMSUB, Op::FMSUB}, {Op::FNMADDS, Op::FMADDS}, {Op::FNMSUBS, Op::FMSUBS}};
  for (auto& n : neg) for (int k = 0; k < 1000; k++) {
    Case c = rnd.make(n[0], 0);
    State s{}, t{};
    toState(c, s); toState(c, t);
    CHECK(run(s, c.insn)); CHECK(run(t, (c.insn & info(n[0]).mask) == info(n[0]).match ? info(n[1]).match | (c.insn & ~info(n[0]).mask) : 0));
    uint64_t r = t.fpr[Insn{c.insn}.d()][0];
    CHECK_EQ(s.fpr[Insn{c.insn}.d()][0], std::isnan(D(r)) ? r : r ^ (1ull << 63));
  }

  // Single-precision multiply first rounds C to 25 bits: 1 + 2^-25 becomes 1 + 2^-24... and lower bits are dropped.
  { State s{}; s.fpr[1][0] = U(1); s.fpr[3][0] = 0x3FF0000007FFFFFF; CHECK(run(s, word(Op::FMULS, 5, 1, 0, 3))); CHECK_EQ(s.fpr[5][0], U(1)); }

  // Estimates: the manual promises 1/x within 1/256 and 1/sqrt(x) within 1/4096.
  for (int k = 0; k < 20000; k++) {
    double x = std::ldexp(1.0 + rnd.pick(1 << 30) / double(1 << 30), int(rnd.pick(60)) - 30);
    State s{}; s.fpr[2][0] = U(x);
    CHECK(run(s, info(Op::FRES).match | 5 << 21 | 2 << 11)); CHECK(std::fabs(D(s.fpr[5][0]) * x - 1) <= 1.0 / 256);
    CHECK(run(s, info(Op::FRSQRTE).match | 6 << 21 | 2 << 11)); CHECK(std::fabs(D(s.fpr[6][0]) * std::sqrt(x) - 1) <= 1.0 / 4096);
  }

  // ---- Packed loads and stores ----
  auto psq = [&](State& s, Op op, uint32_t d, uint32_t gqr, bool w, int off) { return run(s, info(op).match | d << 21 | 4 << 16 | w << 15 | gqr << 12 | (off & 0xFFF)); };
  {
    State s{}; s.mem = mem; s.gpr[4] = DATA;
    auto fmt = [](uint32_t type, int scale) { uint32_t h = type | uint32_t(scale & 63) << 8; return h << 16 | h; };
    s.gqr[1] = fmt(4, 2); s.gqr[2] = fmt(5, 0); s.gqr[3] = fmt(6, 3); s.gqr[4] = fmt(7, -1);
    mem[DATA] = 6; mem[DATA + 1] = 0xFF;
    CHECK(psq(s, Op::PSQ_L, 1, 1, false, 0)); CHECK_EQ(s.fpr[1][0], U(1.5)); CHECK_EQ(s.fpr[1][1], U(63.75));   // u8 / 4
    CHECK(psq(s, Op::PSQ_L, 1, 2, false, 0)); CHECK_EQ(s.fpr[1][0], U(0x06FF));                                // u16
    CHECK(psq(s, Op::PSQ_L, 1, 3, false, 0)); CHECK_EQ(s.fpr[1][0], U(0.75)); CHECK_EQ(s.fpr[1][1], U(-0.125)); // s8 / 8
    wr16(mem, DATA, 0xFFFE);
    CHECK(psq(s, Op::PSQ_L, 1, 4, true, 0)); CHECK_EQ(s.fpr[1][0], U(-4)); CHECK_EQ(s.fpr[1][1], U(1));         // s16 * 2, second half = 1
    s.fpr[2][0] = U(100); s.fpr[2][1] = U(-3);
    CHECK(psq(s, Op::PSQ_ST, 2, 1, false, 8)); CHECK_EQ(mem[DATA + 8], 255); CHECK_EQ(mem[DATA + 9], 0);        // clamped
    s.fpr[2][0] = U(1.99); s.fpr[2][1] = U(-1.99);
    CHECK(psq(s, Op::PSQ_ST, 2, 3, false, 8)); CHECK_EQ(mem[DATA + 8], 15); CHECK_EQ(mem[DATA + 9], 0xF1);      // cut, not rounded
    CHECK(psq(s, Op::PSQ_STU, 2, 0, false, -8)); CHECK_EQ(s.gpr[4], DATA - 8);  // stores cut extra digits, like stfs (checked with QEMU)
    CHECK_EQ(rd32(mem, DATA - 8), 0x3FFEB851u);
    CHECK_EQ(rd32(mem, DATA - 4), 0xBFFEB851u);
  }

  // ---- lwarx / stwcx. : a successful store, then one without a reservation ----
  {
    State s{}; s.mem = mem; s.gpr[4] = DATA; s.gpr[5] = 77;
    wr32(mem, DATA, 42);
    CHECK(run(s, word(Op::LWARX, 3, 0, 4))); CHECK_EQ(s.gpr[3], 42u);
    CHECK(run(s, word(Op::STWCX_RC, 5, 0, 4))); CHECK_EQ(rd32(mem, DATA), 77u); CHECK_EQ(s.cr >> 28, 2u);
    s.gpr[5] = 78;
    CHECK(run(s, word(Op::STWCX_RC, 5, 0, 4))); CHECK_EQ(rd32(mem, DATA), 77u); CHECK_EQ(s.cr >> 28, 0u);
    CHECK(run(s, word(Op::LWARX, 3, 0, 4))); wr32(mem, DATA, 1);  // someone else writes in between
    CHECK(run(s, word(Op::STWCX_RC, 5, 0, 4))); CHECK_EQ(rd32(mem, DATA), 1u); CHECK_EQ(s.cr >> 28, 0u);
  }

  // Stops: unknown words, traps, special registers we do not have.
  { State s{}; HostRounding hr(s); CHECK(step(s, 0) == Stop::Unknown); CHECK(step(s, 0x44000002) == Stop::Trap); CHECK(step(s, 0x7FE00008) == Stop::Trap);
    CHECK(step(s, 0x7C1042A6) == Stop::Unknown); CHECK_EQ(s.pc, 0u); }
  return done("test_ppc");
}
