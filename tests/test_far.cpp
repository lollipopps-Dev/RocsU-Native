// A jump over code that becomes much larger than usual. The first guess, that a simple jump will reach, is wrong, and the translator must notice it.
// Only on a PC: this is a lot of code.
#include <random>
#include <vector>
#include "../core/translator/translate.h"
#include "check.h"
using namespace rocsu;

int main() {
  std::mt19937 random(1);
  std::vector<uint8_t> mem;
  const auto add = [&](uint32_t w) { for (int shift = 24; shift >= 0; shift -= 8) mem.push_back(uint8_t(w >> shift)); };
  constexpr uint32_t COUNT = 230000;
  add(0x48000000 | 4 * (COUNT + 1));  // b
  for (uint32_t k = 0; k < COUNT; k++) add(0x1000003A | (random() & 0x03FFFFC0));  // ps_madd
  add(0x4E800020);
  const Translation t = translate(mem.data(), 0, uint32_t(mem.size()));
  printf("%s%zu bytes, %u relays\n", t.error.c_str(), t.code.size(), t.relays);
  CHECK(t.error.empty()); CHECK(t.code.size() > 128u << 20); CHECK(t.relays > 0);
  return done("test_far");
}
