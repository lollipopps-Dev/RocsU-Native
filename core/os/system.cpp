#include "system.h"
#include <cstdio>

namespace rocsu {

struct Function { const char *module, *name; void (*run)(State& s); };

// Just enough for our own test programs.
static const Function FUNCTIONS[] = {
  {"coreinit", "OSConsoleWrite", [](State& s) {
    fwrite(s.mem + s.gpr[3], 1, s.gpr[4], stdout);
    fflush(stdout);  // the app shows it live
  }},
};

static const Function* find(const Import& i) {
  if (!i.isData) for (const Function& f : FUNCTIONS) if (i.module == f.module && i.name == f.name) return &f;
  return nullptr;
}
bool systemHas(const Import& i) { return find(i); }
std::string systemCall(const Import& i, State& s) {
  const Function* f = find(i);
  if (!f) return "this game cannot run yet: the system function " + i.module + "." + i.name + " is missing";
  f->run(s);
  return "";
}

}  // namespace rocsu
