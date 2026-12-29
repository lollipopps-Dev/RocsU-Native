#pragma once
#include <cstddef>
#include <cstdint>

namespace rocsu {
// Unpacks one Zstandard frame. True only if it is sound and fills `out` exactly. No dictionaries.
bool unzstd(const uint8_t* in, size_t size, uint8_t* out, size_t outSize);
}
