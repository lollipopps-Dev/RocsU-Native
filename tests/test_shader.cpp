// Shader translation.
//   test_shader draw [strict]   on a graphics chip: every calculation with 128 sets of numbers, conditions and loops, and the programs of
//                               tests/shaders/cases.h as made by LLVM. Each answer is 32 bits, painted as one point. The right ones are worked out here in C++.
//                               strict: endless numbers and "not a number" must be right too (chips may differ there), and Vulkan's checker listens.
//   test_shader damaged [spirv-val]   damaged shaders must be refused or become valid ones, and never crash.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <unistd.h>
#include "../runtime/gfx/registers.h"
#include "../runtime/gfx/vulkan.h"
#include "check.h"
#include "shaders/cases.h"
#include "shaders/compiled.inc"
using namespace rocsu::gfx;

enum : uint32_t {
#define OP2(number, name, inputs, unit) name = number,
#define OP3(number, name) name = number,
#include "../runtime/gfx/shader_ops.def"
#undef OP2
#undef OP3
};
static float F(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static uint32_t B(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }

// --- a small assembler for shaders ------------------------------------------------------------------
struct In { uint32_t select, part = 0; bool negative = false, absolute = false, relative = false; };
static In R(uint32_t n, uint32_t part) { return {n, part}; }
static In C(uint32_t n, uint32_t part, bool relative = false) { return {256 + n, part, false, false, relative}; }
static const In ZERO{248}, ONE{249}, LAST_X{254, 0}, LAST_T{255}, L0{253, 0}, L1{253, 1};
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
  void step(uint32_t op, uint32_t pop = 0) { list.push_back(0); list.push_back(pop | op << 23 | 1u << 31); }
  void output(uint32_t type, uint32_t base, uint32_t reg, bool end, uint32_t order = 0x688, uint32_t count = 1) { list.push_back(base | type << 13 | reg << 15 | 3u << 30); list.push_back(order | (count - 1) << 17 | uint32_t(end) << 21 | 0x28 << 23 | 1u << 31); }
  std::vector<uint32_t> finish() {
    std::vector<uint32_t> all = list;
    for (size_t c : clauses) all[c] += uint32_t(list.size() / 2);
    all.insert(all.end(), code.begin(), code.end());
    return all;
  }
};
enum { NOP_ = 0, LOOP_END_ = 5, LOOP_ = 6, CONTINUE_ = 8, BREAK_ = 9, JUMP_ = 10, PUSH_ = 11, ELSE_ = 13, POP_ = 14, FETCH_ = 19 };

// Reads this point's numbers into R1 and R2. The point's column decides which: this also tests addressing.
static void readNumbers(Asm& s) {
  s.group({{false, FLOOR, 0, 1, R(0, 0)}});
  s.group({{false, MUL_IEEE, 0, 1, {254, 1}, L0}}, {B(2)});
  s.group({{false, MOVA_FLOOR, 0, 0, R(0, 1), {}, {}, false}});
  for (uint32_t n = 0; n < 2; n++) { std::vector<Op> g; for (uint32_t c = 0; c < 4; c++) g.push_back({false, MOV, n + 1, c, C(n, c, true)}); s.group(g); }
}
static void paint(Asm& s, In value) {  // 32 bits as four colors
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
    const uint32_t command = reg >= CTL_BASE ? SET_CTL_CONST : reg >= RESOURCE_BASE ? SET_RESOURCE : reg >= ALU_BASE ? SET_ALU_CONST : reg >= CONTEXT_BASE ? SET_CONTEXT_REG : SET_CONFIG_REG,
                   base = reg >= CTL_BASE ? CTL_BASE : reg >= RESOURCE_BASE ? RESOURCE_BASE : reg >= ALU_BASE ? ALU_BASE : reg >= CONTEXT_BASE ? CONTEXT_BASE : CONFIG_BASE;
    list.push_back(header(command, uint32_t(v.size()) + 1)); list.push_back(reg - base); list.insert(list.end(), v.begin(), v.end());
  }
  void run() { const std::string e = gpu->run(list.data(), list.size()); list.clear(); if (!e.empty()) { printf("FAILED: %s: %s\n", now.c_str(), e.c_str()); exit(1); } }
  std::string now;  // what is being drawn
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
      for (float f : {x / WIDTH * 2 - 1, 1 - yy / height * 2, 0.5f, 1.0f}) all.push_back(f);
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

