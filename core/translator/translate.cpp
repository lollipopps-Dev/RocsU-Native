// The program's registers live in memory (State). Within a block of code, those that are used stay in registers of this machine as well: an instruction
// finds them there, and what it changes goes back to memory only where the block can be left ("flush"). A block starts where a jump may land: `leader`.
// All other instructions cannot be entered. Their place in the jump table is 0, and Program::run lets the interpreter go on to the next block.
//
// Host registers while guest code runs:
//   x19 State   x20 guest memory   x21 jump table   x22 code start   w23 text base   w24 text size
//   w25 how many more jumps back until the others get a turn
//   WORDS and REALS: copies of the program's registers
//   the other ones up to x16, d0-d4, d16-d17: free for one instruction. d17 also for putting a copy back into memory
//
// When a rare case needs exact care (NaN, unusual numbers), the code calls the interpreter for that
// one instruction. No register changes until the result is known to be right, so this is always safe.
#include "translate.h"
#include <iterator>
#include <memory>
#include "../ppc/decode.h"
#include "../ppc/state.h"
#include "xbyak_aarch64/xbyak_aarch64.h"

namespace rocsu {
namespace {
using namespace Xbyak_aarch64;

#define FIELD(f) uint32_t(offsetof(State, f))
constexpr uint32_t gprAt(uint32_t r) { return FIELD(gpr) + r * 4; }
constexpr uint32_t fprAt(uint32_t r, uint32_t half) { return FIELD(fpr) + r * 16 + half * 8; }

class Emitter : public CodeGenerator {
 public:
  Emitter(const uint8_t* mem, uint32_t base, uint32_t size, Translation& t, size_t reach, const std::vector<uint32_t>& entries)
      : CodeGenerator(4096, AutoGrow), mem_(mem), base_(base), size_(size), t_(t), reach_(reach), entries_(entries) {}

  void all(const std::function<void(int)>& progress) {
    wayIn();
    const uint32_t n = size_ / 4;
    // Direct jump targets get a label.
    for (uint32_t k = 0; k < n; k++) {
      uint32_t to;
      if (directTarget(k, to) && inText(to)) labels_.try_emplace(to, std::make_unique<Label>());
    }
    findLeaders(n);
    t_.jumpTable.resize(n);
    int percent = -1;
    for (uint32_t k = 0; k < n; k++) {
      if (int now = int(uint64_t(k) * 100 / n); progress && now != percent) progress(percent = now);
      pc_ = base_ + k * 4;
      instruction_++;
      if (leader_[k]) {
        flush(); forget();
        flags_.pc = 1;
        if (auto it = labels_.find(pc_); it != labels_.end()) L(*it->second);
        t_.jumpTable[k] = uint32_t(getSize());
      }
      word_ = rd32(mem_, pc_);
      i_ = Insn{word_};
      op_ = decode(word_);
      one();
      // Rare-case code goes out of the way, but near enough for a conditional jump (1 MB) to reach. It can be larger than the code that it belongs to.
      if (!rare_.empty() && (getSize() - rareSince_ > 256 * 1024 || getSize() - rareSince_ + rareSize_ > 960 * 1024)) flushRare(true);
      if (getSize() - relayAt_ > reach_ / 2) { Label over; b(over); shared(); L(over); t_.relays++; }
    }
    // Running past the end of the code.
    flush();
    mov(w0, base_ + size_);
    b(*leaveJump_);
    flushRare(false);
    ready();
    t_.code.assign(getCode(), getCode() + getSize());
    if (progress) progress(100);
  }

 private:
  // --- small helpers -------------------------------------------------------------------------
  void lg(const WReg& r, uint32_t g) { ls(r, gprAt(g)); }
  void sg(const WReg& r, uint32_t g) { ss(r, gprAt(g)); }
  void ls(const WReg& r, uint32_t field) { mov(r, word(field)); }
  void ss(const WReg& r, uint32_t field) { const WReg h = fresh(field); mov(h, r); }
  WReg rg(uint32_t g) { return word(gprAt(g)); }
  WReg wg(uint32_t g) { return fresh(gprAt(g)); }  // only when nothing can go wrong any more
  void raw(const WReg& r, uint32_t field) { ldr(r, ptr(x19, field)); }
  void setRaw(const WReg& r, uint32_t field) { str(r, ptr(x19, field)); }

  // --- copies of the program's registers ------------------------------------------------------------
  static constexpr uint32_t WORDS[] = {6, 7, 12, 13, 14, 15, 17, 26, 27, 28}, REALS[] = {5, 6, 7, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31}, NONE = ~0u;
  // new: the instruction that loaded or changed it last. used: the last one that needed it.
  struct Word { uint32_t field = NONE; bool dirty = false; uint32_t isNew = 0, used = 0; };
  // Half of a float register, 2 * number + half. single: this machine's register holds it in single precision, which is exact, and it is no NaN.
  // twin: the other half has the same value (only for the first half).
  struct Real { uint32_t half = NONE; bool single = false, twin = false, dirty = false; uint32_t isNew = 0, used = 0; };
  struct Copies { Word words[std::size(WORDS)]; Real reals[std::size(REALS)]; } now_;
  uint32_t instruction_ = 0, version_ = 0;  // version_: changes with everything that flush() depends on

