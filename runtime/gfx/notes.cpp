#include "notes.h"
#include <cstdio>
#include <memory>

namespace rocsu::gfx {

uint64_t fingerprint(const void* data, size_t size) {
  const auto* p = static_cast<const uint8_t*>(data);
  uint64_t h = size * 0x9E3779B97F4A7C15ull + 1;
  for (; size >= 8; p += 8, size -= 8) { uint64_t w; memcpy(&w, p, 8); h = (h ^ w) * 0xFF51AFD7ED558CCDull; h ^= h >> 32; }
  uint64_t w = 0;
  if (size) memcpy(&w, p, size);
  h = (h ^ w) * 0xC4CEB9FE1A85EC53ull;
  return h ^ h >> 33;
}

namespace {
struct Head { uint64_t size, print; };
// CMake makes this from the source files, so a RocsU that translates or prepares in another way never uses old pieces.
constexpr char VERSION[] = "ROCSUNOTES " ROCSU_PICTURES_VERSION;
constexpr uint64_t MOST = 256 << 20;
}  // namespace

std::vector<std::string> Notes::open(const std::string& path) {
  std::lock_guard hold(lock_);
  path_ = path;
  const std::string trying = path + ".trying";
  std::vector<std::string> all;
  remove(trying.c_str());  // still there: the last run did not survive it
  if (rename(path.c_str(), trying.c_str())) return all;
  std::unique_ptr<FILE, int (*)(FILE*)> f(fopen(trying.c_str(), "rb"), fclose);
  char version[sizeof VERSION];
  if (!f || fread(version, sizeof version, 1, f.get()) != 1 || memcmp(version, VERSION, sizeof version)) return all;
  good_ = sizeof version;
  Head h;
  while (fread(&h, sizeof h, 1, f.get()) == 1 && h.size && h.size < MOST && good_ + h.size < MOST) {
    std::string piece(size_t(h.size), 0);
    if (fread(piece.data(), 1, piece.size(), f.get()) != piece.size() || fingerprint(piece.data(), piece.size()) != h.print) break;
    good_ += sizeof h + piece.size();
    all.push_back(std::move(piece));
  }
  return all;
}

void Notes::trust() {
  std::lock_guard hold(lock_);
  if (trusted_ || path_.empty()) return;
  trusted_ = true;
  const std::string trying = path_ + ".trying";
  if (!good_ || rename(trying.c_str(), path_.c_str())) remove(trying.c_str()), good_ = 0;
}

void Notes::add(std::string piece) {
  std::lock_guard hold(lock_);
  if (path_.empty() || piece.empty()) return;
  const Head h{piece.size(), fingerprint(piece.data(), piece.size())};
  news_.append(reinterpret_cast<const char*>(&h), sizeof h);
  news_ += piece;
}

void Notes::write() {
  std::lock_guard hold(lock_);
  if (!trusted_ || news_.empty() || good_ + news_.size() > MOST) return;
  std::unique_ptr<FILE, int (*)(FILE*)> f(fopen(path_.c_str(), good_ ? "r+b" : "wb"), fclose);
  if (!f) return;
  if (!good_) { if (fwrite(VERSION, sizeof VERSION, 1, f.get()) != 1) return; good_ = sizeof VERSION; }
  if (fseek(f.get(), long(good_), SEEK_SET)) return;  // behind the last good piece
  if (fwrite(news_.data(), 1, news_.size(), f.get()) != news_.size() || fflush(f.get())) return;  // no room: the next time, over the half piece
  good_ += news_.size();
  news_.clear();
}

}  // namespace rocsu::gfx
