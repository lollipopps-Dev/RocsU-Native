#include "decode.h"
#include <array>
#include <vector>

namespace rocsu {
static const OpInfo kOps[] = {
    {"unknown", 0, 0, Kind::None, ""},
#define OP(name, mask, match, kind, regs) {#name, mask, match, Kind::kind, regs},
#include "opcodes.def"
#undef OP
};

const OpInfo& info(Op op) { return kOps[size_t(op)]; }

Op decode(uint32_t insn) {
  // Candidates per primary opcode, so only a few are compared.
  static const auto table = [] {
    std::array<std::vector<Op>, 64> t;
    for (size_t i = 1; i < size_t(Op::Count); i++) t[kOps[i].match >> 26].push_back(Op(i));
    return t;
  }();
  for (Op op : table[insn >> 26])
    if ((insn & info(op).mask) == info(op).match) return op;
  return Op::Unknown;
}
}  // namespace rocsu
