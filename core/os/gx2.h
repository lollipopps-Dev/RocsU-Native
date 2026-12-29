// What GX2 remembers between calls. The functions are in gx2.cpp; drawing is done by runtime/gfx.
#pragma once
#include <deque>
#include <memory>
#include <vector>
#include "../../runtime/gfx/gpu.h"

namespace rocsu {

struct Graphics {
  Graphics(const uint8_t* mem, gfx::Renderer& r) : gpu(mem, r) {}
  gfx::Gpu gpu;
  std::vector<uint32_t> list;                       // commands that the graphics chip has not seen yet
  struct DisplayList { uint32_t at = 0, size = 0, used = 0; } display[3];  // for each core: commands go here instead
  uint32_t swapInterval = 1, swaps = 0, flips = 0;
  std::deque<uint64_t> pending;                     // when each requested picture becomes visible
  uint64_t lastFlip = 0;
};

}  // namespace rocsu
