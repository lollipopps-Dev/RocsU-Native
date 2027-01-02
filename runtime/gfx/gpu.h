// The graphics chip, seen from the program's side. It reads the command list, keeps the registers, and turns every draw
// into a plain description. A Renderer makes the picture. There is one for Vulkan, and one that only writes down what it is told.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "evaluate.h"
#include "notes.h"
#include "shader.h"
#include "texture.h"

namespace rocsu::gfx {

// REMEMBERED: as in vulkan.cpp, for the numbers that are in the notes.
// Colors in the order of the table in gpu.cpp, then depth.
enum class Pixels : uint32_t { None, Rgba8, Rgba8Srgb, Rgba8Snorm, R8, R8Snorm, Rg8, Rg8Snorm, Rgb565, Rgb5A1, Rgb10A2, R16, Rg16, Rg16Snorm, Rgba16, Rgba16Snorm,
  R16f, Rg16f, Rgba16f, R32f, Rg32f, Rgba32f, Rg11B10f, Depth16, Depth24Stencil8, Depth32, Depth32Stencil8 };

struct Target {  // a picture that can be drawn on. The address in the program's memory is its name
  uint32_t address = 0, width = 0, height = 0;
  Pixels pixels = Pixels::None;
  uint32_t kind = 0;                      // for None: the format in GX2's numbers, and PART or SMOOTH
  bool operator==(const Target&) const = default;
};

struct Attribute {
  enum Kind : uint8_t { Unorm, Snorm, Uint, Sint, Float };
  uint32_t slot, offset;
  uint8_t bits, parts, kind, perInstance;
};
// REMEMBERED ends here.
struct Uniform { uint32_t stage, binding; const uint8_t* data; uint32_t size; };  // stage: 0 vertex, 1 pixel. Only valid during the draw

struct TextureUse {  // one picture that a shader reads
  uint32_t stage = 0, binding = 0;
  std::shared_ptr<const Texture> texture; // from the program's memory. Null: the program drew it itself, on `drawn`
  Target drawn;
  struct Part { Target target; uint32_t level = 0, layer = 0, y = 0; uint64_t version = 0; std::shared_ptr<const std::vector<uint32_t>> words{}; };  // y: it begins this far below the top. words: its bytes are in other places now, see Gpu::sameBytes
  std::vector<Part> parts;                // with `texture`: the program drew these parts of it. The same number: nothing was drawn on it since then
  bool compares = false, srgb = false, list = false;  // for `drawn`. list: the shader wants a list of pictures, with only this one in it
  std::array<uint8_t, 4> order{0, 1, 2, 3};
  Sampler sampler;
};

struct Canvas {  // one of the up to 8 pictures that a draw paints on
  Target target;                          // without an address: the shader's output of this number goes nowhere
  uint32_t channels = 15;                 // which of red, green, blue, alpha are written
  bool blend = false;
  uint32_t blendControl = 0;              // as in the chip's register
};
struct StencilSide {  // for triangles seen from the front, or from the back
  uint32_t compare = 7, fail = 0, depthFail = 0, pass = 0;  // compare: as for depth. The others: keep, zero, replace, one more, one less, invert, one more and around, one less and around
  uint32_t reference = 0, mask = 0, writeMask = 0;
};

struct Draw {
  const Shader *vertexShader, *pixelShader;  // these live as long as the Gpu
  std::vector<Uniform> uniforms;
  std::vector<TextureUse> textures;
  std::vector<Canvas> colors;             // by the number of the shader's output. None: only depth
  Target depth;                           // depth.pixels may be None
  uint32_t primitive = 4;                 // 1: points, 2: lines, 3: a strip of lines, 4: triangles, 6: a strip of triangles. Everything else is made of these
  std::vector<Attribute> attributes;
  uint32_t stride = 0, instanceStride = 0;
  std::vector<uint8_t> vertices, perInstance;  // already in this machine's byte order
  uint32_t firstVertex = 0;               // the number of the first of these vertices, as the program counts
  float alphaReference = 0;
  std::vector<uint32_t> indices;          // empty: the vertices one after the other
  uint64_t mesh = 0;                      // not 0: vertices and indices are the same whenever this number is. The renderer may keep them
  bool meshKept = false;                  // the renderer got them with this number before, and they are left out here
  uint32_t count = 0, instances = 1;
  std::array<float, 6> viewport{};        // x, y, width, height (negative: up side down), nearest and farthest depth
  std::array<int32_t, 4> scissor{};       // left, top, width, height
  bool halfZ = false;                     // the program counts depth from 0 to 1 and not from -1 to 1
  std::array<float, 4> blendColor{};
  bool depthTest = false, depthWrite = false;
  uint32_t depthCompare = 7;              // never, less, equal, less or equal, greater, not equal, greater or equal, always
  bool stencil = false;
  StencilSide front, back;
  bool offset = false;                    // moves the depth a little: by a number of smallest steps, and by how steep it is
  float offsetSteps = 0, offsetSteep = 0, offsetMost = 0;
  bool anyDepth = false;                  // points nearer than the nearest and farther than the farthest depth stay
  bool cullFront = false, cullBack = false, clockwise = false;
};

constexpr const char* ROUGHER = "drawn, but simpler than on a console: ";  // how such lines of the list of left out things begin
class Renderer {  // every function returns an error text, or ""
 public:
  virtual ~Renderer() = default;
  std::function<bool(const std::string&)> rougher;  // may it do something simpler than the program asked for? It hears what
  virtual std::string clear(const Target& color, const float* rgba, const Target& depth, const float* depthValue, const uint32_t* stencilValue) = 0;
  virtual std::string draw(Draw& d) = 0;  // it may take the contents out of it
  virtual std::string show(const Target& color, bool gamepad, uint32_t width, uint32_t height, bool srgb = false) = 0;  // copies it to the TV's or the GamePad's picture. srgb: that holds sRGB
  virtual std::string copy(const Target& from, const Target& to) = 0;  // the same size and kind of points
  virtual void forget(uint64_t texture) = 0;  // it will not be used again
  virtual bool keepsMeshes() const { return false; }
  virtual void forgetMesh(uint64_t) {}
  virtual std::string swap() = 0;    // the copied pictures become visible
  virtual std::string finish() = 0;  // gives everything so far to the graphics chip
  // How many points of the drawings between these two can be seen, because nothing is in front of them? The answer comes later, from inside of any call.
  virtual std::string startCount() { return "this way of drawing cannot count points"; }
  virtual std::string endCount(std::function<void(uint64_t)>) { return startCount(); }
  virtual std::string counts(bool) { return ""; }  // the program waits for the answers: pass on those that are there. true: all of them, so wait for the chip
  virtual std::string settle() { return ""; }  // waits until all of this has been carried out. After it, other threads may use what is behind this renderer
  std::function<bool(std::string&, bool)> leftOut;  // for errors that come later: may this be left out? true: it was a draw
  std::function<void()> pictureDone;  // after every swap that worked
};

class Gpu {
 public:
  // A copy of a picture that is only in the program's memory, done by the calling thread. `a`: as for the command. `check`: only say where it reads and writes.
  struct Places { uint32_t from = 0, fromSize = 0, to = 0, toSize = 0; };
  static std::string copyInMemory(uint8_t* mem, const uint32_t* a, Places& where, bool check);
  Gpu(uint8_t* mem, Renderer& r) : mem_(mem), renderer_(r), regs_(0x10000), kept_(0x10000) {
    answers_->memory = mem;
    renderer_.rougher = [this](const std::string& what) { return rougher(what); };
    renderer_.leftOut = [this](std::string& e, bool draw) { if (!leaveOut(e)) return false; if (draw) draws--; return true; };
  }
  ~Gpu() { renderer_.settle(); renderer_.rougher = nullptr; renderer_.leftOut = nullptr; }
  std::string run(const uint32_t* words, size_t count, int depth = 0);
  uint32_t reg(uint32_t n) const { return regs_[n & 0xFFFF]; }
  uint32_t tvWidth = 1280, tvHeight = 720;
  std::atomic<int> shown{0};                 // the kind of points of the last picture for the TV
  std::atomic<bool> tvSrgb{false}, gamepadSrgb{false};  // the screen's picture holds sRGB: finished pictures are changed to it if they are not sRGB themselves
  // The program says that it has changed this memory. On a console it must do so (DCFlushRange and others), because the graphics chip cannot see the
  // processor's cache. So we need not read everything again and again. Some memory is still looked at in between, in case we miss something.
  void touched(uint32_t address, uint64_t bytes);
  std::atomic<uint32_t> shadersMade{0};  // translated since the start
  std::atomic<uint32_t> shadersRemembered{0};  // of the last runs
  void remember(const std::string& file);  // keep translated shaders in this file, and use those that are in it. Before the first draw
  void save() { notes_.write(); }          // any thread
  std::atomic<uint32_t> tops{0}, bottoms{0};  // places in the commands that the program wants to hear about: reached, and done
  std::atomic<uint64_t> looked{0};  // bytes read to find changes

