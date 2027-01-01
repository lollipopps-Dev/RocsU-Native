// Translated code must do exactly what the interpreter does. ARM64 only (QEMU or a real device).
#include <algorithm>
#include <map>
#include "../core/ppc/interpreter.h"
#include "../core/translator/run.h"
#include "cases.h"
#include "check.h"
using namespace rocsu;

static bool same(const State& a, const State& b, std::string& why) {
  auto diff = [&](const std::string& n, uint64_t x, uint64_t y) {
    if (x == y) return;
    char t[128]; snprintf(t, sizeof t, "  %s: translated %llx, interpreter %llx\n", n.c_str(), (unsigned long long)x, (unsigned long long)y); why += t;
  };
  for (int i = 0; i < 32; i++) diff("r" + std::to_string(i), a.gpr[i], b.gpr[i]);
  for (int i = 0; i < 32; i++) for (int h = 0; h < 2; h++) diff("f" + std::to_string(i) + (h ? ".ps1" : ".ps0"), a.fpr[i][h], b.fpr[i][h]);
  for (int i = 0; i < 8; i++) diff("gqr" + std::to_string(i), a.gqr[i], b.gqr[i]);
  diff("cr", a.cr, b.cr); diff("lr", a.lr, b.lr); diff("ctr", a.ctr, b.ctr); diff("xer", a.xer, b.xer); diff("fpscr", a.fpscr, b.fpscr); diff("pc", a.pc, b.pc);
  return why.empty();
}

// 1,000 random cases for every instruction, paired singles included.
static void singles(uint8_t* mem, uint32_t per, size_t part, size_t parts) {
  std::vector<Op> ops;
  for (size_t i = 1; i < size_t(Op::Count); i++) if (info(Op(i)).kind != Kind::SYS && i % parts == part) ops.push_back(Op(i));
  const uint32_t n = uint32_t(ops.size()) * per, end = TEXT + n * SLOT;
  std::vector<Case> all;
  all.reserve(n);
  CaseMaker maker(777);
  for (uint32_t k = 0; k < n; k++) {
    all.push_back(maker.make(ops[k / per], k));
    uint32_t w[8];
    slotWords(all.back(), end, w);
    for (int j = 0; j < 8; j++) wr32(mem, TEXT + k * SLOT + 4 * j, w[j]);
  }
  Program p;
  std::vector<uint32_t> entries;
  for (const Case& c : all) entries.push_back(c.addr);
  Translation t = translate(mem, TEXT, n * SLOT, {}, REACH, entries);
  CHECK(t.unknown.empty());
  if (std::string e = p.load(std::move(t)); !e.empty()) { printf("%s\n", e.c_str()); exit(1); }
  std::map<Op, int> bad;
  for (const Case& c : all) {
    State a{}, b{};
    a.mem = b.mem = mem;
    toState(c, a); toState(c, b);
    uint8_t ma[DATA_SIZE];
    p.attach(a);
    memcpy(mem + DATA, c.mem, DATA_SIZE);
    Stop ra = p.run(a);
    memcpy(ma, mem + DATA, DATA_SIZE);
    memcpy(mem + DATA, c.mem, DATA_SIZE);
    // Three steps at most: the instruction and the jump after it. Both end at `end` or `end + 4`.
    Stop rb = Stop::None;
    { HostRounding hr(b); for (int k = 0; k < 2 && rb == Stop::None && b.pc < end; k++) rb = step(b, rd32(mem, b.pc)); }
    std::string why;
    bool ok = same(a, b, why) && !memcmp(ma, mem + DATA, DATA_SIZE) && ra == Stop::Jump && rb == Stop::None;
    ++g_checks;
    if (!ok) { ++g_failed; if (bad[c.op]++ < 2) printf("DIFFERENT %s, word %08x (stop %u/%u)\n%s", info(c.op).name, c.insn, uint32_t(ra), uint32_t(rb), why.c_str()); }
  }
  for (auto [op, k] : bad) printf("FAILED %s: %d of %u\n", info(op).name, k, per);
  printf("%zu instructions x %u cases\n", ops.size(), per);
}