// --- every calculation ------------------------------------------------------------------------------
using Three = std::array<uint32_t, 3>;
struct Rule { bool three; uint32_t op; const char* name; char in, out; std::function<uint32_t(Three)> right; float close = 0; };  // in, out: f with a point, i whole
static uint32_t yes(bool b) { return b ? ~0u : 0; }
static float zeroWins(float a, float b) { return a == 0 || b == 0 ? 0 : a * b; }
static std::vector<Rule> rules() {
  std::vector<Rule> r;
  auto real = [&](bool three, uint32_t op, const char* name, float close, float (*f)(float, float, float)) { r.push_back({three, op, name, 'f', 'f', [f](Three v) { return B(f(F(v[0]), F(v[1]), F(v[2]))); }, close}); };
  auto test = [&](uint32_t op, const char* name, bool (*f)(float, float)) { r.push_back({false, op, name, 'f', 'i', [f](Three v) { return yes(f(F(v[0]), F(v[1]))); }}); };
  auto whole = [&](bool three, uint32_t op, const char* name, uint32_t (*f)(uint32_t, uint32_t, uint32_t)) { r.push_back({three, op, name, 'i', 'i', [f](Three v) { return f(v[0], v[1], v[2]); }}); };
#define REAL(op, close, x) real(false, op, #op, close, [](float a, float b, float) -> float { (void)a; (void)b; return x; });
#define REAL3(op, close, x) real(true, op, #op, close, [](float a, float b, float c) -> float { return x; });
#define TEST(op, x) test(op, #op, [](float a, float b) -> bool { return x; });
#define WHOLE(op, x) whole(false, op, #op, [](uint32_t a, uint32_t b, uint32_t) -> uint32_t { (void)a; (void)b; [[maybe_unused]] const int32_t s = int32_t(a), t = int32_t(b); return x; });
#define WHOLE3(op, x) whole(true, op, #op, [](uint32_t a, uint32_t b, uint32_t c) -> uint32_t { return x; });
  const float exact = 2e-7f, good = 1e-5f;
  REAL(ADD, exact, a + b) REAL(MUL, exact, zeroWins(a, b)) REAL(MUL_IEEE, exact, a * b) REAL(MAX, 0, a >= b ? a : b) REAL(MIN, 0, a < b ? a : b) REAL(MAX_DX10, 0, std::fmax(a, b)) REAL(MIN_DX10, 0, std::fmin(a, b))
  REAL(SETE, 0, a == b) REAL(SETGT, 0, a > b) REAL(SETGE, 0, a >= b) REAL(SETNE, 0, a != b)
  TEST(SETE_DX10, a == b) TEST(SETGT_DX10, a > b) TEST(SETGE_DX10, a >= b) TEST(SETNE_DX10, a != b)
  REAL(FRACT, 1e-6f, a - std::floor(a)) REAL(TRUNC, 0, std::trunc(a)) REAL(CEIL, 0, std::ceil(a)) REAL(RNDNE, 0, std::nearbyint(a)) REAL(FLOOR, 0, std::floor(a)) REAL(MOV, 0, a)
  WHOLE(AND_INT, a & b) WHOLE(OR_INT, a | b) WHOLE(XOR_INT, a ^ b) WHOLE(NOT_INT, ~a) WHOLE(ADD_INT, a + b) WHOLE(SUB_INT, a - b) WHOLE(MAX_INT, uint32_t(std::max(s, t))) WHOLE(MIN_INT, uint32_t(std::min(s, t)))
  WHOLE(MAX_UINT, std::max(a, b)) WHOLE(MIN_UINT, std::min(a, b)) WHOLE(SETE_INT, yes(a == b)) WHOLE(SETGT_INT, yes(s > t)) WHOLE(SETGE_INT, yes(s >= t)) WHOLE(SETNE_INT, yes(a != b)) WHOLE(SETGT_UINT, yes(a > b)) WHOLE(SETGE_UINT, yes(a >= b))
  REAL(EXP_IEEE, 1e-4f, std::exp2(a)) REAL(LOG_IEEE, good, std::log2(std::fmax(a, 0.0f)))
  REAL(LOG_CLAMPED, good, std::clamp(std::log2(std::fmax(a, 0.0f)), -3.40282347e38f, 3.40282347e38f)) REAL(RECIP_IEEE, 1e-6f, 1 / a) REAL(RECIP_CLAMPED, 1e-6f, std::clamp(1 / a, -3.40282347e38f, 3.40282347e38f)) REAL(RECIP_FF, 1e-6f, a == 0 ? 0 : 1 / a)
  REAL(RECIPSQRT_IEEE, 1e-6f, 1 / std::sqrt(a)) REAL(RECIPSQRT_CLAMPED, 1e-6f, a == 0 ? std::copysign(3.40282347e38f, a) : 1 / std::sqrt(a)) REAL(RECIPSQRT_FF, 1e-6f, a == 0 ? 0 : 1 / std::sqrt(a)) REAL(SQRT_IEEE, 1e-6f, std::sqrt(a))
  WHOLE(INT_TO_FLT, B(float(s))) WHOLE(UINT_TO_FLT, B(float(a))) WHOLE(ASHR_INT, uint32_t(s >> (b & 31))) WHOLE(LSHR_INT, a >> (b & 31)) WHOLE(LSHL_INT, a << (b & 31)) WHOLE(MULLO_INT, a * b) WHOLE(MULLO_UINT, a * b)
  WHOLE(MULHI_INT, uint32_t(int64_t(s) * t >> 32)) WHOLE(MULHI_UINT, uint32_t(uint64_t(a) * b >> 32))
  r.push_back({false, FLT_TO_INT, "FLT_TO_INT", 'f', 'i', [](Three v) { const float a = F(v[0]); return a != a ? 0u : a >= 2147483648.0f ? 0x7FFFFFFFu : a <= -2147483648.0f ? 0x80000000u : uint32_t(int32_t(a)); }});
  r.push_back({false, FLT_TO_UINT, "FLT_TO_UINT", 'f', 'i', [](Three v) { const float a = F(v[0]); return !(a > 0) ? 0u : a >= 4294967296.0f ? ~0u : uint32_t(a); }});
  REAL3(MULADD, exact, zeroWins(a, b) + c) REAL3(MULADD_M2, exact, (zeroWins(a, b) + c) * 2) REAL3(MULADD_M4, exact, (zeroWins(a, b) + c) * 4) REAL3(MULADD_D2, exact, (zeroWins(a, b) + c) / 2)
  REAL3(MULADD_IEEE, exact, a * b + c) REAL3(MULADD_IEEE_M2, exact, (a * b + c) * 2) REAL3(MULADD_IEEE_M4, exact, (a * b + c) * 4) REAL3(MULADD_IEEE_D2, exact, (a * b + c) / 2)
  REAL3(CNDE, 0, a == 0 ? b : c) REAL3(CNDGT, 0, a > 0 ? b : c) REAL3(CNDGE, 0, a >= 0 ? b : c)
  WHOLE3(CNDE_INT, a == 0 ? b : c) WHOLE3(CNDGT_INT, int32_t(a) > 0 ? b : c) WHOLE3(CNDGE_INT, int32_t(a) >= 0 ? b : c)
  return r;
}

