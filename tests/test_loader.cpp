// 10,000 damaged copies of a good RPX: each must be read, or refused with a message. Never a crash or a hang.
#include <cstring>
#include <random>
#include <vector>
#include "../core/loader/rpx.h"
#include "check.h"
using namespace rocsu;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  FILE* f = fopen(argv[1], "rb");
  if (!f) return 2;
  std::vector<uint8_t> good(1 << 20);
  good.resize(fread(good.data(), 1, good.size(), f));
  fclose(f);
  uint8_t* mem = guestMemory();
  Rpx r;
  CHECK(readRpx(good, r).empty()); CHECK(r.load(mem).empty()); CHECK_EQ(r.imports.size(), 1u);
  // The file is already linked for these addresses, so linking again may change only the calls to system functions.
  int compared = 0, highPlusOne = 0;
  for (auto& s : r.sections) {
    if (s.type != SHT_PROGBITS || !(s.flags & SHF_ALLOC)) continue;
    std::vector<uint8_t> want = s.data;
    for (auto& x : r.relocs) {
      if (x.offset < s.addr || x.offset >= s.addr + s.size) continue;
      compared++;
      if (x.type == 6 && (x.target & 0x8000)) highPlusOne++;
      if (x.target >= IMPORT_BASE && x.target < IMPORT_END) for (int k = 0; k < 4 && x.offset - s.addr + k < s.size; k++) want[x.offset - s.addr + k] = mem[x.offset + k];
    }
    CHECK(!memcmp(want.data(), mem + s.addr, want.size()));
  }
  CHECK(compared > 50); CHECK(highPlusOne > 0);
  CHECK(!readRpx({}, r).empty());
  std::mt19937 rng(7);
  int refused = 0, accepted = 0;
  for (int k = 0; k < 10000; k++) {
    std::vector<uint8_t> bad = good;
    if (k % 5 == 0) bad.resize(rng() % bad.size());                    // cut short
    int hits = 1 + rng() % 4;
    for (int h = 0; h < hits && !bad.empty(); h++) {
      size_t at = k % 2 ? rng() % bad.size() : rng() % std::min<size_t>(bad.size(), 64 + 13 * 40);  // often in the headers
      bad[at] = rng() % 3 ? uint8_t(rng()) : 0xFF;
    }
    std::string e = readRpx(bad, r);
    if (!e.empty()) { refused++; continue; }
    accepted++;
    uint64_t total = 0;
    for (auto& s : r.sections) if (s.flags & SHF_ALLOC) total += s.size;
    if (total < (16u << 20)) { r.load(mem); madvise(mem, (1ull << 32) + 65536, MADV_DONTNEED); }
  }
  printf("%d refused, %d read\n", refused, accepted);
  CHECK_EQ(refused + accepted, 10000); CHECK(refused > 1000);
  return done("test_loader");
}