// Random short programs: mixed instructions, forward jumps, calls and a counted loop.
static void programs(uint8_t* mem, uint32_t count, size_t reach) {
  std::vector<Op> plain;
  for (size_t i = 1; i < size_t(Op::Count); i++) {
    Kind k = info(Op(i)).kind;
    if (k != Kind::SYS && k != Kind::BRANCH) plain.push_back(Op(i));
  }
  CaseMaker rnd(4242);
  std::vector<uint32_t> text, entry;
  std::vector<Case> start;
  for (uint32_t k = 0; k < count; k++) {
    entry.push_back(TEXT + uint32_t(text.size()) * 4);
    start.push_back(rnd.make(Op::ADD, 0));
    auto body = [&](uint32_t n) {
      while (n--) {
        Case c = rnd.make(plain[rnd.pick(uint32_t(plain.size()))], 0);
        Insn i{c.insn};
        if (c.op == Op::MTSPR) continue;  // LR and CTR belong to the loop and the calls
        const OpInfo& o = info(c.op);
        bool memory = o.kind == Kind::LOAD || o.kind == Kind::STORE || o.kind == Kind::FLOAD || o.kind == Kind::FSTORE || o.kind == Kind::PSQ;
        auto set = [&](uint32_t r) { text.push_back(info(Op::ADDIS).match | r << 21 | (c.gpr[r] >> 16)); text.push_back(info(Op::ORI).match | r << 21 | r << 16 | (c.gpr[r] & 0xFFFF)); };
        if (c.op == Op::LSWX || c.op == Op::STSWX) continue;  // depends on XER
        if (memory) { if (strchr(o.regs, 'A') && i.a()) set(i.a()); if (strchr(o.regs, 'B')) set(i.b()); }
        text.push_back(c.insn);
        if (rnd.pick(6) == 0) {  // skip the next instruction, sometimes. BO: on a condition, or always
          text.push_back(info(Op::BC).match | (rnd.pick(4) ? (rnd.pick(2) ? 12 : 4) : 20) << 21 | rnd.pick(32) << 16 | 8);
          text.push_back(info(Op::ADDI).match | 3 << 21 | 3 << 16 | rnd.pick(1000));
        }
        if (rnd.pick(12) == 0) text.push_back(info(Op::B).match | 5);  // call the next instruction
      }
    };
    body(4 + rnd.pick(rnd.pick(4) ? 8 : 60));  // long ones need more registers than this machine has
    text.push_back(info(Op::ADDI).match | 6 << 21 | (1 + rnd.pick(5)));  // li r6, n
    text.push_back(0x7CC903A6);                                          // mtctr r6
    uint32_t loop = uint32_t(text.size());
    body(3 + rnd.pick(8));
    text.push_back(info(Op::BC).match | 16 << 21 | ((loop - uint32_t(text.size())) * 4 & 0xFFFC));  // bdnz loop
    body(2 + rnd.pick(4));
    // Return through LR to an address outside the program.
    text.push_back(0x3CE0FFFF); text.push_back(0x60E7FF00); text.push_back(0x7CE803A6); text.push_back(0x4E800020);
  }
  for (size_t k = 0; k < text.size(); k++) wr32(mem, TEXT + uint32_t(k) * 4, text[k]);
  Program p;
  Translation t = translate(mem, TEXT, uint32_t(text.size()) * 4, {}, reach, reach == REACH ? entry : std::vector<uint32_t>());  // without them, the interpreter must find the way
  CHECK_EQ(t.relays > 100, reach != REACH);
  // Also prove that saving and loading changes nothing.
  uint8_t id[32] = {1, 2, 3};
  Translation back;
  std::vector<uint8_t> file = save(t, id);
  CHECK(restore(file, id, back).empty()); CHECK(back.code == t.code); CHECK(back.jumpTable == t.jumpTable);
  if (std::string e = p.load(std::move(back)); !e.empty()) { printf("%s\n", e.c_str()); exit(1); }
  uint64_t steps = 0, slow = 0, turns = 0;
  int failed = 0;
  for (uint32_t k = 0; k < count; k++) {
    State a{}, b{};
    a.mem = b.mem = mem;
    toState(start[k], a); toState(start[k], b);
    a.pc = b.pc = entry[k];
    p.attach(a);
    if (k & 1) a.turnLength = 2 + k / 2 % 3;  // half of them in many short turns, which must not change anything
    uint8_t ma[DATA_SIZE];
    memcpy(mem + DATA, start[k].mem, DATA_SIZE);
    Stop ra = p.run(a);
    for (int more = 0; ra == Stop::Limit && more < 1000; more++, turns++) ra = p.run(a);
    memcpy(ma, mem + DATA, DATA_SIZE);
    memcpy(mem + DATA, start[k].mem, DATA_SIZE);
    Stop rb = Stop::None;
    uint32_t n = 0;
    { HostRounding hr(b); while (b.pc != 0xFFFFFF00 && rb == Stop::None && n++ < 100000) rb = step(b, rd32(mem, b.pc)); }
    steps += n; slow += a.slowCount;
    std::string why;
    ++g_checks;
    if (!same(a, b, why) || memcmp(ma, mem + DATA, DATA_SIZE) || ra != Stop::Jump || rb != Stop::None) {
      if (failed++ < 3) {
        // Find the first instruction where they part: run each alone from the interpreter's state.
        State c{};
        c.mem = mem;
        toState(start[k], c);
        c.pc = entry[k];
        memcpy(mem + DATA, start[k].mem, DATA_SIZE);
        HostRounding hr(c);
        for (uint32_t j = 0; j < n && c.pc < TEXT + text.size() * 4; j++) {
          Program one;
          State d = c;
          uint32_t w = rd32(mem, c.pc);
          uint8_t before[DATA_SIZE];
          memcpy(before, mem + DATA, DATA_SIZE);
          if (info(decode(w)).kind != Kind::BRANCH && one.load(translate(mem, c.pc, 4)).empty()) {
            one.attach(d);
            one.run(d);
            memcpy(mem + DATA, before, DATA_SIZE);
          } else { step(c, w); continue; }
          State old = c;
          step(c, w);
          std::string at;
          if (!same(d, c, at)) {
            Insn i{w};
            printf("first at %08x: %s %08x fpscr %x\n%s", old.pc, info(decode(w)).name, w, old.fpscr, at.c_str());
            for (uint32_t r : {i.a(), i.b(), i.c()}) printf("  f%u = %016llx %016llx\n", r, (unsigned long long)old.fpr[r][0], (unsigned long long)old.fpr[r][1]);
            break;
          }
        }
        printf("DIFFERENT program %u at %08x (stop %u/%u)\n%s", k, entry[k], uint32_t(ra), uint32_t(rb), why.c_str());
      }
    }
  }
  g_failed += failed;
  CHECK(turns > count / 4);
  printf("%u programs, %llu instructions run, %llu of them by the interpreter, %llu extra turns\n", count, (unsigned long long)steps, (unsigned long long)slow, (unsigned long long)turns);
}

