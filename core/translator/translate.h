// Turns PowerPC code into ARM64 code, ahead of time.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace rocsu {

// Raise this whenever the generated code changes, so old saved builds are not reused.
constexpr uint32_t TRANSLATOR_VERSION = 6;

struct Translation {
  uint32_t textBase = 0, textSize = 0;  // guest code that was translated
  std::vector<uint32_t> jumpTable;      // per guest instruction: where its ARM64 code starts. 0: it is inside a block, and can only be reached from the one before
  std::vector<uint8_t> code;            // position-independent. Offset 0 is the way in, see run.h
  std::string error;                    // not empty: the translation failed, and the rest is worthless
  // For reports:
  uint32_t relays = 0;                          // extra copies of the shared jump code, see REACH
  uint32_t native = 0;                          // instructions with their own ARM64 code
  std::map<std::string, uint32_t> viaHelper;    // instructions that call the interpreter, by name
  std::map<uint32_t, uint32_t> unknown;         // unsupported words: word -> how often (may be data between functions)
};

// An ARM64 jump reaches 128 MB. Bigger translations go through relays. Tests use a tiny reach, to try relays on small programs.
constexpr size_t REACH = 120u << 20;

// `mem` is guest memory with the program loaded. The result depends only on the code in it.
// `entries` are more places where the program may jump to, like the addresses in its tables. If one is missing, the interpreter has to help there.
// `progress` hears how many percent are done, from 0 to 100.
Translation translate(const uint8_t* mem, uint32_t textBase, uint32_t textSize, const std::function<void(int)>& progress = {}, size_t reach = REACH, const std::vector<uint32_t>& entries = {});

// A saved build. `gameHash` ties it to one exact program.
std::vector<uint8_t> save(const Translation& t, const uint8_t gameHash[32]);
// Returns an error text, or "" when the file is whole and fits this game and this translator.
std::string restore(const std::vector<uint8_t>& file, const uint8_t gameHash[32], Translation& out);

// A quick look at the start of a file, for lists: made by this translator, and not cut short? restore() checks everything.
constexpr size_t SAVE_HEAD = 88;
bool looksReady(const uint8_t head[SAVE_HEAD], uint64_t fileSize);

}  // namespace rocsu
