// "Check game": what a program needs, and what we do not have yet. Only names, addresses and counts, never its code.
#pragma once
#include <functional>
#include "rpx.h"

namespace rocsu {

struct Report {
  uint32_t codeBytes = 0, functions = 0, instructions = 0;  // functions and instructions we can reach without running it
  struct Unknown { uint32_t addr, kind, extra; };           // kind: the first 6 bits. extra: the 10 bits that pick the operation
  std::vector<Unknown> unknown;
  struct Need { const Import* import; uint32_t uses; bool ready; };
  std::vector<Need> needs;  // system functions and data the program uses, most used first
  uint32_t missing = 0;     // how many of those are not ready

  std::string text() const;
};

// `mem`: guest memory with the program loaded. `ready`: do we have this system function?
Report inspect(const Rpx& program, const uint8_t* mem, const std::function<bool(const Import&)>& ready);

}  // namespace rocsu
