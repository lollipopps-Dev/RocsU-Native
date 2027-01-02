// What our tests on a graphics chip share: a small assembler for Wii U shaders, and a stage of 256 points in a row where they are drawn.
#pragma once
#include <array>
#include <cmath>
#include <cstring>
#include "../runtime/gfx/evaluate.h"
#include "../runtime/gfx/registers.h"
#include "../runtime/gfx/vulkan.h"
#include "check.h"
using namespace rocsu::gfx;

enum : uint32_t {
#define OP2(number, name, inputs, unit) name = number,
#define OP3(number, name) name = number,
#include "../runtime/gfx/shader_ops.def"
#undef OP2
#undef OP3
};
inline float F(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
inline uint32_t B(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }

// --- a small assembler for shaders ------------------------------------------------------------------
struct In { uint32_t select, part = 0; bool negative = false, absolute = false, relative = false; };
inline In R(uint32_t n, uint32_t part) { return {n, part}; }
inline In C(uint32_t n, uint32_t part, bool relative = false) { return {256 + n, part, false, false, relative}; }
inline const In ZERO{248}, ONE{249}, LAST_X{254, 0}, LAST_T{255}, L0{253, 0}, L1{253, 1};
struct Op { bool three; uint32_t op, to, part; In a, b, c; bool write = true, clamp = false, active = false, predicate = false, relative = false; uint32_t scale = 0, onlyIf = 0; };
struct Asm {
  std::vector<uint32_t> list, code;  // the main list, and the clauses behind it. Addresses are filled in at the end
  std::vector<size_t> clauses;
  void group(std::vector<Op> ops, std::vector<uint32_t> literal = {}) {
    for (const Op& o : ops) {
      const bool last = &o == &ops.back();
      code.push_back(o.a.select | o.a.relative << 9 | o.a.part << 10 | o.a.negative << 12 | o.b.select << 13 | o.b.relative << 22 | o.b.part << 23 | o.b.negative << 25 | o.onlyIf << 29 | uint32_t(last) << 31);
      const uint32_t to = o.to << 21 | o.relative << 28 | o.part << 29 | uint32_t(o.clamp) << 31;
      if (o.three) code.push_back(to | o.c.select | o.c.relative << 9 | o.c.part << 10 | o.c.negative << 12 | o.op << 13);
      else code.push_back(to | o.a.absolute | o.b.absolute << 1 | o.active << 2 | o.predicate << 3 | o.write << 4 | o.scale << 5 | o.op << 7);
    }
    if (literal.size() & 1) literal.push_back(0);
    code.insert(code.end(), literal.begin(), literal.end());
  }
  size_t from = 0;
  void clause(uint32_t kind = 8) {  // everything since the last one. 8 plain, 9 push before, 10 pop after, 11 pop twice, 13 continue, 14 break, 15 else after
    clauses.push_back(list.size());
    list.push_back(uint32_t(from / 2));
    list.push_back(uint32_t((code.size() - from) / 2 - 1) << 18 | kind << 26 | 1u << 31);
    from = code.size();
  }
  uint32_t looks = 0;
  // Reads a texture. Call `clause` before the first of these and `lookClause` after the last one.
  void look(uint32_t op, uint32_t texture, uint32_t sampler, uint32_t from, std::array<uint32_t, 4> in, uint32_t to, std::array<uint32_t, 4> out = {0, 1, 2, 3}, bool points = false, std::array<int, 3> shift = {}) {
    code.push_back(op | texture << 8 | from << 16);
    code.push_back(to | out[0] << 9 | out[1] << 12 | out[2] << 15 | out[3] << 18 | (points ? 0 : 0xFu << 28));
    code.push_back((uint32_t(2 * shift[0]) & 31) | (uint32_t(2 * shift[1]) & 31) << 5 | (uint32_t(2 * shift[2]) & 31) << 10 | sampler << 15 | in[0] << 20 | in[1] << 23 | in[2] << 26 | in[3] << 29);
    code.push_back(0);
    looks++;
  }
  // Reads the entry of a uniform block that part `part` of register `from` says.
  void entry(uint32_t block, uint32_t from, uint32_t part, uint32_t to, std::array<uint32_t, 4> out = {0, 1, 2, 3}, uint32_t further = 0) {
    code.push_back(2 << 5 | (128 + block) << 8 | from << 16 | part << 24 | 15u << 26);
    code.push_back(to | out[0] << 9 | out[1] << 12 | out[2] << 15 | out[3] << 18 | 35 << 22 | 2 << 28 | 1 << 30);
    code.push_back(16 * further | 1 << 19);
    code.push_back(0);
    looks++;
  }
  void lookClause() { clauses.push_back(list.size()); list.push_back(uint32_t(from / 2)); list.push_back((looks - 1) << 10 | 1 << 23 | 1u << 31); from = code.size(); looks = 0; }
  void step(uint32_t op, uint32_t pop = 0) { list.push_back(0); list.push_back(pop | op << 23 | 1u << 31); }
  void output(uint32_t type, uint32_t base, uint32_t reg, bool end, uint32_t order = 0x688, uint32_t count = 1) { list.push_back(base | type << 13 | reg << 15 | 3u << 30); list.push_back(order | (count - 1) << 17 | uint32_t(end) << 21 | 0x28 << 23 | 1u << 31); }
  void write(uint32_t buffer, uint32_t at, uint32_t reg, uint32_t mask, bool end) { list.push_back(at | reg << 15); list.push_back(3 | mask << 12 | uint32_t(end) << 21 | (0x20 + buffer) << 23 | 1u << 31); }
  std::vector<uint32_t> finish() {
    std::vector<uint32_t> all = list;
    for (size_t c : clauses) all[c] += uint32_t(list.size() / 2);
    all.insert(all.end(), code.begin(), code.end());
    return all;
  }
};
enum { NOP_ = 0, LOOP_END_ = 5, LOOP_ = 6, CONTINUE_ = 8, BREAK_ = 9, JUMP_ = 10, PUSH_ = 11, ELSE_ = 13, POP_ = 14, FETCH_ = 19 };

inline void paint(Asm& s, In value) {  // 32 bits as four colors
  for (uint32_t c = 0; c < 4; c++) {
    s.group({{false, LSHR_INT, 10, c, value, L0}}, {8 * c});
    s.group({{false, AND_INT, 10, c, R(10, c), L0}}, {255});
    s.group({{false, UINT_TO_FLT, 10, c, R(10, c)}});
    s.group({{false, MUL_IEEE, 10, c, R(10, c), L0}}, {B(1 / 255.0f)});
  }
}

// --- the stage --------------------------------------------------------------------------------------
constexpr uint32_t WIDTH = 256;
struct Stage {
  uint8_t* mem = guestMemory();
  std::unique_ptr<VulkanRenderer> chip;
  std::unique_ptr<Gpu> gpu;
  uint32_t top = 0x10000, height;
  std::vector<uint32_t> list;
  explicit Stage(uint32_t rows) : height(rows) {}
  uint32_t place(const void* p, size_t n, uint32_t align = 256) { top = (top + align - 1) & ~(align - 1); memcpy(mem + top, p, n); const uint32_t at = top; top += uint32_t(n); return at; }
  void set(uint32_t reg, std::vector<uint32_t> v) {
    const uint32_t command = reg >= CTL_BASE ? SET_CTL_CONST : reg >= SAMPLER_BASE ? SET_SAMPLER : reg >= RESOURCE_BASE ? SET_RESOURCE : reg >= ALU_BASE ? SET_ALU_CONST : reg >= CONTEXT_BASE ? SET_CONTEXT_REG : SET_CONFIG_REG,
                   base = reg >= CTL_BASE ? CTL_BASE : reg >= SAMPLER_BASE ? SAMPLER_BASE : reg >= RESOURCE_BASE ? RESOURCE_BASE : reg >= ALU_BASE ? ALU_BASE : reg >= CONTEXT_BASE ? CONTEXT_BASE : CONFIG_BASE;
    list.push_back(header(command, uint32_t(v.size()) + 1)); list.push_back(reg - base); list.insert(list.end(), v.begin(), v.end());
  }
  void run() { const std::string e = gpu->run(list.data(), list.size()); list.clear(); refused = e.find("this chip cannot") != std::string::npos ? e : ""; if (!e.empty() && !(maySkip && !refused.empty())) { printf("FAILED: %s: %s\n", now.c_str(), e.c_str()); exit(1); } }
  float depth = 0.5f;  // of every point
  std::string now;  // what is being drawn
  bool maySkip = false;  // go on when this chip cannot do something, and say what in `refused`
  std::string refused;
  void shader(uint32_t start, const std::vector<uint32_t>& words) { set(start, {place(words.data(), 4 * words.size()) >> 8, uint32_t(words.size() / 2)}); }
  std::string begin(bool strict) {
    std::string e;
    chip = makeVulkan({.validate = strict, .makeWindow = {}}, e);
    if (!chip) return e;
    gpu = std::make_unique<Gpu>(mem, *chip);
    gpu->tvWidth = WIDTH; gpu->tvHeight = height;
    set(PA_CL_VTE_CNTL, {0x43F}); set(CB_COLOR_CONTROL, {0xCC0000}); set(CB_TARGET_MASK, {15}); set(CB_SHADER_MASK, {15}); set(PA_CL_CLIP_CNTL, {1 << 19}); set(PA_SC_GENERIC_SCISSOR_TL, {0, WIDTH | height << 16});
    set(PA_CL_VPORT_XSCALE, {B(WIDTH / 2.0f), B(WIDTH / 2.0f), B(-(height / 2.0f)), B(height / 2.0f), B(1), B(0)});
    set(CB_COLOR0_BASE, {COLOR}); set(CB_COLOR0_INFO, {0x1A << 2}); set(OUR_COLOR0_EXTENT, {(WIDTH - 1) | (height - 1) << 16});
    set(VGT_PRIMITIVE_TYPE, {4});
    // three inputs of four numbers each: place, and two that the vertex shader passes on
    std::vector<uint32_t> fetch{2, 3u << 23 | 2 << 10, 0, 0x14u << 23 | 1u << 31};
    for (uint32_t k = 0; k < 3; k++) for (uint32_t w : {1u | 0xA0 << 8, k | 0 << 9 | 1 << 12 | 2 << 15 | 3 << 18 | 0x23 << 22 | 2 << 28, 16 * k, 0u}) fetch.push_back(w);
    set(SQ_PGM_START_FS, {place(fetch.data(), 4 * fetch.size()) >> 8, uint32_t(fetch.size() / 2)});
    std::vector<uint32_t> semantics(32, 0xFF); for (uint32_t k = 0; k < 3; k++) semantics[k] = k;
    set(SQ_VTX_SEMANTIC_0, semantics);
    Asm v; v.step(FETCH_); v.output(1, 60, 1, false); v.output(2, 0, 2, true, 0x688, 2);
    shader(SQ_PGM_START_VS, v.finish());
    set(SPI_VS_OUT_CONFIG, {1 << 1}); set(SPI_VS_OUT_ID_0, {5 | 9 << 8});  // the outputs are called 5 and 9
    set(SPI_PS_INPUT_CNTL_0, {5 | 1 << 10, 9 | 1 << 10});
    const float black[4]{};
    e = chip->clear(target(), black, {}, nullptr, nullptr);
    return e;
  }
  Target target() const { return {COLOR, WIDTH, height, Pixels::Rgba8}; }
  // One square for each group of 8 numbers, starting at the left of this row.
  void row(uint32_t y, const std::vector<uint32_t>& words, const std::vector<std::array<float, 8>>& inputs, uint32_t wide = 1) {
    std::vector<float> all;
    for (size_t n = 0; n < inputs.size(); n++) for (int k : {0, 1, 2, 0, 2, 3}) {
      const float x = float(n * wide + (k == 2 || k == 3 ? wide : 0)), yy = float(y + (k == 1 || k == 2));
      for (float f : {x / WIDTH * 2 - 1, 1 - yy / height * 2, depth, 1.0f}) all.push_back(f);
      all.insert(all.end(), inputs[n].begin(), inputs[n].end());
    }
    set(VERTEX_BUFFERS, {place(all.data(), 4 * all.size()), uint32_t(4 * all.size() - 1), 48 << 11});
    shader(SQ_PGM_START_PS, words);
    list.push_back(header(NUM_INSTANCES, 1)); list.push_back(1);
    list.push_back(header(DRAW_INDEX_AUTO, 1)); list.push_back(uint32_t(6 * inputs.size()));
    run();
    if (const std::string e = chip->finish(); !e.empty()) { printf("FAILED: %s: %s\n", now.c_str(), e.c_str()); exit(1); }  // a chip in software compiles while it draws, and must be done in 5 seconds: so one row at a time
  }
  std::vector<uint8_t> look() {
    std::vector<uint8_t> all;
    uint32_t w = 0, h = 0;
    std::string e = chip->show(target(), false, WIDTH, height);
    if (e.empty()) e = chip->read(all, w, h);
    if (e.empty()) e = chip->finish();
    if (!e.empty() || w != WIDTH || h != height) { printf("FAILED: %s\n", e.c_str()); exit(1); }
    return all;
  }
  static constexpr uint32_t COLOR = 0x4000000;
};
