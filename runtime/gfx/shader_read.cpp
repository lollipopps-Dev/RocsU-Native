// Reads the instructions of a shader. Where this knowledge comes from is written at the top of shader.cpp.
#include "shader_read.h"
#include <algorithm>

namespace rocsu::gfx {
namespace reading {

// --- reading the program ----------------------------------------------------------------------------

std::string Reader::readClause(size_t at, uint32_t slots, Step& step) {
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

std::string Reader::readLooks(size_t at, uint32_t count, Step& step, bool lists) {  // lists: a clause that is only for lists of numbers, not for pictures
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

std::string Reader::read() {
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
        if (s.op < 0x24 && ofVertices_) {  // stream out. The same fields as in Cemu's LatteDecompiler
          s.kind = Step::Write;
          s.pop = 0;
          s.type = s.op - 0x20; s.base = w0 & 0x1FFF; s.source = w0 >> 15 & 0x7F; s.count = std::min((w1 & 0xFFF) + 1, 4u); s.mask = w1 >> 12 & 15;
          if (w0 >> 13 & 3 || w0 >> 22 & 1 || w1 >> 17 & 15) return unknown("writing several registers to memory at once");
          steps_.push_back(std::move(s));
          if (end) break;
          continue;
        }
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
          case 0x13: s.kind = Step::Fetch; s.pop = 0; if (!ofVertices_) return "damaged shader: a pixel shader that reads vertices"; break;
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

}  // namespace reading

uint32_t texturesOf(const uint8_t* code, size_t size) { return reading::Reader(code, size, true).textures(); }

}  // namespace rocsu::gfx
