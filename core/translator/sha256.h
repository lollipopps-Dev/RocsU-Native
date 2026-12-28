#pragma once
#include <cstddef>
#include <cstdint>
namespace rocsu { void sha256(const void* data, size_t size, uint8_t out[32]); }
