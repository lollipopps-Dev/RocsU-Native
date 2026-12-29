// The saved build: a header, the jump table, the code. A hash over everything catches damage.
#include <cstring>
#include "sha256.h"
#include "translate.h"

namespace rocsu {
struct Header {
  char magic[8];  // "ROCSUBIN"
  uint32_t version, textBase, textSize, codeSize;
  uint8_t gameHash[32];
  uint8_t bodyHash[32];  // of the header with this field zeroed, the table and the code
};
static_assert(sizeof(Header) == SAVE_HEAD);

std::vector<uint8_t> save(const Translation& t, const uint8_t gameHash[32]) {
  Header h{{'R', 'O', 'C', 'S', 'U', 'B', 'I', 'N'}, TRANSLATOR_VERSION, t.textBase, t.textSize, uint32_t(t.code.size()), {}, {}};
  memcpy(h.gameHash, gameHash, 32);
  std::vector<uint8_t> f(sizeof h + t.jumpTable.size() * 4 + t.code.size());
  memcpy(f.data(), &h, sizeof h);
  memcpy(f.data() + sizeof h, t.jumpTable.data(), t.jumpTable.size() * 4);
  memcpy(f.data() + sizeof h + t.jumpTable.size() * 4, t.code.data(), t.code.size());
  uint8_t hash[32];
  sha256(f.data(), f.size(), hash);
  memcpy(f.data() + offsetof(Header, bodyHash), hash, 32);
  return f;
}

bool looksReady(const uint8_t head[SAVE_HEAD], uint64_t fileSize) {
  Header h;
  memcpy(&h, head, sizeof h);
  return !memcmp(h.magic, "ROCSUBIN", 8) && h.version == TRANSLATOR_VERSION && fileSize == sizeof h + uint64_t(h.textSize) + h.codeSize;
}

std::string restore(const std::vector<uint8_t>& file, const uint8_t gameHash[32], Translation& out) {
  Header h;
  if (file.size() < sizeof h) return "not a saved build";
  memcpy(&h, file.data(), sizeof h);
  if (memcmp(h.magic, "ROCSUBIN", 8)) return "not a saved build";
  if (h.version != TRANSLATOR_VERSION) return "made by another version of RocsU Native; build again";
  if (memcmp(h.gameHash, gameHash, 32)) return "made for another program; build again";
  if (h.textSize % 4 || file.size() != sizeof h + uint64_t(h.textSize) + h.codeSize) return "damaged build; build again";
  std::vector<uint8_t> copy = file;
  memset(copy.data() + offsetof(Header, bodyHash), 0, 32);
  uint8_t hash[32];
  sha256(copy.data(), copy.size(), hash);
  if (memcmp(hash, h.bodyHash, 32)) return "damaged build; build again";
  out = {};
  out.textBase = h.textBase; out.textSize = h.textSize;
  out.jumpTable.resize(h.textSize / 4);
  memcpy(out.jumpTable.data(), file.data() + sizeof h, h.textSize);
  out.code.assign(file.begin() + sizeof h + h.textSize, file.end());
  return "";
}
}  // namespace rocsu