  template <class T, size_t N> static int find(const T (&all)[N], uint32_t v, uint32_t T::* what) { for (size_t k = 0; k < N; k++) if (all[k].*what == v) return int(k); return -1; }
  void put(const Word& w, uint32_t host) { str(WReg(host), ptr(x19, w.field)); }
  void put(const Real& r, uint32_t host) {
    const uint32_t f = r.half / 2, h = r.half & 1;
    const DReg& from = r.single ? d17 : DReg(host);
    if (r.single) fcvt(d17, SReg(host));
    str(from, ptr(x19, fprAt(f, h)));
    if (r.twin) str(from, ptr(x19, fprAt(f, 1)));
  }
  // A free place, or that of the copy that nobody needed for the longest time.
  template <class T, size_t N> int room(T (&all)[N], const uint32_t (&hosts)[N], uint32_t T::* what) {
    int best = -1;
    for (size_t k = 0; k < N; k++) {
      if (all[k].*what == NONE) return int(k);
      if (all[k].used != instruction_ && (best < 0 || all[k].used < all[best].used)) best = int(k);
    }
    if (best < 0) throw std::runtime_error("an instruction needs too many registers");
    if (all[best].dirty) put(all[best], hosts[best]), version_++;
    all[best] = {};
    return best;
  }
  WReg word(uint32_t field) {  // a copy to read from
    int k = find(now_.words, field, &Word::field);
    if (k < 0) { k = room(now_.words, WORDS, &Word::field); now_.words[k] = {field, false, instruction_, instruction_}; raw(WReg(WORDS[k]), field); }
    now_.words[k].used = instruction_;
    return WReg(WORDS[k]);
  }
  WReg fresh(uint32_t field) {  // a copy that is about to get a new value
    int k = find(now_.words, field, &Word::field);
    if (k < 0) k = room(now_.words, WORDS, &Word::field);
    now_.words[k] = {field, true, instruction_, instruction_};
    version_++;
    return WReg(WORDS[k]);
  }
  WReg change(uint32_t field) { word(field); return fresh(field); }  // to read, and to change a part of it
  Real& real(uint32_t f, uint32_t h) {
    int k = h ? find(now_.reals, 2 * f, &Real::half) : -1;
    if (k < 0 || !now_.reals[k].twin) k = find(now_.reals, 2 * f + h, &Real::half);
    if (k < 0) { k = room(now_.reals, REALS, &Real::half); now_.reals[k] = {2 * f + h, false, false, false, instruction_, instruction_}; ldr(DReg(REALS[k]), ptr(x19, fprAt(f, h))); }
    now_.reals[k].used = instruction_;
    return now_.reals[k];
  }
  uint32_t hostOf(const Real& r) const { return REALS[&r - now_.reals]; }
  Real& freshReal(uint32_t f, uint32_t h, bool single) {
    const int first = find(now_.reals, 2 * f, &Real::half);
    if (first >= 0 && now_.reals[first].twin) {
      Real& r = now_.reals[first];
      r.used = instruction_;
      if (!h) {  // the other half keeps the old value
        const int k = room(now_.reals, REALS, &Real::half);
        now_.reals[k] = {2 * f + 1, r.single, false, r.dirty, instruction_, instruction_};
        if (r.single) fmov(SReg(REALS[k]), SReg(hostOf(r))); else fmov(DReg(REALS[k]), DReg(hostOf(r)));
      }
      r.twin = false;
    }
    int k = find(now_.reals, 2 * f + h, &Real::half);
    if (k < 0) k = room(now_.reals, REALS, &Real::half);
    now_.reals[k] = {2 * f + h, single, false, true, instruction_, instruction_};
    version_++;
    return now_.reals[k];
  }
  void put(const Copies& c) {
    for (size_t k = 0; k < std::size(WORDS); k++) if (c.words[k].dirty) put(c.words[k], WORDS[k]);
    for (size_t k = 0; k < std::size(REALS); k++) if (c.reals[k].dirty) put(c.reals[k], REALS[k]);
  }
  void flush() {  // memory is right again. The copies stay. No flags change
    put(now_);
    for (Word& w : now_.words) w.dirty = false;
    for (Real& r : now_.reals) r.dirty = false;
    version_++;
  }
  void forget() { now_ = {}; version_++; }

  void lf(const DReg& r, uint32_t f, uint32_t half) { const Real& x = real(f, half); if (x.single) fcvt(r, SReg(hostOf(x))); else fmov(r, DReg(hostOf(x))); }
  void sf(const DReg& r, uint32_t f, uint32_t half) { const Real& x = freshReal(f, half, false); fmov(DReg(hostOf(x)), r); }
  void sf(const SReg& r, uint32_t f, uint32_t half) { const Real& x = freshReal(f, half, true); fmov(SReg(hostOf(x)), r); }
  void sfBoth(const SReg& r, uint32_t f) {
    if (const int k = find(now_.reals, 2 * f + 1, &Real::half); k >= 0) now_.reals[k] = {}, version_++;
    if (const int k = find(now_.reals, 2 * f, &Real::half); k >= 0) now_.reals[k].twin = false;
    Real& x = freshReal(f, 0, true);
    x.twin = true;
    fmov(SReg(hostOf(x)), r);
  }
  // In the precision that it has. True: single, in the s register of the same number.
  bool any(const DReg& r, uint32_t f, uint32_t half) {
    const Real& x = real(f, half);
    if (x.single) fmov(SReg(r.getIdx()), SReg(hostOf(x))); else fmov(r, DReg(hostOf(x)));
    return x.single;
  }
  void setAny(bool single, const DReg& r, uint32_t f, uint32_t half) { if (single) sf(SReg(r.getIdx()), f, half); else sf(r, f, half); }

  // Where may a jump land? The rest can be reached only from the instruction before it.
  void findLeaders(uint32_t n) {
    leader_.assign(n + 1, false);
    leader_[0] = true;
    for (const auto& [at, label] : labels_) leader_[(at - base_) / 4] = true;
    for (uint32_t at : entries_) if (inText(at)) leader_[(at - base_) / 4] = true;
    for (uint32_t k = 0; k < n; k++) {
      const uint32_t w = rd32(mem_, base_ + k * 4);
      const Op op = decode(w);
      const Insn i{w};
      const bool jump = op == Op::B || op == Op::BC || op == Op::BCLR || op == Op::BCCTR;
      if (op == Op::Unknown || op == Op::SC || (jump && (i.rc() || op == Op::B || (i.d() & 20) == 20)) || (leader_[k] && w == 0x60000000)) leader_[k + 1] = true;
    }
  }
  void imm(const WReg& r, uint32_t v) {
    if ((v >> 16) == 0) movz(r, v);
    else if ((v & 0xFFFF) == 0) movz(r, v >> 16, 16);
    else if ((v >> 16) == 0xFFFF) movn(r, ~v & 0xFFFF);
    else { movz(r, v & 0xFFFF); movk(r, v >> 16, 16); }
  }
  bool inText(uint32_t a) const { return a - base_ < size_ && !(a & 3); }
  bool directTarget(uint32_t k, uint32_t& to) const {
    uint32_t w = rd32(mem_, base_ + k * 4), pc = base_ + k * 4;
    Insn i{w};
    Op op = decode(w);
    if (op == Op::B) to = (w & 2 ? 0 : pc) + i.li();
    else if (op == Op::BC) to = (w & 2 ? 0 : pc) + i.bd();
    else return false;
    return true;
  }

