// Translates the shaders of a game (small programs for the graphics chip) from the Wii U's form ("Latte") into SPIR-V, the form Vulkan reads.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rocsu::gfx {

// What the calculations of a shader cannot tell, because it depends on settings of the program. The same shader with another state is another translation.
struct VertexInput {
  enum Kind : uint8_t { None, Float, Uint, Sint, UintToFloat, SintToFloat, Packed = 16 };  // Packed: three parts of 10 bits and one of 2 in a single number
  uint8_t kind = None;                         // Packed + Float: unsigned, 0 to 1. Packed + SintToFloat + 1: signed, -1 to 1
  std::array<uint8_t, 4> order{0, 1, 2, 3};    // 0-3: that part, 4: zero, 5: one, 7: leave the register alone
};
constexpr uint8_t PACKED_SIGNED_ONE = VertexInput::Packed + VertexInput::SintToFloat + 1;
// What kind of picture is in each of the 18 texture places of a shader. Only filled in for those that it reads (see texturesOf).
struct TextureKind {
  enum Shape : uint8_t { None, Line, Flat, Solid, Cube, Flats };  // 1D, 2D, 3D, six sides of a cube, a list of 2D ones
  enum Numbers : uint8_t { Real, Whole, WholeSigned };
  uint8_t shape = None, numbers = Real;
};
constexpr uint32_t TEXTURES = 18;
struct VertexState { std::array<VertexInput, 32> inputs; std::array<TextureKind, TEXTURES> textures;   uint8_t points = 0;       // it draws points of this size. 0: something else. OWN_SIZE: the shader says how large each one is
  static constexpr uint8_t OWN_SIZE = 0xFF;
};  // input n arrives in register n + 1

struct PixelInput {
  enum : uint8_t { Position = 0xFE, Nothing = 0xFF };
  uint8_t from = Nothing;      // which output of the vertex shader
  uint8_t otherwise = 0;       // for Nothing: 0: (0,0,0,0), 1: (0,0,0,1), 2: (1,1,1,0), 3: (1,1,1,1)
  bool flat = false, linear = false, centroid = false;
};
struct PixelState {
  uint8_t inputs = 0;                              // they arrive in registers 0, 1, 2 ...
  std::array<PixelInput, 32> input;
  std::array<uint8_t, 8> color{0, 1, 2, 3, 4, 5, 6, 7};  // which picture each color goes to. 0xFF: none
  uint8_t alphaTest = 7;                           // never, less, equal, less or equal, greater, not equal, greater or equal, always
  uint8_t face = 0;                                // 1: +1.0 for the front and -1.0 for the back, 2: the whole numbers 1 and 0
  uint8_t faceRegister = 0, facePart = 0;
  std::array<TextureKind, TEXTURES> textures;
};

struct Sampling {           // a picture together with a way of reading it
  uint8_t texture = 0, sampler = 0;
  bool compares = false;    // it does not read the depth but compares with it
  bool operator==(const Sampling&) const = default;
};
constexpr uint8_t NO_SAMPLER = 0xFF;  // reads single points by their number

struct Shader {
  std::vector<uint32_t> code;   // SPIR-V
  std::string name;             // for logs
  uint32_t blocks = 0;          // which of the 16 uniform blocks it reads
  uint32_t registers = 0;       // how many uniform registers it may read (0 to 256)
  bool readsVertices = false;
  std::vector<Sampling> samplings;  // number n is at binding TEXTURE_BINDING + n
  uint32_t outputs = 0;         // vertex shader: which outputs it writes. Pixel shader: which pictures it paints on
};

// In a vertex shader, uniform things are in descriptor set 0, in a pixel shader in set 1. Binding 0-15: the blocks, 16: the registers, from 32: pictures.
constexpr uint32_t REGISTER_BINDING = 16, TEXTURE_BINDING = 32;
// Push constants. Vertex shader: { float halfZ; uint firstVertex; } at 0. Pixel shader: { float alphaReference; } at 16.
constexpr uint32_t PIXEL_CONSTANTS = 16;

// Returns an error text, or "". Never guesses: what it does not know, it refuses by name.
std::string translateVertexShader(const uint8_t* code, size_t size, const VertexState& state, Shader& out);
std::string translatePixelShader(const uint8_t* code, size_t size, const PixelState& state, Shader& out);

uint32_t texturesOf(const uint8_t* code, size_t size);  // bit n: the shader reads texture n

}  // namespace rocsu::gfx
