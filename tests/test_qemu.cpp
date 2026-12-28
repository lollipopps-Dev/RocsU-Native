// Interpreter against QEMU:  test_qemu emit N | qemu-ppc ppc_runner | test_qemu check N
#include <cstdio>
#include <map>
#include <sys/mman.h>
#include "../core/ppc/interpreter.h"
#include "cases.h"
using namespace rocsu;

struct Wire { uint32_t gpr[32]; uint32_t fpr[64]; uint32_t cr, xer, lr, ctr, fpscr, taken, slot, sp; uint8_t mem[256]; };
static_assert(sizeof(Wire) == 672);
static uint32_t be(uint32_t v) { return __builtin_bswap32(v); }

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  bool emit = argv[1][0] == 'e';
  uint32_t per = atoi(argv[2]);
  std::vector<Op> ops;
  for (size_t i = 1; i < size_t(Op::Count); i++) if (qemuCanCheck(Op(i))) ops.push_back(Op(i));
  const uint32_t n = uint32_t(ops.size()) * per, end = TEXT + n * SLOT;
  CaseMaker maker(12345, true);
  if (emit) {
    std::vector<Case> all;
    all.reserve(n);
    uint32_t head[4] = {be(TEXT), be(n), be(DATA), be(end)};
    fwrite(head, 4, 4, stdout);
    for (uint32_t k = 0; k < n; k++) {
      all.push_back(maker.make(ops[k / per], k));
      uint32_t w[8];
      slotWords(all.back(), end, w);
      for (auto& x : w) x = be(x);
      fwrite(w, 4, 8, stdout);
    }
    for (uint32_t k = 0; k < n; k++) {
      const Case& c = all[k];
      Wire o{};
      for (int r = 0; r < 32; r++) o.gpr[r] = be(c.gpr[r]), o.fpr[2 * r] = be(uint32_t(c.fpr[r][0] >> 32)), o.fpr[2 * r + 1] = be(uint32_t(c.fpr[r][0]));
      o.cr = be(c.cr); o.xer = be(c.xer); o.lr = be(c.lr); o.ctr = be(c.ctr); o.fpscr = be(c.fpscr); o.slot = be(TEXT + k * SLOT);
      memcpy(o.mem, c.mem, 256);
      if (fwrite(&o, sizeof o, 1, stdout) != 1) return 1;
    }
    return fflush(stdout);
  }
  uint8_t* mem = (uint8_t*)mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (mem == MAP_FAILED) return 1;
  std::map<Op, int> bad;
  uint32_t checked = 0;
  for (uint32_t k = 0; k < n; k++) {
    Case c = maker.make(ops[k / per], k);
    Wire q;
    if (fread(&q, sizeof q, 1, stdin) != 1) { printf("QEMU stopped at case %u (%s, word %08x)\n", k, info(c.op).name, c.insn); return 1; }
    State s{};
    s.mem = mem;
    toState(c, s);
    memcpy(mem + DATA, c.mem, 256);
    uint32_t w[8];
    slotWords(c, end, w);
    for (int j = 0; j < 8; j++) wr32(mem, TEXT + k * SLOT + 4 * j, w[j]);
    Stop r;
    { HostRounding hr(s); r = step(s, c.insn); }
    std::string why;
    auto differ = [&](const std::string& what, uint64_t ours, uint64_t theirs) {
      if (ours == theirs) return;
      char b[160]; snprintf(b, sizeof b, "  %s: ours %llx, QEMU %llx\n", what.c_str(), (unsigned long long)ours, (unsigned long long)theirs);
      why += b;
    };
    if (r != Stop::None) why = "  did not run\n";
    for (int g = 0; g < 32; g++) if (g != 1) differ("r" + std::to_string(g), s.gpr[g], be(q.gpr[g]));
    bool upperJunk = c.op == Op::FCTIW || c.op == Op::FCTIWZ || c.op == Op::MFFS;  // top half is undefined
    for (int g = 0; g < 32; g++) {
      uint64_t t = uint64_t(be(q.fpr[2 * g])) << 32 | be(q.fpr[2 * g + 1]), m = upperJunk && uint32_t(g) == Insn{c.insn}.d() ? 0xFFFFFFFF : ~0ull;
      differ("f" + std::to_string(g), s.fpr[g][0] & m, t & m);
    }
    differ("cr", s.cr, be(q.cr)); differ("xer", s.xer, be(q.xer)); differ("lr", s.lr, be(q.lr)); differ("ctr", s.ctr, be(q.ctr));
    if (info(c.op).kind == Kind::FSCR || info(c.op).kind == Kind::FCMP) differ("fpscr", s.fpscr & 0xF003, be(q.fpscr) & 0xF003);
    differ("jump taken", s.pc == c.addr + 8, be(q.taken));
    if (memcmp(mem + DATA, q.mem, 256)) why += "  memory differs\n";
    checked++;
    if (!why.empty() && bad[c.op]++ < 3) printf("DIFFERENT %s, word %08x at %08x (fpscr %x)\n%s", info(c.op).name, c.insn, c.addr, c.fpscr, why.c_str());
  }
  for (auto [op, count] : bad) if (count) printf("FAILED %s: %d of %u\n", info(op).name, count, per);
  printf("%zu instructions, %u cases, %zu instructions with differences\n", ops.size(), checked, bad.size());
  return bad.empty() && n ? 0 : 1;
}
