// The Wii U CPU's registers, as plain memory. Translated code reads and writes this directly.
#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace rocsu {

// Why running stopped.
enum class Stop : uint32_t {
  None = 0,     // keep going
  Jump,         // the next address is in `pc`, but there is no translated code for it
  Unknown,      // an instruction we do not support (see pc)
  Trap,         // the program asked to stop (tw/twi), or a system call
  Limit,        // the turn is over: too many instructions (interpreter) or jumps back (translated code). It can go on from pc
};

struct State {
  uint32_t gpr[32];
  uint64_t fpr[32][2];  // raw bits of doubles: [n][0] is ps0, [n][1] is ps1
  uint32_t cr;          // bit 31 is CR0's "less than"
  uint32_t lr, ctr;
  uint32_t xer;         // SO=bit 31, OV=bit 30, CA=bit 29, low 7 bits=byte count
  uint32_t fpscr;
  uint32_t gqr[8];      // number formats for psq_l / psq_st
  uint32_t pc;
  uint32_t reserveValid, reserveAddr, reserveValue;  // lwarx / stwcx.
  uint32_t coreId;
  uint64_t timeBase;
  // Used by translated code only:
  uint8_t* mem;               // start of the 4 GB guest address range
  const uint32_t* jumpTable;  // per instruction: code offset, or 0 when it cannot be entered
  const uint8_t* codeBase;
  uint32_t textBase, textSize;
  uint32_t (*slow)(State*, uint32_t insn);  // interpreter, for one instruction
  uint64_t slowCount;         // how often that happened
  uint32_t turnLength = 0;    // after this many jumps back, translated code stops with Limit, so that others get a turn. 0: 4 billion
  uint64_t (*clock)(const void*) = nullptr;  // where "read the time" gets it from; without it, from timeBase
  const void* clockOwner = nullptr;
};
static_assert(std::is_standard_layout_v<State>);

constexpr uint32_t XER_SO = 0x80000000, XER_OV = 0x40000000, XER_CA = 0x20000000;

// Guest memory is big-endian.
inline uint8_t rd8(const uint8_t* m, uint32_t a) { return m[a]; }
inline uint16_t rd16(const uint8_t* m, uint32_t a) { uint16_t v; __builtin_memcpy(&v, m + a, 2); return __builtin_bswap16(v); }
inline uint32_t rd32(const uint8_t* m, uint32_t a) { uint32_t v; __builtin_memcpy(&v, m + a, 4); return __builtin_bswap32(v); }
inline uint64_t rd64(const uint8_t* m, uint32_t a) { uint64_t v; __builtin_memcpy(&v, m + a, 8); return __builtin_bswap64(v); }
inline void wr8(uint8_t* m, uint32_t a, uint32_t v) { m[a] = uint8_t(v); }
inline void wr16(uint8_t* m, uint32_t a, uint32_t v) { uint16_t x = __builtin_bswap16(uint16_t(v)); __builtin_memcpy(m + a, &x, 2); }
inline void wr32(uint8_t* m, uint32_t a, uint32_t v) { v = __builtin_bswap32(v); __builtin_memcpy(m + a, &v, 4); }
inline void wr64(uint8_t* m, uint32_t a, uint64_t v) { v = __builtin_bswap64(v); __builtin_memcpy(m + a, &v, 8); }

}  // namespace rocsu