// Every loop must end its turn at some time, and go on in the next one as if nothing had happened.
static void turns(uint8_t* mem) {
  const uint32_t BIG = 100000;  // so far back that a conditional jump does not reach
  for (uint32_t length : {0u, 1u, BIG}) {
    for (uint32_t k = 0; k < length; k++) wr32(mem, TEXT + 4 * k, info(Op::ADDI).match | 3 << 21 | 3 << 16 | 1);  // addi r3, r3, 1
    const uint32_t last = TEXT + 4 * length;
    wr32(mem, last, info(Op::BC).match | (length == BIG ? 16u << 21 : 20u << 21) | (0 - 4 * length & 0xFFFC));  // bdnz, or a jump back for ever
    if (length == BIG) wr32(mem, last, info(Op::B).match | (0 - 4 * length & 0x3FFFFFC));
    Program p;
    CHECK(p.load(translate(mem, TEXT, 4 * length + 4)).empty());
    State s{};
    s.mem = mem; s.pc = TEXT;
    p.attach(s);
    s.turnLength = 6;  // going in is the first one
    for (uint32_t n = 1; n <= 3; n++) { CHECK(p.run(s) == Stop::Limit); CHECK_EQ(s.pc, TEXT); CHECK_EQ(s.gpr[3], 5 * n * length); }
  }
  // A loop by way of a register
  wr32(mem, TEXT, info(Op::ADDI).match | 3 << 21 | 3 << 16 | 1); wr32(mem, TEXT + 4, 0x4E800420);  // bctr
  Program p;
  CHECK(p.load(translate(mem, TEXT, 8)).empty());
  State s{};
  s.mem = mem; s.pc = s.ctr = TEXT; s.turnLength = 6;
  p.attach(s);
  CHECK(p.run(s) == Stop::Limit); CHECK_EQ(s.pc, TEXT); CHECK_EQ(s.gpr[3], 5u);
}

