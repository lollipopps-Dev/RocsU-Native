// The layout was learned from ZArchive's headers (Exzap, MIT-0). Numbers are big-endian.
#include "wua.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "zstd.h"

namespace rocsu {
namespace {
constexpr uint32_t BLOCK = 65536, FOOTER = 144, RECORD = 40;
uint64_t be(const uint8_t* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | *p++; return v; }
std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
bool isRpx(const std::string& n) { return n.size() > 4 && lower(n.substr(n.size() - 4)) == ".rpx"; }
}

bool Wua::at(uint64_t offset, void* to, size_t n) { return !fseeko(file, off_t(offset), SEEK_SET) && fread(to, 1, n, file) == n; }

std::string Wua::open(const char* path) {
  file = fopen(path, "rb");
  if (!file) return "cannot read the .wua file";
  if (fseeko(file, 0, SEEK_END)) return "cannot read the .wua file";
  const uint64_t size = uint64_t(ftello(file));
  uint8_t f[FOOTER];
  if (size < FOOTER || !at(size - FOOTER, f, FOOTER) || be(f + 140, 4) != 0x169f52d6 || be(f + 136, 4) != 0x61bf3a01) return "this is not a .wua file, or it is not complete";
  if (be(f + 128, 8) != size) return "the .wua file is not complete";
  auto part = [&](int n, uint64_t& offset, uint64_t& length) { offset = be(f + 16 * n, 8); length = be(f + 16 * n + 8, 8); return offset <= size && length <= size - offset; };
  auto load = [&](int n, std::vector<uint8_t>& to) {
    uint64_t offset, length;
    if (!part(n, offset, length) || length > (64u << 20)) return false;
    to.resize(size_t(length));
    return at(offset, to.data(), to.size());
  };
  if (!part(0, dataAt, dataSize) || !load(1, records) || !load(2, names) || !load(3, tree) || tree.size() < 16 || entry(0).isFile) return "the .wua file is damaged";
  return "";
}

Wua::Entry Wua::entry(uint32_t n) const {
  const uint8_t* p = tree.data() + size_t(n) * 16;
  Entry e{};
  const uint32_t head = uint32_t(be(p, 4));
  e.isFile = head >> 31;
  size_t at = head & 0x7FFFFFFF;
  if (at < names.size()) {
    size_t length = names[at++];
    if (length & 128) length = at < names.size() ? (length & 127) | size_t(names[at++]) << 7 : 0;
    if (length <= names.size() - at) e.name.assign(reinterpret_cast<const char*>(names.data()) + at, length);
  }
  if (e.isFile) { e.offset = be(p + 4, 4) | be(p + 14, 2) << 32; e.size = be(p + 8, 4) | be(p + 12, 2) << 32; }
  else { e.first = uint32_t(be(p + 4, 4)); e.count = uint32_t(be(p + 8, 4)); }
  return e;
}

std::vector<Wua::Entry> Wua::list(const Entry& folder) const {
  std::vector<Entry> out;
  const uint64_t total = tree.size() / 16;
  if (folder.isFile) return out;
  for (uint64_t n = folder.first; n < std::min(total, uint64_t(folder.first) + folder.count); n++) out.push_back(entry(uint32_t(n)));
  return out;
}

const Wua::Entry* Wua::find(std::vector<Entry>& in, const std::string& name) const {
  for (Entry& e : in) if (lower(e.name) == lower(name)) return &e;
  return nullptr;
}

bool Wua::inside(Entry& at, const std::string& name) {
  if (at.isFile || !at.count) return false;
  std::lock_guard hold(indexLock);
  const auto [index, fresh] = indexes.try_emplace(at.first);
  if (fresh) {
    const std::vector<Entry> all = list(at);
    for (size_t n = 0; n < all.size(); n++) index->second.try_emplace(lower(all[n].name), at.first + uint32_t(n));  // the first one counts
  }
  const auto found = index->second.find(lower(name));
  if (found == index->second.end()) return false;
  at = entry(found->second);
  return true;
}

const uint8_t* Wua::block(uint64_t n) {
  if (recent.empty()) recent.resize(32);  // 2 MB
  Block& b = recent[n % recent.size()];
  if (b.number == n) return b.data.data();
  const uint64_t record = n / 16;
  if (record >= records.size() / RECORD) return nullptr;
  const uint8_t* r = records.data() + record * RECORD;
  uint64_t offset = be(r, 8);
  for (uint64_t i = 0; i < n % 16; i++) offset += be(r + 8 + 2 * i, 2) + 1;
  const uint32_t size = uint32_t(be(r + 8 + 2 * (n % 16), 2)) + 1;
  std::vector<uint8_t> packed(size);
  if (offset > dataSize || size > dataSize - offset || !at(dataAt + offset, packed.data(), size)) return nullptr;
  b.number = ~0ull;
  if (size == BLOCK) b.data = std::move(packed);  // stored as it is
  else {
    b.data.resize(BLOCK);
    if (!unzstd(packed.data(), size, b.data.data(), BLOCK)) return nullptr;
  }
  b.number = n;
  return b.data.data();
}

bool Wua::read(const Entry& e, uint64_t from, uint8_t* to, size_t n) {
  if (!e.isFile || from > e.size || n > e.size - from) return false;
  std::unique_lock hold(lock, std::defer_lock);
  for (uint64_t pos = e.offset + from, end = pos + n; pos < end; ) {
    hold.lock();  // for one block only: a small read does not wait for a large one
    const uint8_t* b = block(pos / BLOCK);
    if (!b) return false;
    const uint64_t take = std::min<uint64_t>(BLOCK - pos % BLOCK, end - pos);
    memcpy(to, b + pos % BLOCK, size_t(take));
    hold.unlock();
    to += take;
    pos += take;
  }
  return true;
}

std::string Wua::read(const Entry& e, std::vector<uint8_t>& out) {
  out.clear();
  if (!e.isFile || e.size > (512u << 20)) return "the .wua file is damaged";
  for (uint64_t pos = 0; pos < e.size; ) {  // step by step: a damaged size must not take all memory
    const size_t n = size_t(std::min<uint64_t>(1 << 20, e.size - pos));
    out.resize(out.size() + n);
    if (!read(e, pos, out.data() + pos, n)) { out.clear(); return "the .wua file is damaged"; }
    pos += n;
  }
  return "";
}

// Folders are called like 0005000012345678_v16. 0005000E is an update, 0005000C is extra content.
static long rankOf(const std::string& id) {
  const size_t v = id.find("_v");
  return (id.rfind("0005000e", 0) == 0 ? 1000000 : 0) + (v == std::string::npos ? 0 : std::min(999999l, std::max(0l, strtol(id.c_str() + v + 2, nullptr, 10))));
}
std::vector<Wua::Entry> Wua::gameFolders() const {
  std::vector<Entry> out;
  for (const Entry& title : list(root())) if (!title.isFile && lower(title.name).rfind("0005000c", 0) != 0) out.push_back(title);
  std::stable_sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return rankOf(lower(a.name)) > rankOf(lower(b.name)); });
  return out;
}

