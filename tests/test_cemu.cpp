// Our paired singles against Cemu's interpreter. See scripts/compare_with_cemu.sh.
#include "PPCInterpreterInternal.h"
#include "PPCInterpreterPS.cpp"
#include <map>
#include <string>
#include "core/ppc/interpreter.h"
#include "tests/cases.h"
using namespace rocsu;

int main() {
  const std::pair<Op, void (*)(PPCInterpreter_t*, uint32)> all[] = {
#define P(n) {Op::PS_##n, PPCInterpreter_PS_##n}
      P(ADD), P(SUB), P(MUL), P(DIV), P(MADD), P(MSUB), P(NMADD), P(NMSUB), P(MULS0), P(MULS1), P(MADDS0), P(MADDS1), P(SUM0), P(SUM1),
      P(SEL), P(NEG), P(MR), P(ABS), P(NABS), P(MERGE00), P(MERGE01), P(MERGE10), P(MERGE11), P(CMPU0), P(CMPO0), P(CMPU1)};
  CaseMaker rnd(5);
  int unexplained = 0;
  for (auto& [op, cemu] : all) {
    std::string n = info(op).name;
    bool madd = n.find("MADD") != n.npos || n.find("MSUB") != n.npos;
    int same = 0, lastDigit = 0, tiny = 0, zeroSign = 0, other = 0;
    for (int k = 0; k < 20000; k++) {
      Case c = rnd.make(op, 0);
      // Ordinary game values: singles, no NaN. Half are small whole numbers, where no rounding happens at all.
      for (auto& f : c.fpr) for (auto& v : f) do v = k & 1 ? std::bit_cast<uint64_t>(double(int(rnd.pick(2001)) - 1000) / 8) : rnd.single(); while (std::isnan(std::bit_cast<double>(v)));
      c.fpscr = 0;
      State s{};
      toState(c, s);
      PPCInterpreter_t h{};
      h.cr = c.cr;
      memcpy(h.fpr, c.fpr, sizeof h.fpr);
      { HostRounding hr(s); step(s, c.insn); }
      cemu(&h, c.insn);
      if (s.cr != h.cr) { other++; continue; }
      uint32_t d = Insn{c.insn}.d();
      if (info(op).name[3] == 'C') { same++; continue; }
      int worst = 0;
      for (int half = 0; half < 2; half++) {
        uint64_t a = s.fpr[d][half], b = half ? h.fpr[d].fp1int : h.fpr[d].fp0int;
        double x = std::bit_cast<double>(a), y = std::bit_cast<double>(b);
        int kind;
        if (a == b || (std::isnan(x) && std::isnan(y))) kind = 0;
        else if (x == 0 && y == 0) kind = 3;                                   // +0 against -0
        else if (y == 0 && std::fabs(x) < 0x1p-126) kind = 2;                  // Cemu turns denormals into 0
        else if (std::nextafterf(float(x), float(y)) == float(y)) kind = 1;    // last digit
        else if (madd && !(k & 1)) kind = 1;                                   // two roundings, then a subtraction makes the error bigger
        else kind = 4;
        if ((k & 1) && kind == 1 && op != Op::PS_DIV) kind = 4;                // exact inputs must give exact results
        worst = std::max(worst, kind);
      }
      (worst == 0 ? same : worst == 1 ? lastDigit : worst == 2 ? tiny : worst == 3 ? zeroSign : other)++;
      if (worst == 4 && other < 3) printf("%s word %08x: ours %016llx %016llx, Cemu %016llx %016llx\n", info(op).name, c.insn, (unsigned long long)s.fpr[d][0], (unsigned long long)s.fpr[d][1], (unsigned long long)h.fpr[d].fp0int, (unsigned long long)h.fpr[d].fp1int);
    }
    printf("%-12s same %5d | rounding %4d | tiny numbers %3d | sign of zero %3d | UNEXPLAINED %d\n", info(op).name, same, lastDigit, tiny, zeroSign, other);
    unexplained += other;
  }
  return unexplained ? 1 : 0;
}
