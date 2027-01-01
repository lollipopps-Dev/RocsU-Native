// 20,000 damaged copies of two good RPX files, one of them with thread-local variables: each must be read, or refused with a message. Never a crash or a hang.
#include <cstring>
#include <random>
#include <vector>
#include "../core/loader/report.h"
#include "../core/loader/rpx.h"
#include "../core/ppc/interpreter.h"
#include "check.h"
using namespace rocsu;

static std::vector<uint8_t> file(const char* name) {
  std::vector<uint8_t> b(1 << 20);
  FILE* f = fopen(name, "rb");
  if (!f) exit(2);
  b.resize(fread(b.data(), 1, b.size(), f));
  fclose(f);
  return b;
}

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  std::vector<uint8_t> good = file(argv[1]);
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
  // Calls to a system function from a very large program: near ones by distance, far ones absolute. Both must arrive.
  for (uint32_t at : {0x02000000u, 0x02FFFFFCu, 0x03000010u, 0x03000014u, 0x03E00000u}) {
    Rpx big;
    Section code;
    code.type = SHT_PROGBITS; code.flags = SHF_ALLOC | SHF_EXEC; code.addr = at; code.size = 4; code.data = {0x48, 0, 0, 1};  // bl
    big.sections = {code};
    big.relocs = {{10, at, IMPORT_BASE + 16}};
    CHECK(big.load(mem).empty());
    State s{};
    s.mem = mem; s.pc = at;
    step(s, rd32(mem, at));
    CHECK_EQ(s.pc, IMPORT_BASE + 16); CHECK_EQ(s.lr, at + 4);
    big.relocs = {{10, at, at + 0x04000000}};
    CHECK(!big.load(mem).empty());  // out of reach for both kinds: refused, never wrong
  }
  CHECK(!readRpx({}, r).empty());
  // Thread-local variables: which program, and how far from the beginning. See tests/homebrew/tls.c.
  const std::vector<uint8_t> other = file(argv[2]);
  CHECK(readRpx(other, r).empty()); CHECK(r.load(mem).empty()); CHECK_EQ(r.tlsSize, 56u); CHECK_EQ(r.tlsAlign, 32u); CHECK_EQ(rd32(mem, r.tlsStart), 0x12345678u);
  std::vector<uint32_t> found;
  for (auto& x : r.relocs) if (x.type == R_DTPMOD32 || x.type == R_DTPREL32) found.push_back(rd32(mem, x.offset));
  CHECK((found == std::vector<uint32_t>{TLS_MODULE, 0, TLS_MODULE, 12, TLS_MODULE, 52}));
  std::mt19937 rng(7);
  int refused = 0, accepted = 0;
  for (int k = 0; k < 20000; k++) {
    std::vector<uint8_t> bad = k % 4 < 2 ? good : other;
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
    if (total < (16u << 20)) { if (r.load(mem).empty()) inspect(r, mem, [](const Import&) { return false; }).text(); madvise(mem, (1ull << 32) + 65536, MADV_DONTNEED); }
  }
  printf("%d refused, %d read\n", refused, accepted);
  CHECK_EQ(refused + accepted, 20000); CHECK(refused > 1000);
  return done("test_loader");
}