  // The way in: x0 = State. Comes back with the reason in w0, and s.pc set.
  void wayIn() {
    stp(x29, x30, pre_ptr(sp, -96));
    stp(x19, x20, ptr(sp, 16)); stp(x21, x22, ptr(sp, 32)); stp(x23, x24, ptr(sp, 48)); stp(x25, x26, ptr(sp, 64)); stp(x27, x28, ptr(sp, 80));
    mov(x19, x0);
    ldr(x20, ptr(x19, FIELD(mem))); ldr(x21, ptr(x19, FIELD(jumpTable))); ldr(x22, ptr(x19, FIELD(codeBase)));
    raw(w23, FIELD(textBase)); raw(w24, FIELD(textSize)); raw(w25, FIELD(turnLength));
    raw(w0, FIELD(pc));
    shared();
  }
  // Jumping to an address that is only known now, and going back to C++. Every register it needs is already set.
  void shared() {
    jump_ = std::make_unique<Label>(); leaveJump_ = std::make_unique<Label>(); leaveTime_ = std::make_unique<Label>(); leave_ = std::make_unique<Label>(); careful_ = std::make_unique<Label>();
    relayAt_ = getSize();
    L(*jump_);  // w0 = guest address to go to
    sub(w1, w0, w23);
    cmp(w1, w24);
    b(HS, *leaveJump_);
    tst(w1, 3);
    b(NE, *leaveJump_);
    sub(w25, w25, 1);
    cbz(w25, *leaveTime_);
    ldr(w1, ptr(x21, x1));
    cbz(w1, *leaveJump_);
    add(x1, x22, x1);
    br(x1);
    L(*leaveJump_);
    setRaw(w0, FIELD(pc));
    mov(w0, uint32_t(Stop::Jump));
    b(*leave_);
    L(*leaveTime_);  // w0 = where to go on in the next turn
    setRaw(w0, FIELD(pc));
    mov(w0, uint32_t(Stop::Limit));
    L(*leave_);  // w0 = reason
    ldp(x19, x20, ptr(sp, 16)); ldp(x21, x22, ptr(sp, 32)); ldp(x23, x24, ptr(sp, 48)); ldp(x25, x26, ptr(sp, 64)); ldp(x27, x28, ptr(sp, 80));
    ldp(x29, x30, post_ptr(sp, 96));
    ret();
    // The interpreter does the instruction w1 at w0. Memory is right already. Keeps all copies as they are.
    static constexpr uint32_t KEPT[] = {6, 7, 12, 13, 14, 15, 17, 30};  // C++ keeps the others
    constexpr uint32_t ROOM = 208;
    const auto copies = [&](auto x, auto d) {
      for (uint32_t k = 0; k < std::size(KEPT); k++) x(XReg(KEPT[k]), ptr(sp, 8 * k));
      for (uint32_t k = 0; k < std::size(REALS); k++) d(DReg(REALS[k]), ptr(sp, uint32_t(64 + 8 * k)));
    };
    L(*careful_);
    sub(sp, sp, ROOM);
    copies([&](const XReg& r, const AdrUimm& a) { str(r, a); }, [&](const DReg& r, const AdrUimm& a) { str(r, a); });
    setRaw(w0, FIELD(pc));
    mov(x0, x19);
    ldr(x16, ptr(x19, FIELD(slow)));
    blr(x16);
    copies([&](const XReg& r, const AdrUimm& a) { ldr(r, a); }, [&](const DReg& r, const AdrUimm& a) { ldr(r, a); });
    add(sp, sp, ROOM);
    cbnz(w0, *leave_);
    ret();
  }

  // --- calling the interpreter for one instruction ------------------------------------------------
  void helper() {
    flush(); forget();
    imm(w1, pc_);
    setRaw(w1, FIELD(pc));
    imm(w1, word_);
    mov(x0, x19);
    ldr(x16, ptr(x19, FIELD(slow)));
    blr(x16);
    Label fine;
    cbz(w0, fine);
    b(*leave_);  // a conditional jump only reaches 1 MB; this one reaches 128 MB
    L(fine);
    t_.viaHelper[info(op_).name]++; helped_ = true;
  }

  // An instruction that may need the interpreter. It can find that out in several places, and each of them has its own way to make memory right.
  struct Rare {
    struct From { std::unique_ptr<Label> label; uint32_t version; Copies copies; };
    std::vector<From> from;
    std::unique_ptr<Label> back;
    uint32_t pc, word;
    std::vector<std::pair<uint32_t, Word>> words;  // copies that are new since then, and their host registers
    std::vector<std::pair<uint32_t, Real>> reals;
  };
  // The place to jump to when this instruction needs the interpreter after all.
  Label& rare() {
    if (rare_.empty()) rareSince_ = getSize();
    if (rare_.empty() || rare_.back().pc != pc_) { rare_.emplace_back(); rare_.back().back = std::make_unique<Label>(); rare_.back().pc = pc_; rare_.back().word = word_; }
    Rare& r = rare_.back();
    if (r.from.empty() || r.from.back().version != version_) {
      r.from.push_back({std::make_unique<Label>(), version_, now_});
      rareSize_ += 4 + 12 * size_t(std::count_if(std::begin(now_.words), std::end(now_.words), [](const Word& w) { return w.dirty; }) + std::count_if(std::begin(now_.reals), std::end(now_.reals), [](const Real& x) { return x.dirty; }));
    }
    return *r.from.back().label;
  }
  void endRare() {
    if (rare_.empty() || rare_.back().pc != pc_) return;
    Rare& r = rare_.back();
    L(*r.back);
    for (size_t k = 0; k < std::size(WORDS); k++) if (now_.words[k].field != NONE && now_.words[k].isNew == instruction_) r.words.push_back({WORDS[k], now_.words[k]});
    for (size_t k = 0; k < std::size(REALS); k++) if (now_.reals[k].half != NONE && now_.reals[k].isNew == instruction_) r.reals.push_back({REALS[k], now_.reals[k]});
    rareSize_ += 64 + 4 * r.words.size() + 48 * r.reals.size();
    flags_.pc = 1;  // the interpreter's way here has other flags
  }
  void flushRare(bool jumpOver) {
    if (rare_.empty()) return;
    Label over;
    if (jumpOver) b(over);
    for (Rare& r : rare_) {
      Label together, odd;
      for (Rare::From& f : r.from) { L(*f.label); put(f.copies); if (&f != &r.from.back()) b(together); }
      L(together);
      imm(w0, r.pc); imm(w1, r.word);
      bl(*careful_);
      for (const auto& [host, w] : r.words) raw(WReg(host), w.field);
      bool exact = false;
      for (const auto& [host, x] : r.reals) {
        const uint32_t at = fprAt(x.half / 2, x.half & 1);
        if (!x.single && !x.twin) { ldr(DReg(host), ptr(x19, at)); continue; }
        // The code after this counts on a single, or on two equal halves. If that is not so, the interpreter goes on to the next block.
        exact = true;
        ldr(x0, ptr(x19, at));
        if (x.twin) { ldr(x1, ptr(x19, at + 8)); cmp(x0, x1); b(NE, odd); }
        fmov(DReg(host), x0);
        if (!x.single) continue;
        fcvt(SReg(host), DReg(host)); fcvt(d17, SReg(host)); fmov(x1, d17); cmp(x0, x1); b(NE, odd);
        fcmp(d17, d17); b(VS, odd);
      }
      b(*r.back);
      if (exact) { L(odd); imm(w0, r.pc + 4); b(*jump_); }
    }
    L(over);
    rare_.clear();
    rareSize_ = 0;
  }

  // --- whole numbers --------------------------------------------------------------------------
  // The flags of this machine after a compare, for a conditional jump that comes right after it.
  struct Flags { uint32_t pc = 1, field = 0; Cond less = LT, greater = GT; bool real = false; } flags_;
  // CR0 from w (compared with zero) and the SO bit.
  void record(const WReg& w) { cmp(w, 0); crFromFlags(0, LT, GT); }
  // After a compare: writes field n. `less` is the ARM condition for "less than".
  void crFromFlags(uint32_t n, Cond less, Cond greater) {
    mov(w8, 8); mov(w9, 4); mov(w10, 2);
    csel(w9, w10, w9, EQ);
    csel(w8, w8, w9, less);
    orr(w8, w8, word(FIELD(xer)), LSR, 31);
    putCrf(n, w8);
    flags_ = {pc_ + 4, n, less, greater, false};
  }
  void putCrf(uint32_t n, const WReg& v) { bfi(change(FIELD(cr)), v, 28 - 4 * n, 4); }
  void setCa(const WReg& bit) { bfi(change(FIELD(xer)), bit, 29, 1); }
  void getCa(const WReg& r) { ubfx(r, word(FIELD(xer)), 29, 1); }
  void toD(const WReg& v) { sg(v, i_.d()); if (i_.rc()) record(v); }
  void toA(const WReg& v) { sg(v, i_.a()); if (i_.rc()) record(v); }

