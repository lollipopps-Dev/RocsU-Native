#pragma once
#include <cstdint>

namespace rocsu {

enum class Op : uint16_t {
  Unknown = 0,
#define OP(name, mask, match, kind, regs) name,
#include "opcodes.def"
#undef OP
  Count
};
enum class Kind : uint8_t { None, INT, SPR, LOAD, STORE, FLOAD, FSTORE, CACHE, BRANCH, SYS, FD, FS, FEST, FCMP, FSCR, PS, PSQ };

struct OpInfo { const char* name; uint32_t mask, match; Kind kind; const char* regs; };
const OpInfo& info(Op op);
Op decode(uint32_t insn);

// Fields of an instruction word.
struct Insn {
  uint32_t w;
  uint32_t d() const { return (w >> 21) & 31; }
  uint32_t a() const { return (w >> 16) & 31; }
  uint32_t b() const { return (w >> 11) & 31; }
  uint32_t c() const { return (w >> 6) & 31; }
  uint32_t mb() const { return c(); }
  uint32_t me() const { return (w >> 1) & 31; }
  bool rc() const { return w & 1; }
  bool oe() const { return w & 0x400; }
  uint32_t crf() const { return (w >> 23) & 7; }
  int32_t simm() const { return int16_t(w); }
  uint32_t uimm() const { return w & 0xFFFF; }
  uint32_t spr() const { return ((w >> 16) & 31) | ((w >> 6) & 0x3E0); }
  int32_t li() const { return int32_t(w << 6) >> 6 & ~3; }
  int32_t bd() const { return int16_t(w) & ~3; }
};

inline uint32_t maskMbMe(uint32_t mb, uint32_t me) {
  uint32_t m = (0xFFFFFFFFu >> mb) ^ (me >= 31 ? 0 : 0xFFFFFFFFu >> (me + 1));
  return mb <= me ? m : ~((0xFFFFFFFFu >> (me + 1)) ^ (0xFFFFFFFFu >> mb));
}

}  // namespace rocsu