struct Numbers { std::array<uint32_t, 8 * 128> all; const uint32_t* at(int n) const { return &all[8 * n]; } };
static Numbers numbers(char kind, std::mt19937& random) {
  static const float REALS[] = {0.0f, -0.0f, 1, -1, 0.5f, -0.5f, 2, -2, 3.7f, -2.5f, 1e30f, -1e30f, 1e-30f, INFINITY, -INFINITY, NAN, 255, 256.5f, 1 / 3.0f, 100.25f, -7.999f, 2147483648.0f, 4e9f, 1.5f, 2.5f};
  static const uint32_t WHOLES[] = {0, 1, 2, 3, 31, 32, 33, 255, 0x7FFFFFFF, 0x80000000, 0x80000001, ~0u, ~1u, 0x12345678, 0xF0F0F0F0};
  Numbers n;
  for (uint32_t& v : n.all) {
    if (kind == 'f') v = random() % 3 == 0 ? B(REALS[random() % std::size(REALS)]) : B((float(random() % 200001) - 100000) / float(1 << random() % 17));
    else v = random() % 3 == 0 ? WHOLES[random() % std::size(WHOLES)] : random() % 2 ? uint32_t(random()) : random() % 64;
  }
  for (size_t k = 1; k < n.all.size(); k += 8) if (random() % 6 == 0) n.all[k] = n.all[k - 1];  // equal numbers would be rare otherwise, and "greater" looks like "greater or equal"
  return n;
}
static bool tiny(uint32_t b) { return (b & 0x7F800000) == 0; }                 // 0, or so small that a chip may take it for 0
static bool strange(uint32_t b) { return (b & 0x7F800000) == 0x7F800000; }     // endless, or not a number
static bool same(uint32_t got, uint32_t right, char kind, float close, float size) {
  if (got == right) return true;
  if (kind == 'i') return false;
  if (tiny(got) && tiny(right)) return true;
  if (std::isnan(F(got)) && std::isnan(F(right))) return true;
  return std::fabs(F(got) - F(right)) <= close * std::max(std::fabs(F(right)), size);
}

struct Odd { int count = 0; std::string example; };
static std::map<std::string, Odd> strangeWrong;  // by calculation
static bool strictNumbers = false;
static void judge(const char* what, uint32_t got, uint32_t right, bool good, bool odd, const uint32_t* in) {
  g_checks++;
  if (good) return;
  if (odd && !strictNumbers) {
    std::string name = what;
    name = name.substr(0, name.find('/'));
    Odd& o = strangeWrong[name];
    if (!o.count++) { char t[160]; snprintf(t, sizeof t, "%s: %08x %08x %08x gives %08x, right is %08x", what, in[0], in[1], in[2], got, right); o.example = t; }
    return;
  }
  if (++g_failed < 25) printf("FAILED: %s of %g %g %g (%08x %08x %08x): %08x %g, right is %08x %g\n", what, F(in[0]), F(in[1]), F(in[2]), in[0], in[1], in[2], got, F(got), right, F(right));
}