  // What we cannot draw yet stops the program. With `skips`, it is left out and written down: a game then shows what works, and the list says what is missing.
  bool skips = false;
  bool doubts = false;  // for tests: makes every kept mesh again and compares. A difference is an error
  std::atomic<uint64_t> meshesUsedAgain{0}, everything{0};  // everything: how often the program said that all memory may have changed
  std::function<void(const std::string&)> firstSkip;  // hears of everything once
  std::string skipped() const;
  std::string lastTextures() const { std::lock_guard hold(skippedLock_); return lastTextures_; }  // which ones a picture read, and how                        // the list. May be called by another thread
  std::atomic<uint64_t> draws{0}, leftOut{0}, streams{0};  // streams: draws whose vertices went into the memory

 private:
  struct Answers { uint8_t* memory; std::atomic<uint32_t> missing{0}; };  // for counted points
  std::shared_ptr<Answers> answers_ = std::make_shared<Answers>();  // gone when the program is: an answer that comes later must not write there
  bool leaveOut(std::string& error);
  bool rougher(const std::string& what);
  std::string draw(uint32_t count, bool indexed, uint32_t indices);
  Target color(int n) const;
  Target depth() const;
  struct Input { Attribute to; uint32_t buffer, offset, stride, size, bytes, swap, every; };
  std::string readFetchShader(VertexState& state, std::vector<Input>& inputs);
  static void describe(Draw& d, const std::vector<Input>& inputs);
  void collect(Draw& d, const std::vector<Input>& inputs, uint32_t lowest, uint32_t number);
  // Most of what a game draws is the same in every picture. Then its vertices and indices stay in the graphics chip's memory.
  struct Look { uint64_t print = 0, few = 0, version = 0, sampledAt = 0, usedAt = 0, everything = 0; uint32_t seen = 0; };
  struct Range { uint32_t address, bytes; uint64_t version; Look* look = nullptr; };
  struct Mesh { std::vector<uint32_t> key; uint64_t id = 0, usedAt = 0, print = 0; std::vector<Range> ranges; uint32_t count = 0, primitive = 0, first = 0, changes = 0; uint64_t restUntil = 0; size_t bytes = 0; bool strange = false, given = false; };  // given: the renderer has it
  std::string mesh(Draw& d, const std::vector<Input>& inputs, uint32_t count, bool indexed, uint32_t indices);
  std::string gather(Draw& d, const std::vector<Input>& inputs, uint32_t count, bool indexed, uint32_t indices, uint32_t& number);
  std::string shaders(Draw& d, VertexState& state);
  std::string streamOut(uint32_t count, bool indexed, uint32_t indices);
  uint32_t streamed_[4]{};  // how many bytes are in each of the buffers
  struct Program;
  std::string program(uint32_t start, const char* kind, Program*& out);
  std::string shader(uint32_t start, const char* kind, VertexState* vertex, PixelState* pixel, const Shader*& out);
  std::string texture(uint32_t stage, const Sampling& s, const Draw& d, TextureUse& out);
  struct Drawn { Target target; uint64_t memory = 0, version = 0, sample = 0; uint32_t touch = 0; };
  uint64_t printOf(uint32_t address, uint32_t bytes);
  uint64_t memoryVersion(uint32_t address, uint32_t bytes, bool rarely = false) { return memoryVersion((rarely ? rareLooks_ : looks_)[{address, bytes}], address, bytes, rarely); }
  uint64_t versionOf(Range& r) { if (!r.look) r.look = &rareLooks_[{r.address, r.bytes}]; return memoryVersion(*r.look, r.address, r.bytes, true); }  // a mesh is forgotten long before its look
  uint64_t memoryVersion(Look& l, uint32_t address, uint32_t bytes, bool rarely);  // another number whenever this memory has changed
  void drawnOn(const Target& t);
  std::vector<Drawn*> drawnIn(uint32_t address, uint32_t bytes);
  struct Kept { std::shared_ptr<Texture> texture; uint64_t memory = 0, smallerMemory = 0, usedAt = 0, sample = 0, notDrawn = 0; uint32_t touch = 0; std::map<uint32_t, std::pair<uint32_t, uint32_t>> places; std::string about; Sampler read; bool empty = false; };  // notDrawn: nothing was drawn in its memory, when drawnPlaces_ had this value
  // places: for every address of a part of it, which size and layer that is. about, read, empty (all points are the same): for reports
  std::string drawnParts(const TextureInfo& i, const Draw& d, TextureUse& use, Kept& kept);
  void smoothed(Target& t);
  std::shared_ptr<const std::vector<uint32_t>> sameBytes(const Target& t, const TextureInfo& i);
  std::map<std::array<uint32_t, 8>, std::shared_ptr<const std::vector<uint32_t>>> sameBytes_;  // both pictures: width, height, bytes of a point; and their layout

