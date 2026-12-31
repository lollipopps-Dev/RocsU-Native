// Shader translation. How a shader is stored follows AMD's public "R700-Family Instruction Set Architecture" and "R600/R700 Shader Analyzer" documents.
// The Wii U's habits that no document tells (0 times anything is 0, how colors find their picture, which jumps can be ignored, front and back)
// were learned from Cemu's src/Cafe/HW/Latte/LegacyShaderDecompiler and decaf-emu's src/libgpu/src/spirv. The code is our own.
//
// A chip of this kind runs many points at once, all through the same instructions. Points that should not take part are masked out. We translate
// for one point: `active` says whether it takes part, and a clause (a run of instructions) becomes `if (active) { ... }`.
#include "shader.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <optional>
#include "spirv.h"

namespace rocsu::gfx {
namespace {
using namespace spirv;

struct OpInfo { const char* name; uint8_t inputs; char unit; };
const OpInfo* op2(uint32_t n) {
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
const char* op3(uint32_t n) {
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
  enum Kind { Nothing, Calculate, Export, Fetch, Read, Push, Else, Pop, LoopStart, LoopEnd, Break, Continue, End } kind = Nothing;
  uint32_t op = 0, pop = 0;
  std::vector<Group> groups;
  std::vector<Look> looks;
  uint32_t bank[2]{}, first[2]{}; bool locked[2]{};
  uint32_t type = 0, base = 0, source = 0, count = 1, order[4]{};
};

std::string hex(uint32_t v) { char b[16]; snprintf(b, sizeof b, "0x%X", v); return b; }
std::string unknown(const std::string& what) { return "a shader uses something that is not translated yet: " + what; }
bool isPredicate(uint32_t op) { return (op >= OP2_PRED_SETGT_UINT && op <= OP2_PRED_SETNE_PUSH) || (op >= OP2_PRED_SETE_INT && op <= OP2_PRED_SETNE_INT) || (op >= OP2_PRED_SETE_PUSH_INT && op <= OP2_PRED_SETLE_PUSH_INT); }
bool isKill(uint32_t op) { return (op >= OP2_KILLE && op <= OP2_KILLNE) || op == OP2_KILLGT_UINT || op == OP2_KILLGE_UINT || (op >= OP2_KILLE_INT && op <= OP2_KILLNE_INT); }
bool isMova(uint32_t op) { return op == OP2_MOVA || op == OP2_MOVA_FLOOR || op == OP2_MOVA_INT; }

class Translator {
 public:
  Translator(const uint8_t* code, size_t size, const VertexState* vertex, const PixelState* pixel) : code_(code), words_(size / 4), vertex_(vertex), pixel_(pixel) {}
  std::string run(Shader& out);
  uint32_t textures() { read(); uint32_t all = 0; for (const Step& s : steps_) for (const Look& l : s.looks) if (l.op && l.op != SET_GRADIENTS_H && l.op != SET_GRADIENTS_V && l.op != GET_GRADIENTS_H && l.op != GET_GRADIENTS_V) all |= 1u << l.texture; return all; }

 private:
  // The instructions for pictures.
  enum : uint32_t { LD = 3, GET_TEXTURE_RESINFO = 4, GET_COMP_TEX_LOD = 6, GET_GRADIENTS_H = 7, GET_GRADIENTS_V = 8, SET_GRADIENTS_H = 11, SET_GRADIENTS_V = 12, FETCH4 = 15, SAMPLE = 16, SAMPLE_L, SAMPLE_LB, SAMPLE_LZ, SAMPLE_G,
    SAMPLE_C = 24, SAMPLE_C_L, SAMPLE_C_LB, SAMPLE_C_LZ };
  // --- reading
  uint32_t word(size_t n) const { uint32_t v = 0; if (n < words_) memcpy(&v, code_ + 4 * n, 4); return v; }  // shader code is little-endian
  std::string read();
  std::string readClause(size_t at, uint32_t slots, Step& step);
  std::string readLooks(size_t at, uint32_t count, Step& step, bool lists);

  // --- values. Registers hold bits; whether they mean a number with a point or a whole number depends on the instruction
  Id toReal(Id bits) { return w.make(Bitcast, w.real(), {bits}); }
  Id toBits(Id real) { return w.make(Bitcast, w.uint(), {real}); }
  Id choose(Id type, Id condition, Id yes, Id no) { return w.make(Select, type, {condition, yes, no}); }
  Id both(Id a, Id b) { return w.make(LogicalAnd, w.boolean(), {a, b}); }
  Id opposite(Id a) { return w.make(LogicalNot, w.boolean(), {a}); }
  Id registerAt(uint32_t n, uint32_t part, Id offset = 0);
  Id readRegister(uint32_t n, uint32_t part, Id offset = 0) { return w.load(w.uint(), registerAt(n, part, offset)); }
  Id uniform(uint32_t binding, uint32_t index, uint32_t part, Id offset);
  Id bits(const Alu& a, int n);       // an input as whole number bits, sign rules applied
  Id real(const Alu& a, int n);       // an input as a number with a point
  Id offsetOf(const Alu& a);
  Id times(const Alu& a, Id x, Id y); // the console's multiplication: 0 times anything is 0
  Id compare(uint32_t how, char kind, Id a, Id b);

  // --- writing
  std::string clause(const Step& s);
  std::string group(const Group& g);
  std::string calculate(const Alu& a, Id& real, Id& bits);
  std::string exportStep(const Step& s);
  std::string look(const Look& l);
  void cube(const Alu* const four[4], Id out[4]);
  void start();
  std::string finishVertex(Shader& out);
  void finishPixel(Shader& out);
  Id active() { return w.load(w.boolean(), active_); }
  Id outputPart(std::map<uint32_t, Id>& all, uint32_t n, uint32_t part);

  const uint8_t* code_;
  size_t words_;
  const VertexState* vertex_;
  const PixelState* pixel_;
  std::vector<Step> steps_;
  Writer w;
  bool indexed_ = false, masks_ = false, kills_ = false, inputsRead_ = false;

  std::map<uint32_t, Id> registers_;                      // by 4 * number + part
  Id registerArray_ = 0, active_ = 0, predicate_ = 0, killed_ = 0;
  Id address_[4]{};
  std::map<uint32_t, Id> uniforms_;                       // by binding
  std::map<uint32_t, Id> attributes_;                     // inputs, by location
  uint32_t registersUsed_ = 0;
  struct Handle { Id variable, type, image; };
  std::vector<Handle> handles_;                           // for each of samplings_
  std::vector<Sampling> samplings_;
  Id gradients_[2][3]{};
  Id vertexIndex_ = 0, instanceIndex_ = 0, constants_ = 0;
  // Only while a clause is translated:
  const Step* step_ = nullptr;
  const Group* group_ = nullptr;
  Id last_[5]{};                                          // what the units x, y, z, w, t calculated in the group before
  Id clauseActive_ = 0;                                   // set if the clause decides who goes on
  std::map<uint32_t, Id> positions_, colors_, outputs_;   // what the shader hands over, by 4 * number + part
  Id pointSize_ = 0, depth_ = 0, alpha_ = 0;  // alpha_: of the first color, for the alpha test
};

// --- reading the program ----------------------------------------------------------------------------

std::string Translator::readClause(size_t at, uint32_t slots, Step& step) {
  if ((at + slots) * 2 > words_) return "damaged shader: a clause outside of the shader";
  for (uint32_t used = 0; used < slots;) {
    Group g;
    bool taken[5]{}, fetchesLiteral = false;
    uint32_t literals = 0;
    for (bool last = false; !last; used++) {
      if (used == slots || g.ops.size() == 5) return "damaged shader: a group of instructions without an end";
      const uint32_t w0 = word(2 * (at + used)), w1 = word(2 * (at + used) + 1);
      Alu a;
      a.three = w1 >> 15 & 7;
      a.in[0] = {w0 & 0x1FF, w0 >> 10 & 3, bool(w0 >> 9 & 1), bool(w0 >> 12 & 1), false};
      a.in[1] = {w0 >> 13 & 0x1FF, w0 >> 23 & 3, bool(w0 >> 22 & 1), bool(w0 >> 25 & 1), false};
      a.index = w0 >> 26 & 7; a.onlyIf = w0 >> 29 & 3; last = w0 >> 31;
      a.to = w1 >> 21 & 0x7F; a.toRelative = w1 >> 28 & 1; a.part = w1 >> 29 & 3; a.clamp = w1 >> 31;
      char unit = 'A';
      if (a.three) {
        a.op = w1 >> 13 & 31; a.inputs = 3; a.write = true;
        a.in[2] = {w1 & 0x1FF, w1 >> 10 & 3, bool(w1 >> 9 & 1), bool(w1 >> 12 & 1), false};
        a.name = op3(a.op);
        if (!a.name) return unknown("calculation 3/" + hex(a.op));
        if (a.op <= OP3_MUL_LIT_D2) unit = 'T';
      } else {
        a.op = w1 >> 7 & 0x7FF;
        a.in[0].absolute = w1 & 1; a.in[1].absolute = w1 >> 1 & 1;
        a.setsActive = w1 >> 2 & 1; a.setsPredicate = w1 >> 3 & 1; a.write = w1 >> 4 & 1; a.scale = w1 >> 5 & 3;
        const OpInfo* info = op2(a.op);
        if (!info) return unknown("calculation 2/" + hex(a.op));
        a.name = info->name; a.inputs = info->inputs; unit = info->unit;
      }
      if (a.onlyIf == 1) return "damaged shader: a condition that does not exist";
      if (a.index > 3 && (a.toRelative || a.in[0].relative || a.in[1].relative || a.in[2].relative)) return unknown("addressing with a loop counter");
      a.fifth = unit == 'T' || (unit == 'A' && taken[a.part]);
      if (taken[a.fifth ? 4 : a.part]) return "damaged shader: two instructions for one unit";
      taken[a.fifth ? 4 : a.part] = true;
      for (uint32_t k = 0; k < a.inputs; k++) if (a.in[k].select == 253) fetchesLiteral = true, literals = std::max(literals, a.in[k].part + 1);
      if ((a.write && a.toRelative)) indexed_ = true;
      for (uint32_t k = 0; k < a.inputs; k++) if (a.in[k].select < 128 && a.in[k].relative) indexed_ = true;
      if (!a.three && isKill(a.op)) kills_ = true;
      if (a.setsActive) masks_ = true;
      g.ops.push_back(a);
    }
    if (fetchesLiteral) {
      const uint32_t pairs = (literals + 1) / 2;
      if (used + pairs > slots) return "damaged shader: numbers outside of the clause";
      for (uint32_t k = 0; k < 2 * pairs; k++) g.literal[k] = word(2 * (at + used) + k);
      used += pairs;
    }
    step.groups.push_back(std::move(g));
  }
  return "";
}

std::string Translator::readLooks(size_t at, uint32_t count, Step& step, bool lists) {  // lists: a clause that is only for lists of numbers, not for pictures
  if ((at + 2 * count) * 2 > words_) return "damaged shader: a clause outside of the shader";
  for (uint32_t k = 0; k < count; k++) {
    const uint32_t w0 = word(4 * k + 2 * at), w1 = word(4 * k + 2 * at + 1), w2 = word(4 * k + 2 * at + 2);
    Look l;
    l.op = w0 & 31; l.texture = w0 >> 8 & 0xFF; l.from = w0 >> 16 & 0x7F;
    l.to = w1 & 0x7F; l.sampler = w2 >> 15 & 31;
    if (l.op == 0) {  // an entry of a uniform block, at a place that the shader calculated. Learned from Cemu: it is the only use of this outside of geometry shaders
      const uint32_t format = w1 >> 21 & 1 ? 35 : w1 >> 22 & 63;
      if (l.texture < 128 || l.texture >= 144) return unknown("reading vertices by itself, from buffer " + std::to_string(l.texture));
      if (format != 34 && format != 35) return unknown("reading a uniform block with format " + std::to_string(format));
      if ((w0 >> 23 | w1 >> 7) & 1) return unknown("reading a uniform block with registers chosen by a loop counter");
      if (w2 & 15) return unknown("reading a uniform block between its entries");
      l.texture -= 128; l.in[0] = w0 >> 24 & 3; l.further = (w2 & 0xFFFF) / 16;
      for (int c = 0; c < 4; c++) if (l.out[c] = w1 >> (9 + 3 * c) & 7; l.out[c] == 6) return "damaged shader: a part that does not exist";
      step.looks.push_back(l);
      continue;
    }
    if (lists) return unknown("way " + std::to_string(l.op) + " of reading vertices");
    switch (l.op) {
      case LD: case GET_TEXTURE_RESINFO: l.sampler = NO_SAMPLER; break;
      case GET_GRADIENTS_H: case GET_GRADIENTS_V: case SET_GRADIENTS_H: case SET_GRADIENTS_V: l.texture = l.sampler = 0; break;
      case GET_COMP_TEX_LOD: case FETCH4: case SAMPLE: case SAMPLE_L: case SAMPLE_LB: case SAMPLE_LZ: case SAMPLE_G: case SAMPLE_C: case SAMPLE_C_L: case SAMPLE_C_LB: case SAMPLE_C_LZ: break;
      case 1: case 2: return unknown("way " + std::to_string(l.op) + " of reading vertices");
      default: return unknown("way " + std::to_string(l.op) + " of reading a texture");
    }
    if ((w0 >> 23 | w1 >> 7) & 1) return unknown("reading a texture at a place chosen by a loop counter");
    if (l.texture >= TEXTURES || (l.sampler >= TEXTURES && l.sampler != NO_SAMPLER)) return "damaged shader: a texture that does not exist";
    if (w1 >> 21 & 0x7F) return unknown("reading a texture with a fixed detail level");
    for (int c = 0; c < 4; c++) {
      l.out[c] = w1 >> (9 + 3 * c) & 7; l.in[c] = w2 >> (20 + 3 * c) & 7; l.points[c] = !(w1 >> (28 + c) & 1);
      if (l.out[c] == 6 || l.in[c] > 5) return "damaged shader: a part that does not exist";
    }
    for (int c = 0; c < 3; c++) {
      const int32_t half = int32_t(w2 >> 5 * c << 27) >> 27;
      if (half & 1) return unknown("reading a texture half a point further");
      l.shift[c] = half / 2;
    }
    step.looks.push_back(l);
  }
  return "";
}

std::string Translator::read() {
  int depth = 0;
  std::vector<int> loops;
  for (size_t at = 0;; at++) {
    if (2 * at + 2 > words_) return "damaged shader: it has no end";
    if (steps_.size() > 4096) return "damaged shader: too long";
    const uint32_t w0 = word(2 * at), w1 = word(2 * at + 1);
    Step s;
    bool end = false;
    if (w1 >> 29 & 1) {
      s.op = w1 >> 26 & 15;
      s.kind = Step::Calculate;
      s.bank[0] = w0 >> 22 & 15; s.bank[1] = w0 >> 26 & 15;
      const uint32_t mode[2] = {w0 >> 30, w1 & 3};
      s.first[0] = 16 * (w1 >> 2 & 0xFF); s.first[1] = 16 * (w1 >> 10 & 0xFF);
      for (int k = 0; k < 2; k++) { if (mode[k] == 3) return unknown("uniform blocks chosen by a loop counter"); s.locked[k] = mode[k]; }
      if (w1 >> 25 & 1) return unknown("the other set of uniform blocks");
      if (s.op == 12) return unknown("a clause with four uniform blocks");
      if (std::string e = readClause(w0 & 0x3FFFFF, (w1 >> 18 & 0x7F) + 1, s); !e.empty()) return e;
      if (s.op == 9) depth++, masks_ = true;
      if (s.op == 10) s.pop = 1;
      if (s.op == 11) s.pop = 2;
      if (s.op == 15) masks_ = true;
      if ((s.op == 13 || s.op == 14) && loops.empty()) return "damaged shader: leaving a loop that is not there";
      if (s.op == 15 && !depth) return "damaged shader: `else` without `if`";
    } else {
      s.op = w1 >> 23 & 0x7F;
      s.pop = w1 & 7;
      end = w1 >> 21 & 1;
      const uint32_t condition = w1 >> 8 & 3;
      if (s.op >= 0x20) {
        if (s.op != 0x27 && s.op != 0x28) return unknown("writing to memory (" + hex(s.op) + ")");
        s.kind = Step::Export;
        s.pop = 0;
        s.base = w0 & 0x1FFF; s.type = w0 >> 13 & 3; s.source = w0 >> 15 & 0x7F; s.count = (w1 >> 17 & 15) + 1;
        if (w0 >> 22 & 1) return unknown("handing over registers chosen by a loop counter");
        if (s.source + s.count > 128) return "damaged shader: registers that do not exist";
        for (int k = 0; k < 4; k++) if (s.order[k] = w1 >> 3 * k & 7; s.order[k] == 6) return "damaged shader: a part that does not exist";
      } else {
        if (condition && s.op != 0) return unknown("a jump that depends on a uniform bit");
        switch (s.op) {
          case 0x00: s.kind = Step::Nothing; s.pop = 0; break;
          case 0x01: case 0x02: case 0x03:
            s.kind = Step::Read; s.pop = 0;
            if (std::string e = readLooks(w0, ((w1 >> 10 & 7) | (w1 >> 16 & 8)) + 1, s, s.op != 1); !e.empty()) return e;
            break;
          case 0x05: s.kind = Step::LoopEnd; s.pop = 0; break;
          case 0x06: case 0x07: s.kind = Step::LoopStart; s.pop = 0; break;
          case 0x08: s.kind = Step::Continue; s.pop = 0; break;
          case 0x09: s.kind = Step::Break; s.pop = 0; break;
          case 0x0A: s.kind = Step::Nothing; s.pop = 0; break;  // JUMP: only taken when no point is active, so nothing between here and its target does anything
          case 0x0B: s.kind = Step::Push; s.pop = 0; break;
          case 0x0D: s.kind = Step::Else; s.pop = 0; break;     // its count is for the same kind of jump
          case 0x0E: s.kind = Step::Pop; break;
          case 0x13: s.kind = Step::Fetch; s.pop = 0; if (!vertex_) return "damaged shader: a pixel shader that reads vertices"; break;
          case 0x19: s.kind = Step::End; s.pop = 0; end = true; break;
          default: return unknown("step " + hex(s.op) + " of the main list");
        }
      }
      if (s.kind == Step::Push) depth++, masks_ = true;
      if (s.kind == Step::Else) { if (!depth) return "damaged shader: `else` without `if`"; masks_ = true; }
      if (s.kind == Step::LoopStart) loops.push_back(depth), masks_ = true;
      if (s.kind == Step::LoopEnd) {
        if (loops.empty() || loops.back() != depth) return "damaged shader: a loop that ends in another place";
        loops.pop_back();
      }
      if ((s.kind == Step::Break || s.kind == Step::Continue) && loops.empty()) return "damaged shader: leaving a loop that is not there";
    }
    depth -= int(s.pop);
    if (depth < (loops.empty() ? 0 : loops.back())) return "damaged shader: more ends than beginnings";
    if (depth > 64) return "damaged shader: too many conditions inside of each other";
    steps_.push_back(std::move(s));
    if (end) break;
  }
  if (!loops.empty()) return "damaged shader: a loop without an end";
  return "";
}

// --- values -----------------------------------------------------------------------------------------

Id Translator::registerAt(uint32_t n, uint32_t part, Id offset) {
  if (!indexed_) {
    Id& v = registers_[4 * n + part];
    if (!v) v = w.local(w.uint());
    return v;
  }
  if (!registerArray_) registerArray_ = w.local(w.uint(), 512);
  Id at = w.u(4 * n + part);
  if (offset) at = w.make(BitwiseAnd, w.uint(), {w.make(IAdd, w.uint(), {w.make(ShiftLeftLogical, w.uint(), {offset, w.u(2)}), at}), w.u(511)});
  return w.make(AccessChain, w.pointer(Local, w.uint()), {registerArray_, at});
}
Id Translator::uniform(uint32_t binding, uint32_t index, uint32_t part, Id offset) {
  const uint32_t size = binding == REGISTER_BINDING ? 256 : 4096;
  if (index >= size) return w.u(0);
  Id& v = uniforms_[binding];
  if (!v) {
    const Id array = w.type(TypeArray, {w.vector(w.uint(), 4), w.u(size)}, false), block = w.type(TypeStruct, {array}, false);
    w.decorate(array, ArrayStride, {16});
    w.decorate(block, Block);
    w.decorateMember(block, 0, Offset, 0);
    v = w.global(Uniform, block);
    w.decorate(v, DescriptorSet, {pixel_ ? 1u : 0u});
    w.decorate(v, Binding, {binding});
  }
  Id at = w.u(index);
  if (offset) at = w.glsl(UMin, w.uint(), {w.make(IAdd, w.uint(), {at, offset}), w.u(size - 1)});  // never outside of the block
  if (binding == REGISTER_BINDING) registersUsed_ = std::max(registersUsed_, offset ? size : index + 1);
  return w.load(w.uint(), w.make(AccessChain, w.pointer(Uniform, w.uint()), {v, w.u(0), at, w.u(part)}));
}
Id Translator::offsetOf(const Alu& a) { return w.load(w.uint(), address_[a.index]); }

Id Translator::bits(const Alu& a, int n) {
  const Source& s = a.in[n];
  const uint32_t sel = s.select;
  const Id offset = s.relative && (sel < 192 || sel >= 256) ? offsetOf(a) : 0;
  Id v;
  if (sel < 128) v = readRegister(sel, s.part, offset);
  else if (sel < 192) { const int k = sel >= 160; v = uniform(step_->bank[k], step_->first[k] + (sel & 31), s.part, offset); }
  else if (sel >= 256) v = uniform(REGISTER_BINDING, sel - 256, s.part, offset);
  else if (sel == 248) v = w.u(0);
  else if (sel == 249) v = w.u(0x3F800000);
  else if (sel == 250) v = w.u(1);
  else if (sel == 251) v = w.u(~0u);
  else if (sel == 252) v = w.u(0x3F000000);
  else if (sel == 253) v = w.u(group_->literal[s.part]);
  else if (sel == 254) v = last_[s.part] ? last_[s.part] : w.u(0);
  else v = last_[4] ? last_[4] : w.u(0);  // 255. Others were refused
  return v;
}
Id Translator::real(const Alu& a, int n) {
  Id v = toReal(bits(a, n));
  if (a.in[n].absolute) v = w.glsl(FAbs, w.real(), {v});
  if (a.in[n].negative) v = w.make(FNegate, w.real(), {v});
  return v;
}

Id Translator::times(const Alu& a, Id x, Id y) {
  const Id plain = w.make(FMul, w.real(), {x, y});
  for (int n = 0; n < 2; n++) {  // a fixed number that is neither 0 nor endless cannot make a difference
    const Source& s = a.in[n];
    const uint32_t v = s.select == 253 ? group_->literal[s.part] & 0x7FFFFFFF : s.select == 249 || s.select == 252 ? 0x3F800000 : 0;
    if (v >= 0x00800000 && v < 0x7F800000) return plain;
  }
  if (!memcmp(&a.in[0].select, &a.in[1].select, sizeof a.in[0].select) && a.in[0].part == a.in[1].part && a.in[0].relative == a.in[1].relative) return plain;  // neither can a square
  const Id zero = w.make(LogicalOr, w.boolean(), {w.make(FOrdEqual, w.boolean(), {x, w.f(0)}), w.make(FOrdEqual, w.boolean(), {y, w.f(0)})});
  return choose(w.real(), zero, w.f(0), plain);
}

// how: 0 equal, 1 greater, 2 greater or equal, 3 not equal. kind: f, i (signed), u
Id Translator::compare(uint32_t how, char kind, Id a, Id b) {
  static constexpr Op REAL[] = {FOrdEqual, FOrdGreaterThan, FOrdGreaterThanEqual, FUnordNotEqual}, SIGNED[] = {IEqual, SGreaterThan, SGreaterThanEqual, INotEqual}, UNSIGNED[] = {IEqual, UGreaterThan, UGreaterThanEqual, INotEqual};
  return w.make(kind == 'f' ? REAL[how] : kind == 'i' ? SIGNED[how] : UNSIGNED[how], w.boolean(), {a, b});
}

// --- calculations -----------------------------------------------------------------------------------

// Sets `r` (a number with a point) or `b` (bits).
std::string Translator::calculate(const Alu& a, Id& r, Id& b) {
  const Id F = w.real(), U = w.uint();
  auto f = [&](int n) { return real(a, n); };
  auto u = [&](int n) { return bits(a, n); };
  auto yes = [&](Id condition) { return choose(U, condition, w.u(~0u), w.u(0)); };
  auto largest = [&](Id v) {  // endless becomes the largest number
    const Id sign = w.make(BitwiseAnd, U, {toBits(v), w.u(0x80000000)});
    return choose(F, w.make(IsInf, w.boolean(), {v}), toReal(w.make(BitwiseOr, U, {sign, w.u(0x7F7FFFFF)})), v);
  };
  auto nothing = [&](Id v) { return choose(F, w.make(IsInf, w.boolean(), {v}), toReal(w.make(BitwiseAnd, U, {toBits(v), w.u(0x80000000)})), v); };  // endless becomes 0
  auto amount = [&] { return w.make(BitwiseAnd, U, {u(1), w.u(31)}); };
  for (uint32_t k = 0; k < a.inputs; k++) {
    const uint32_t s = a.in[k].select;
    if ((s >= 192 && s < 248)) return unknown("input " + hex(s) + " of " + a.name);
    if (s >= 128 && s < 192 && !step_->locked[s >= 160]) return "damaged shader: a uniform block that was not prepared";
  }
  if (a.three) {
    const uint32_t op = a.op;
    if (op >= OP3_MULADD && op <= OP3_MULADD_IEEE_D2) {
      const Id x = f(0), y = f(1), product = op < OP3_MULADD_IEEE ? times(a, x, y) : w.make(FMul, F, {x, y});
      r = w.make(FAdd, F, {product, f(2)});
      static constexpr float BY[] = {1, 2, 4, .5f};
      if (op & 3) r = w.make(FMul, F, {r, w.f(BY[op & 3])});
      return "";
    }
    if (op >= OP3_CNDE && op <= OP3_CNDGE_INT) {
      const bool whole = op >= OP3_CNDE_INT;
      const Id condition = whole ? compare(op - OP3_CNDE_INT, 'i', u(0), w.u(0)) : compare(op - OP3_CNDE, 'f', f(0), w.f(0));
      auto value = [&](int n) { return a.in[n].negative ? toBits(f(n)) : u(n); };
      const Id yes1 = value(1), no = value(2);
      b = choose(U, condition, yes1, no);
      return "";
    }
    return unknown(a.name);
  }
  const uint32_t op = a.op;
  if (isPredicate(op) || isKill(op) || isMova(op)) return "";  // done by group()
  switch (op) {
    case OP2_ADD: { const Id x = f(0), y = f(1); r = w.make(FAdd, F, {x, y}); break; }
    case OP2_MUL: { const Id x = f(0), y = f(1); r = times(a, x, y); break; }
    case OP2_MUL_IEEE: { const Id x = f(0), y = f(1); r = w.make(FMul, F, {x, y}); break; }
    case OP2_MAX: { const Id x = f(0), y = f(1); r = choose(F, compare(2, 'f', x, y), x, y); break; }
    case OP2_MIN: { const Id x = f(0), y = f(1); r = choose(F, w.make(FOrdLessThan, w.boolean(), {x, y}), x, y); break; }
    case OP2_MAX_DX10: { const Id x = f(0), y = f(1); r = w.glsl(FMaxNumber, F, {x, y}); break; }
    case OP2_MIN_DX10: { const Id x = f(0), y = f(1); r = w.glsl(FMinNumber, F, {x, y}); break; }
    case OP2_SETE: case OP2_SETGT: case OP2_SETGE: case OP2_SETNE: { const Id x = f(0), y = f(1); r = choose(F, compare(op & 3, 'f', x, y), w.f(1), w.f(0)); break; }
    case OP2_SETE_DX10: case OP2_SETGT_DX10: case OP2_SETGE_DX10: case OP2_SETNE_DX10: { const Id x = f(0), y = f(1); b = yes(compare(op & 3, 'f', x, y)); break; }
    case OP2_FRACT: r = w.glsl(Fract, F, {f(0)}); break;
    case OP2_TRUNC: r = w.glsl(Trunc, F, {f(0)}); break;
    case OP2_CEIL: r = w.glsl(Ceil, F, {f(0)}); break;
    case OP2_RNDNE: r = w.glsl(RoundEven, F, {f(0)}); break;
    case OP2_FLOOR: r = w.glsl(Floor, F, {f(0)}); break;
    case OP2_MOV: if (a.in[0].absolute || a.in[0].negative || a.scale || a.clamp) r = f(0); else b = u(0); break;
    case OP2_NOP: break;
    case OP2_AND_INT: { const Id x = u(0), y = u(1); b = w.make(BitwiseAnd, U, {x, y}); break; }
    case OP2_OR_INT: { const Id x = u(0), y = u(1); b = w.make(BitwiseOr, U, {x, y}); break; }
    case OP2_XOR_INT: { const Id x = u(0), y = u(1); b = w.make(BitwiseXor, U, {x, y}); break; }
    case OP2_NOT_INT: b = w.make(Not, U, {u(0)}); break;
    case OP2_ADD_INT: { const Id x = u(0), y = u(1); b = w.make(IAdd, U, {x, y}); break; }
    case OP2_SUB_INT: { const Id x = u(0), y = u(1); b = w.make(ISub, U, {x, y}); break; }
    case OP2_MAX_INT: { const Id x = u(0), y = u(1); b = w.glsl(SMax, U, {x, y}); break; }
    case OP2_MIN_INT: { const Id x = u(0), y = u(1); b = w.glsl(SMin, U, {x, y}); break; }
    case OP2_MAX_UINT: { const Id x = u(0), y = u(1); b = w.glsl(UMax, U, {x, y}); break; }
    case OP2_MIN_UINT: { const Id x = u(0), y = u(1); b = w.glsl(UMin, U, {x, y}); break; }
    case OP2_SETE_INT: case OP2_SETGT_INT: case OP2_SETGE_INT: case OP2_SETNE_INT: { const Id x = u(0), y = u(1); b = yes(compare(op - OP2_SETE_INT, 'i', x, y)); break; }
    case OP2_SETGT_UINT: case OP2_SETGE_UINT: { const Id x = u(0), y = u(1); b = yes(compare(op == OP2_SETGT_UINT ? 1 : 2, 'u', x, y)); break; }
    case OP2_EXP_IEEE: r = w.glsl(Exp2, F, {f(0)}); break;
    case OP2_LOG_IEEE: case OP2_LOG_CLAMPED: {
      const Id x = w.glsl(FMaxNumber, F, {f(0), w.f(0)});
      r = choose(F, compare(0, 'f', x, w.f(0)), toReal(w.u(op == OP2_LOG_CLAMPED ? 0xFF7FFFFF : 0xFF800000)), w.glsl(Log2, F, {x}));  // some drivers say -127 for 0
      if (op == OP2_LOG_CLAMPED) r = largest(r);
      break;
    }
    case OP2_RECIP_IEEE: case OP2_RECIP_CLAMPED: case OP2_RECIP_FF:
      r = w.make(FDiv, F, {w.f(1), f(0)});
      if (op != OP2_RECIP_IEEE) r = op == OP2_RECIP_FF ? nothing(r) : largest(r);
      break;
    case OP2_RECIPSQRT_IEEE: case OP2_RECIPSQRT_CLAMPED: case OP2_RECIPSQRT_FF: {
      const Id x = f(0), sign = w.make(BitwiseAnd, U, {toBits(x), w.u(0x80000000)});
      const Id ofZero = toReal(w.make(BitwiseOr, U, {sign, w.u(op == OP2_RECIPSQRT_FF ? 0 : op == OP2_RECIPSQRT_CLAMPED ? 0x7F7FFFFF : 0x7F800000)}));
      r = choose(F, compare(0, 'f', x, w.f(0)), ofZero, w.glsl(InverseSqrt, F, {x}));  // Adreno forgets the sign of -0
      if (op != OP2_RECIPSQRT_IEEE) r = op == OP2_RECIPSQRT_FF ? nothing(r) : largest(r);
      break;
    }
    case OP2_SQRT_IEEE: r = w.glsl(Sqrt, F, {f(0)}); break;
    case OP2_SIN: r = w.glsl(Sin, F, {w.make(FMul, F, {f(0), w.f(6.2831853071795865f)})}); break;  // counts whole turns
    case OP2_COS: r = w.glsl(Cos, F, {w.make(FMul, F, {f(0), w.f(6.2831853071795865f)})}); break;
    case OP2_FLT_TO_INT: {  // too large numbers become the largest, "not a number" becomes 0
      const Id x = f(0), safe = w.glsl(ClampNumber, F, {x, w.f(-2147483648.0f), w.f(2147483520.0f)}), v = w.make(Bitcast, U, {w.make(ConvertFToS, w.sint(), {safe})});
      const Id good = choose(U, compare(0, 'f', x, x), v, w.u(0));
      b = choose(U, compare(2, 'f', x, w.f(2147483648.0f)), w.u(0x7FFFFFFF), good);
      break;
    }
    case OP2_FLT_TO_UINT: {
      const Id x = f(0), v = w.make(ConvertFToU, U, {w.glsl(ClampNumber, F, {x, w.f(0), w.f(4294967040.0f)})});
      const Id good = choose(U, compare(0, 'f', x, x), v, w.u(0));
      b = choose(U, compare(2, 'f', x, w.f(4294967296.0f)), w.u(~0u), good);
      break;
    }
    case OP2_INT_TO_FLT: r = w.make(ConvertSToF, F, {u(0)}); break;
    case OP2_UINT_TO_FLT: r = w.make(ConvertUToF, F, {u(0)}); break;
    case OP2_ASHR_INT: { const Id x = u(0), y = amount(); b = w.make(ShiftRightArithmetic, U, {x, y}); break; }
    case OP2_LSHR_INT: { const Id x = u(0), y = amount(); b = w.make(ShiftRightLogical, U, {x, y}); break; }
    case OP2_LSHL_INT: { const Id x = u(0), y = amount(); b = w.make(ShiftLeftLogical, U, {x, y}); break; }
    case OP2_MULLO_INT: case OP2_MULLO_UINT: { const Id x = u(0), y = u(1); b = w.make(IMul, U, {x, y}); break; }
    case OP2_MULHI_INT: case OP2_MULHI_UINT: {
      const Id x = u(0), y = u(1), pair = w.type(TypeStruct, {U, U});
      b = w.make(CompositeExtract, U, {w.make(op == OP2_MULHI_INT ? SMulExtended : UMulExtended, pair, {x, y}), 1});
      break;
    }
    default: return unknown(a.name);
  }
  return "";
}

std::string Translator::group(const Group& g) {
  group_ = &g;
  // Every instruction of a group sees the registers as they were before it. So first read and calculate everything, then write.
  struct Result { const Alu* op; Id bits; };
  std::vector<Result> results;
  std::vector<std::pair<uint32_t, Id>> addresses;
  Id newLast[5]{}, newPredicate = 0, dot = 0, side[4]{};
  for (const Alu& a : g.ops) {
    Id r = 0, b = 0;
    const OpInfo* info = a.three ? nullptr : op2(a.op);
    if (info && info->unit == 'R') {  // all four units work on one answer
      if (!dot) {
        const Alu* four[4]{};
        for (const Alu& o : g.ops) if (!o.fifth && !o.three && o.op == a.op) four[o.part] = &o;
        for (int k = 0; k < 4; k++) {
          if (!four[k]) return "damaged shader: " + std::string(a.name) + " without all four parts";
          for (uint32_t n = 0; n < a.inputs; n++) if (const uint32_t s = four[k]->in[n].select; s >= 192 && s < 248) return unknown("input " + hex(s) + " of " + a.name);
            else if (s >= 128 && s < 192 && !step_->locked[s >= 160]) return "damaged shader: a uniform block that was not prepared";
          if (a.op == OP2_CUBE) continue;
          const Id x = real(*four[k], 0);
          if (a.op == OP2_MAX4) { dot = k ? choose(w.real(), compare(2, 'f', dot, x), dot, x) : x; continue; }
          const Id y = real(*four[k], 1), product = a.op == OP2_DOT4 ? times(*four[k], x, y) : w.make(FMul, w.real(), {x, y});
          dot = k ? w.make(FAdd, w.real(), {dot, product}) : product;
        }
      } else if (g.ops[0].op != a.op) return "damaged shader: two different instructions for all four units";
      if (a.op == OP2_CUBE && !side[0]) {
        const Alu* four[4];
        for (const Alu& o : g.ops) if (!o.fifth) four[o.part] = &o;
        cube(four, side);
        dot = side[0];
      }
      r = a.op == OP2_CUBE ? side[a.part] : dot;
    } else if (std::string e = calculate(a, r, b); !e.empty()) return e;

    const Id applies = a.onlyIf ? w.make(a.onlyIf == 2 ? IEqual : INotEqual, w.boolean(), {w.load(w.uint(), predicate_), w.u(0)}) : 0;
    if (!a.three && isPredicate(a.op)) {
      if (a.write) return unknown(std::string(a.name) + " that also writes a register");
      if (a.onlyIf) return unknown(std::string(a.name) + " that depends on another");
      char kind = 'f';
      uint32_t how = a.op & 3;
      if (a.op == OP2_PRED_SETGT_UINT || a.op == OP2_PRED_SETGE_UINT) kind = 'u', how = a.op == OP2_PRED_SETGT_UINT ? 1 : 2;
      else if (a.op >= OP2_PRED_SETE_INT && a.op <= OP2_PRED_SETNE_INT) kind = 'i', how = a.op - OP2_PRED_SETE_INT;
      else if (a.op < OP2_PRED_SETE || a.op > OP2_PRED_SETNE) return unknown(a.name);  // the others count conditions in a register
      const Id x = kind == 'f' ? real(a, 0) : bits(a, 0), y = kind == 'f' ? real(a, 1) : bits(a, 1);
      const Id is = compare(how, kind, x, y);
      if (a.setsPredicate) newPredicate = choose(w.uint(), is, w.u(1), w.u(0));
      if (a.setsActive) clauseActive_ = clauseActive_ ? both(clauseActive_, is) : is;
      continue;
    }
    if (!a.three && isKill(a.op)) {
      if (!pixel_) return "damaged shader: a vertex shader that throws points away";
      if (a.write) return unknown(std::string(a.name) + " that also writes a register");
      char kind = 'f';
      uint32_t how = a.op & 3;
      if (a.op == OP2_KILLGT_UINT || a.op == OP2_KILLGE_UINT) kind = 'u', how = a.op == OP2_KILLGT_UINT ? 1 : 2;
      else if (a.op >= OP2_KILLE_INT) kind = 'i', how = a.op - OP2_KILLE_INT;
      const Id x = kind == 'f' ? real(a, 0) : bits(a, 0), y = kind == 'f' ? real(a, 1) : bits(a, 1);
      Id is = compare(how, kind, x, y);
      if (applies) is = both(is, applies);
      w.store(killed_, w.make(LogicalOr, w.boolean(), {w.load(w.boolean(), killed_), is}));
      continue;
    }
    if (!a.three && isMova(a.op)) {
      if (a.write || a.onlyIf) return unknown(std::string(a.name) + " that also writes a register");
      const Id S = w.sint();
      Id v;
      if (a.op == OP2_MOVA_INT) v = w.make(Bitcast, S, {bits(a, 0)});
      else {
        const Id x = real(a, 0), whole = w.glsl(a.op == OP2_MOVA ? RoundEven : Floor, w.real(), {x});
        v = w.make(ConvertFToS, S, {w.glsl(ClampNumber, w.real(), {whole, w.f(-257), w.f(256)})});
      }
      const Id low = w.constant(S, uint32_t(-256)), fits = both(w.make(SGreaterThanEqual, w.boolean(), {v, low}), w.make(SLessThanEqual, w.boolean(), {v, w.constant(S, 255)}));
      addresses.push_back({a.part, w.make(Bitcast, w.uint(), {choose(S, fits, v, low)})});
      continue;
    }
    if (!r && !b) continue;  // NOP
    if (r) {
      static constexpr float BY[] = {1, 2, 4, .5f};
      if (a.scale) r = w.make(FMul, w.real(), {r, w.f(BY[a.scale])});
      if (a.clamp) r = w.glsl(ClampNumber, w.real(), {r, w.f(0), w.f(1)});
      b = toBits(r);
    } else {
      if (a.scale) return unknown(std::string(a.name) + " with a factor");
      if (a.clamp) b = toBits(w.glsl(ClampNumber, w.real(), {toReal(b), w.f(0), w.f(1)}));
    }
    newLast[a.fifth ? 4 : a.part] = b;
    if (!a.write) continue;
    if (applies) b = choose(w.uint(), applies, b, readRegister(a.to, a.part, a.toRelative ? offsetOf(a) : 0));
    results.push_back({&a, b});
  }
  for (const Result& r : results) w.store(registerAt(r.op->to, r.op->part, r.op->toRelative ? offsetOf(*r.op) : 0), r.bits);
  for (const auto& [part, v] : addresses) w.store(address_[part], v);
  if (newPredicate) w.store(predicate_, newPredicate);
  for (int k = 0; k < 5; k++) if (newLast[k]) last_[k] = newLast[k];
  return "";
}

// Which side of a cube a direction points at. Gives the place on that side (T, S), twice the longest part, and the number of the side.
void Translator::cube(const Alu* const four[4], Id out[4]) {
  const Id F = w.real(), B = w.boolean();
  const Id x = real(*four[1], 1), y = real(*four[0], 1), z = real(*four[0], 0);  // the program gives z z x y and y x z z
  const Id ax = w.glsl(FAbs, F, {x}), ay = w.glsl(FAbs, F, {y}), az = w.glsl(FAbs, F, {z}), zero = w.f(0);
  const Id isZ = both(compare(2, 'f', az, ax), compare(2, 'f', az, ay)), isY = compare(2, 'f', ay, ax);
  auto less = [&](Id v) { return w.make(FOrdLessThan, B, {v, zero}); };
  auto minus = [&](Id v) { return w.make(FNegate, F, {v}); };
  auto pick = [&](Id ofX, Id ofY, Id ofZ) { return choose(F, isZ, ofZ, choose(F, isY, ofY, ofX)); };
  const Id xl = less(x), yl = less(y), zl = less(z), up = minus(y);
  out[0] = pick(up, choose(F, yl, minus(z), z), up);
  out[1] = pick(choose(F, xl, z, minus(z)), x, choose(F, zl, minus(x), x));
  out[2] = w.make(FMul, F, {pick(x, y, z), w.f(2)});
  out[3] = pick(choose(F, xl, w.f(1), w.f(0)), choose(F, yl, w.f(3), w.f(2)), choose(F, zl, w.f(5), w.f(4)));
}

// Reads a picture. The chip also calculates for points that do not take part, because their neighbours need to know how far apart they are.
// So this is not inside of an `if`: everybody reads, and only those who take part keep the answer.
std::string Translator::look(const Look& l) {
  const Id F = w.real(), U = w.uint(), S = w.sint(), F4 = w.vector(F, 4);
  auto input = [&](int n) { return l.in[n] < 4 ? readRegister(l.from, l.in[n]) : w.u(l.in[n] == 5 ? 0x3F800000 : 0); };
  auto inputReal = [&](int n) { return toReal(input(n)); };
  Id answer[4]{}, one = w.u(0x3F800000);
  auto fourReals = [&](Id v) { for (uint32_t c = 0; c < 4; c++) answer[c] = toBits(w.make(CompositeExtract, F, {v, c})); };
  auto keep = [&] {
    for (uint32_t c = 0; c < 4; c++) {
      if (l.out[c] == 7) continue;
      const Id place = registerAt(l.to, c), v = l.out[c] < 4 ? answer[l.out[c]] : l.out[c] == 5 ? one : w.u(0);
      w.store(place, masks_ ? choose(U, active(), v, w.load(U, place)) : v);
    }
  };
  if (l.op == 0) {
    const Id at = readRegister(l.from, l.in[0]);
    for (uint32_t c = 0; c < 4; c++) if (std::find(l.out, l.out + 4, c) != l.out + 4) answer[c] = uniform(l.texture, l.further, c, at);
    keep();
    return "";
  }
  if (l.op == GET_GRADIENTS_H || l.op == GET_GRADIENTS_V) {
    if (!pixel_) return "damaged shader: a vertex shader with neighbours";
    const Id a = inputReal(0), b = inputReal(1), c = inputReal(2), d = inputReal(3);
    fourReals(w.make(l.op == GET_GRADIENTS_H ? DPdx : DPdy, F4, {w.make(CompositeConstruct, F4, {a, b, c, d})}));
    keep();
    return "";
  }
  if (l.op == SET_GRADIENTS_H || l.op == SET_GRADIENTS_V) {
    for (int c = 0; c < 3; c++) {
      Id& place = gradients_[l.op - SET_GRADIENTS_H][c];
      if (!place) place = w.local(F);
      const Id v = inputReal(c);
      w.store(place, masks_ ? choose(F, active(), v, w.load(F, place)) : v);
    }
    return "";
  }

  const TextureKind kind = (pixel_ ? pixel_->textures : vertex_->textures)[l.texture];
  if (!kind.shape) return "a shader reads texture " + std::to_string(l.texture) + ", but the program did not set it";
  const bool compares = l.op >= SAMPLE_C, isCube = kind.shape == TextureKind::Cube, list = kind.shape == TextureKind::Flats, solid = kind.shape == TextureKind::Solid;
  const uint32_t sides = solid ? 3 : 2, all = isCube || solid || list ? 3 : 2;  // how many parts have a size, and how many a coordinate has. A 1D picture is a 2D one with one line
  const Id number = kind.numbers == TextureKind::Real ? F : kind.numbers == TextureKind::Whole ? U : S;
  if (compares && kind.numbers != TextureKind::Real) return unknown("comparing with a texture of whole numbers");
  if (compares && solid) return unknown("comparing with a 3D texture");
  const Sampling want{uint8_t(l.texture), uint8_t(l.sampler), compares};
  size_t which = std::find(samplings_.begin(), samplings_.end(), want) - samplings_.begin();
  if (which == samplings_.size()) {
    const Id image = w.type(TypeImage, {number, isCube ? 3u : solid ? 2u : 1u, compares, list, 0, 1, 0}), both = w.type(TypeSampledImage, {image}), v = w.global(Constants, both);
    w.decorate(v, DescriptorSet, {pixel_ ? 1u : 0u});
    w.decorate(v, Binding, {TEXTURE_BINDING + uint32_t(which)});
    samplings_.push_back(want);
    handles_.push_back({v, both, image});
  }
  const Handle h = handles_[which];
  const Id texture = w.load(h.type, h.variable);
  auto plain = [&] { return w.make(ImageOf, h.image, {texture}); };
  auto sizes = [&](Id level) { w.asksImages = true; return w.make(ImageQuerySizeLod, w.vector(S, all == 3 && !isCube ? 3 : 2), {plain(), level}); };
  auto levels = [&] { w.asksImages = true; return w.make(ImageQueryLevels, S, {plain()}); };
  auto nearLevel = [&](Id v) { return w.glsl(SMin, S, {w.glsl(SMax, S, {v, w.constant(S, 0)}), w.make(ISub, S, {levels(), w.constant(S, 1)})}); };
  auto fourParts = [&](Id v) { for (uint32_t c = 0; c < 4; c++) { const Id part = w.make(CompositeExtract, number, {v, c}); answer[c] = number == U ? part : toBits(part); } };
  const bool shifted = l.shift[0] || l.shift[1] || l.shift[2];
  if (shifted && isCube) return unknown("reading a cube texture some points further");

  if (l.op == GET_TEXTURE_RESINFO) {
    const Id size = sizes(nearLevel(w.make(Bitcast, S, {input(3)})));
    for (uint32_t c = 0; c < 3; c++) answer[c] = c < (all == 3 && !isCube ? 3u : 2u) && !(c == 1 && kind.shape == TextureKind::Line) ? toBits(w.make(CompositeExtract, S, {size, c})) : w.u(0);
    answer[3] = toBits(levels());
    one = w.u(1);
    keep();
    return "";
  }
  if (l.op == LD) {
    if (isCube) return unknown("reading single points of a cube texture");
    Id at[3];
    for (uint32_t c = 0; c < all; c++) {
      at[c] = c == 1 && kind.shape == TextureKind::Line ? w.constant(S, 0) : w.make(Bitcast, S, {input(int(c))});
      if (l.shift[c]) at[c] = w.make(IAdd, S, {at[c], w.constant(S, uint32_t(l.shift[c]))});
    }
    const Id type = w.vector(S, all), place = all == 3 ? w.make(CompositeConstruct, type, {at[0], at[1], at[2]}) : w.make(CompositeConstruct, type, {at[0], at[1]});
    const Id level = nearLevel(w.make(Bitcast, S, {input(3)}));
    fourParts(w.make(ImageFetch, w.vector(number, 4), {plain(), place, 2, level}));
    keep();
    return "";
  }

  // Everything else takes a place between 0 and 1.
  Id at[3]{}, size = 0;
  for (uint32_t c = 0; c < all; c++) {
    at[c] = c == 1 && kind.shape == TextureKind::Line ? w.f(.5f) : inputReal(int(c));
    if (c >= sides || (c == 1 && kind.shape == TextureKind::Line) || (!l.points[c] && l.op != FETCH4)) continue;
    if (isCube) { if (l.points[c]) return unknown("a cube texture read by points"); continue; }
    if (!size) size = sizes(w.constant(S, 0));
    const Id length = w.make(ConvertSToF, F, {w.make(CompositeExtract, S, {size, c})});
    if (l.op == FETCH4) {  // the chip rounds places to 1/256 of a point. Without this, a place exactly between points can fall to the wrong side
      if (!l.points[c]) at[c] = w.make(FMul, F, {at[c], length});
      at[c] = w.make(FAdd, F, {at[c], w.f(1.0f / 512)});
    }
    at[c] = w.make(FDiv, F, {at[c], length});
  }
  if (isCube) {  // back from the side and the place on it to a direction
    const Id side = w.glsl(RoundEven, F, {at[2]});
    const Id s = w.make(FMul, F, {w.make(FSub, F, {at[0], w.f(1.5f)}), w.f(2)}), t = w.make(FMul, F, {w.make(FSub, F, {at[1], w.f(1.5f)}), w.f(2)}), S1 = w.make(FNegate, F, {s}), T1 = w.make(FNegate, F, {t}), p = w.f(1), m = w.f(-1);
    auto pick = [&](Id a, Id b, Id c, Id d, Id e, Id f) {
      Id v = f;
      const Id options[] = {a, b, c, d, e};
      for (int k = 4; k >= 0; k--) v = choose(F, compare(0, 'f', side, w.f(float(k))), options[k], v);
      return v;
    };
    at[0] = pick(p, m, s, s, s, S1); at[1] = pick(T1, T1, p, m, T1, T1); at[2] = pick(S1, s, t, T1, p, m);
  }
  const Id type = w.vector(F, all), place = all == 3 ? w.make(CompositeConstruct, type, {at[0], at[1], at[2]}) : w.make(CompositeConstruct, type, {at[0], at[1]});
  Id shift = 0;
  if (shifted) {
    if (sides < 3 && l.shift[2]) return unknown("reading a texture some layers further");
    const Id kindOfShift = w.vector(S, sides), x = w.constant(S, uint32_t(l.shift[0])), y = w.constant(S, uint32_t(l.shift[1]));
    shift = sides == 3 ? w.fixed(kindOfShift, {x, y, w.constant(S, uint32_t(l.shift[2]))}) : w.fixed(kindOfShift, {x, y});
  }
  if (l.op == GET_COMP_TEX_LOD) {
    if (!pixel_) return "damaged shader: a vertex shader with neighbours";
    w.asksImages = true;
    const Id flatPlace = list ? w.make(CompositeConstruct, w.vector(F, 2), {at[0], at[1]}) : place;
    const Id level = w.make(CompositeExtract, F, {w.make(ImageQueryLod, w.vector(F, 2), {texture, flatPlace}), 1});
    const Id last = w.make(ConvertSToF, F, {w.make(ISub, S, {levels(), w.constant(S, 1)})});
    answer[0] = answer[2] = toBits(level);
    answer[1] = answer[3] = toBits(w.glsl(ClampNumber, F, {w.glsl(Floor, F, {w.make(FAdd, F, {level, w.f(.5f)})}), w.f(0), last}));
    keep();
    return "";
  }
  if (l.op == FETCH4) {  // the first part of four neighbours
    if (solid) return unknown("four neighbours of a 3D texture");
    const Id v = shift ? w.make(ImageGather, w.vector(number, 4), {texture, place, w.constant(S, 0), 8, shift}) : w.make(ImageGather, w.vector(number, 4), {texture, place, w.constant(S, 0)});
    fourParts(v);
    const Id a = answer[0], b = answer[1], c = answer[2];
    answer[0] = c; answer[1] = a; answer[2] = b;  // Vulkan begins with another corner
    keep();
    return "";
  }
  // How detailed: nothing (the chip finds out), more or less than that, exactly, or from given distances.
  std::vector<uint32_t> how{0};
  const bool given = l.op == SAMPLE_L || l.op == SAMPLE_C_L, moved = l.op == SAMPLE_LB || l.op == SAMPLE_C_LB;
  if (compares && (given || moved) && all == 3) return unknown("comparing with a list of textures with a detail level");
  if (moved && !pixel_) return unknown("a vertex shader that chooses the detail of a texture by its neighbours");
  const bool exact = given || l.op == SAMPLE_LZ || l.op == SAMPLE_C_LZ || l.op == SAMPLE_G || !pixel_;
  if (l.op == SAMPLE_G) {
    if (isCube || list || l.points[0] || l.points[1]) return unknown("given distances for a texture that is not 2D or 3D");
    Id by[2];
    for (int d = 0; d < 2; d++) {
      Id v[3];
      for (uint32_t c = 0; c < all; c++) v[c] = gradients_[d][c] ? w.load(F, gradients_[d][c]) : w.f(0);
      by[d] = all == 3 ? w.make(CompositeConstruct, type, {v[0], v[1], v[2]}) : w.make(CompositeConstruct, type, {v[0], v[1]});
    }
    how[0] = 4; how.push_back(by[0]); how.push_back(by[1]);
  } else if (moved) how[0] = 1, how.push_back(inputReal(3));
  else if (exact) how[0] = 2, how.push_back(given ? inputReal(3) : w.f(0));
  if (shift) how[0] |= 8, how.push_back(shift);
  std::vector<uint32_t> words{texture, place};
  if (compares) words.push_back(inputReal(given || moved ? 2 : 3));
  if (how[0]) words.insert(words.end(), how.begin(), how.end());
  if (compares) {
    const Id v = toBits(w.makeLong(exact ? ImageSampleDrefExplicitLod : ImageSampleDrefImplicitLod, F, words));
    for (Id& a : answer) a = v;
  } else fourParts(w.makeLong(exact ? ImageSampleExplicitLod : ImageSampleImplicitLod, w.vector(number, 4), words));
  keep();
  return "";
}

std::string Translator::clause(const Step& s) {
  step_ = &s;
  clauseActive_ = 0;
  for (Id& l : last_) l = 0;
  for (const Group& g : s.groups) if (std::string e = group(g); !e.empty()) return e;
  step_ = nullptr;
  return "";
}

// --- the beginning and the end ----------------------------------------------------------------------

Id Translator::outputPart(std::map<uint32_t, Id>& all, uint32_t n, uint32_t part) {
  Id& v = all[4 * n + part];
  if (!v) { for (uint32_t k = 0; k < 4; k++) if (!all[4 * n + k]) all[4 * n + k] = w.local(w.uint()); }
  return all[4 * n + part];
}

std::string Translator::exportStep(const Step& s) {
  for (uint32_t k = 0; k < s.count; k++) {
    std::map<uint32_t, Id>* to = nullptr;
    uint32_t n = s.base + k;
    if (s.type == 2) {
      if (pixel_) return "damaged shader: a pixel shader with outputs of a vertex shader";
      if (n >= 32) return "damaged shader: more than 32 outputs";
      to = &outputs_;
    } else if (s.type == 1) {
      if (pixel_) return "damaged shader: a pixel shader with a position";
      if (n == 61) {  // first the size of points. A program that uses more of this was refused in Gpu::draw
        if (vertex_->points != VertexState::OWN_SIZE || s.order[0] == 7) continue;
        if (!pointSize_) pointSize_ = w.local(w.uint());
        w.store(pointSize_, s.order[0] < 4 ? readRegister(s.source + k, s.order[0]) : w.u(s.order[0] == 5 ? 0x3F800000 : 0));
        continue;
      }
      if (n != 60) return unknown("position output " + std::to_string(n));
      to = &positions_; n = 0;
    } else if (s.type == 0) {
      if (!pixel_) return "damaged shader: a vertex shader with a color";
      if (n == 61) {
        if (s.order[1] != 7 || s.order[2] != 7 || s.order[3] != 7 || s.order[0] == 7) return unknown("a stencil value for every point");
        if (!depth_) depth_ = w.local(w.uint());
        w.store(depth_, s.order[0] < 4 ? readRegister(s.source + k, s.order[0]) : w.u(s.order[0] == 5 ? 0x3F800000 : 0));
        continue;
      }
      if (n >= 8) return unknown("color output " + std::to_string(n));
      if (!n && pixel_->alphaTest != 7 && s.order[3] != 7) {  // tested even if this color goes nowhere
        if (!alpha_) alpha_ = w.local(w.uint());
        w.store(alpha_, s.order[3] < 4 ? readRegister(s.source + k, s.order[3]) : w.u(s.order[3] == 5 ? 0x3F800000 : 0));
      }
      n = pixel_->color[n];
      if (n > 7) continue;
      to = &colors_;
    } else return "damaged shader: an output that does not exist";
    for (uint32_t c = 0; c < 4; c++) {
      const uint32_t from = s.order[c];
      const Id place = outputPart(*to, n, c);
      if (from != 7) w.store(place, from < 4 ? readRegister(s.source + k, from) : w.u(from == 5 ? 0x3F800000 : 0));
    }
  }
  return "";
}

void Translator::start() {
  w.exact = vertex_;  // things drawn twice, first only their depth, must land on the same points
  if (masks_) { active_ = w.local(w.boolean()); w.store(active_, w.make(IEqual, w.boolean(), {w.u(0), w.u(0)})); }
  if (kills_) killed_ = w.local(w.boolean());
  predicate_ = w.local(w.uint());
  for (Id& a : address_) a = w.local(w.uint());
  const Id F = w.real(), F4 = w.vector(F, 4), U = w.uint();
  if (vertex_) {
    const Id block = w.type(TypeStruct, {F, U}, false);
    w.decorate(block, Block); w.decorateMember(block, 0, Offset, 0); w.decorateMember(block, 1, Offset, 4);
    constants_ = w.global(PushConstant, block);
    vertexIndex_ = w.global(Input, U); w.decorate(vertexIndex_, BuiltIn, {VertexIndex});
    instanceIndex_ = w.global(Input, U); w.decorate(instanceIndex_, BuiltIn, {InstanceIndex});
    const Id first = w.load(U, w.make(AccessChain, w.pointer(PushConstant, U), {constants_, w.u(1)}));
    w.store(registerAt(0, 0), w.make(IAdd, U, {w.load(U, vertexIndex_), first}));
    w.store(registerAt(0, 3), w.load(U, instanceIndex_));
    return;
  }
  for (uint32_t n = 0; n < std::min<uint32_t>(32, pixel_->inputs); n++) {
    const PixelInput& in = pixel_->input[n];
    if (in.from == PixelInput::Nothing) {
      for (uint32_t c = 0; c < 4; c++) w.store(registerAt(n, c), w.u((c < 3 ? in.otherwise & 2 : in.otherwise & 1) ? 0x3F800000 : 0));
      continue;
    }
    const bool position = in.from == PixelInput::Position;
    Id& v = attributes_[in.from];
    if (!v) {
      v = w.global(Input, F4);
      if (position) w.decorate(v, BuiltIn, {FragCoord});
      else {
        w.decorate(v, Location, {in.from});
        if (in.flat) w.decorate(v, Flat);
        else { if (in.linear) w.decorate(v, NoPerspective); if (in.centroid) w.decorate(v, Centroid); }
      }
    }
    const Id all = w.load(F4, v);
    for (uint32_t c = 0; c < 4; c++) {
      Id part = w.make(CompositeExtract, F, {all, c});
      if (position && c == 3) part = w.make(FDiv, F, {w.f(1), part});  // Vulkan gives 1/w
      w.store(registerAt(n, c), toBits(part));
    }
  }
  if (pixel_->face) {
    const Id v = w.global(Input, w.boolean());
    w.decorate(v, BuiltIn, {FrontFacing});
    const bool whole = pixel_->face == 2;
    w.store(registerAt(pixel_->faceRegister, pixel_->facePart), choose(U, w.load(w.boolean(), v), w.u(whole ? 1 : 0x3F800000), w.u(whole ? 0 : 0xBF800000)));
  }
}

std::string Translator::finishVertex(Shader& out) {
  if (positions_.empty()) return "damaged shader: a vertex shader without a position";
  const Id F = w.real(), F4 = w.vector(F, 4);
  auto part = [&](std::map<uint32_t, Id>& all, uint32_t n, uint32_t c) { return toReal(w.load(w.uint(), all[4 * n + c])); };
  const Id x = part(positions_, 0, 0), y = part(positions_, 0, 1), z = part(positions_, 0, 2), last = part(positions_, 0, 3);
  // The Wii U counts depth from -1 to 1 unless the program says otherwise, Vulkan from 0 to 1.
  const Id half = w.load(F, w.make(AccessChain, w.pointer(PushConstant, F), {constants_, w.u(0)})), moved = w.make(FMul, F, {w.make(FAdd, F, {z, last}), w.f(.5f)});
  const Id depth = choose(F, w.make(FOrdEqual, w.boolean(), {half, w.f(0)}), moved, z), position = w.global(Output, F4);
  w.decorate(position, BuiltIn, {Position});
  if (vertex_->points) {
    const Id size = w.global(Output, F);
    w.decorate(size, BuiltIn, {PointSize});
    w.store(size, vertex_->points != VertexState::OWN_SIZE ? w.f(vertex_->points) : pointSize_ ? w.glsl(ClampNumber, F, {toReal(w.load(w.uint(), pointSize_)), w.f(1), w.f(64)}) : w.f(1));
  }
  w.decorate(position, Invariant);  // two shaders that calculate the same position must hit the same points
  w.store(position, w.make(CompositeConstruct, F4, {x, y, depth, last}));
  for (uint32_t n = 0; n < 32; n++) {
    if (!outputs_.count(4 * n)) continue;
    out.outputs |= 1u << n;
    const Id v = w.global(Output, F4);
    w.decorate(v, Location, {n});
    const Id a = part(outputs_, n, 0), b = part(outputs_, n, 1), c = part(outputs_, n, 2), d = part(outputs_, n, 3);
    w.store(v, w.make(CompositeConstruct, F4, {a, b, c, d}));
  }
  return "";
}

void Translator::finishPixel(Shader& out) {
  const Id F = w.real(), F4 = w.vector(F, 4), B = w.boolean();
  Id gone = kills_ ? w.load(B, killed_) : 0;
  if (pixel_->alphaTest != 7 && alpha_) {
    const Id block = w.type(TypeStruct, {F}, false), constants = w.global(PushConstant, block);
    w.decorate(block, Block); w.decorateMember(block, 0, Offset, PIXEL_CONSTANTS);
    const Id limit = w.load(F, w.make(AccessChain, w.pointer(PushConstant, F), {constants, w.u(0)})), alpha = toReal(w.load(w.uint(), alpha_));
    static constexpr Op HOW[] = {FOrdLessThan, FOrdLessThan, FOrdEqual, FOrdLessThanEqual, FOrdGreaterThan, FUnordNotEqual, FOrdGreaterThanEqual};
    const Id fails = pixel_->alphaTest ? opposite(w.make(HOW[pixel_->alphaTest], B, {alpha, limit})) : w.make(IEqual, B, {w.u(0), w.u(0)});
    gone = gone ? w.make(LogicalOr, B, {gone, fails}) : fails;
  }
  if (gone) {
    const Id yes = w.fresh(), after = w.fresh();
    w.emit(SelectionMerge, {after, 0}); w.emit(BranchConditional, {gone, yes, after});
    w.label(yes); w.emit(Kill, {});
    w.label(after);
  }
  for (uint32_t n = 0; n < 8; n++) {
    if (!colors_.count(4 * n)) continue;
    out.outputs |= 1u << n;
    const Id v = w.global(Output, F4);
    w.decorate(v, Location, {n});
    Id c[4];
    for (uint32_t k = 0; k < 4; k++) c[k] = toReal(w.load(w.uint(), colors_[4 * n + k]));
    w.store(v, w.make(CompositeConstruct, F4, {c[0], c[1], c[2], c[3]}));
  }
  if (depth_) {
    const Id v = w.global(Output, F);
    w.decorate(v, BuiltIn, {FragDepth});
    w.store(v, toReal(w.load(w.uint(), depth_)));
  }
}

std::string Translator::run(Shader& out) {
  if (std::string e = read(); !e.empty()) return e;
  start();
  std::vector<Id> stack;
  struct Loop { Id head, again, after, outside; };
  std::vector<Loop> loops;
  auto place = [&](size_t n) { while (stack.size() <= n) stack.push_back(w.local(w.boolean())); return stack[n]; };
  size_t depth = 0;
  auto push = [&] { w.store(place(depth), active()); depth++; };
  auto pop = [&](uint32_t n) { if (n) { depth -= n; w.store(active_, w.load(w.boolean(), place(depth))); } };
  auto turn = [&] { const Id outer = w.load(w.boolean(), place(depth - 1)); w.store(active_, both(outer, opposite(active()))); };  // else
  auto leave = [&](Id to) { w.emit(Branch, {to}); };

  for (const Step& s : steps_) switch (s.kind) {
    case Step::Nothing: case Step::End: break;
    case Step::Push: push(); break;
    case Step::Pop: pop(s.pop); break;
    case Step::Else: turn(); break;
    case Step::Calculate: {
      if (s.op == 9) push();
      const Id after = masks_ ? w.open(active()) : 0;
      if (std::string e = clause(s); !e.empty()) return e;
      if (clauseActive_) {
        w.store(active_, clauseActive_);
        if (s.op == 13 || s.op == 14) {  // who fails the condition leaves the loop, or goes on with the next round
          const Id out2 = w.open(opposite(clauseActive_));
          if (s.op == 13) w.store(active_, w.make(IEqual, w.boolean(), {w.u(0), w.u(0)}));
          leave(s.op == 14 ? loops.back().after : loops.back().again);
          w.label(out2);
        }
      }
      if (masks_) w.close(after);
      if (s.op == 15) turn();
      pop(s.pop);
      break;
    }
    case Step::Read: for (const Look& l : s.looks) if (std::string e = look(l); !e.empty()) return e; break;
    case Step::Export: {
      const Id after = masks_ ? w.open(active()) : 0;
      if (std::string e = exportStep(s); !e.empty()) return e;
      if (masks_) w.close(after);
      break;
    }
    case Step::LoopStart: {  // whoever is not active does not even start
      Loop l{w.fresh(), w.fresh(), w.fresh(), w.open(active())};
      const Id body = w.fresh();
      leave(l.head); w.label(l.head);
      w.emit(LoopMerge, {l.after, l.again, 0}); leave(body);
      w.label(body);
      loops.push_back(l);
      break;
    }
    case Step::LoopEnd: {
      const Loop l = loops.back();
      loops.pop_back();
      leave(l.again); w.label(l.again);
      const Id goesOn = active();
      w.emit(BranchConditional, {goesOn, l.head, l.after});
      w.label(l.after);
      w.store(active_, w.make(IEqual, w.boolean(), {w.u(0), w.u(0)}));  // everybody who was here at the start
      w.close(l.outside);
      break;
    }
    case Step::Break: case Step::Continue: {
      const Id after = w.open(active());
      leave(s.kind == Step::Break ? loops.back().after : loops.back().again);
      w.label(after);
      break;
    }
    case Step::Fetch: {
      if (inputsRead_) return "damaged shader: it reads its vertices twice";
      inputsRead_ = true;
      const Id F = w.real(), U = w.uint();
      for (uint32_t n = 0; n < 32; n++) {
        const VertexInput& in = vertex_->inputs[n];
        if (!in.kind) continue;
        const bool packed = in.kind >= VertexInput::Packed;
        const uint32_t how = in.kind & 15;
        const Id type = in.kind == VertexInput::Float ? F : in.kind == VertexInput::Sint || in.kind == VertexInput::SintToFloat ? w.sint() : U, four = w.vector(type, 4), v = w.global(Input, four);
        w.decorate(v, Location, {n});
        const Id all = w.load(four, v);
        for (uint32_t c = 0; c < 4; c++) {
          const uint32_t from = in.order[c];
          if (from > 5) continue;
          Id value;
          if (from >= 4) value = w.u(from == 5 ? 0x3F800000 : 0);
          else if (packed) {
            const bool isSigned = how == VertexInput::Sint || how >= VertexInput::SintToFloat;
            const uint32_t size = from == 3 ? 2 : 10;
            const Id raw = w.make(CompositeExtract, U, {all, 0});
            value = isSigned ? w.make(Bitcast, U, {w.make(BitFieldSExtract, w.sint(), {w.make(Bitcast, w.sint(), {raw}), w.u(10 * from), w.u(size)})}) : w.make(BitFieldUExtract, U, {raw, w.u(10 * from), w.u(size)});
            if (how == VertexInput::Float) value = toBits(w.make(FDiv, F, {w.make(ConvertUToF, F, {value}), w.f(float((1 << size) - 1))}));
            else if (how == VertexInput::SintToFloat + 1) value = toBits(w.glsl(FMaxNumber, F, {w.make(FDiv, F, {w.make(ConvertSToF, F, {value}), w.f(float((1 << (size - 1)) - 1))}), w.f(-1)}));
            else if (how == VertexInput::UintToFloat || how == VertexInput::SintToFloat) value = toBits(w.make(isSigned ? ConvertSToF : ConvertUToF, F, {value}));
          } else {
            value = w.make(CompositeExtract, type, {all, from});
            if (how == VertexInput::UintToFloat || how == VertexInput::SintToFloat) value = w.make(how == VertexInput::SintToFloat ? ConvertSToF : ConvertUToF, F, {value});
            if (how != VertexInput::Uint) value = toBits(value);
          }
          w.store(registerAt(n + 1, c), value);
        }
      }
      break;
    }
  }
  if (pixel_) finishPixel(out);
  else if (std::string e = finishVertex(out); !e.empty()) return e;
  out.code = w.finish(pixel_, depth_);
  for (const auto& [binding, id] : uniforms_) if (binding < 16) out.blocks |= 1u << binding;
  out.registers = registersUsed_;
  out.readsVertices = inputsRead_;
  out.samplings = samplings_;
  return "";
}

}  // namespace

std::string translateVertexShader(const uint8_t* code, size_t size, const VertexState& state, Shader& out) { return Translator(code, size, &state, nullptr).run(out); }
std::string translatePixelShader(const uint8_t* code, size_t size, const PixelState& state, Shader& out) { return Translator(code, size, nullptr, &state).run(out); }
uint32_t texturesOf(const uint8_t* code, size_t size) { const VertexState any; return Translator(code, size, &any, nullptr).textures(); }

}  // namespace rocsu::gfx
