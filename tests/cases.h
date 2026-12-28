// Random single-instruction tests. The same seed always makes the same cases, so the sender and
// the checker can each make them without exchanging anything.
#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <random>
#include <vector>
#include "../core/ppc/decode.h"
#include "../core/ppc/state.h"

namespace rocsu {

constexpr uint32_t TEXT = 0x0F000000, DATA = 0x0E000000, DATA_SIZE = 256;
constexpr uint32_t SLOT = 32, INSN_AT = 12;  // bytes per case, and where the tested instruction is

// The manual says fnmadd and friends round first and flip the sign after. QEMU 8.2 flips first, which gives another
// last digit when rounding up or down. So QEMU checks these in the other two modes, and test_ppc checks the manual's rule.
inline bool negatesAfterRounding(Op op) {
  return op == Op::FNMADD || op == Op::FNMSUB || op == Op::FNMADDS || op == Op::FNMSUBS;
}

struct Case {
  Op op;
  uint32_t insn, addr;  // addr: of the instruction. A jump "taken" lands on addr + 8.
  uint32_t gpr[32];
  uint64_t fpr[32][2];
  uint32_t cr, xer, lr, ctr, fpscr, gqr[8];
  uint8_t mem[DATA_SIZE];
};

class CaseMaker {
 public:
  explicit CaseMaker(uint64_t seed, bool forQemu = false) : rng_(seed), forQemu_(forQemu) {}

  Case make(Op op, uint32_t slot) {
    Case c{};
    const OpInfo& o = info(op);
    c.op = op;
    c.addr = TEXT + slot * SLOT + INSN_AT;
    for (auto& r : c.gpr) r = word();
    for (auto& f : c.fpr) f[0] = number(), f[1] = number();
    for (auto& b : c.mem) b = uint8_t(bits());
    c.cr = bits(); c.xer = bits() & 0xE0000000; c.lr = bits() & ~3u; c.ctr = pick(3) ? bits() : pick(3);
    c.fpscr = bits() & 0x0000F003;
    if (forQemu_ && negatesAfterRounding(op)) c.fpscr &= ~2u;
    for (auto& q : c.gqr) q = bits() & 0x3F073F07;
    do c.insn = o.match | (bits() & ~o.mask); while (!allowed(c, o));
    prepare(c, o);
    return c;
  }

  // For ordinary use of single-precision math all inputs are singles; then our result must equal QEMU's.
  static bool usesC(Op op) {
    switch (op) {
      case Op::FMULS: case Op::FMADDS: case Op::FMSUBS: case Op::FNMADDS: case Op::FNMSUBS: return true;
      default: return false;
    }
  }

  uint32_t bits() { return uint32_t(rng_()); }
  uint32_t pick(uint32_t n) { return bits() % n; }
  uint32_t word() {
    static const uint32_t special[] = {0, 1, 2, 31, 32, 63, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFE, 0xFFFFFFFF};
    return pick(3) ? bits() : special[pick(std::size(special))];
  }
  uint64_t number() {
    switch (pick(8)) {
      case 0: { static const uint64_t s[] = {0, 1ull << 63, 0x3FF0000000000000, 0xBFF0000000000000, 0x7FF0000000000000, 0xFFF0000000000000,
                                             0x7FF8000000000000, 0xFFF8000020000000, 0x7FF0000020000000, 0x36A0000000000000, 0x3810000000000000, 0x47EFFFFFE0000000, 0x41DFFFFFFFC00000};
                return s[pick(std::size(s))]; }
      case 1: return std::bit_cast<uint64_t>(double(int32_t(bits()) >> pick(31)));
      case 2: return uint64_t(bits()) << 32 | bits();                                        // any double
      case 3: return ((uint64_t(bits()) << 32 | bits()) & 0x800FFFFFFFFFFFFF) | uint64_t(1003 + pick(40)) << 52;  // full precision, medium size
      case 4: return std::bit_cast<uint64_t>(double(int32_t(bits() | 1)) + 0.5);
      default: return single();
    }
  }
  uint64_t single() {
    uint32_t v = (bits() & 0x807FFFFFu) | ((pick(8) ? 107 + pick(40) : pick(255)) << 23);
    return std::bit_cast<uint64_t>(double(std::bit_cast<float>(v)));
  }

 private:
  static bool has(const OpInfo& o, char f) { return strchr(o.regs, f); }
  static bool updates(Op op) {
    std::string_view n = info(op).name;
    Kind k = info(op).kind;
    if (k != Kind::LOAD && k != Kind::STORE && k != Kind::FLOAD && k != Kind::FSTORE && k != Kind::PSQ) return false;
    return n.ends_with("U") || n.ends_with("UX");
  }

