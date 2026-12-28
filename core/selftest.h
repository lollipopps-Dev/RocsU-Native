#pragma once
#include <string>
namespace rocsu {
// Translates a tiny PowerPC program (1 + 2 + ... + 100) and runs it. ARM64 only.
// Returns "" if the answer is 5050, or what went wrong.
std::string selfTest();
}