static void drawAll(bool strict) {
  strictNumbers = strict;
  const std::vector<Rule> all = rules();
  std::mt19937 random(8);
  struct Row { std::string name; Numbers in; std::function<void(const uint32_t* in, uint32_t got)> check; Asm s; };
  std::vector<Row> rows;
  for (const Rule& rule : all) for (int form = 0; form < 3; form++) {
    // 0: as it is. 1: with signs changed, a factor and a limit. 2: in the fifth unit, with the first one busy
    if (form == 1 && rule.in == 'i') continue;
    const bool fifthOnly = !rule.three && std::string("EXP_IEEE LOG_IEEE LOG_CLAMPED RECIP_IEEE RECIP_CLAMPED RECIP_FF RECIPSQRT_IEEE RECIPSQRT_CLAMPED RECIPSQRT_FF SQRT_IEEE FLT_TO_INT FLT_TO_UINT INT_TO_FLT UINT_TO_FLT MULLO_INT MULLO_UINT MULHI_INT MULHI_UINT ").find(std::string(rule.name) + " ") != std::string::npos;
    Row r;
    r.name = std::string(rule.name) + "/" + std::to_string(form);
    r.in = numbers(rule.in, random);
    Op o{rule.three, rule.op, 3, 0, R(1, 0), R(1, 1), R(1, 2)};
    if (form == 1) {
      In* in[3] = {&o.a, &o.b, &o.c};
      const uint32_t bits = uint32_t(random());
      for (int k = 0; k < 3; k++) { in[k]->negative = bits >> k & 1; if (!rule.three) in[k]->absolute = bits >> (3 + k) & 1; }
      if (rule.out == 'f' && !(rule.three && rule.op >= CNDE)) { if (!rule.three) o.scale = bits >> 8 & 3; o.clamp = bits >> 10 & 1; }
    }
    r.check = [rule, o, form](const uint32_t* in, uint32_t got) {
      Three v{in[0], in[1], in[2]};
      const In* m[3] = {&o.a, &o.b, &o.c};
      bool odd = false;
      const int used = rule.three ? 3 : 2;
      for (int k = 0; k < used; k++) { if (rule.in == 'f') odd |= strange(v[k]); if (m[k]->absolute) v[k] &= 0x7FFFFFFF; if (m[k]->negative) v[k] ^= 0x80000000; }
      uint32_t right = rule.right(v);
      odd |= rule.out == 'f' && strange(right);
      float size = rule.three && rule.op < CNDE ? 4 * (std::fabs(F(v[0]) * F(v[1])) + std::fabs(F(v[2]))) : 0;
      if (rule.op == LOG_IEEE || rule.op == LOG_CLAMPED) if (!rule.three) size = 0.1f;  // near 1 the answer is near 0, where chips are allowed a fixed mistake
      if (o.scale) right = B(F(right) * (o.scale == 1 ? 2 : o.scale == 2 ? 4 : 0.5f)), size *= 4;
      if (o.clamp) right = B(std::fmin(std::fmax(F(right), 0.0f), 1.0f));
      const bool lastDigit = !strictNumbers && !rule.three && rule.op == UINT_TO_FLT && got - right + 1 <= 2;  // SwiftShader rounds very large whole numbers twice
      judge((std::string(rule.name) + "/" + std::to_string(form)).c_str(), got, right, lastDigit || same(got, right, rule.out, rule.close, std::isfinite(size) ? size : 0), odd, in);
    };
    readNumbers(r.s);
    if (form == 2 && !fifthOnly) r.s.group({{false, MOV, 4, 0, R(2, 0)}, o}); else r.s.group({o});
    if (form == 2) r.s.group({{false, MOV, 3, 0, LAST_T}});
    if (form == 0 && !fifthOnly) r.s.group({{false, MOV, 3, 0, LAST_X}});
    paint(r.s, R(3, 0));
    r.s.clause();
    r.s.output(0, 0, 10, true);
    rows.push_back(std::move(r));
  }
  auto add = [&](const char* name, char kind, std::function<uint32_t(const uint32_t*)> right, std::function<void(Asm&)> make, float close = 0) {
    Row r;
    r.name = name; r.in = numbers(kind, random);
    r.check = [=](const uint32_t* in, uint32_t got) { const uint32_t t = right(in); bool odd = false; if (kind == 'f') for (int k = 0; k < 8; k++) odd |= strange(in[k]); judge(name, got, t, same(got, t, close ? 'f' : 'i', close, 0), odd, in); };
    readNumbers(r.s);
    make(r.s);
    if (r.s.code.size() > r.s.from) r.s.clause();
    paint(r.s, R(3, 0)); r.s.clause();
    r.s.output(0, 0, 10, true);
    rows.push_back(std::move(r));
  };
  auto four = [](Asm& s, uint32_t op) { std::vector<Op> g; for (uint32_t c = 0; c < 4; c++) g.push_back({false, op, 3, c, R(1, c), R(2, c), {}, c == 0}); s.group(g); };
  add("DOT4", 'f', [](const uint32_t* v) { float s = 0; for (int k = 0; k < 4; k++) { const float p = zeroWins(F(v[k]), F(v[k + 4])); s = k ? s + p : p; } return B(s); }, [&](Asm& s) { four(s, DOT4); }, 1e-3f);
  add("DOT4_IEEE", 'f', [](const uint32_t* v) { float s = F(v[0]) * F(v[4]); for (int k = 1; k < 4; k++) s += F(v[k]) * F(v[k + 4]); return B(s); }, [&](Asm& s) { four(s, DOT4_IEEE); }, 1e-3f);
  add("MAX4", 'f', [](const uint32_t* v) { float s = F(v[0]); for (int k = 1; k < 4; k++) s = s >= F(v[k]) ? s : F(v[k]); return B(s); }, [&](Asm& s) { four(s, MAX4); }, 1e-7f);
  auto turns = [](const uint32_t* v) { return float(int32_t(v[0]) % 4096) / 4096; };
  for (uint32_t op : {SIN, COS}) add(op == SIN ? "SIN" : "COS", 'i', [=](const uint32_t* v) { const double t = turns(v) * 6.283185307179586; return B(float((op == SIN ? std::sin(t) : std::cos(t)) + 2)); }, [=](Asm& s) {
    // the numbers become -4095/4096 ... 4095/4096 of a turn
    s.group({{false, ASHR_INT, 4, 0, R(1, 0), L0}}, {31}); s.group({{false, XOR_INT, 4, 1, R(1, 0), R(4, 0)}}); s.group({{false, SUB_INT, 4, 1, R(4, 1), R(4, 0)}}); s.group({{false, AND_INT, 4, 1, R(4, 1), L0}}, {4095});
    s.group({{false, XOR_INT, 4, 1, R(4, 1), R(4, 0)}}); s.group({{false, SUB_INT, 4, 1, R(4, 1), R(4, 0)}}); s.group({{false, INT_TO_FLT, 4, 1, R(4, 1)}});
    s.group({{false, MUL_IEEE, 4, 1, R(4, 1), L0}}, {B(1 / 4096.0f)}); s.group({{false, op, 3, 0, R(4, 1)}}); s.group({{false, ADD, 3, 0, R(3, 0), L0}}, {B(2)});
  }, 1e-3f);

  // Conditions. In all of them, the numbers are whole.
  struct Condition { uint32_t op; const char* name; bool (*is)(uint32_t, uint32_t); };
  static const Condition CONDITIONS[] = {{PRED_SETE_INT, "PRED_SETE_INT", [](uint32_t a, uint32_t b) { return a == b; }}, {PRED_SETGT_INT, "PRED_SETGT_INT", [](uint32_t a, uint32_t b) { return int32_t(a) > int32_t(b); }},
    {PRED_SETGE_INT, "PRED_SETGE_INT", [](uint32_t a, uint32_t b) { return int32_t(a) >= int32_t(b); }}, {PRED_SETNE_INT, "PRED_SETNE_INT", [](uint32_t a, uint32_t b) { return a != b; }},
    {PRED_SETGT_UINT, "PRED_SETGT_UINT", [](uint32_t a, uint32_t b) { return a > b; }}, {PRED_SETGE_UINT, "PRED_SETGE_UINT", [](uint32_t a, uint32_t b) { return a >= b; }}};
  auto put = [](Asm& s, uint32_t v) { s.group({{false, MOV, 3, 0, L0}}, {v}); };
  auto when = [](Asm& s, uint32_t op, In a, In b) { Op o{false, op, 0, 0, a, b, {}, false}; o.active = o.predicate = true; s.group({o}); };
  for (const Condition& c : CONDITIONS) {
    add(c.name, 'i', [&c](const uint32_t* v) { return c.is(v[0] & 7, v[1] & 7) ? 111u : 222u; }, [&](Asm& s) {  // if and else
      s.group({{false, AND_INT, 1, 0, R(1, 0), L0}, {false, AND_INT, 1, 1, R(1, 1), L0}}, {7}); s.clause();
      when(s, c.op, R(1, 0), R(1, 1)); s.clause(9); s.step(JUMP_, 1);
      put(s, 111); s.clause(); s.step(ELSE_, 1);
      put(s, 222); s.clause(10);
    });
    add("a condition for single instructions", 'i', [&c](const uint32_t* v) { return c.is(v[0], v[1]) ? v[2] : v[3]; }, [&](Asm& s) {
      Op o{false, c.op, 0, 0, R(1, 0), R(1, 1), {}, false}; o.predicate = true; s.group({o});
      Op x{false, MOV, 3, 0, R(1, 2)}, y{false, MOV, 3, 0, R(1, 3)}; x.onlyIf = 3; y.onlyIf = 2; s.group({x}); s.group({y});
    });
  }
  static const Condition REAL_CONDITIONS[] = {{PRED_SETE, "PRED_SETE", [](uint32_t a, uint32_t b) { return F(a) == F(b); }}, {PRED_SETGT, "PRED_SETGT", [](uint32_t a, uint32_t b) { return F(a) > F(b); }},
    {PRED_SETGE, "PRED_SETGE", [](uint32_t a, uint32_t b) { return F(a) >= F(b); }}, {PRED_SETNE, "PRED_SETNE", [](uint32_t a, uint32_t b) { return F(a) != F(b); }}};
  for (const Condition& c : REAL_CONDITIONS) add(c.name, 'f', [&c](const uint32_t* v) { return c.is(v[0], v[1]) ? 111u : 222u; }, [&](Asm& s) {
    put(s, 222); s.clause(); s.step(PUSH_); when(s, c.op, R(1, 0), R(1, 1)); s.clause(); put(s, 111); s.clause(); s.step(POP_, 1); });
  add("if inside if, else after, pop twice", 'i', [](const uint32_t* v) { const uint32_t a = v[0] & 1, b = v[1] & 1; return a ? (b ? 1 : 2) + 100u : b ? 3u : 0u; }, [&](Asm& s) {
    s.group({{false, AND_INT, 1, 0, R(1, 0), L0}, {false, AND_INT, 1, 1, R(1, 1), L0}, {false, MOV, 3, 0, ZERO}}, {1}); s.clause();
    when(s, PRED_SETNE_INT, R(1, 0), ZERO); s.clause(9);
      when(s, PRED_SETNE_INT, R(1, 1), ZERO); s.clause(9);
        put(s, 101); s.clause(15);
        put(s, 102); s.clause(10);
      s.step(ELSE_, 1);
      when(s, PRED_SETNE_INT, R(1, 1), ZERO); s.clause(9);
        put(s, 3); s.clause(11);
  });
  auto turnsOf = [](uint32_t v) { return v & 15; };
  add("a loop that ends in a clause", 'i', [=](const uint32_t* v) { uint32_t r = 5, n = turnsOf(v[0]); while (n != 0) { r = r * 3 + n; n--; } return r; }, [&](Asm& s) {
    s.group({{false, AND_INT, 1, 0, R(1, 0), L0}, {false, MOV, 3, 0, L1}}, {15, 5}); s.clause();
    s.step(LOOP_);
    when(s, PRED_SETNE_INT, R(1, 0), ZERO); s.clause(14);
    s.group({{false, MULLO_INT, 3, 0, R(3, 0), L0}}, {3}); s.group({{false, ADD_INT, 3, 0, R(3, 0), R(1, 0)}, {false, SUB_INT, 1, 3, R(1, 0), {250}}}); s.group({{false, MOV, 1, 0, R(1, 3)}}); s.clause();
    s.step(LOOP_END_);
  });
  add("a loop inside if, with continue and break", 'i', [=](const uint32_t* v) {
    if (!(v[1] & 1)) return 77u;
    uint32_t r = 0, n = 0;
    for (;;) { n++; if (n > turnsOf(v[0])) break; if (!(n & 1)) continue; r = r * 5 + n; if (r > 1000) break; }
    return r + 1;
  }, [&](Asm& s) {
    s.group({{false, AND_INT, 1, 0, R(1, 0), L0}, {false, AND_INT, 1, 1, R(1, 1), {250}}, {false, MOV, 4, 2, ZERO}, {false, MOV, 4, 3, ZERO}}, {15}); s.clause();
    when(s, PRED_SETNE_INT, R(1, 1), ZERO); s.clause(9);
      s.step(LOOP_);
        s.group({{false, ADD_INT, 4, 2, R(4, 2), {250}}}); when(s, PRED_SETGT_INT, R(4, 2), R(1, 0)); s.clause(9);
          s.step(BREAK_); s.step(POP_, 1);
        s.group({{false, AND_INT, 4, 0, R(4, 2), {250}}}); when(s, PRED_SETNE_INT, R(4, 0), ZERO); s.clause(13);
        s.group({{false, MULLO_INT, 4, 3, R(4, 3), L0}}, {5}); s.group({{false, ADD_INT, 4, 3, R(4, 3), R(4, 2)}}); when(s, PRED_SETGT_INT, R(4, 3), L0); s.code.push_back(1000); s.code.push_back(0); s.clause(9);
          s.step(BREAK_); s.step(POP_, 1);
      s.step(LOOP_END_);
      s.group({{false, ADD_INT, 3, 0, R(4, 3), {250}}}); s.clause();
    s.step(ELSE_, 1);
      put(s, 77); s.clause(10);
  });
  add("registers chosen by a number", 'i', [](const uint32_t* v) { uint32_t r[4] = {v[4], v[5], v[6], v[7]}; r[v[0] & 3] = 99; return r[v[1] & 3] ^ r[2]; }, [&](Asm& s) {
    for (uint32_t c = 0; c < 4; c++) s.group({{false, MOV, 5 + c, 0, R(2, c)}});
    s.group({{false, AND_INT, 1, 0, R(1, 0), L0}, {false, AND_INT, 1, 1, R(1, 1), L0}}, {3});
    s.group({{false, MOVA_INT, 0, 0, R(1, 0), {}, {}, false}}); Op w{false, MOV, 5, 0, L0}; w.relative = true; s.group({w}, {99});
    s.group({{false, MOVA_INT, 0, 0, R(1, 1), {}, {}, false}}); s.group({{false, MOV, 4, 0, {5, 0, false, false, true}}}); s.group({{false, XOR_INT, 3, 0, R(4, 0), R(7, 0)}});
  });
  add("a group sees the values from before it", 'i', [](const uint32_t* v) { return v[1] - v[0]; }, [&](Asm& s) { s.group({{false, MOV, 1, 0, R(1, 1)}, {false, MOV, 1, 1, R(1, 0)}}); s.group({{false, SUB_INT, 3, 0, R(1, 0), R(1, 1)}}); });
  struct KillRule { uint32_t op; const char* name; char kind; bool (*is)(uint32_t, uint32_t); };
  static const KillRule KILLS[] = {{KILLE, "KILLE", 'f', [](uint32_t a, uint32_t b) { return F(a) == F(b); }}, {KILLGT, "KILLGT", 'f', [](uint32_t a, uint32_t b) { return F(a) > F(b); }}, {KILLGE, "KILLGE", 'f', [](uint32_t a, uint32_t b) { return F(a) >= F(b); }},
    {KILLNE, "KILLNE", 'f', [](uint32_t a, uint32_t b) { return F(a) != F(b); }}, {KILLE_INT, "KILLE_INT", 'i', [](uint32_t a, uint32_t b) { return a == b; }}, {KILLGT_INT, "KILLGT_INT", 'i', [](uint32_t a, uint32_t b) { return int32_t(a) > int32_t(b); }},
    {KILLGE_INT, "KILLGE_INT", 'i', [](uint32_t a, uint32_t b) { return int32_t(a) >= int32_t(b); }}, {KILLNE_INT, "KILLNE_INT", 'i', [](uint32_t a, uint32_t b) { return a != b; }}, {KILLGT_UINT, "KILLGT_UINT", 'i', [](uint32_t a, uint32_t b) { return a > b; }}, {KILLGE_UINT, "KILLGE_UINT", 'i', [](uint32_t a, uint32_t b) { return a >= b; }}};
  for (const KillRule& k : KILLS) add(k.name, k.kind, [&k](const uint32_t* v) { return k.is(v[0], v[1]) ? 0u : 333u; }, [&](Asm& s) { s.group({{false, k.op, 0, 0, R(1, 0), R(1, 1), {}, false}}); put(s, 333); });

  // The programs that LLVM made
  struct Program { const char* name; const uint32_t* words; size_t count; float close; uint32_t (*right)(const float*, const float*, const float*); };
#define X(n, close) {#n, SHADER_##n, std::size(SHADER_##n), close, [](const float* i, const float* u, const float* v) -> uint32_t { const auto r = n(i[0], i[1], i[2], i[3], i[4], i[5], i[6], i[7], u, v); uint32_t b; memcpy(&b, &r, 4); return b; }},
  static const Program PROGRAMS[] = {CASES(X)};
#undef X

  Stage stage(uint32_t(rows.size() + std::size(PROGRAMS)));
  if (std::string e = stage.begin(strict); !e.empty()) { printf("FAILED: %s\n", e.c_str()); exit(1); }
  const std::vector<std::array<float, 8>> one(1);
  stage.set(SPI_PS_IN_CONTROL_0, {1 | 1 << 8});  // R0: the place of the point
  for (uint32_t y = 0; y < rows.size(); y++) {
    stage.set(PIXEL_CONSTANTS_START, std::vector<uint32_t>(rows[y].in.all.begin(), rows[y].in.all.end()));
    stage.now = rows[y].name;
    stage.row(y, rows[y].s.finish(), one, 128);
  }
  stage.set(SPI_PS_IN_CONTROL_0, {2});
  std::vector<float> u(256), v(256);
  for (float& f : u) f = float(int(random() % 401) - 200) / 64;
  for (float& f : v) f = float(int(random() % 401) - 200) / 64;
  stage.set(PIXEL_BLOCKS, {stage.place(u.data(), 1024), 1023}); stage.set(PIXEL_BLOCKS + 7, {stage.place(v.data(), 1024), 1023});
  std::vector<std::vector<std::array<float, 8>>> inputs;
  for (uint32_t n = 0; n < std::size(PROGRAMS); n++) {
    std::vector<std::array<float, 8>> in(WIDTH);
    for (auto& i : in) for (float& f : i) f = float(int(random() % 2001) - 1000) / 64;
    inputs.push_back(in);
    stage.now = PROGRAMS[n].name;
    stage.row(uint32_t(rows.size()) + n, std::vector<uint32_t>(PROGRAMS[n].words, PROGRAMS[n].words + PROGRAMS[n].count), in);
  }
  const std::vector<uint8_t> seen = stage.look();
  auto at = [&](uint32_t x, uint32_t y) { uint32_t b; memcpy(&b, &seen[4 * (size_t(y) * WIDTH + x)], 4); return b; };
  for (uint32_t y = 0; y < rows.size(); y++) for (int x = 0; x < 128; x++) rows[y].check(rows[y].in.at(x), at(x, y));
  for (uint32_t n = 0; n < std::size(PROGRAMS); n++) for (uint32_t x = 0; x < WIDTH; x++) {
    const Program& p = PROGRAMS[n];
    const uint32_t right = p.right(inputs[n][x].data(), u.data(), v.data()), got = at(x, uint32_t(rows.size()) + n);
    judge(p.name, got, right, same(got, right, p.close ? 'f' : 'i', p.close, 1), false, reinterpret_cast<const uint32_t*>(inputs[n][x].data()));
  }
  printf("%s\n", stage.chip->about().c_str());
  int odd = 0;
  for (const auto& [name, o] : strangeWrong) odd += o.count;
  if (odd) printf("note: %d answers with endless numbers or \"not a number\" differ from the console\n", odd);
  for (const auto& [name, o] : strangeWrong) printf("  %d x %s\n", o.count, o.example.c_str());
  printf("%zu calculations in %zu forms with 128 sets of numbers each, and %zu programs made by LLVM with %u each: %d answers, %d wrong\n", all.size() + 5 + std::size(CONDITIONS) + std::size(REAL_CONDITIONS) + std::size(KILLS), rows.size(), std::size(PROGRAMS), WIDTH, g_checks, g_failed);
  exit(g_failed ? 1 : 0);
}