std::string readWuaGame(const char* path, WuaGame& out) {
  Wua w;
  if (std::string e = w.open(path); !e.empty()) return e;
  Wua::Entry program{}, meta{}, icon{}, banner{};
  std::string gameId;
  long best = -1;
  for (const Wua::Entry& title : w.list(w.root())) {
    const std::string id = lower(title.name);
    if (title.isFile || id.rfind("0005000c", 0) == 0) continue;
    std::vector<Wua::Entry> parts = w.list(title);
    const Wua::Entry* code = w.find(parts, "code");
    if (!code) continue;
    const std::vector<Wua::Entry> files = w.list(*code);
    const auto rpx = std::find_if(files.begin(), files.end(), [](const Wua::Entry& f) { return f.isFile && isRpx(f.name); });
    if (rpx == files.end()) continue;
    if (std::count_if(files.begin(), files.end(), [](const Wua::Entry& f) { return f.isFile && isRpx(f.name); }) > 1) return "the code folder has more than one .rpx program";
    const std::string game = id.size() >= 16 ? id.substr(8, 8) : id;
    if (!gameId.empty() && game != gameId) return "this .wua file holds more than one game";
    gameId = game;
    const bool update = id.rfind("0005000e", 0) == 0;
    const long rank = rankOf(id);
    if (rank <= best) continue;
    best = rank;
    program = *rpx;
    out.folder = title.name;
    out.programName = rpx->name;
    out.isUpdate = update;
    if (const Wua::Entry* m = w.find(parts, "meta")) {
      std::vector<Wua::Entry> in = w.list(*m);
      if (const Wua::Entry* x = w.find(in, "meta.xml")) meta = *x;
      if (const Wua::Entry* x = w.find(in, "iconTex.tga")) icon = *x;
      if (const Wua::Entry* x = w.find(in, "bootTvTex.tga")) banner = *x;
    }
  }
  if (best < 0) return "there is no game program in this .wua file";
  if (std::string e = w.read(program, out.program); !e.empty()) return e;
  // Only for show: a game without them, or with damaged ones, still opens.
  auto extra = [&](const Wua::Entry& e, std::vector<uint8_t>& to, uint64_t most) { if (!e.isFile || e.size > most || !w.read(e, to).empty()) to.clear(); };
  extra(meta, out.meta, 1000000);
  extra(icon, out.icon, 8000000);
  extra(banner, out.banner, 8000000);
  return "";
}
}  // namespace rocsu
