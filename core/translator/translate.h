// Turns PowerPC code into ARM64 code, ahead of time.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace rocsu {

// Raise this whenever the generated code changes, so old saved builds are not reused.
constexpr uint32_t TRANSLATOR_VERSION = 1;

struct Translation {
  uint32_t textBase = 0, textSize = 0;  // guest code that was translated
  std::vector<uint32_t> jumpTable;      // per guest instruction: where its ARM64 code starts
  std::vector<uint8_t> code;            // position-independent. Offset 0 is the way in, see run.h
  // For reports:
  uint32_t native = 0;                          // instructions with their own ARM64 code
  std::map<std::string, uint32_t> viaHelper;    // instructions that call the interpreter, by name
  std::map<uint32_t, uint32_t> unknown;         // unsupported words: word -> how often (may be data between functions)
};

// `mem` is guest memory with the program loaded. The result depends only on the code in it.
// `progress` hears how many percent are done, from 0 to 100.
Translation translate(const uint8_t* mem, uint32_t textBase, uint32_t textSize, const std::function<void(int)>& progress = {});

// A saved build. `gameHash` ties it to one exact program.
std::vector<uint8_t> save(const Translation& t, const uint8_t gameHash[32]);
// Returns an error text, or "" when the file is whole and fits this game and this translator.
std::string restore(const std::vector<uint8_t>& file, const uint8_t gameHash[32], Translation& out);

}  // namespace rocsu