// --- damaged shaders --------------------------------------------------------------------------------
static int damaged(const char* checker) {
  std::mt19937 random(5);
  int refused = 0, accepted = 0, judged = 0;
#define X(n, close) {SHADER_##n, SHADER_##n + std::size(SHADER_##n)},
  const std::vector<std::vector<uint32_t>> all{CASES(X)};
#undef X
  auto valid = [&](const Shader& s) {
    if (!checker || judged >= 200) return;
    judged++;
    char name[] = "/tmp/shaderXXXXXX";
    const int f = mkstemp(name);
    CHECK(write(f, s.code.data(), 4 * s.code.size()) == ssize_t(4 * s.code.size()));
    close(f);
    CHECK_EQ(system((std::string(checker) + " --target-env vulkan1.3 " + name).c_str()), 0);
    unlink(name);
  };
  for (int n = 0; n < 30000; n++) {
    std::vector<uint32_t> w = all[random() % all.size()];
    if (n >= int(all.size())) {
      for (uint32_t k = 0, many = 1 + random() % 4; k < many; k++) { uint32_t& x = w[random() % (random() % 2 ? w.size() : std::min<size_t>(w.size(), 24))]; if (random() % 4) x ^= 1u << random() % 32; else x = uint32_t(random()); }
      if (random() % 8 == 0) w.resize(random() % (w.size() + 1));
    } else w = all[n];
    PixelState p;
    p.inputs = 2; p.input[0].from = 0; p.input[1].from = random() % 3 ? 1 : random() % 2 ? uint8_t(PixelInput::Position) : uint8_t(PixelInput::Nothing); p.input[1].flat = random() % 2;
    p.alphaTest = random() % 8; p.face = random() % 3;
    VertexState v;
    for (VertexInput& i : v.inputs) if (random() % 4 == 0) { static const uint8_t KINDS[] = {1, 2, 3, 4, 5, 17, 18, 19, 20, 21, PACKED_SIGNED_ONE}; i.kind = KINDS[random() % std::size(KINDS)]; for (uint8_t& o : i.order) o = random() % 8; }
    Shader s;
    const bool vertex = n % 5 == 4;
    if (vertex && w.size() > 8) for (size_t k = 0; k + 1 < std::min<size_t>(w.size(), 40); k += 2) if ((w[k + 1] >> 23 & 0x7F) == 0x27 || (w[k + 1] >> 23 & 0x7F) == 0x28) { w[k] = (w[k] & ~0x7FFFu) | 60 | 1 << 13; break; }  // a position instead of a color
    const std::string e = vertex ? translateVertexShader(reinterpret_cast<const uint8_t*>(w.data()), 4 * w.size(), v, s) : translatePixelShader(reinterpret_cast<const uint8_t*>(w.data()), 4 * w.size(), p, s);
    if (n < int(all.size()) && !vertex) CHECK(e.empty());
    if (!e.empty()) refused++; else { accepted++; valid(s); }
  }
  CHECK(refused > 1000 && accepted > 1000);
  printf("%d refused, %d still valid, %d of them seen by Khronos' checker\n", refused, accepted, judged);
  return done("damaged shaders");
}

int main(int argc, char** argv) {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "draw") drawAll(argc > 2);
  if (what == "damaged") return damaged(argc > 2 ? argv[2] : nullptr);
  return 2;
}