  // w0 + w1 + carry (none, a constant 1, or the CA bit)
  enum class Carry { No, One, Ca };
  void sum(Carry c, bool setsCa) {
    if (i_.oe()) return helper();
    if (!setsCa && c == Carry::No) add(w0, w0, w1);
    else {
      add(x0, x0, x1);
      if (c == Carry::One) add(x0, x0, 1);
      if (c == Carry::Ca) { getCa(w2); add(x0, x0, x2); }
      if (setsCa) { lsr(x3, x0, 32); setCa(w3); }
    }
    toD(w0);
  }
  void ab() { lg(w0, i_.a()); lg(w1, i_.b()); }
  void sb() { lg(w0, i_.d()); lg(w1, i_.b()); }

  // --- addresses: result in x0 -------------------------------------------------------------------
  void eaD(int32_t off) {
    if (!i_.a()) return imm(w0, uint32_t(off));
    const WReg a = rg(i_.a());
    if (off > 0 && off < 4096) add(w0, a, off);
    else if (off < 0 && off > -4096) sub(w0, a, -off);
    else if (off) { imm(w1, uint32_t(off)); add(w0, a, w1); }
    else mov(w0, a);
  }
  void eaX() { const WReg b = rg(i_.b()); if (i_.a()) add(w0, rg(i_.a()), b); else mov(w0, b); }
  AdrReg at() { return ptr(x20, x0); }

  template <class F> void load(bool x, bool update, F f) {
    if (x) eaX(); else eaD(i_.simm());
    f();
    sg(w1, i_.d());
    if (update) sg(w0, i_.a());
  }
  template <class F> void store(bool x, bool update, F f) {
    if (x) eaX(); else eaD(i_.simm());
    lg(w1, i_.d());
    f();
    if (update) sg(w0, i_.a());
  }

  // --- floats ------------------------------------------------------------------------------------
  // Is it really a single that code may count on? A NaN takes the rare path.
  void sure(const SReg& s) { fcmp(s, s); b(VS, rare()); }
  // Half of a register as a single. Anything that does not fit exactly takes the rare path.
  SReg narrow(uint32_t f, uint32_t half) {
    Real& x = real(f, half);
    const uint32_t host = hostOf(x);
    if (!x.single) {
      fcvt(s16, DReg(host)); fcvt(d17, s16); fcmp(d17, DReg(host)); b(NE, rare());
      fmov(SReg(host), s16);
      x.single = true; x.isNew = instruction_;
      version_++;
    }
    return SReg(host);
  }
  DReg wide(uint32_t f, uint32_t half, const DReg& room) { const Real& x = real(f, half); if (!x.single) return DReg(hostOf(x)); fcvt(room, SReg(hostOf(x))); return room; }

  void loadSingle(bool x, bool update) {
    if (x) eaX(); else eaD(i_.simm());
    ldr(w1, at()); rev(w1, w1); fmov(s0, w1);
    sure(s0);
    sfBoth(s0, i_.d());
    if (update) sg(w0, i_.a());
  }
  void storeSingle(bool x, bool update) {
    if (x) eaX(); else eaD(i_.simm());
    fmov(w1, narrow(i_.d(), 0)); rev(w1, w1); str(w1, at());
    if (update) sg(w0, i_.a());
  }
  void loadDouble(bool x, bool update) {
    if (x) eaX(); else eaD(i_.simm());
    ldr(x1, at()); rev(x1, x1); fmov(d0, x1); sf(d0, i_.d(), 0);
    if (update) sg(w0, i_.a());
  }
  void storeDouble(bool x, bool update) {
    if (x) eaX(); else eaD(i_.simm());
    fmov(x1, wide(i_.d(), 0, d0)); rev(x1, x1); str(x1, at());
    if (update) sg(w0, i_.a());
  }

  enum class Fp { Add, Sub, Mul, Div, Madd, Msub, Nmadd, Nmsub };
  template <class R> void fpOp(Fp op, const R& r, const R& a, const R& b, const R& c) {
    switch (op) {
      case Fp::Add: fadd(r, a, b); break;
      case Fp::Sub: fsub(r, a, b); break;
      case Fp::Mul: fmul(r, a, c); break;
      case Fp::Div: fdiv(r, a, b); break;
      case Fp::Madd: fmadd(r, a, c, b); break;
      case Fp::Msub: fnmsub(r, a, c, b); break;                    // ARM's name for a*c - b
      case Fp::Nmadd: fmadd(r, a, c, b); fneg(r, r); break;        // sign flips after rounding
      case Fp::Nmsub: fnmsub(r, a, c, b); fneg(r, r); break;
    }
    fcmp(r, r);
    this->b(VS, rare());  // NaN: which one comes out has its own rules
  }
  static bool hasB(Fp op) { return op != Fp::Mul; }
  static bool hasC(Fp op) { return op != Fp::Add && op != Fp::Sub && op != Fp::Div; }

