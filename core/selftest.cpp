#include "selftest.h"
#include <vector>
#include "translator/run.h"

namespace rocsu {
std::string selfTest() {
  const uint32_t code[] = {
      0x38600000,  // li r3, 0
      0x38800064,  // li r4, 100
      0x7C8903A6,  // mtctr r4
      0x7C632214,  // add r3, r3, r4
      0x3884FFFF,  // addi r4, r4, -1
      0x4200FFF8,  // bdnz to the add
      0x4E800020,  // blr
  };
  const uint32_t base = 0x1000, back = 0xFFFFFF00;
  std::vector<uint8_t> mem(0x2000);
  for (uint32_t i = 0; i < 7; i++) wr32(mem.data(), base + 4 * i, code[i]);
  Program p;
  if (std::string e = p.load(translate(mem.data(), base, sizeof code)); !e.empty()) return e;
  State s{};
  s.mem = mem.data();
  s.pc = base;
  s.lr = back;
  p.attach(s);
  Stop r = p.run(s);
  if (r == Stop::Jump && s.pc == back && s.gpr[3] == 5050 && s.slowCount == 0) return "";
  return "wrong answer: " + std::to_string(s.gpr[3]) + " (expected 5050), stop reason " + std::to_string(uint32_t(r));
}
}  // namespace rocsu
