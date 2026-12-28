// Runs PowerPC instructions one at a time. Slow and simple: it is the reference the translator is
// checked against, and the fallback for code that was not translated.
#pragma once
#include "state.h"

namespace rocsu {

// Runs one instruction, given as a word, at s.pc. Moves s.pc on. The caller must use HostRounding.
Stop step(State& s, uint32_t insn);

// Runs from s.pc until something stops it, `end` is reached, or `limit` instructions have run.
// Returns None when `end` was reached.
Stop interpret(State& s, uint32_t end, uint64_t limit);

// Makes the host round like the guest asks (FPSCR), and puts the old mode back afterwards.
class HostRounding {
 public:
  explicit HostRounding(const State& s);
  ~HostRounding();
 private:
  int old_;
};

}  // namespace rocsu
