// A picture that a shader reads: from the chip's registers and the program's memory to plain rows of points that Vulkan understands.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "shader.h"

namespace rocsu::gfx {

enum class Points : uint8_t { None, R8, Rg8, Rgba8, Rgb565, Rgb5A1, Rgba4, R16, Rg16, Rgba16, R32, Rg32, Rgba32, Rgb10A2, Rg11B10, Bc1, Bc2, Bc3, Bc4, Bc5, Depth16, Depth32 };
enum class Form : uint8_t { Unorm, Snorm, Uint, Sint, Float, Srgb };

struct TextureInfo {  // what the seven registers of a texture say
  TextureKind::Shape shape = TextureKind::None;
  uint32_t width = 1, height = 1, depth = 1;    // of the full size. depth: also the number of layers, 6 for a cube
  uint32_t format = 0, mode = 0, pitch = 0;     // format: the chip's number. mode: how it is shuffled
  uint32_t address = 0, smaller = 0;            // in memory, with the swizzle taken out. smaller: the smaller sizes
  uint32_t swizzle = 0, smallerSwizzle = 0;
  bool isDepth = false, packed = false;         // packed: blocks of 4x4 points
  Points points = Points::None;
  Form numbers = Form::Unorm;
  uint32_t firstLevel = 0, levels = 1, firstLayer = 0, layers = 1;  // the part of it that the shader sees
  std::array<uint8_t, 4> order{0, 1, 2, 3};     // 0-3: that part, 4: zero, 5: one
  uint32_t bytes = 0, smallerBytes = 0;         // in memory
  TextureKind kind() const { return {uint8_t(shape), uint8_t(numbers == Form::Uint ? TextureKind::Whole : numbers == Form::Sint ? TextureKind::WholeSigned : TextureKind::Real)}; }
};
// Returns an error text, or "". An unset texture gives shape None and no error.
std::string readTextureRegisters(const uint32_t* r, TextureInfo& out);

struct Texture {
  uint64_t id = 0;                    // another content gets another number
  uint64_t print = 0;                 // a fingerprint of how it begins: the same in every run
  TextureKind::Shape shape = TextureKind::None;
  Points points = Points::None;
  Form numbers = Form::Unorm;
  uint32_t width = 1, height = 1, depth = 1, layers = 1;
  std::vector<size_t> levels;         // where each size starts in `bytes`. Layer after layer, without space between rows
  mutable std::vector<uint8_t> bytes; // the renderer may empty this when it has its own copy
};
uint32_t partOf(const TextureInfo& info, uint32_t level, uint32_t layer);  // see tiling.h
// Reads the sizes that the shader sees. compares: the shader compares with it, so it must be one of the depth formats.
std::string loadTexture(const uint8_t* mem, const TextureInfo& info, bool compares, Texture& out);

struct Sampler {  // how a texture is read
  std::array<uint8_t, 3> outside{};  // for x, y, z: 0 again and again, 1 mirrored, 2 the edge, 3 mirrored once and then the edge, 6 the border's color
  uint8_t larger = 0, smaller = 0;   // 0 the nearest point, 1 four mixed
  uint8_t levels = 0;                // 0 only the full size, 1 the nearest size, 2 two sizes mixed
  uint8_t slanted = 0;               // 2 to the power of this: how many samples for surfaces seen from the side
  uint8_t compares = 0, compare = 0; // compare: as for depth
  uint8_t border = 0;                // 0 nothing, 1 black, 2 white
  float lowest = 0, highest = 0, moved = 0;
  bool operator==(const Sampler&) const = default;
};
std::string readSamplerRegisters(const uint32_t* r, const float* borderColor, bool compares, Sampler& out);

}  // namespace rocsu::gfx
