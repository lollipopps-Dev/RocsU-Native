// Runs translated code. The code itself only runs on ARM64.
#pragma once
#include <functional>
#include <string>
#include "../ppc/state.h"
#include "translate.h"

namespace rocsu {

// Translated code in memory that is ready to run: writable while copying, then executable, never both.
class Program {
 public:
  Program() = default;
  ~Program();
  Program(const Program&) = delete;
  Program& operator=(const Program&) = delete;
  std::string load(Translation t);  // error text, or ""
  void attach(State& s) const;      // points the State at this program

  // Runs from s.pc until the code stops or leaves the translated area.
  Stop run(State& s) const;

 private:
  Translation t_;
  uint8_t* code_ = nullptr;
  size_t size_ = 0;
};

}  // namespace rocsu
