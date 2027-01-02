// Runs a vertex shader on the processor, for "stream out": a program lets a shader calculate (where each drop of water is, for example), writes the
// results into its memory, and draws with them afterwards. They are needed in the program's memory at once, and there are few of them: so asking
// the graphics chip and waiting for its answer would take longer.
#pragma once
#include <functional>
#include <memory>
#include "shader.h"

namespace rocsu::gfx {

struct Evaluation {
  uint32_t vertices = 0, instances = 1, first = 0;
  const uint32_t* indices = nullptr;      // or nothing: one after the other
  const uint32_t* registers = nullptr;    // 256 uniform registers with 4 parts
  struct Block { const uint8_t* data = nullptr; uint32_t size = 0; };
  std::array<Block, 16> blocks;
  uint32_t inputs = 0;                    // bit n: input n arrives in register n + 1. `fetch` fills them in
  std::function<void(uint32_t vertex, uint32_t instance, uint32_t (*to)[4])> fetch;
  struct Out { uint8_t* at = nullptr; uint32_t room = 0, stride = 0; };  // in bytes. A vertex that does not fit is not written
  std::array<Out, 4> out;
};
class Evaluator {
 public:
  virtual ~Evaluator() = default;
  virtual std::string run(const Evaluation& e) = 0;  // returns an error text, or ""
  uint32_t writes = 0;                    // bit n: it writes into buffer n
};
std::unique_ptr<Evaluator> makeEvaluator(const uint8_t* code, size_t size, std::string& error);

}  // namespace rocsu::gfx
