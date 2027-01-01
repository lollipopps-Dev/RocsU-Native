// test_wua good.wua original-folder scratch.wua
// Every file must come out as it went in. Then damaged copies: each must be read or refused, never a crash or a hang.
#include <thread>
#include <cctype>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include "../core/loader/wua.h"
#include "../core/loader/zstd.h"
#include "check.h"
using namespace rocsu;
namespace fs = std::filesystem;
static std::vector<uint8_t> bytes(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

static int compare(Wua& w, const Wua::Entry& folder, const fs::path& at) {
  int files = 0;
  for (const Wua::Entry& e : w.list(folder)) {
    std::string other = e.name;  // the same by its name, in large letters
    for (char& c : other) c = char(toupper(uint8_t(c)));
    Wua::Entry found = folder;
    if (!w.inside(found, other) || found.name != e.name || found.isFile != e.isFile || found.first != e.first || found.size != e.size) { printf("not found: %s\n", e.name.c_str()); CHECK(false); }
    if (!e.isFile) { files += compare(w, e, at / e.name); continue; }
    std::vector<uint8_t> got;
    CHECK(w.read(e, got).empty());
    CHECK(fs::exists(at / e.name));
    if (got != bytes(at / e.name)) { printf("different: %s\n", e.name.c_str()); CHECK(false); }
    files++;
  }
  return files;
}

int main(int argc, char** argv) {
  if (argc != 4) return 2;
  size_t want = 0;
  for (auto& e : fs::recursive_directory_iterator(argv[2])) want += e.is_regular_file();
  {
    Wua w;
    CHECK(w.open(argv[1]).empty());
    CHECK_EQ(size_t(compare(w, w.root(), argv[2])), want); CHECK(want > 150);
    Wua::Entry none = w.root();
    CHECK(!w.inside(none, "no such thing")); CHECK_EQ(none.first, w.root().first);
  }
  {  // the three cores of the console read at the same time
    Wua w;
    CHECK(w.open(argv[1]).empty());
    std::atomic<size_t> right{0};
    std::vector<std::thread> all;
    for (int n = 0; n < 4; n++) all.emplace_back([&] { right += size_t(compare(w, w.root(), argv[2])); });
    for (std::thread& t : all) t.join();
    CHECK_EQ(right.load(), 4 * want);
  }
  WuaGame g;
  CHECK(readWuaGame(argv[1], g).empty());
  CHECK(g.isUpdate); CHECK(g.programName == "Game.RPX"); CHECK(g.program == bytes(fs::path(argv[2]) / g.folder / "code/Game.RPX"));
  CHECK(std::string(g.meta.begin(), g.meta.end()).find("Update") != std::string::npos);
  CHECK_EQ(g.icon.size(), 5u); CHECK_EQ(g.banner.size(), 7u);

  const std::vector<uint8_t> good = bytes(argv[1]);
  std::mt19937 rng(3);
  int refused = 0;
  for (int k = 0; k < 300; k++) {
    std::vector<uint8_t> bad = good;
    if (k % 6 == 0) bad.resize(rng() % bad.size());
    const size_t tail = std::min<size_t>(bad.size(), 20000);  // tables and footer
    for (int h = 0; h < 6 && !bad.empty(); h++) bad[k % 2 ? rng() % bad.size() : bad.size() - 1 - rng() % tail] = uint8_t(rng());
    { std::ofstream f(argv[3], std::ios::binary); f.write(reinterpret_cast<char*>(bad.data()), long(bad.size())); }
    WuaGame b;
    refused += !readWuaGame(argv[3], b).empty();
  }
  printf("%d of 300 damaged files refused\n", refused);
  CHECK(refused > 40);  // the rest hit content we do not read when opening a game

  // Damage inside the packed blocks themselves.
  std::vector<uint8_t> out(65536);
  int blocks = 0, stillFine = 0;
  for (size_t at = 0; at + 4 < good.size(); at++) {
    if (good[at] != 0x28 || good[at + 1] != 0xB5 || good[at + 2] != 0x2F || good[at + 3] != 0xFD) continue;
    blocks++;
    for (int k = 0; k < 150; k++) {
      const size_t size = std::min<size_t>(good.size() - at, 65536);
      std::vector<uint8_t> bad(good.begin() + long(at), good.begin() + long(at + size));
      for (int h = 0; h < 2; h++) bad[4 + rng() % std::min<size_t>(size - 4, k % 2 ? 60 : 4000)] = uint8_t(rng());
      if (k % 9 == 0) bad.resize(4 + rng() % (size - 4));
      stillFine += unzstd(bad.data(), bad.size(), out.data(), out.size());
    }
  }
  printf("%d blocks damaged 150 times each; %d still unpacked\n", blocks, stillFine);
  CHECK(blocks > 20);
  return done("test_wua");
}
