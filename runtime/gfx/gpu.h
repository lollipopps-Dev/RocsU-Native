// The graphics chip, seen from the program's side. It reads the command list, keeps the registers, and turns every draw
// into a plain description. A Renderer makes the picture. There is one for Vulkan, and one that only writes down what it is told.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rocsu::gfx {

enum class Pixels : uint32_t { None, Rgba8, Rgba8Srgb, Depth16, Depth24Stencil8, Depth32, Depth32Stencil8 };

struct Target {  // a picture that can be drawn on. The address in the program's memory is its name
  uint32_t address = 0, width = 0, height = 0;
  Pixels pixels = Pixels::None;
  bool operator==(const Target&) const = default;
};

enum class VertexData : uint32_t { Float1, Float2, Float3, Float4, Half2, Half4, Unorm8x4, Snorm8x4 };
struct Attribute { uint32_t slot, offset; VertexData data; };

struct Draw {
  const uint32_t* vertexShader; size_t vertexShaderWords;   // SPIR-V
  const uint32_t* pixelShader; size_t pixelShaderWords;
  const char* shaderName;
  Target color, depth;                    // depth.pixels may be None
  uint32_t primitive = 4;                 // 4: triangles, 6: a strip of triangles
  std::vector<Attribute> attributes;
  uint32_t stride = 0;
  std::vector<uint8_t> vertices;          // already in this machine's byte order
  std::vector<uint32_t> indices;          // empty: the vertices one after the other
  uint32_t count = 0, instances = 1;
  std::array<float, 6> viewport{};        // x, y, width, height (negative: up side down), nearest and farthest depth
  std::array<int32_t, 4> scissor{};       // left, top, width, height
  bool halfZ = false;                     // the program counts depth from 0 to 1 and not from -1 to 1
  uint32_t channels = 15;                 // which of red, green, blue, alpha are written
  bool blend = false;
  uint32_t blendControl = 0;              // as in the chip's register
  std::array<float, 4> blendColor{};
  bool depthTest = false, depthWrite = false;
  uint32_t depthCompare = 7;              // never, less, equal, less or equal, greater, not equal, greater or equal, always
  bool cullFront = false, cullBack = false, clockwise = false;
};

class Renderer {  // every function returns an error text, or ""
 public:
  virtual ~Renderer() = default;
  virtual std::string clear(const Target& color, const float* rgba, const Target& depth, const float* depthValue, const uint32_t* stencilValue) = 0;
  virtual std::string draw(const Draw& d) = 0;
  virtual std::string show(const Target& color, bool gamepad, uint32_t width, uint32_t height) = 0;  // copies it to the TV's or the GamePad's picture
  virtual std::string swap() = 0;    // the copied pictures become visible
  virtual std::string finish() = 0;  // gives everything so far to the graphics chip
};

class Gpu {
 public:
  Gpu(const uint8_t* mem, Renderer& r) : mem_(mem), renderer_(r), regs_(0x10000) {}
  std::string run(const uint32_t* words, size_t count, int depth = 0);
  uint32_t reg(uint32_t n) const { return regs_[n & 0xFFFF]; }
  uint32_t tvWidth = 1280, tvHeight = 720;

 private:
  std::string draw(uint32_t count, bool indexed, uint32_t indices);
  Target color(int n) const;
  Target depth() const;
  std::string vertices(Draw& d, uint32_t lowest, uint32_t number);

  const uint8_t* mem_;
  Renderer& renderer_;
  std::vector<uint32_t> regs_;
  uint32_t indexType_ = 0, instances_ = 1;
};

// The pixel formats of GX2 that we can draw on. None: not yet.
Pixels colorPixels(uint32_t gx2Format);
Pixels depthPixels(uint32_t gx2Format);
const char* name(Pixels p);

// Writes down every command as a line of text. Runs anywhere, so ARM64 and PC can be compared without a graphics chip.
std::unique_ptr<Renderer> makeRecorder(std::function<void(const std::string&)> line);

// Shaders of our own test program, translated by hand. Real shader translation is the next step of the plan (0.0.8).
struct KnownShader { const char* name; const char* sha256; const uint32_t* spirv; size_t words; };
const KnownShader* findShader(const uint8_t* code, size_t size);

}  // namespace rocsu::gfx