// Ordinary numbers must stay in translated code. (An early version was right but always used the interpreter.)
static void fastPath(uint8_t* mem) {
  CaseMaker rnd(31);
  const Kind kinds[] = {Kind::INT, Kind::LOAD, Kind::STORE, Kind::FLOAD, Kind::FSTORE, Kind::FD, Kind::FS, Kind::FCMP, Kind::PS, Kind::PSQ};
  const Op alwaysHelper[] = {Op::MCRXR, Op::LSWI, Op::LSWX, Op::STSWI, Op::STSWX, Op::LWARX, Op::STWCX_RC, Op::PS_RES, Op::PS_RSQRTE, Op::FCTIW};
  int tested = 0;
  for (size_t n = 1; n < size_t(Op::Count); n++) {
    Op op = Op(n);
    if (std::find(std::begin(kinds), std::end(kinds), info(op).kind) == std::end(kinds) || std::find(std::begin(alwaysHelper), std::end(alwaysHelper), op) != std::end(alwaysHelper)) continue;
    Case c = rnd.make(op, 0);
    if (info(op).kind == Kind::INT && !(info(op).mask & 0x400) && decode(c.insn & ~0x400u) == op && (c.insn >> 26) == 31) c.insn &= ~0x400u;  // the rare "watch for overflow" forms
    for (auto& f : c.fpr) for (auto& v : f) v = std::bit_cast<uint64_t>(double(1 + rnd.pick(500)) / 4);
    for (uint32_t k = 0; k < DATA_SIZE; k += 4) { uint8_t one[] = {0x3F, 0x80, 0, 0}; memcpy(c.mem + k, one, 4); }
    for (auto& q : c.gqr) q = 0;
    if (op == Op::DIVW || op == Op::DIVWU) c.gpr[Insn{c.insn}.b()] = 5;
    if (info(op).kind == Kind::FLOAD || info(op).kind == Kind::PSQ) {  // aligned, so that 1.0 is read
      Insn i{c.insn}; uint32_t ea = (strchr(info(op).regs, 'B') ? c.gpr[i.b()] + (i.a() ? c.gpr[i.a()] : 0) : 0);
      if (strchr(info(op).regs, 'B')) c.gpr[i.b()] -= ea & 3;
      else c.gpr[i.a()] = DATA + 64 - (info(op).kind == Kind::PSQ ? int32_t(c.insn << 20) >> 20 : i.simm());
    }
    State a{};
    a.mem = mem;
    toState(c, a);
    memcpy(mem + DATA, c.mem, DATA_SIZE);
    wr32(mem, c.addr, c.insn);
    Program p;
    CHECK(p.load(translate(mem, c.addr, 4)).empty());
    p.attach(a);
    p.run(a);
    if (a.slowCount) printf("%s %08x used the interpreter\n", info(op).name, c.insn);
    CHECK_EQ(a.slowCount, 0u);
    tested++;
  }
  printf("fast path: %d instructions\n", tested);
}

// Calculations whose code for rare cases is larger than their own code: it must still be in reach.
static void far(uint8_t* mem) {
  CaseMaker rnd(77);
  const uint32_t count = 6000;
  for (uint32_t k = 0; k < count; k++) wr32(mem, TEXT + 4 * k, info(Op::FMADDS).match | rnd.pick(32) << 21 | rnd.pick(32) << 16 | rnd.pick(32) << 11 | rnd.pick(32) << 6);
  wr32(mem, TEXT + 4 * count, 0x4E800020);
  Translation t = translate(mem, TEXT, 4 * count + 4);
  printf("%s%zu bytes\n", t.error.c_str(), t.code.size());
  CHECK(t.error.empty()); CHECK(t.code.size() > 1 << 20);
  Program p;
  CHECK(p.load(std::move(t)).empty());
  const Case c = rnd.make(Op::ADD, 0);
  State a{}, b{};
  a.mem = b.mem = mem;
  toState(c, a); toState(c, b);
  for (State* s : {&a, &b}) for (int f = 0; f < 32; f++) for (int h = 0; h < 2; h++) { const double v = f % 7 == 6 ? NAN : (f - 15) * 0.0625; memcpy(&s->fpr[f][h], &v, 8); }  // small numbers, and some that need the interpreter
  a.pc = b.pc = TEXT; a.lr = b.lr = 0xFFFFFF00;
  p.attach(a);
  CHECK(p.run(a) == Stop::Jump);
  { HostRounding hr(b); for (uint32_t k = 0; k <= count; k++) CHECK(step(b, rd32(mem, b.pc)) == Stop::None); }
  std::string why;
  CHECK(same(a, b, why)); printf("%s", why.c_str());
}

// Split in parts so they can run at the same time:  singles <part> <parts>  |  programs  |  relays  |  fast  |  far
int main(int argc, char** argv) {
  uint8_t* mem = guestMemory();
  if (argc == 4 && !strcmp(argv[1], "singles")) singles(mem, 1000, size_t(atoi(argv[2])), size_t(atoi(argv[3])));
  else if (argc == 2 && !strcmp(argv[1], "programs")) programs(mem, 10000, REACH);
  else if (argc == 2 && !strcmp(argv[1], "relays")) programs(mem, 3000, 256);  // as if jumps reached only 256 bytes
  else if (argc == 2 && !strcmp(argv[1], "fast")) fastPath(mem), turns(mem);
  else if (argc == 2 && !strcmp(argv[1], "far")) far(mem);
  else return 2;
  return done("test_translator");
}