  void arithDouble(Fp op) {
    const DReg a = wide(i_.a(), 0, d0), b = hasB(op) ? wide(i_.b(), 0, d1) : d1, c = hasC(op) ? wide(i_.c(), 0, d2) : d2;
    fpOp(op, d3, a, b, c);
    sf(d3, i_.d(), 0);
  }
  // Inputs that are real singles give exactly the chip's result with ARM's single-precision maths.
  void half(Fp op, const SReg& r, uint32_t ha, uint32_t hb, uint32_t hc) {
    const SReg a = narrow(i_.a(), ha), b = hasB(op) ? narrow(i_.b(), hb) : s1, c = hasC(op) ? narrow(i_.c(), hc) : s2;
    fpOp(op, r, a, b, c);
  }
  void arithSingle(Fp op) {
    if ((op == Fp::Add || op == Fp::Sub) && !(real(i_.a(), 0).single && real(i_.b(), 0).single)) return sumOfDoubles(op == Fp::Sub);
    half(op, s3, 0, 0, 0);
    sfBoth(s3, i_.d());
  }
  // Programs turn whole numbers into floats by taking one double from another. If that result is exact in double precision, rounding it once is right.
  void sumOfDoubles(bool minus) {
    lf(d0, i_.a(), 0); lf(d1, i_.b(), 0);
    Label exactly, done;
    fcvt(s2, d0); fcvt(d16, s2); fcmp(d16, d0); b(NE, exactly);
    fcvt(s4, d1); fcvt(d16, s4); fcmp(d16, d1); b(NE, exactly);
    if (minus) fsub(s3, s2, s4); else fadd(s3, s2, s4);
    b(done);
    L(exactly);
    if (minus) { fsub(d3, d0, d1); fsub(d16, d0, d3); fcmp(d16, d1); b(NE, rare()); fadd(d16, d3, d1); }
    else { fadd(d3, d0, d1); fsub(d16, d3, d0); fcmp(d16, d1); b(NE, rare()); fsub(d16, d3, d1); }
    fcmp(d16, d0); b(NE, rare());
    fcvt(s3, d3);
    L(done);
    sure(s3);
    sfBoth(s3, i_.d());
  }
  void arithPair(Fp op, uint32_t c0 = 0, uint32_t c1 = 1) {
    half(op, s3, 0, 0, c0); half(op, s4, 1, 1, c1);
    sf(s3, i_.d(), 0); sf(s4, i_.d(), 1);
  }
  void sumPair(bool first) {
    const SReg a = narrow(i_.a(), 0), b = narrow(i_.b(), 1), c = narrow(i_.c(), first ? 1 : 0);
    fmov(s4, c);
    fpOp(Fp::Add, s3, a, b, b);
    sf(first ? s3 : s4, i_.d(), 0); sf(first ? s4 : s3, i_.d(), 1);
  }
  void move(uint32_t from, uint32_t halves, int sign) {  // sign: 0 copy, 1 flip, 2 clear, 3 set
    bool single[2] = {};
    const auto turn = [&](const auto& r) {
      if (sign == 1) fneg(r, r);
      if (sign >= 2) fabs(r, r);
      if (sign == 3) fneg(r, r);
    };
    for (uint32_t h = 0; h < halves; h++) { single[h] = any(DReg(h), from, h); if (single[h]) turn(SReg(h)); else turn(DReg(h)); }
    for (uint32_t h = 0; h < halves; h++) setAny(single[h], DReg(h), i_.d(), h);
  }
  void merge(uint32_t ha, uint32_t hb) { const bool a = any(d0, i_.a(), ha), b = any(d1, i_.b(), hb); setAny(a, d0, i_.d(), 0); setAny(b, d1, i_.d(), 1); }
  void select(uint32_t halves) {
    bool single[2] = {};
    for (uint32_t h = 0; h < halves; h++) {
      const DReg a = wide(i_.a(), h, d0);
      single[h] = real(i_.b(), h).single && real(i_.c(), h).single;
      if (single[h]) { any(d1, i_.b(), h); any(d2, i_.c(), h); } else { lf(d1, i_.b(), h); lf(d2, i_.c(), h); }
      fcmp(a, 0.0);
      if (single[h]) fcsel(SReg(3 + h), s2, s1, GE); else fcsel(DReg(3 + h), d2, d1, GE);
    }
    for (uint32_t h = 0; h < halves; h++) setAny(single[h], DReg(3 + h), i_.d(), h);
  }
  void compareFloat(uint32_t h) {
    const DReg a = wide(i_.a(), h, d0), b = wide(i_.b(), h, d1);
    fcmp(a, b);
    mov(w8, 8); mov(w9, 4); mov(w10, 2); mov(w11, 1);
    csel(w9, w10, w9, EQ); csel(w8, w8, w9, MI); csel(w8, w11, w8, VS);
    putCrf(i_.crf(), w8);
    bfi(change(FIELD(fpscr)), w8, 12, 4);
    flags_ = {pc_ + 4, i_.crf(), MI, GT, true};
  }
  // Plain-float format only; the packed formats take the rare path.
  void quant(bool x, bool isLoad, bool update) {
    uint32_t q = x ? word_ >> 7 & 7 : word_ >> 12 & 7;
    bool one = x ? word_ >> 10 & 1 : word_ >> 15 & 1;
    tst(word(FIELD(gqr) + 4 * q), isLoad ? 0x70000 : 7);
    b(NE, rare());
    if (x) eaX(); else eaD(int32_t(word_ << 20) >> 20);
    for (uint32_t h = 0; h < (one ? 1u : 2u); h++) {
      const SReg s = h ? s1 : s0; const WReg w = h ? w4 : w3;
      if (isLoad) {
        if (h) { add(w5, w0, 4); ldr(w, ptr(x20, x5)); } else ldr(w, at());
        rev(w, w); fmov(s, w); sure(s);
      } else {
        fmov(w, narrow(i_.d(), h));
        Label fine;
        tst(w, 0x7F800000); this->b(NE, fine);
        tst(w, 0x7FFFFFFF); this->b(NE, rare());  // too small for a real float: becomes zero there
        L(fine);
        rev(w, w);
      }
    }
    if (isLoad) {
      if (one) fmov(s1, 1.0);
      sf(s0, i_.d(), 0); sf(s1, i_.d(), 1);
    } else {
      str(w3, at());
      if (!one) { add(w5, w0, 4); str(w4, ptr(x20, x5)); }
    }
    if (update) sg(w0, i_.a());
  }

  // --- jumps -------------------------------------------------------------------------------------
  // Backwards we know the distance. Forwards we guess with room to spare: real code grows about 5 times.
  bool near(uint32_t to) const { return to <= pc_ ? getSize() - t_.jumpTable[(to - base_) / 4] < reach_ : uint64_t(to - pc_) * 16 < reach_; }
  void go(uint32_t to) {
    if (auto it = labels_.find(to); it != labels_.end() && near(to)) {
      if (to > pc_ || i_.rc()) return b(*it->second);  // a call needs no counting: coming back from it counts
      // Backwards: maybe a loop that waits for another thread. So every loop ends its turn at some time.
      sub(w25, w25, 1);
      if (getSize() - t_.jumpTable[(to - base_) / 4] < 1 << 19) cbnz(w25, *it->second);  // a conditional jump only reaches 1 MB
      else { Label over; cbz(w25, over); b(*it->second); L(over); }
      imm(w0, to); b(*leaveTime_);
    } else { imm(w0, to); b(*jump_); }
  }
  void link() { imm(fresh(FIELD(lr)), pc_ + 4); }
  void branch() {
    if (op_ == Op::B) {
      if (i_.rc()) link();
      flush();
      return go((word_ & 2 ? 0 : pc_) + i_.li());
    }
    const uint32_t bo = i_.d();
    Label skip;
    if (op_ == Op::BCLR) ls(w0, FIELD(lr));  // before LR changes
    // CTR changes even if the other half of the condition fails.
    if (!(bo & 4)) { const WReg c = change(FIELD(ctr)); sub(c, c, 1); mov(w2, c); }
    if (i_.rc()) link();
    if (op_ == Op::BCCTR) ls(w0, FIELD(ctr));
    const bool known = flags_.pc == pc_ && flags_.field == i_.a() / 4 && (flags_.real || i_.a() % 4 != 3);  // right after a compare
    if (!(bo & 16) && !known) mov(w3, word(FIELD(cr)));
    flush();
    if (!(bo & 4)) { if (bo & 2) cbnz(w2, skip); else cbz(w2, skip); }
    if (!(bo & 16)) {
      if (known) {
        const Cond yes[] = {flags_.less, flags_.greater, EQ, VS};
        b(bo & 8 ? Cond(yes[i_.a() % 4] ^ 1) : yes[i_.a() % 4], skip);  // the lowest bit of a condition turns it around
      } else { tst(w3, 0x80000000u >> i_.a()); b(bo & 8 ? EQ : NE, skip); }
    }
    if (op_ == Op::BC) go((word_ & 2 ? 0 : pc_) + i_.bd());
    else { and_(w0, w0, ~3u); b(*jump_); }
    L(skip);
  }

  void one();

