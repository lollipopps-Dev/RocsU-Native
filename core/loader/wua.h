#pragma once
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <string>
#include <vector>

namespace rocsu {
// A .wua file: a decrypted dump packed into one file, the format Cemu makes. Nothing in it is encrypted.
class Wua {
 public:
  ~Wua() { if (file) fclose(file); }
  std::string open(const char* path);  // "" or what is wrong
  struct Entry { std::string name; bool isFile; uint64_t offset, size; uint32_t first, count; };
  std::vector<Entry> list(const Entry& folder) const;
  Entry root() const { return entry(0); }
  const Entry* find(std::vector<Entry>& in, const std::string& name) const;  // capital letters do not matter
  bool inside(Entry& at, const std::string& name);                           // from a folder to something in it. Fast, also in a folder with thousands of files
  std::string read(const Entry& e, std::vector<uint8_t>& out);               // "" or what is wrong
  bool read(const Entry& e, uint64_t from, uint8_t* to, size_t n);           // a part. False if damaged
  std::vector<Entry> gameFolders() const;                                    // the game and its updates, the newest first

 private:
  FILE* file = nullptr;
  uint64_t dataAt = 0, dataSize = 0;
  std::vector<uint8_t> records, names, tree;
  Entry entry(uint32_t n) const;
  bool at(uint64_t offset, void* to, size_t n);
  struct Block { uint64_t number = ~0ull; std::vector<uint8_t> data; };
  std::vector<Block> recent;  // unpacked blocks, because programs read small parts
  const uint8_t* block(uint64_t number);
  std::mutex lock;  // for recent and the file: several threads may read at the same time
  std::mutex indexLock;
  std::unordered_map<uint32_t, std::unordered_map<std::string, uint32_t>> indexes;  // by a folder's first entry: small letters -> number
};

// Finds the game's program in the archive. An update's program replaces the game's own.
struct WuaGame { std::string folder, programName; bool isUpdate = false; std::vector<uint8_t> program, meta, icon, banner; };  // icon and banner: TGA pictures, or empty
std::string readWuaGame(const char* path, WuaGame& out);
}
