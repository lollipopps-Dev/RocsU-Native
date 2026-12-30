#include "run.h"
#include <sys/mman.h>
#include <unistd.h>
#include <cstring>
#include "../ppc/interpreter.h"

namespace rocsu {

static uint32_t slowPath(State* s, uint32_t insn) {
  s->slowCount++;
  return uint32_t(step(*s, insn));
}

Program::~Program() { if (code_) munmap(code_, size_); }

std::string Program::load(Translation t) {
  if (!t.error.empty()) return t.error;
  if (code_) munmap(code_, size_);
  code_ = nullptr;
  const size_t page = size_t(sysconf(_SC_PAGESIZE));
  size_ = (t.code.size() + page - 1) / page * page;
  void* p = mmap(nullptr, size_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED) return "no memory for the translated code";
  memcpy(p, t.code.data(), t.code.size());
  if (mprotect(p, size_, PROT_READ | PROT_EXEC)) { munmap(p, size_); return "this device refuses to run generated code"; }
  code_ = static_cast<uint8_t*>(p);
  __builtin___clear_cache(reinterpret_cast<char*>(code_), reinterpret_cast<char*>(code_ + size_));
  t_ = std::move(t);
  return "";
}

void Program::attach(State& s) const {
  s.jumpTable = t_.jumpTable.data();
  s.codeBase = code_;
  s.textBase = t_.textBase;
  s.textSize = t_.textSize;
  s.slow = slowPath;
}

Stop Program::run(State& s) const {
#if defined(__aarch64__)
  HostRounding rounding(s);
  return Stop(reinterpret_cast<uint32_t (*)(State*)>(code_)(&s));
#else
  (void)s;
  return Stop::Unknown;  // this machine is not ARM64
#endif
}

}  // namespace rocsu
