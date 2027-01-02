// How a shader of the Wii U is stored: its instructions, read but not yet translated. For shader.cpp, which translates them, and evaluate.cpp, which runs them.
#pragma once
#include <cstdio>
#include <cstring>
#include "shader.h"

namespace rocsu::gfx::reading {

struct OpInfo { const char* name; uint8_t inputs; char unit; };
inline const OpInfo* op2(uint32_t n) {
  static const std::array<OpInfo, 128> table = [] {
    std::array<OpInfo, 128> t{};
#define OP2(number, name, inputs, unit) t[number] = {#name, inputs, #unit[0]};
#define OP3(number, name)
#include "shader_ops.def"
#undef OP2
#undef OP3
    return t;
  }();
  return n < 128 && table[n].name ? &table[n] : nullptr;
}
inline const char* op3(uint32_t n) {
  switch (n) {
#define OP2(number, name, inputs, unit)
#define OP3(number, name) case number: return #name;
#include "shader_ops.def"
#undef OP2
#undef OP3
  }
  return nullptr;
}
enum : uint32_t {
#define OP2(number, name, inputs, unit) OP2_##name = number,
#define OP3(number, name) OP3_##name = number,
#include "shader_ops.def"
#undef OP2
#undef OP3
};

struct Source { uint32_t select = 0, part = 0; bool relative = false, negative = false, absolute = false; };
struct Alu {
  bool three = false;
  uint32_t op = 0;
  const char* name = "";
  Source in[3];
  uint32_t inputs = 0, index = 0, onlyIf = 0, to = 0, part = 0, scale = 0;
  bool toRelative = false, write = false, clamp = false, setsActive = false, setsPredicate = false;
  bool fifth = false;  // runs in the unit "t"
};
struct Group { std::vector<Alu> ops; std::array<uint32_t, 4> literal{}; };
struct Look {  // one instruction that reads a picture
  uint32_t op = 0, texture = 0, sampler = 0, from = 0, to = 0, in[4]{}, out[4]{};
  uint32_t further = 0;  // for a uniform block: this many entries after the calculated place
  bool points[4]{};    // this coordinate counts points, and not from 0 to 1
  int32_t shift[3]{};  // in whole points
};
struct Step {  // one instruction of the main list
  enum Kind { Nothing, Calculate, Export, Write, Fetch, Read, Push, Else, Pop, LoopStart, LoopEnd, Break, Continue, End } kind = Nothing;
  uint32_t op = 0, pop = 0;
  std::vector<Group> groups;
  std::vector<Look> looks;
  uint32_t bank[2]{}, first[2]{}; bool locked[2]{};
  uint32_t type = 0, base = 0, source = 0, count = 1, order[4]{};
  uint32_t mask = 0;  // for Write, into buffer `type`: which parts of the register
};

inline std::string hex(uint32_t v) { char b[16]; snprintf(b, sizeof b, "0x%X", v); return b; }
inline std::string unknown(const std::string& what) { return "a shader uses something that is not translated yet: " + what; }
inline bool isPredicate(uint32_t op) { return (op >= OP2_PRED_SETGT_UINT && op <= OP2_PRED_SETNE_PUSH) || (op >= OP2_PRED_SETE_INT && op <= OP2_PRED_SETNE_INT) || (op >= OP2_PRED_SETE_PUSH_INT && op <= OP2_PRED_SETLE_PUSH_INT); }
inline bool isKill(uint32_t op) { return (op >= OP2_KILLE && op <= OP2_KILLNE) || op == OP2_KILLGT_UINT || op == OP2_KILLGE_UINT || (op >= OP2_KILLE_INT && op <= OP2_KILLNE_INT); }
inline bool isMova(uint32_t op) { return op == OP2_MOVA || op == OP2_MOVA_FLOOR || op == OP2_MOVA_INT; }

class Reader {
 public:
  Reader(const uint8_t* code, size_t size, bool vertex) : code_(code), words_(size / 4), ofVertices_(vertex) {}
  std::string read();
  uint32_t textures() { read(); uint32_t all = 0; for (const Step& s : steps_) for (const Look& l : s.looks) if (l.op && l.op != SET_GRADIENTS_H && l.op != SET_GRADIENTS_V && l.op != GET_GRADIENTS_H && l.op != GET_GRADIENTS_V) all |= 1u << l.texture; return all; }

 protected:
  // The instructions for pictures.
  enum : uint32_t { LD = 3, GET_TEXTURE_RESINFO = 4, GET_COMP_TEX_LOD = 6, GET_GRADIENTS_H = 7, GET_GRADIENTS_V = 8, SET_GRADIENTS_H = 11, SET_GRADIENTS_V = 12, FETCH4 = 15, SAMPLE = 16, SAMPLE_L, SAMPLE_LB, SAMPLE_LZ, SAMPLE_G,
    SAMPLE_C = 24, SAMPLE_C_L, SAMPLE_C_LB, SAMPLE_C_LZ };
  uint32_t word(size_t n) const { uint32_t v = 0; if (n < words_) memcpy(&v, code_ + 4 * n, 4); return v; }  // shader code is little-endian
  std::string readClause(size_t at, uint32_t slots, Step& step);
  std::string readLooks(size_t at, uint32_t count, Step& step, bool lists);


  const uint8_t* code_;
  size_t words_;
  bool ofVertices_;
  std::vector<Step> steps_;
  bool indexed_ = false, masks_ = false, kills_ = false;
};

}  // namespace rocsu::gfx::reading
