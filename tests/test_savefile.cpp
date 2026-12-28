// Saved builds: damage, a different game, and an old version must all be refused.
#include <cstring>
#include "../core/translator/sha256.h"
#include "../core/translator/translate.h"
#include "check.h"
using namespace rocsu;
int main() {
  uint8_t h[32];
  sha256("abc", 3, h); CHECK(!memcmp(h, "\xba\x78\x16\xbf\x8f\x01\xcf\xea\x41\x41\x40\xde\x5d\xae\x22\x23\xb0\x03\x61\xa3\x96\x17\x7a\x9c\xb4\x10\xff\x61\xf2\x00\x15\xad", 32));
  sha256("", 0, h); CHECK(!memcmp(h, "\xe3\xb0\xc4\x42\x98\xfc\x1c\x14\x9a\xfb\xf4\xc8\x99\x6f\xb9\x24\x27\xae\x41\xe4\x64\x9b\x93\x4c\xa4\x95\x99\x1b\x78\x52\xb8\x55", 32));
  uint8_t* mem = guestMemory();
  const uint32_t words[] = {0xE0, 0x03, 0x38, 0x60, 0x00, 0x05, 0x4E, 0x80, 0x00, 0x20};
  for (int i = 0; i < 10; i++) mem[0x02000000 + i] = uint8_t(words[i]);
  Translation a = translate(mem, 0x02000000, 64), b = translate(mem, 0x02000000, 64), c;
  uint8_t game[32] = {1}, other[32] = {2};
  auto f = save(a, game);
  CHECK(f == save(b, game));  // same input, same file
  CHECK(restore(f, game, c).empty()); CHECK(c.code == a.code);
  CHECK(!restore(f, other, c).empty());
  for (size_t i = 0; i < f.size(); i++) { auto d = f; d[i] ^= 1; CHECK(!restore(d, game, c).empty()); }
  for (size_t n = 0; n < f.size(); n += 7) CHECK(!restore({f.begin(), f.begin() + long(n)}, game, c).empty());
  return done("test_savefile");
}