  std::string load(const uint32_t* a, size_t n, uint32_t base);
  std::string copy(const uint32_t* a);
  std::string depthToColor();
  static bool assemble(Draw& d, bool cuts);

  uint8_t* mem_;
  Renderer& renderer_;
  std::vector<uint32_t> regs_;
  std::vector<uint32_t> kept_;   // for each register: where in memory it is kept as well. 0: nowhere
  bool keeping_ = false;
  uint32_t indexType_ = 0, instances_ = 1;
  // Translated shaders. A program may put another shader in the same place, so the code itself is compared.
  struct Program { std::vector<uint8_t> code; std::string name; uint32_t textures = 0; std::map<std::string, std::unique_ptr<Shader>> forms; std::map<std::string, std::string> errors; std::string last; const Shader* lastForm = nullptr; std::unique_ptr<Evaluator> evaluator; };  // last: most draws use the same form as the one before
  std::map<std::string, Program> programs_;  // by fingerprint
  Notes notes_;
  std::unordered_map<std::string, std::string> remembered_;  // by the program's fingerprint and the key of the form: a packed Shader
  std::map<uint64_t, Program*> places_;      // by address and size
  // Pictures from the program's memory, by their registers. Their memory is looked at again after every batch of commands.
  std::map<std::array<uint32_t, 8>, Kept> textures_;
  // What the program drew on. The drawing is in the graphics chip's memory, not in the program's. As long as the program's memory there
  // stays the same, the drawing counts. If it changes, the program has put something else there.
  std::map<uint32_t, Drawn> drawn_;
  uint64_t versions_ = 0, drawnPlaces_ = 1;  // drawnPlaces_ changes when there is a drawing in a new place
  std::vector<uint8_t> roomForVertices_, roomForInstances_;  // kept from draw to draw, because asking for memory takes time
  std::vector<uint32_t> roomForIndices_, meshKey_, lists_[10];
  std::map<std::pair<uint32_t, uint32_t>, Look> looks_, rareLooks_;  // by address and size. rareLooks_: vertices and indices
  std::vector<uint32_t> touches_;                        // for every 4 kB: when the program last said that it changed this
  std::vector<uint32_t> rough_;                          // the same for every MB, to look faster
  uint32_t touch_ = 1;
  uint64_t memoryVersions_ = 0, samples_ = 1;
  uint64_t swaps_ = 0, nextTexture_ = 1, nextMesh_ = 1;
  static constexpr size_t MOST_KEPT = 200 << 20;         // bytes of meshes
  size_t keptBytes_ = 0;
  Mesh* fresh_ = nullptr;                                // the one that this draw gives to the renderer
  void drop(Mesh& m) { if (m.id) renderer_.forgetMesh(m.id), keptBytes_ -= m.bytes; m.id = 0; m.given = false; }
  std::unordered_map<uint64_t, Mesh> meshes_;            // by a fingerprint of the key
  mutable std::mutex skippedLock_;
  std::string lastTextures_;
  void writeTextures();
  std::map<std::string, uint64_t> skipped_;
};

// The pixel formats of GX2 that we can draw on. None: not yet.
Pixels colorPixels(uint32_t gx2Format);
Pixels depthPixels(uint32_t gx2Format);
const char* name(Pixels p);
struct ColorFormat { uint32_t gx2; Points points; Form form; uint32_t bytes; const char* name; };
const ColorFormat* colorFormat(Pixels p);  // or null: a depth, or nothing

// Writes down every command as a line of text. Runs anywhere, so ARM64 and PC can be compared without a graphics chip.
// Does the same as `to`, in a thread of its own.
std::unique_ptr<Renderer> makeRelay(std::unique_ptr<Renderer> to);

std::unique_ptr<Renderer> makeRecorder(std::function<void(const std::string&)> line);

}  // namespace rocsu::gfx
