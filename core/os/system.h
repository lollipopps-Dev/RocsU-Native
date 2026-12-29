// The Wii U system functions that exist so far. A game asks for them by library and name.
#pragma once
#include <string>
#include "../loader/rpx.h"
#include "../ppc/state.h"

namespace rocsu {

bool systemHas(const Import& i);
// Runs one with the program's registers. Returns an error text, or "" when all went well.
std::string systemCall(const Import& i, State& s);

}  // namespace rocsu