  // Refuses forms the manual calls invalid, and register 1, which the QEMU side needs for itself.
  bool allowed(const Case& c, const OpInfo& o) {
    Insn i{c.insn};
    if ((has(o, 'D') && i.d() == 1) || (has(o, 'A') && i.a() == 1) || (has(o, 'B') && i.b() == 1)) return false;
    bool memory = o.kind == Kind::LOAD || o.kind == Kind::STORE || o.kind == Kind::FLOAD || o.kind == Kind::FSTORE || o.kind == Kind::PSQ || o.kind == Kind::CACHE;
    if (memory && has(o, 'A')) {
      if (!has(o, 'B') && i.a() == 0) return false;
      if (has(o, 'B') && i.a() && i.a() == i.b()) return false;
      if (updates(c.op) && (i.a() == 0 || (o.kind == Kind::LOAD && i.a() == i.d()))) return false;
    }
    switch (c.op) {
      case Op::LMW: case Op::STMW: return i.d() >= 2 && i.a() < i.d();
      case Op::LSWI: case Op::STSWI: { uint32_t n = i.b() ? i.b() : 32, last = i.d() + (n + 3) / 4 - 1; return i.d() >= 2 && last < 32 && (i.a() < i.d() || i.a() > last); }
      case Op::LSWX: case Op::STSWX: return i.d() >= 2 && i.d() < 24 && (i.a() < i.d() || i.a() >= i.d() + 8) && (i.b() < i.d() || i.b() >= i.d() + 8);
      case Op::MFSPR: case Op::MTSPR: return i.spr() == 1 || i.spr() == 8 || i.spr() == 9;
      case Op::MFTB: return i.spr() == 268 || i.spr() == 269;  // the only two that exist
      case Op::BCCTR: return i.d() & 4;  // "decrement CTR and jump to CTR" is invalid
      case Op::MTFSB0: case Op::MTFSB1: return (i.d() >= 16 && i.d() < 20) || i.d() >= 30;
      case Op::MTFSFI: return i.crf() == 4 || (i.crf() == 7 && !(c.insn & 0xC000));
      default: return true;
    }
  }

  void prepare(Case& c, const OpInfo& o) {
    Insn i{c.insn};
    if (o.kind == Kind::BRANCH) {
      if (c.op == Op::BC) c.insn = (c.insn & 0xFFFF0001) | 8;
      if (c.op == Op::B) c.insn = (c.insn & 0xFC000001) | 8;
      if (c.op == Op::BCLR) c.lr = c.addr + 8;
      if (c.op == Op::BCCTR) c.ctr = c.addr + 8;
    }
    if (c.op == Op::DIVW || c.op == Op::DIVWU) {  // dividing by zero and similar is undefined: skip
      if (c.gpr[i.b()] == 0) c.gpr[i.b()] = 7;
      if (c.op == Op::DIVW && c.gpr[i.a()] == 0x80000000 && c.gpr[i.b()] == ~0u) c.gpr[i.b()] = 3;
    }
    if (c.op == Op::MTSPR && i.spr() == 1) c.gpr[i.d()] &= 0xE000007F;  // the other XER bits are reserved
    if (c.op == Op::LSWX || c.op == Op::STSWX) c.xer |= 1 + pick(32);
    if (usesC(c.op)) c.fpr[i.c()][0] = single();
    if (o.kind == Kind::FSCR && c.op == Op::MTFSF) c.fpr[i.b()][0] &= 0xFFFFFFFF0000F003;
    if (o.kind == Kind::PSQ && pick(2)) for (auto& q : c.gqr) q &= 0x3F003F00;  // plain floats half of the time
    bool memory = o.kind == Kind::LOAD || o.kind == Kind::STORE || o.kind == Kind::FLOAD || o.kind == Kind::FSTORE || o.kind == Kind::PSQ || o.kind == Kind::CACHE;
    if (!memory || !has(o, 'A')) return;
    uint32_t ea = DATA + 64 + pick(64);
    if (c.op == Op::LMW || c.op == Op::STMW || c.op == Op::LWARX || c.op == Op::STWCX_RC) ea &= ~3u;
    if (has(o, 'B')) {
      if (i.a()) { c.gpr[i.a()] = word(); c.gpr[i.b()] = ea - c.gpr[i.a()]; } else c.gpr[i.b()] = ea;
    } else if (c.op == Op::LSWI || c.op == Op::STSWI) c.gpr[i.a()] = ea;
    else if (o.kind == Kind::PSQ) c.gpr[i.a()] = ea - (int32_t(c.insn << 20) >> 20);
    else c.gpr[i.a()] = ea - i.simm();
  }

  std::mt19937 rng_;
  bool forQemu_;
};

// Can QEMU's PowerPC check this instruction? If not, the reason is in the comment.
inline bool qemuCanCheck(Op op) {
  switch (info(op).kind) {
    case Kind::None: case Kind::SYS: return false;     // stops the program
    case Kind::PS: case Kind::PSQ: return false;       // QEMU has no paired singles
    case Kind::FEST: return false;                     // QEMU gives exact answers, the real chip rough ones
    default: break;
  }
  return op != Op::DCBZ_L && op != Op::DCBI && op != Op::MFTB;  // paired-single chips only; forbidden in QEMU user mode; a clock
}

inline void slotWords(const Case& c, uint32_t end, uint32_t out[8]) {
  uint32_t at = c.addr - INSN_AT;
  auto jump = [&](uint32_t from, uint32_t to) { return 0x48000000 | ((to - from) & 0x03FFFFFC); };
  // QEMU side: r1 points to the saved registers; load CTR from there, then the real r3.
  out[0] = 0x80610000 | 396; out[1] = 0x7C6903A6; out[2] = 0x80610000 | 12;
  out[3] = c.insn;
  out[4] = jump(at + 16, end); out[5] = jump(at + 20, end + 4);
  out[6] = out[7] = 0x60000000;
}

inline void toState(const Case& c, State& s) {
  memcpy(s.gpr, c.gpr, sizeof s.gpr);
  memcpy(s.fpr, c.fpr, sizeof s.fpr);
  s.cr = c.cr; s.xer = c.xer; s.lr = c.lr; s.ctr = c.ctr; s.fpscr = c.fpscr;
  memcpy(s.gqr, c.gqr, sizeof s.gqr);
  s.pc = c.addr; s.reserveValid = 0; s.coreId = 1; s.timeBase = 0x123456789ABCDEFull;
}

}  // namespace rocsu