  const uint8_t* mem_;
  uint32_t base_, size_;
  Translation& t_;
  const size_t reach_;
  size_t relayAt_ = 0;
  std::map<uint32_t, std::unique_ptr<Label>> labels_;
  std::vector<Rare> rare_;
  size_t rareSince_ = 0, rareSize_ = 0;  // rareSize_: at most so much code will flushRare() write
  const std::vector<uint32_t>& entries_;
  std::vector<bool> leader_;
  std::unique_ptr<Label> jump_, leaveJump_, leaveTime_, leave_, careful_;  // the nearest copy
  uint32_t pc_ = 0, word_ = 0;
  Insn i_{};
  Op op_ = Op::Unknown;
  bool helped_ = false;
};

void Emitter::one() {
  helped_ = false;
  const uint32_t D = i_.d(), A = i_.a(), B = i_.b();
  switch (op_) {
    case Op::Unknown: case Op::Count:
      t_.unknown[word_]++;
      flush(); imm(w1, pc_); setRaw(w1, FIELD(pc)); mov(w0, uint32_t(Stop::Unknown)); b(*leave_);
      return;

    case Op::ADDI: case Op::ADDIS: {
      const int32_t v = op_ == Op::ADDI ? i_.simm() : int32_t(word_ << 16);
      if (A) { eaD(v); sg(w0, D); } else imm(wg(D), uint32_t(v));
      break;
    }
    case Op::ADDIC: case Op::ADDIC_RC:
      lg(w0, A); imm(w1, uint32_t(i_.simm())); add(x0, x0, x1);
      lsr(x3, x0, 32); setCa(w3); sg(w0, D);
      if (op_ == Op::ADDIC_RC) record(w0);
      break;
    case Op::SUBFIC:
      lg(w0, A); mvn(w0, w0); imm(w1, uint32_t(i_.simm())); add(x0, x0, x1); add(x0, x0, 1);
      lsr(x3, x0, 32); setCa(w3); sg(w0, D);
      break;
    case Op::MULLI: lg(w0, A); imm(w1, uint32_t(i_.simm())); mul(w0, w0, w1); sg(w0, D); break;
    case Op::ORI: case Op::ORIS: case Op::XORI: case Op::XORIS: case Op::ANDI_RC: case Op::ANDIS_RC: {
      bool high = op_ == Op::ORIS || op_ == Op::XORIS || op_ == Op::ANDIS_RC;
      uint32_t v = high ? i_.uimm() << 16 : i_.uimm();
      if (op_ == Op::ORI && !v && D == A) break;  // nop
      lg(w0, D);
      if (op_ == Op::ANDI_RC || op_ == Op::ANDIS_RC) { imm(w1, v); and_(w0, w0, w1); sg(w0, A); record(w0); break; }
      if (v) { imm(w1, v); if (op_ == Op::ORI || op_ == Op::ORIS) orr(w0, w0, w1); else eor(w0, w0, w1); }
      sg(w0, A);
      break;
    }
    case Op::CMPI: case Op::CMPLI: {
      const WReg a = rg(A);
      const uint32_t v = op_ == Op::CMPI ? uint32_t(i_.simm()) : i_.uimm();
      if (v < 4096) cmp(a, v); else { imm(w1, v); cmp(a, w1); }
      if (op_ == Op::CMPI) crFromFlags(i_.crf(), LT, GT); else crFromFlags(i_.crf(), LO, HI);
      break;
    }
    case Op::CMP: case Op::CMPL: {
      const WReg a = rg(A), b = rg(B);
      cmp(a, b);
      if (op_ == Op::CMP) crFromFlags(i_.crf(), LT, GT); else crFromFlags(i_.crf(), LO, HI);
      break;
    }

    case Op::ADD:
      if (!i_.oe()) { const WReg a = rg(A), b = rg(B), d = wg(D); add(d, a, b); if (i_.rc()) record(d); break; }
      ab(); sum(Carry::No, false); break;
    case Op::ADDC: ab(); sum(Carry::No, true); break;
    case Op::ADDE: ab(); sum(Carry::Ca, true); break;
    case Op::ADDZE: lg(w0, A); mov(w1, 0); sum(Carry::Ca, true); break;
    case Op::ADDME: lg(w0, A); imm(w1, ~0u); sum(Carry::Ca, true); break;
    case Op::SUBF:
      if (!i_.oe()) { const WReg a = rg(A), b = rg(B), d = wg(D); sub(d, b, a); if (i_.rc()) record(d); break; }
      ab(); mvn(w0, w0); sum(Carry::One, false); break;
    case Op::SUBFC: ab(); mvn(w0, w0); sum(Carry::One, true); break;
    case Op::SUBFE: ab(); mvn(w0, w0); sum(Carry::Ca, true); break;
    case Op::SUBFZE: lg(w0, A); mvn(w0, w0); mov(w1, 0); sum(Carry::Ca, true); break;
    case Op::SUBFME: lg(w0, A); mvn(w0, w0); imm(w1, ~0u); sum(Carry::Ca, true); break;
    case Op::NEG: lg(w0, A); mvn(w0, w0); mov(w1, 0); sum(Carry::One, false); break;
    case Op::MULLW: if (i_.oe()) { helper(); break; } ab(); mul(w0, w0, w1); toD(w0); break;
    case Op::MULHW: ab(); smull(x0, w0, w1); lsr(x0, x0, 32); toD(w0); break;
    case Op::MULHWU: ab(); umull(x0, w0, w1); lsr(x0, x0, 32); toD(w0); break;
    case Op::DIVW: case Op::DIVWU:
      if (i_.oe()) { helper(); break; }
      ab();
      cbz(w1, rare());
      if (op_ == Op::DIVW) {
        Label fine;
        cmn(w1, 1); b(NE, fine);                               // dividing by -1?
        imm(w2, 0x80000000); cmp(w0, w2); b(EQ, rare());       // the one that overflows
        L(fine);
        sdiv(w0, w0, w1);
      } else udiv(w0, w0, w1);
      toD(w0);
      break;
    case Op::AND: { const WReg s = rg(D), b = rg(B), a = wg(A); and_(a, s, b); if (i_.rc()) record(a); break; }
    case Op::ANDC: sb(); bic(w0, w0, w1); toA(w0); break;
    case Op::OR: { const WReg s = rg(D), b = rg(B), a = wg(A); if (D == B) mov(a, s); else orr(a, s, b); if (i_.rc()) record(a); break; }
    case Op::ORC: sb(); orn(w0, w0, w1); toA(w0); break;
    case Op::XOR: sb(); eor(w0, w0, w1); toA(w0); break;
    case Op::EQV: sb(); eon(w0, w0, w1); toA(w0); break;
    case Op::NOR: sb(); orr(w0, w0, w1); mvn(w0, w0); toA(w0); break;
    case Op::NAND: sb(); and_(w0, w0, w1); mvn(w0, w0); toA(w0); break;
    // 64-bit shifts: a count of 32 to 63 pushes everything out, just like PowerPC.
    case Op::SLW: sb(); and_(w1, w1, 63); lsl(x0, x0, x1); toA(w0); break;
    case Op::SRW: sb(); and_(w1, w1, 63); lsr(x0, x0, x1); toA(w0); break;
    case Op::SRAW: case Op::SRAWI:
      lg(w0, D); sxtw(x0, w0);
      if (op_ == Op::SRAWI) mov(w1, B); else { lg(w1, B); and_(w1, w1, 63); }
      asr(x2, x0, x1); lsl(x3, x2, x1);
      cmp(x3, x0); cset(w4, NE);        // bits were lost...
      lsr(x5, x0, 63); and_(w4, w4, w5); // ...from a negative number
      setCa(w4);
      toA(w2);
      break;
    case Op::CNTLZW: lg(w0, D); clz(w0, w0); toA(w0); break;
    case Op::EXTSB: lg(w0, D); sxtb(w0, w0); toA(w0); break;
    case Op::EXTSH: lg(w0, D); sxth(w0, w0); toA(w0); break;
    case Op::RLWINM: case Op::RLWIMI: case Op::RLWNM: {
      uint32_t k = maskMbMe(i_.mb(), i_.me());
      if (op_ == Op::RLWINM) {
        const WReg s = rg(D), a = wg(A);
        if (B && i_.mb() == 0 && i_.me() == 31 - B) lsl(a, s, B);
        else if (B && i_.me() == 31 && i_.mb() == 32 - B) lsr(a, s, 32 - B);
        else {
          if (B) ror(a, s, 32 - B); else mov(a, s);
          if (k != ~0u) and_(a, a, k);
        }
        if (i_.rc()) record(a);
        break;
      }
      lg(w0, D);
      if (op_ == Op::RLWNM) { lg(w1, B); neg(w1, w1); ror(w0, w0, w1); }
      else if (B) ror(w0, w0, 32 - B);
      if (k != ~0u) { imm(w1, k); and_(w0, w0, w1); }
      if (op_ == Op::RLWIMI) { lg(w2, A); imm(w1, ~k); and_(w2, w2, w1); orr(w0, w0, w2); }
      toA(w0);
      break;
    }
    case Op::MFCR: ls(w0, FIELD(cr)); sg(w0, D); break;
    case Op::MTCRF: {
      uint32_t k = 0;
      for (int n = 0; n < 8; n++) if (word_ >> (12 + n) & 1) k |= 15u << (4 * n);
      lg(w0, D); imm(w1, k); and_(w0, w0, w1); ls(w2, FIELD(cr)); bic(w2, w2, w1); orr(w0, w0, w2); ss(w0, FIELD(cr));
      break;
    }
    case Op::MCRF: ls(w0, FIELD(cr)); ubfx(w1, w0, 28 - 4 * (A >> 2), 4); bfi(w0, w1, 28 - 4 * i_.crf(), 4); ss(w0, FIELD(cr)); break;
    case Op::CRAND: case Op::CROR: case Op::CRXOR: case Op::CRNAND: case Op::CRNOR: case Op::CREQV: case Op::CRANDC: case Op::CRORC:
      ls(w0, FIELD(cr)); ubfx(w1, w0, 31 - A, 1); ubfx(w2, w0, 31 - B, 1);
      switch (op_) {
        case Op::CRAND: and_(w1, w1, w2); break;
        case Op::CROR: orr(w1, w1, w2); break;
        case Op::CRXOR: eor(w1, w1, w2); break;
        case Op::CRNAND: and_(w1, w1, w2); mvn(w1, w1); break;
        case Op::CRNOR: orr(w1, w1, w2); mvn(w1, w1); break;
        case Op::CREQV: eon(w1, w1, w2); break;
        case Op::CRANDC: bic(w1, w1, w2); break;
        default: orn(w1, w1, w2); break;
      }
      bfi(w0, w1, 31 - D, 1); ss(w0, FIELD(cr));
      break;
    case Op::MFSPR: case Op::MTSPR: {
      uint32_t n = i_.spr(), field = n == 8 ? FIELD(lr) : n == 9 ? FIELD(ctr) : 0;
      if (!field) { helper(); break; }
      if (op_ == Op::MFSPR) { ls(w0, field); sg(w0, D); } else { lg(w0, D); ss(w0, field); }
      break;
    }

    case Op::LWZ: case Op::LWZU: load(false, op_ == Op::LWZU, [&] { ldr(w1, at()); rev(w1, w1); }); break;
    case Op::LWZX: case Op::LWZUX: load(true, op_ == Op::LWZUX, [&] { ldr(w1, at()); rev(w1, w1); }); break;
    case Op::LBZ: case Op::LBZU: load(false, op_ == Op::LBZU, [&] { ldrb(w1, at()); }); break;
    case Op::LBZX: case Op::LBZUX: load(true, op_ == Op::LBZUX, [&] { ldrb(w1, at()); }); break;
    case Op::LHZ: case Op::LHZU: load(false, op_ == Op::LHZU, [&] { ldrh(w1, at()); rev16(w1, w1); }); break;
    case Op::LHZX: case Op::LHZUX: load(true, op_ == Op::LHZUX, [&] { ldrh(w1, at()); rev16(w1, w1); }); break;
    case Op::LHA: case Op::LHAU: load(false, op_ == Op::LHAU, [&] { ldrh(w1, at()); rev16(w1, w1); sxth(w1, w1); }); break;
    case Op::LHAX: case Op::LHAUX: load(true, op_ == Op::LHAUX, [&] { ldrh(w1, at()); rev16(w1, w1); sxth(w1, w1); }); break;
    case Op::LWBRX: load(true, false, [&] { ldr(w1, at()); }); break;
    case Op::LHBRX: load(true, false, [&] { ldrh(w1, at()); }); break;
    case Op::STW: case Op::STWU: store(false, op_ == Op::STWU, [&] { rev(w1, w1); str(w1, at()); }); break;
    case Op::STWX: case Op::STWUX: store(true, op_ == Op::STWUX, [&] { rev(w1, w1); str(w1, at()); }); break;
    case Op::STB: case Op::STBU: store(false, op_ == Op::STBU, [&] { strb(w1, at()); }); break;
    case Op::STBX: case Op::STBUX: store(true, op_ == Op::STBUX, [&] { strb(w1, at()); }); break;
    case Op::STH: case Op::STHU: store(false, op_ == Op::STHU, [&] { rev16(w1, w1); strh(w1, at()); }); break;
    case Op::STHX: case Op::STHUX: store(true, op_ == Op::STHUX, [&] { rev16(w1, w1); strh(w1, at()); }); break;
    case Op::STWBRX: store(true, false, [&] { str(w1, at()); }); break;
    case Op::STHBRX: store(true, false, [&] { strh(w1, at()); }); break;
    case Op::LMW: case Op::STMW:
      eaD(i_.simm());
      flush(); forget();  // too many for our copies
      for (uint32_t r = D; r < 32; r++) {
        if (r != D) add(w0, w0, 4);
        if (op_ == Op::LMW) { ldr(w1, at()); rev(w1, w1); setRaw(w1, gprAt(r)); } else { raw(w1, gprAt(r)); rev(w1, w1); str(w1, at()); }
      }
      break;
    case Op::DCBZ: case Op::DCBZ_L: eaX(); and_(w0, w0, ~31u); add(x0, x20, x0); stp(xzr, xzr, ptr(x0)); stp(xzr, xzr, ptr(x0, 16)); break;
    case Op::DCBST: case Op::DCBF: case Op::DCBTST: case Op::DCBT: case Op::DCBI: case Op::ICBI: break;
    case Op::SYNC: case Op::EIEIO: dmb(ISH); break;
    case Op::ISYNC: dmb(ISH); isb(SY); break;

    case Op::B: case Op::BC: case Op::BCLR: case Op::BCCTR: branch(); break;

    case Op::LFS: case Op::LFSU: loadSingle(false, op_ == Op::LFSU); break;
    case Op::LFSX: case Op::LFSUX: loadSingle(true, op_ == Op::LFSUX); break;
    case Op::LFD: case Op::LFDU: loadDouble(false, op_ == Op::LFDU); break;
    case Op::LFDX: case Op::LFDUX: loadDouble(true, op_ == Op::LFDUX); break;
    case Op::STFS: case Op::STFSU: storeSingle(false, op_ == Op::STFSU); break;
    case Op::STFSX: case Op::STFSUX: storeSingle(true, op_ == Op::STFSUX); break;
    case Op::STFD: case Op::STFDU: storeDouble(false, op_ == Op::STFDU); break;
    case Op::STFDX: case Op::STFDUX: storeDouble(true, op_ == Op::STFDUX); break;
    case Op::STFIWX: eaX(); fmov(x1, wide(D, 0, d0)); rev(w1, w1); str(w1, at()); break;

    case Op::FADD: arithDouble(Fp::Add); break;
    case Op::FSUB: arithDouble(Fp::Sub); break;
    case Op::FMUL: arithDouble(Fp::Mul); break;
    case Op::FDIV: arithDouble(Fp::Div); break;
    case Op::FMADD: arithDouble(Fp::Madd); break;
    case Op::FMSUB: arithDouble(Fp::Msub); break;
    case Op::FNMADD: arithDouble(Fp::Nmadd); break;
    case Op::FNMSUB: arithDouble(Fp::Nmsub); break;
    case Op::FADDS: arithSingle(Fp::Add); break;
    case Op::FSUBS: arithSingle(Fp::Sub); break;
    case Op::FMULS: arithSingle(Fp::Mul); break;
    case Op::FDIVS: arithSingle(Fp::Div); break;
    case Op::FMADDS: arithSingle(Fp::Madd); break;
    case Op::FMSUBS: arithSingle(Fp::Msub); break;
    case Op::FNMADDS: arithSingle(Fp::Nmadd); break;
    case Op::FNMSUBS: arithSingle(Fp::Nmsub); break;
    case Op::FMR: move(B, 1, 0); break;
    case Op::FNEG: move(B, 1, 1); break;
    case Op::FABS: move(B, 1, 2); break;
    case Op::FNABS: move(B, 1, 3); break;
    case Op::FSEL: select(1); break;
    case Op::FRSP:
      if (!any(d0, B, 0)) { fcvt(s0, d0); sure(s0); }
      sfBoth(s0, D);
      break;
    case Op::FCTIWZ:
      lf(d0, B, 0); fcmp(d0, d0); b(VS, rare());
      fcvtzs(w0, d0);
      movz(x1, 0xFFF8, 48); orr(x1, x0, x1);
      fmov(x2, d0); lsr(x2, x2, 63); orr(x2, x1, x2, LSL, 32);  // zero keeps the sign of what it came from in another bit
      cmp(w0, 0); csel(x1, x2, x1, EQ);
      fmov(d0, x1); sf(d0, D, 0);
      break;
    case Op::FCMPU: case Op::FCMPO: case Op::PS_CMPU0: case Op::PS_CMPO0: compareFloat(0); break;
    case Op::PS_CMPU1: case Op::PS_CMPO1: compareFloat(1); break;

    case Op::PS_ADD: arithPair(Fp::Add); break;
    case Op::PS_SUB: arithPair(Fp::Sub); break;
    case Op::PS_MUL: arithPair(Fp::Mul); break;
    case Op::PS_DIV: arithPair(Fp::Div); break;
    case Op::PS_MADD: arithPair(Fp::Madd); break;
    case Op::PS_MSUB: arithPair(Fp::Msub); break;
    case Op::PS_NMADD: arithPair(Fp::Nmadd); break;
    case Op::PS_NMSUB: arithPair(Fp::Nmsub); break;
    case Op::PS_MULS0: arithPair(Fp::Mul, 0, 0); break;
    case Op::PS_MULS1: arithPair(Fp::Mul, 1, 1); break;
    case Op::PS_MADDS0: arithPair(Fp::Madd, 0, 0); break;
    case Op::PS_MADDS1: arithPair(Fp::Madd, 1, 1); break;
    case Op::PS_SUM0: sumPair(true); break;
    case Op::PS_SUM1: sumPair(false); break;
    case Op::PS_SEL: select(2); break;
    case Op::PS_MR: move(B, 2, 0); break;
    case Op::PS_NEG: move(B, 2, 1); break;
    case Op::PS_ABS: move(B, 2, 2); break;
    case Op::PS_NABS: move(B, 2, 3); break;
    case Op::PS_MERGE00: merge(0, 0); break;
    case Op::PS_MERGE01: merge(0, 1); break;
    case Op::PS_MERGE10: merge(1, 0); break;
    case Op::PS_MERGE11: merge(1, 1); break;
    case Op::PSQ_L: case Op::PSQ_LU: quant(false, true, op_ == Op::PSQ_LU); break;
    case Op::PSQ_LX: case Op::PSQ_LUX: quant(true, true, op_ == Op::PSQ_LUX); break;
    case Op::PSQ_ST: case Op::PSQ_STU: quant(false, false, op_ == Op::PSQ_STU); break;
    case Op::PSQ_STX: case Op::PSQ_STUX: quant(true, false, op_ == Op::PSQ_STUX); break;

    // Rare instructions: the interpreter does them. They are counted and shown in the build report.
    case Op::MCRXR: case Op::MFTB: case Op::LSWI: case Op::LSWX: case Op::STSWI: case Op::STSWX: case Op::LWARX: case Op::STWCX_RC:
    case Op::TW: case Op::TWI: case Op::SC: case Op::FRES: case Op::FRSQRTE: case Op::PS_RES: case Op::PS_RSQRTE: case Op::FCTIW:
    case Op::MFFS: case Op::MTFSF: case Op::MTFSFI: case Op::MTFSB0: case Op::MTFSB1: case Op::MCRFS:
      helper();
      break;
  }
  if (!helped_) t_.native++;
  endRare();
}

}  // namespace

Translation translate(const uint8_t* mem, uint32_t textBase, uint32_t textSize, const std::function<void(int)>& progress, size_t reach, const std::vector<uint32_t>& entries) {
  for (;; reach /= 8) {
    Translation t;
    t.textBase = textBase;
    t.textSize = textSize & ~3u;
    try { Emitter(mem, t.textBase, t.textSize, t, reach, entries).all(progress); return t; }
    catch (const Error& e) { if (int(e) == ERR_LABEL_IS_TOO_FAR && reach > 1 << 20) continue; t.error = std::string("translating failed: ") + e.what(); return t; }  // the guess in near() was wrong: guess more carefully
    catch (const std::exception& e) { t.error = std::string("translating failed: ") + e.what(); return t; }
  }
}

}  // namespace rocsu
