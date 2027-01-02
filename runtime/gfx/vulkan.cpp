#include "../../core/timing.h"
#include "vulkan.h"
#include "steps.inc"
#include <atomic>
#include <bit>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/resource.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <utility>
#include <mutex>
#include <set>
#include <thread>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

// Every Vulkan function we use, loaded by name, so the program also starts on a machine without Vulkan.
#define INSTANCE_FUNCTIONS(F) F(DestroyInstance) F(EnumeratePhysicalDevices) F(GetPhysicalDeviceProperties) F(GetPhysicalDeviceProperties2) F(GetPhysicalDeviceFeatures2) F(GetPhysicalDeviceMemoryProperties) \
  F(GetPhysicalDeviceQueueFamilyProperties) F(GetPhysicalDeviceFormatProperties) F(CreateDevice) F(GetDeviceProcAddr) F(EnumerateDeviceExtensionProperties)
#define DEVICE_FUNCTIONS(F) F(DestroyDevice) F(GetDeviceQueue) F(DeviceWaitIdle) F(CreateCommandPool) F(DestroyCommandPool) F(AllocateCommandBuffers) F(ResetCommandBuffer) F(BeginCommandBuffer) F(EndCommandBuffer) \
  F(CreateFence) F(DestroyFence) F(WaitForFences) F(ResetFences) F(CreateSemaphore) F(DestroySemaphore) F(QueueSubmit) F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(BindBufferMemory) \
  F(CreateImage) F(DestroyImage) F(GetImageMemoryRequirements) F(BindImageMemory) F(CreateImageView) F(DestroyImageView) F(AllocateMemory) F(FreeMemory) F(MapMemory) F(CreateShaderModule) F(DestroyShaderModule) \
  F(CreatePipelineLayout) F(DestroyPipelineLayout) F(CreateGraphicsPipelines) F(DestroyPipeline) F(CmdPipelineBarrier) F(CmdClearColorImage) F(CmdClearDepthStencilImage) F(CmdBlitImage) F(CmdCopyImage) F(CmdCopyImageToBuffer) F(CmdCopyBufferToImage) F(CreateSampler) F(DestroySampler) \
  F(CmdBeginRendering) F(CmdEndRendering) F(CmdBindPipeline) F(CmdSetViewport) F(CmdSetScissor) F(CmdSetBlendConstants) F(CmdSetDepthBias) F(CmdSetStencilReference) F(CmdSetStencilCompareMask) F(CmdSetStencilWriteMask) F(CmdPushConstants) F(CmdBindVertexBuffers) F(CmdBindIndexBuffer) \
  F(CreateDescriptorSetLayout) F(DestroyDescriptorSetLayout) F(CreateDescriptorPool) F(DestroyDescriptorPool) F(ResetDescriptorPool) F(AllocateDescriptorSets) F(UpdateDescriptorSets) F(CmdBindDescriptorSets) F(CmdDraw) F(CmdDrawIndexed) F(CreateComputePipelines) F(CmdFillBuffer) F(CmdDispatch) F(CreateQueryPool) F(DestroyQueryPool) F(CmdResetQueryPool) F(CmdBeginQuery) F(CmdEndQuery) F(CmdWriteTimestamp) F(GetQueryPoolResults) F(GetFenceStatus) F(CreatePipelineCache) F(DestroyPipelineCache) F(GetPipelineCacheData)
#define WINDOW_FUNCTIONS(F) F(CreateSwapchainKHR) F(DestroySwapchainKHR) F(GetSwapchainImagesKHR) F(AcquireNextImageKHR) F(QueuePresentKHR)
#define TIMING_FUNCTIONS(F) F(GetRefreshCycleDurationGOOGLE) F(GetPastPresentationTimingGOOGLE)
#define SURFACE_FUNCTIONS(F) F(DestroySurfaceKHR) F(GetPhysicalDeviceSurfaceSupportKHR) F(GetPhysicalDeviceSurfaceCapabilitiesKHR) F(GetPhysicalDeviceSurfaceFormatsKHR) F(GetPhysicalDeviceSurfacePresentModesKHR)

namespace rocsu::gfx {
thread_local const char* preparing[2];
namespace {

#define DECLARE(f) PFN_vk##f f = nullptr;
struct Functions {
  PFN_vkGetInstanceProcAddr GetInstanceProcAddr = nullptr;
  INSTANCE_FUNCTIONS(DECLARE) DEVICE_FUNCTIONS(DECLARE) WINDOW_FUNCTIONS(DECLARE) SURFACE_FUNCTIONS(DECLARE) TIMING_FUNCTIONS(DECLARE)
};

struct Memory { VkDeviceMemory memory = VK_NULL_HANDLE; void* at = nullptr; uint32_t kind = 0; VkDeviceSize size = 0; };
struct Buffer { VkBuffer buffer = VK_NULL_HANDLE; Memory memory; VkDeviceSize size = 0, used = 0; };
struct Image {
  VkImage image = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  Memory memory;
  VkFormat format = VK_FORMAT_UNDEFINED;
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
  VkImageAspectFlags aspect = 0;
  uint32_t width = 0, height = 0;
  Pixels pixels = Pixels::None;
  uint32_t levels = 1, layers = 1;
  uint64_t number = 0;                    // another one for every picture that a shader has read
  std::map<uint32_t, VkImageView> views;  // ways a shader looks at it, by the order of its parts
  std::map<uint32_t, uint64_t> parts;     // of a texture: which drawing is in this size and layer
  uint32_t drawnAt = 0, drawnBefore = 0;  // in which picture the program drew on it, and before that
  VkPipelineStageFlags readers = 0;       // while shaders read it: which kinds of them may
  // These parts get one color or depth, but nobody has needed it yet. Most phone chips draw in small tiles: one that begins with a color costs nothing, and one
  // that must first be read from memory costs a lot. So we wait, and tell the chip when the drawing begins.
  VkImageAspectFlags clearing = 0;
  std::array<float, 4> color{};           // as the program said it
  VkClearDepthStencilValue depth{};
};
// How many points of some drawings can be seen. The chip counts only within one rendering, so we add up several numbers.
struct Count { uint64_t points = 0; uint32_t waiting = 0; bool ended = false; std::function<void(uint64_t)> then; };
struct Frame {
  VkCommandBuffer commands = VK_NULL_HANDLE, both[2]{};  // the one that is being written: the drawings, and then only what must wait for the window
  VkFence done = VK_NULL_HANDLE;
  VkSemaphore acquired = VK_NULL_HANDLE;
  bool running = false;
  std::vector<Buffer> data;     // vertices, indices and uniform numbers
  size_t firstData = 0;         // those before this one are full
  std::vector<VkDescriptorPool> pools, oldPools;  // room for descriptor sets: which numbers belong to a draw. Old ones: the chip may still read them
  size_t pool = 0;
  std::vector<Image> old;       // pictures replaced while the chip may still read them
  std::vector<Buffer> oldMeshes;
  VkQueryPool counters = VK_NULL_HANDLE;
  std::vector<std::shared_ptr<Count>> counts;  // what each counter in use is for
  VkQueryPool clock = VK_NULL_HANDLE;
  bool timed = false;           // the end of the drawings has its time
};

VkFormat formatOf(Points p, Form n) {
  static constexpr VkFormat NO = VK_FORMAT_UNDEFINED;
#define ALL(size) {VK_FORMAT_##size##_UNORM, VK_FORMAT_##size##_SNORM, VK_FORMAT_##size##_UINT, VK_FORMAT_##size##_SINT, VK_FORMAT_##size##_SFLOAT, NO}
#define BIG(size) {NO, NO, VK_FORMAT_##size##_UINT, VK_FORMAT_##size##_SINT, VK_FORMAT_##size##_SFLOAT, NO}
  static constexpr VkFormat TABLE[][6] = {  // Unorm, Snorm, Uint, Sint, Float, Srgb
    {NO, NO, NO, NO, NO, NO}, {VK_FORMAT_R8_UNORM, VK_FORMAT_R8_SNORM, VK_FORMAT_R8_UINT, VK_FORMAT_R8_SINT, NO, NO}, {VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8_SINT, NO, NO},
    {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SNORM, VK_FORMAT_R8G8B8A8_UINT, VK_FORMAT_R8G8B8A8_SINT, NO, VK_FORMAT_R8G8B8A8_SRGB},
    {VK_FORMAT_R5G6B5_UNORM_PACK16, NO, NO, NO, NO, NO}, {VK_FORMAT_A1R5G5B5_UNORM_PACK16, NO, NO, NO, NO, NO}, {VK_FORMAT_B4G4R4A4_UNORM_PACK16, NO, NO, NO, NO, NO},
    ALL(R16), ALL(R16G16), ALL(R16G16B16A16), BIG(R32), BIG(R32G32), BIG(R32G32B32A32),
    {VK_FORMAT_A2B10G10R10_UNORM_PACK32, NO, VK_FORMAT_A2B10G10R10_UINT_PACK32, NO, NO, NO}, {NO, NO, NO, NO, VK_FORMAT_B10G11R11_UFLOAT_PACK32, NO},
    {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, NO, NO, NO, NO, VK_FORMAT_BC1_RGBA_SRGB_BLOCK}, {VK_FORMAT_BC2_UNORM_BLOCK, NO, NO, NO, NO, VK_FORMAT_BC2_SRGB_BLOCK}, {VK_FORMAT_BC3_UNORM_BLOCK, NO, NO, NO, NO, VK_FORMAT_BC3_SRGB_BLOCK},
    {VK_FORMAT_BC4_UNORM_BLOCK, VK_FORMAT_BC4_SNORM_BLOCK, NO, NO, NO, NO}, {VK_FORMAT_BC5_UNORM_BLOCK, VK_FORMAT_BC5_SNORM_BLOCK, NO, NO, NO, NO},
    {VK_FORMAT_D16_UNORM, NO, NO, NO, NO, NO}, {NO, NO, NO, NO, VK_FORMAT_D32_SFLOAT, NO}};
#undef ALL
#undef BIG
  return TABLE[int(p)][int(n)];
}
VkFormat formatOf(Pixels p) {
  if (p == Pixels::Rgba8Srgb) return VK_FORMAT_R8G8B8A8_UNORM;  // sRGB is another way of looking at it
  if (const ColorFormat* c = colorFormat(p)) return formatOf(c->points, c->form);
  switch (p) {
    case Pixels::Depth16: return VK_FORMAT_D16_UNORM;
    case Pixels::Depth24Stencil8: case Pixels::Depth32Stencil8: return VK_FORMAT_D32_SFLOAT_S8_UINT;  // not every chip has 24 bits
    case Pixels::Depth32: return VK_FORMAT_D32_SFLOAT;
    default: return VK_FORMAT_UNDEFINED;
  }
}
VkFormat viewOf(Pixels p) { return p == Pixels::Rgba8Srgb ? VK_FORMAT_R8G8B8A8_SRGB : formatOf(p); }

class Vulkan final : public VulkanRenderer {
 public:
  ~Vulkan() override;
  std::string start(const VulkanOptions& options);
  std::string clear(const Target& color, const float* rgba, const Target& depth, const float* depthValue, const uint32_t* stencilValue) override;
  std::string copy(const Target& from, const Target& to) override;
  std::string draw(Draw& d) override;
  std::string show(const Target& color, bool gamepad, uint32_t width, uint32_t height, bool srgb) override;
  std::string swap() override;
  void forget(uint64_t texture) override;
  bool keepsMeshes() const override { return true; }
  void forgetMesh(uint64_t id) override;
  void save(bool end) override;
  std::string finish() override;
  std::string startCount() override;
  std::string endCount(std::function<void(uint64_t)> then) override;
  std::string counts(bool all) override;
  std::string read(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) override;
  void loseWindow(bool gamepad) override;
  void newWindow(const std::function<uint64_t(void*, void*)>& make, bool gamepad) override;
  void look(Shape shape, bool sharp) override;
  std::string again() override;
  uint32_t swaps() const override { return swaps_; }
  uint32_t shown() const override { return shown_; }
  uint32_t shownSecond() const override { return shownSecond_; }
  std::string about() const override { return about_; }

 private:
  static VKAPI_ATTR VkBool32 VKAPI_CALL complaint(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* d, void* me) {
    std::string& all = static_cast<Vulkan*>(me)->complaints_;
    std::lock_guard hold(static_cast<Vulkan*>(me)->complaining_);
    fprintf(stderr, "Vulkan: %s\n", d->pMessage);
    if (all.size() < 4000) all += std::string(d->pMessage) + "\n";
    return VK_FALSE;
  }
  std::string check(VkResult r, const char* what);
  std::string allocate(const VkMemoryRequirements& need, VkMemoryPropertyFlags kind, Memory& out);
  std::string makeBuffer(VkDeviceSize size, VkBufferUsageFlags use, Buffer& out);
  std::string makeImage(uint32_t width, uint32_t height, Pixels pixels, Image& out, VkFormat format = VK_FORMAT_UNDEFINED);
  void destroy(Buffer& b) { vk.DestroyBuffer(device_, b.buffer, nullptr); release(b.memory); b = {}; }
  void destroy(Image& i) { for (auto& [order, v] : i.views) vk.DestroyImageView(device_, v, nullptr); vk.DestroyImageView(device_, i.view, nullptr); vk.DestroyImage(device_, i.image, nullptr); release(i.memory); i = {}; }
  std::string begin();                              // commands can be recorded after this
  std::string submit(VkSemaphore wait, VkSemaphore signal);
  std::string waitFor(Frame& f);
  void endRendering() { stopCounter(); if (rendering_) vk.CmdEndRendering(commands()); rendering_ = false; }
  static constexpr uint32_t COUNTERS = 1024;            // for each list
  std::shared_ptr<Count> count_;                        // the program is counting
  bool counting_ = false, exactCounts_ = false;         // counting_: a counter of the chip runs
  void stopCounter() { if (counting_) vk.CmdEndQuery(commands(), frames_[frame_].counters, uint32_t(frames_[frame_].counts.size()) - 1); counting_ = false; }
  std::string makeCounters();
  std::string addUp(Frame& f);
  std::string lookAtCounts(bool all);
  VkCommandBuffer commands() { return frames_[frame_].commands; }
  void barrier(VkImage image, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to, uint32_t levels = 1, uint32_t layers = 1, VkPipelineStageFlags readBefore = 0, VkPipelineStageFlags readAfter = 0);
  void to(Image& i, VkImageLayout layout, VkPipelineStageFlags readers = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  void clearNow(Image& i);                          // does what is left of a clear()
  std::string sendDrawings();                       // the chip can begin with them. What follows in this list waits for the window
  void endClock();
  double tick_ = 0;                                 // microseconds of the chip's clock, or 0: it has none
  uint64_t clockMask_ = 0, clockEnd_ = 0;
  std::string picture(const Target& t, Image*& out);
  void drawnNow(Image& i) { if (const uint32_t now = swaps_ + 2; i.drawnAt != now) i.drawnBefore = i.drawnAt, i.drawnAt = now; }
  std::string upload(const void* data, size_t size, VkBuffer& buffer, VkDeviceSize& offset);
  struct Way { VkPipeline pipeline = VK_NULL_HANDLE; VkPipelineLayout layout = VK_NULL_HANDLE; VkDescriptorSetLayout sets[2]{}; std::string error; std::atomic<bool> ready{false}; bool remembered = false; bool moves[2]{}; };
  struct Order { Way* way; Draw d; Shader vertex, pixel; Order(Way* w, const Draw& from, const Shader& v, const Shader& p); };  // d: only what belongs to the way of drawing. It has its own shaders
  std::string pipeline(const Draw& d, Way*& out);
  std::string layout(const Draw& d, Way& p);
  const std::string& keyOf(const Draw& d);  // good until the next call
  std::string keyRoom_;
  uint64_t shaderPrint(const Shader& s) { uint64_t& p = prints_[&s]; if (!p) p = contentOf(s); return p; }
  static uint64_t contentOf(const Shader& s) { Pack put; each(put, s); return fingerprint(put.out.data(), put.out.size()); }
  void note(const Draw& d);
  void remember();
  std::string prepare(const Draw& d, Way& p);
  void prepareNow(const Draw& d, Way& p);
  void prepareLater(bool always);
  bool comesAgain(const Draw& d);
  void openKept();
  std::string setLayout(uint32_t stage, const Shader& s, VkDescriptorSetLayout& out);
  // Making a descriptor set takes a driver long, and most draws need the same one in every picture: only the places of their numbers change, and those are given
  // when it is bound ("dynamic"). A chip allows a few of these. A shader with more gets a new set for every draw.
  bool moves(const Shader& s) const { return uint32_t(std::popcount(s.blocks)) + (s.registers ? 1 : 0) <= movingLimit_; }
  std::string roomForSet(std::vector<VkDescriptorPool>& pools, size_t& pool, VkDescriptorSetLayout layout, VkDescriptorSet& out);
  struct Mix { size_t operator()(const std::vector<uint64_t>& v) const { uint64_t h = v.size(); for (uint64_t x : v) h = (h ^ x) * 0x9E3779B97F4A7C15ull, h ^= h >> 29; return size_t(h); } };
  std::unordered_map<std::vector<uint64_t>, VkDescriptorSet, Mix> sets_;  // by everything that is in them
  std::vector<uint64_t> setKey_;
  std::vector<VkDescriptorPool> setPools_;
  size_t setPool_ = 0;
  static constexpr size_t MOST_SETS = 8192;
  uint32_t movingLimit_ = 4;
  uint64_t imagesRead_ = 0;
  std::string bindUniforms(const Draw& d, const Way& way);
  std::string putTogether(const TextureUse& u, Image& all);
  std::string copyPart(const Image& i, const VkImageSubresourceLayers& from, const Image& all, const VkImageSubresourceLayers& into, VkOffset3D at, VkExtent3D size);
  std::string prepareTexture(const TextureUse& u, VkDescriptorImageInfo& out, std::array<uint64_t, 2>& number);
  bool mixes(VkFormat format);
  std::string makeTexture(const Texture& t, Image& out, bool mixed);
  std::string sampler(const Sampler& s, bool whole, VkSampler& out);
  std::string makeSampler(const Sampler& s, bool whole, VkSampler& out);
  struct LastSampler { Sampler how; bool whole = false; VkSampler made = VK_NULL_HANDLE; };
  std::array<LastSampler, 8> lastSamplers_;
  size_t oldestSampler_ = 0;
  struct Window;
  std::string makeSwapchain(Window& of);
  void destroySwapchain(Window& of);
  std::string present(Window& of, Image& picture, uint64_t when = 0);
  std::string presentSecond();
  // Our own small programs for the chip (runtime/gfx/steps).
  enum Small { Match, Between, Reorder, SMALL };
  std::string runSmall(Small which, const std::array<VkDescriptorImageInfo, 4>& images, const std::array<VkDescriptorBufferInfo, 3>& buffers, const void* numbers, uint32_t size, uint32_t x, uint32_t y);
  void afterSmall(VkPipelineStageFlags next, VkAccessFlags reads, VkPipelineStageFlags before = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VkAccessFlags writes = VK_ACCESS_SHADER_WRITE_BIT);
  VkPipeline small_[SMALL]{};
  VkPipelineLayout smallLayout_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout smallSet_ = VK_NULL_HANDLE;
  std::map<std::shared_ptr<const std::vector<uint32_t>>, Buffer> tables_;  // see Gpu::sameBytes
  std::string moveBytes(Image& from, Image& to, const std::shared_ptr<const std::vector<uint32_t>>& words);
  // Smooth motion: a game that draws 30 pictures in a second gets another one between each two of them.
  std::string makeStorage(uint32_t width, uint32_t height, VkFormat format, uint32_t levels, VkImageUsageFlags use, Image& out);
  std::string takePast(Image& now);                 // remembers this picture, with smaller copies of it
  std::string makeMiddle();                         // from the last two of them
  std::string middle(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, uint32_t width, uint32_t height, std::vector<uint8_t>& out) override;
  std::string takeOut(Image& i, std::vector<uint8_t>& rgba);
  void smooth(bool on) override { smooth_ = on; }
  std::atomic<bool> smooth_{false};
  static constexpr uint32_t FINEST = 2;             // ways are searched down to this copy: a quarter of the width
  Image past_[2], ways_[8], middle_;
  Buffer sum_;
  VkSampler plainSampler_ = VK_NULL_HANDLE;
  uint32_t pastCount_ = 0;                          // how many pictures were taken one after the other
  int pace_ = 0;                                    // how evenly they come as 30 in a second
  bool evenly_ = false;
  uint64_t lastSwap_ = 0;
  double usualSwap_ = 0;                            // nanoseconds from one to the next, about
  // When a picture should be seen. Only with VK_GOOGLE_display_timing, which Android has, and a screen that is faster than 60 pictures in a second.
  bool timing_ = false;
  uint64_t cycle_ = 0, seenAt_ = 0, nextAt_ = 0;    // nanoseconds: how long the screen shows a picture, when it showed one, and when the next one of ours is due
  uint32_t presents_ = 0;
  uint64_t due(uint64_t step);

  Functions vk;
  void* library_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
  VkPhysicalDevice chip_ = VK_NULL_HANDLE;
  VkPhysicalDeviceMemoryProperties memories_{};
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  uint32_t family_ = 0;
  VkCommandPool pool_ = VK_NULL_HANDLE;
  std::map<std::array<uint32_t, 3>, VkDescriptorSetLayout> setLayouts_;   // by stage, which uniform bindings, and how many textures
  std::map<std::pair<VkDescriptorSetLayout, VkDescriptorSetLayout>, VkPipelineLayout> layouts_;
  uint32_t uniformLimit_ = 65536;
  float slantedLimit_ = 1, movedLimit_ = 0;
  bool packed_ = false, mirrorsOnce_ = false;       // BC formats, and one way of reading outside of a texture
  bool clampsDepth_ = false, limitsOffset_ = false, largePoints_ = false, separateMixing_ = false;
  uint32_t mostColors_ = 4;
  std::map<uint64_t, Image> textures_;              // by Texture::id
  std::map<std::string, VkSampler> samplers_;
  std::vector<VkDescriptorImageInfo> looks_;        // of the draw that is being recorded
  std::vector<std::array<uint64_t, 2>> lookNumbers_;  // the picture's number, and how the shader looks at it. The driver may use an address of an old view again
  static constexpr uint32_t LISTS = 8;  // a program may end several lists for one picture. With too few, we would wait for the chip
  Frame frames_[LISTS];
  // A chip that has nothing to do gets what is there, and does not wait for the end of the picture. Not for every few drawings: sending takes time, too.
  static constexpr uint32_t ENOUGH = 100;
  uint32_t drawsInList_ = 0;
  bool checked_ = false;
  bool chipIdle() {
    const Frame& last = frames_[(frame_ + LISTS - 1) % LISTS];
    return !last.running || vk.GetFenceStatus(device_, last.done) == VK_SUCCESS;
  }
  int frame_ = 0;
  bool recording_ = false, rendering_ = false;
  std::vector<Target> renderingColors_;
  Target renderingDepth_;
  std::map<uint32_t, Image> pictures_;              // by address in the program's memory
  std::unordered_map<std::string, Way> pipelines_;  // they stay where they are until the end
  std::vector<Image*> colorsRoom_;  // for draw(), which should not ask for memory every time
  std::vector<Target> targetsRoom_;
  std::unordered_map<const Shader*, uint64_t> prints_;  // fingerprints of what is in them
  Notes notes_;
  std::mutex noting_;                               // for noted_
  std::set<uint64_t> noted_;                        // shaders that are in the notes
  std::atomic<uint32_t> untried_{0};                // remembered ways that are not ready yet
  bool later_ = false, stop_ = false;
  uint32_t slowly_ = 0;
  bool fewMixes_ = false;
  std::mutex ordering_;                             // for orders_, stop_, and for waiting until a way is ready
  std::condition_variable ordered_, readyNow_;
  std::deque<Order> orders_;
  std::vector<std::thread> helpers_;
  std::multimap<std::pair<uint32_t, VkDeviceSize>, Memory> spare_;  // by kind and size. Asking the driver for memory can take milliseconds
  VkDeviceSize spareSize_ = 0;
  void release(Memory& m);
  std::string keep_, keptData_;                     // see VulkanOptions; and the file with the driver's own data
  VkPipelineCache kept_ = VK_NULL_HANDLE;
  std::atomic<uint32_t> newWays_{0};                // made since the start
  uint32_t seenWays_ = 0, savedWays_ = 0, quiet_ = 0;  // only for save()
  // Vertices and indices that stay the same. Many of them share one piece of memory, which goes away together with the last of them.
  struct Store { Buffer buffer; uint32_t meshes = 0; };
  struct KeptMesh { uint32_t store; VkDeviceSize vertices, indices; bool indexed; };
  static constexpr VkDeviceSize STORE = 8 << 20;
  std::map<uint32_t, Store> stores_;
  uint32_t lastStore_ = 0;
  std::unordered_map<uint64_t, KeptMesh> meshes_;
  std::string keepMesh(const Draw& d);
  void dropStore(std::map<uint32_t, Store>::iterator s);
  struct { VkPipeline pipeline; VkViewport view; VkRect2D box; std::array<float, 4> blend; std::array<float, 3> offset; std::array<StencilSide, 2> stencil; bool stencilSet; VkBuffer vertices, indices; VkDeviceSize verticesAt, indicesAt; } last_{};  // what this list has been told
  bool settled_ = false;  // last_ is about this list
  std::map<VkFormat, bool> mixes_;  // can the chip mix the points of such textures?
  Image tv_, gamepad_;
  Image between_[2];  // on the way to the TV and the GamePad, for changing to sRGB or back
  std::mutex complaining_;                          // the threads that prepare ways of drawing may complain, too
  std::string complaints_, about_;
  std::atomic<uint32_t> swaps_{0}, shown_{0}, shownSecond_{0};  // another thread reads them

  std::recursive_mutex queueLock_;                  // the app may take the window away from another thread
  struct Window {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkExtent2D size{};
    std::vector<VkImage> images;
    std::vector<VkSemaphore> rendered;              // one for each of them
  } window_, second_;                               // for the TV's picture, and for the GamePad's, if the user wants to see it on another screen
  std::atomic<bool> gamepadNew_{false};                         // the GamePad's picture was not in its window yet
  bool swapchainPossible_ = false;  // there was a window at the start, so the device can show pictures
  std::atomic<Shape> shape_{Shape::Whole};
  std::atomic<bool> sharp_{false}, stale_{false};  // stale: the window does not show the last picture, or not as it should
};

std::string Vulkan::check(VkResult r, const char* what) {
  if (std::lock_guard hold(complaining_); !complaints_.empty()) return "Vulkan's checker complains:\n" + complaints_;
  if (r == VK_SUCCESS) return "";
  return std::string("graphics: ") + what + " failed" + (r == VK_ERROR_DEVICE_LOST ? ": the graphics chip stopped working" : r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY ? ": out of memory" : " (error " + std::to_string(r) + ")");
}
#define TRY(x) do { if (std::string e_ = (x); !e_.empty()) return e_; } while (0)

std::string Vulkan::start(const VulkanOptions& options) {
  library_ = options.library;
  for (const char* n : {"libvulkan.so.1", "libvulkan.so"}) if (!library_) library_ = dlopen(n, RTLD_NOW | RTLD_LOCAL);
  if (library_) vk.GetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library_, "vkGetInstanceProcAddr"));
  if (!vk.GetInstanceProcAddr) return "this device has no Vulkan graphics";

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "RocsU Native";
  app.apiVersion = VK_API_VERSION_1_3;
  std::vector<const char*> layers, extensions;
  if (options.windowExtension) { extensions.push_back("VK_KHR_surface"); extensions.push_back(options.windowExtension); }
  if (options.validate) { layers.push_back("VK_LAYER_KHRONOS_validation"); extensions.push_back("VK_EXT_debug_utils"); extensions.push_back("VK_EXT_validation_features"); }
  VkDebugUtilsMessengerCreateInfoEXT listen{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
  listen.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
  listen.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
  listen.pfnUserCallback = complaint;
  listen.pUserData = this;
  const VkValidationFeatureEnableEXT also = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
  VkValidationFeaturesEXT features{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT, &listen, 1, &also, 0, nullptr};
  VkInstanceCreateInfo make{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  if (options.validate) make.pNext = &features;
  checked_ = options.validate;  // then every possible place for such a break is tried
  make.pApplicationInfo = &app;
  make.enabledLayerCount = uint32_t(layers.size()); make.ppEnabledLayerNames = layers.data();
  make.enabledExtensionCount = uint32_t(extensions.size()); make.ppEnabledExtensionNames = extensions.data();
  auto create = reinterpret_cast<PFN_vkCreateInstance>(vk.GetInstanceProcAddr(nullptr, "vkCreateInstance"));
  if (!create) return "this device has no Vulkan graphics";
  if (VkResult r = create(&make, nullptr, &instance_); r != VK_SUCCESS)
    return r == VK_ERROR_LAYER_NOT_PRESENT ? "Vulkan's checker (vulkan-validationlayers) is not installed" : check(r, "starting Vulkan");
#define LOAD_INSTANCE(f) if (!(vk.f = reinterpret_cast<PFN_vk##f>(vk.GetInstanceProcAddr(instance_, "vk" #f)))) return "Vulkan has no vk" #f;
  INSTANCE_FUNCTIONS(LOAD_INSTANCE)
  if (options.validate) {
    auto f = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vk.GetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
    if (!f || f(instance_, &listen, nullptr, &messenger_) != VK_SUCCESS) return "Vulkan's checker cannot report";
  }
  if (options.windowExtension) {
    SURFACE_FUNCTIONS(LOAD_INSTANCE)
    window_.surface = reinterpret_cast<VkSurfaceKHR>(options.makeWindow(instance_, reinterpret_cast<void*>(vk.GetInstanceProcAddr)));
    if (!window_.surface) return "the window cannot be used for graphics";
    swapchainPossible_ = true;
  }

  uint32_t n = 0;
  vk.EnumeratePhysicalDevices(instance_, &n, nullptr);
  std::vector<VkPhysicalDevice> chips(n);
  vk.EnumeratePhysicalDevices(instance_, &n, chips.data());
  std::string why = "no graphics chip found";
  for (VkPhysicalDevice c : chips) {
    VkPhysicalDeviceProperties p;
    vk.GetPhysicalDeviceProperties(c, &p);
    const std::string version = std::to_string(VK_API_VERSION_MAJOR(p.apiVersion)) + "." + std::to_string(VK_API_VERSION_MINOR(p.apiVersion)) + "." + std::to_string(VK_API_VERSION_PATCH(p.apiVersion));
    if (p.apiVersion < VK_API_VERSION_1_3) { why = std::string(p.deviceName) + " has Vulkan " + version + ", but 1.3 is needed"; continue; }
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &f12};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f13, {}};
    vk.GetPhysicalDeviceFeatures2(c, &f);
    uniformLimit_ = std::min(65536u, p.limits.maxUniformBufferRange);
    movingLimit_ = p.limits.maxDescriptorSetUniformBuffersDynamic / 2;  // for both shaders together
    packed_ = f.features.textureCompressionBC; mirrorsOnce_ = f12.samplerMirrorClampToEdge;
    clampsDepth_ = f.features.depthClamp; limitsOffset_ = f.features.depthBiasClamp; separateMixing_ = f.features.independentBlend; mostColors_ = p.limits.maxColorAttachments;
    largePoints_ = f.features.largePoints; exactCounts_ = f.features.occlusionQueryPrecise;
    slantedLimit_ = f.features.samplerAnisotropy ? p.limits.maxSamplerAnisotropy : 1; movedLimit_ = p.limits.maxSamplerLodBias;
    if (!f13.dynamicRendering) { why = std::string(p.deviceName) + " cannot do dynamic rendering"; continue; }
    vk.GetPhysicalDeviceQueueFamilyProperties(c, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vk.GetPhysicalDeviceQueueFamilyProperties(c, &n, families.data());
    for (uint32_t k = 0; k < n && !chip_; k++) {
      VkBool32 shows = VK_TRUE;
      if (window_.surface) vk.GetPhysicalDeviceSurfaceSupportKHR(c, k, window_.surface, &shows);
      if (families[k].queueFlags & VK_QUEUE_GRAPHICS_BIT && shows) chip_ = c, family_ = k, clockMask_ = families[k].timestampValidBits >= 64 ? ~0ull : (1ull << families[k].timestampValidBits) - 1;
    }
    if (!chip_) { why = std::string(p.deviceName) + " cannot draw into this window"; continue; }
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceProperties2 more{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &p12, {}};
    vk.GetPhysicalDeviceProperties2(c, &more);
    about_ = std::string(p.deviceName) + ", Vulkan " + version + ", driver " + p12.driverName + " " + p12.driverInfo + " (" + std::to_string(p.driverVersion) + ")" + (p12.shaderSignedZeroInfNanPreserveFloat32 ? ", can keep endless numbers" : ", cannot keep endless numbers") + ", " + std::to_string(2 * movingLimit_) + " moving blocks" + (packed_ ? "" : ", no packed textures (BC)");
    break;
  }
  if (!chip_) return "graphics: " + why;
  vk.GetPhysicalDeviceMemoryProperties(chip_, &memories_);

  const float priority = 1;
  VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  queue.queueFamilyIndex = family_; queue.queueCount = 1; queue.pQueuePriorities = &priority;
  VkPhysicalDeviceVulkan13Features want{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  want.dynamicRendering = VK_TRUE;
  want.robustImageAccess = VK_TRUE;    // the same for points outside of a texture. Every Vulkan 1.3 device can do this too
  VkPhysicalDeviceVulkan12Features want12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
  want12.samplerMirrorClampToEdge = mirrorsOnce_;
  want.pNext = &want12;
  std::vector<const char*> with;
  if (window_.surface) {
    with.push_back("VK_KHR_swapchain");
    vk.EnumerateDeviceExtensionProperties(chip_, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> has(n);
    vk.EnumerateDeviceExtensionProperties(chip_, nullptr, &n, has.data());
    for (const auto& e : has) timing_ |= !strcmp(e.extensionName, "VK_GOOGLE_display_timing");
    if (timing_) with.push_back("VK_GOOGLE_display_timing");
  }
  VkDeviceCreateInfo device{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &want};
  device.queueCreateInfoCount = 1; device.pQueueCreateInfos = &queue;
  VkPhysicalDeviceFeatures basic{};
  basic.robustBufferAccess = VK_TRUE;  // reading behind the end of a uniform block must not crash the chip. Every Vulkan device can do this
  basic.textureCompressionBC = packed_;
  basic.depthClamp = clampsDepth_; basic.depthBiasClamp = limitsOffset_; basic.independentBlend = separateMixing_;
  basic.largePoints = largePoints_; basic.occlusionQueryPrecise = exactCounts_;
  basic.samplerAnisotropy = slantedLimit_ > 1;
  device.pEnabledFeatures = &basic;
  device.enabledExtensionCount = uint32_t(with.size()); device.ppEnabledExtensionNames = with.data();
  TRY(check(vk.CreateDevice(chip_, &device, nullptr, &device_), "starting the graphics chip"));
#define LOAD_DEVICE(f) if (!(vk.f = reinterpret_cast<PFN_vk##f>(vk.GetDeviceProcAddr(device_, "vk" #f)))) return "Vulkan has no vk" #f;
  DEVICE_FUNCTIONS(LOAD_DEVICE)
  if (window_.surface) { WINDOW_FUNCTIONS(LOAD_DEVICE) }
  if (timing_) { TIMING_FUNCTIONS(LOAD_DEVICE) }
  vk.GetDeviceQueue(device_, family_, 0, &queue_);

  VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family_};
  TRY(check(vk.CreateCommandPool(device_, &pool, nullptr, &pool_), "making a command pool"));
  VkPhysicalDeviceProperties chip;
  vk.GetPhysicalDeviceProperties(chip_, &chip);
  tick_ = clockMask_ ? chip.limits.timestampPeriod / 1000.0 : 0;
  for (Frame& f : frames_) {
    VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool_, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    a.commandBufferCount = 2;
    TRY(check(vk.AllocateCommandBuffers(device_, &a, f.both), "making a command list"));
    f.commands = f.both[0];
    VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    q.queryType = VK_QUERY_TYPE_TIMESTAMP; q.queryCount = 2;
    if (tick_ > 0) TRY(check(vk.CreateQueryPool(device_, &q, nullptr, &f.clock), "making a clock"));
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    TRY(check(vk.CreateFence(device_, &fence, nullptr, &f.done), "making a fence"));
    VkSemaphoreCreateInfo s{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    TRY(check(vk.CreateSemaphore(device_, &s, nullptr, &f.acquired), "making a semaphore"));
  }
  keep_ = options.keep;
  if (!keep_.empty()) keptData_ = keep_ + (options.library ? ".driver" : "");  // so that the device's own driver finds its data again
  openKept();
  later_ = options.later; slowly_ = options.slowly; fewMixes_ = options.fewMixes;
  if (later_ && !keep_.empty()) remember();
  if (later_) for (int k = 0; k < 4; k++) helpers_.emplace_back([this, k] { prepareLater(k < 3); });  // one of them does the remembered ones only before the program starts: then it needs the cores
  return "";
}

// The driver's own data. Our header in front of it: a damaged file could make a driver crash.
struct KeptHeader { char name[8]; uint64_t size, print; };
static uint64_t printOf(const std::vector<uint8_t>& all) { uint64_t h = 0xCBF29CE484222325ull; for (uint8_t b : all) h = (h ^ b) * 0x100000001B3ull; return h; }
void Vulkan::openKept() {
  std::vector<uint8_t> all;
  if (std::unique_ptr<FILE, int (*)(FILE*)> f(keptData_.empty() ? nullptr : fopen(keptData_.c_str(), "rb"), fclose); f) {
    KeptHeader h;
    if (fread(&h, sizeof h, 1, f.get()) == 1 && !memcmp(h.name, "ROCSUGP1", 8) && h.size < 512u << 20) {
      all.resize(size_t(h.size));
      if (fread(all.data(), 1, all.size(), f.get()) != all.size() || printOf(all) != h.print) all.clear();
    }
  }
  VkPipelineCacheCreateInfo c{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO, nullptr, 0, all.size(), all.data()};
  if (vk.CreatePipelineCache(device_, &c, nullptr, &kept_) != VK_SUCCESS) kept_ = VK_NULL_HANDLE;  // then without it. A driver ignores data of another driver by itself
}
void Vulkan::save(bool end) {
  notes_.write();
  const uint32_t now = newWays_;
  quiet_ = now == seenWays_ ? quiet_ + 1 : 0;
  seenWays_ = now;
  if (keep_.empty() || !kept_ || now == savedWays_ || (!end && quiet_ < 4 && now < savedWays_ + 200)) return;  // it is many megabytes: not after every new thing in the middle of a game
  size_t size = 0;
  if (vk.GetPipelineCacheData(device_, kept_, &size, nullptr) != VK_SUCCESS || !size) return;
  std::vector<uint8_t> all(size);
  if (vk.GetPipelineCacheData(device_, kept_, &size, all.data()) != VK_SUCCESS) return;  // it grew in this moment: the next time
  all.resize(size);
  savedWays_ = now;
  const std::string part = keep_ + ".part";
  KeptHeader h{{'R', 'O', 'C', 'S', 'U', 'G', 'P', '1'}, all.size(), printOf(all)};
  FILE* f = fopen(part.c_str(), "wb");
  if (!f) return;
  const bool good = fwrite(&h, sizeof h, 1, f) == 1 && fwrite(all.data(), 1, all.size(), f) == all.size();
  if (fclose(f) || !good || rename(part.c_str(), keptData_.c_str())) remove(part.c_str());
}

Vulkan::~Vulkan() {
  { std::lock_guard hold(ordering_); stop_ = true; }
  ordered_.notify_all();
  for (std::thread& t : helpers_) t.join();
  notes_.trust();  // the rest was not tried, but nothing went wrong
  notes_.write();
  if (device_ && vk.DeviceWaitIdle) {
    vk.DeviceWaitIdle(device_);
    destroySwapchain(window_); destroySwapchain(second_);
    for (auto& [address, i] : pictures_) destroy(i);
    for (auto& [id, i] : textures_) destroy(i);
    for (auto& [key, x] : samplers_) vk.DestroySampler(device_, x, nullptr);
    for (Image* i : {&past_[0], &past_[1], &middle_}) destroy(*i);
    for (Image& i : ways_) destroy(i);
    destroy(sum_);
    for (auto& [words, b] : tables_) destroy(b);
    for (VkPipeline p : small_) vk.DestroyPipeline(device_, p, nullptr);
    vk.DestroyPipelineLayout(device_, smallLayout_, nullptr);
    vk.DestroyDescriptorSetLayout(device_, smallSet_, nullptr);
    vk.DestroySampler(device_, plainSampler_, nullptr);
    destroy(tv_); destroy(gamepad_); destroy(between_[0]); destroy(between_[1]);
    for (auto& [key, p] : pipelines_) vk.DestroyPipeline(device_, p.pipeline, nullptr);
    vk.DestroyPipelineCache(device_, kept_, nullptr);
    for (auto& [number, s] : stores_) destroy(s.buffer);
    for (Frame& f : frames_) {
      for (Buffer& b : f.data) destroy(b);
      for (Buffer& b : f.oldMeshes) destroy(b);
      for (Image& i : f.old) destroy(i);
      for (auto* all : {&f.pools, &f.oldPools}) for (VkDescriptorPool p : *all) vk.DestroyDescriptorPool(device_, p, nullptr);
      vk.DestroyFence(device_, f.done, nullptr);
      vk.DestroyQueryPool(device_, f.counters, nullptr);
      vk.DestroyQueryPool(device_, f.clock, nullptr);
      vk.DestroySemaphore(device_, f.acquired, nullptr);
    }
    for (VkDescriptorPool p : setPools_) vk.DestroyDescriptorPool(device_, p, nullptr);
    for (auto& [key, l] : layouts_) vk.DestroyPipelineLayout(device_, l, nullptr);
    for (auto& [key, l] : setLayouts_) vk.DestroyDescriptorSetLayout(device_, l, nullptr);
    for (auto& [kind, m] : spare_) vk.FreeMemory(device_, m.memory, nullptr);
    vk.DestroyCommandPool(device_, pool_, nullptr);
    vk.DestroyDevice(device_, nullptr);
  }
  if (!instance_) return;
  for (Window* w : {&window_, &second_}) if (w->surface) vk.DestroySurfaceKHR(instance_, w->surface, nullptr);
  if (messenger_) if (auto f = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vk.GetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"))) f(instance_, messenger_, nullptr);
  if (vk.DestroyInstance) vk.DestroyInstance(instance_, nullptr);
}

// --- memory ----------------------------------------------------------------------------------------

std::string Vulkan::allocate(const VkMemoryRequirements& need, VkMemoryPropertyFlags kind, Memory& out) {
  for (uint32_t k = 0; k < memories_.memoryTypeCount; k++) {
    if (!(need.memoryTypeBits >> k & 1) || (memories_.memoryTypes[k].propertyFlags & kind) != kind) continue;
    out.kind = k;
    out.size = (need.size + 0xFFFF) & ~VkDeviceSize(0xFFFF);  // rounded up, so that it fits for more things later
    if (const auto s = spare_.find({k, out.size}); s != spare_.end()) { out = s->second; spareSize_ -= out.size; spare_.erase(s); }
    else {
      made.memory++;
      VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, out.size, k};
      TRY(check(vk.AllocateMemory(device_, &a, nullptr, &out.memory), "getting graphics memory"));
    }
    // Some drivers have one kind of memory for everything. Then this can be a spare piece that was a picture before, and nobody has opened it yet.
    if (kind & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT && !out.at) TRY(check(vk.MapMemory(device_, out.memory, 0, VK_WHOLE_SIZE, 0, &out.at), "opening graphics memory"));
    return "";
  }
  return "graphics: no fitting kind of memory";
}
void Vulkan::release(Memory& m) {
  if (!m.memory) return;
  if (spareSize_ + m.size > 128u << 20) vk.FreeMemory(device_, m.memory, nullptr);
  else spare_.emplace(std::pair(m.kind, m.size), m), spareSize_ += m.size;
  m = {};
}
std::string Vulkan::makeBuffer(VkDeviceSize size, VkBufferUsageFlags use, Buffer& out) {
  VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  b.size = size; b.usage = use;
  TRY(check(vk.CreateBuffer(device_, &b, nullptr, &out.buffer), "making a buffer"));
  out.size = size;
  VkMemoryRequirements need;
  vk.GetBufferMemoryRequirements(device_, out.buffer, &need);
  TRY(allocate(need, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, out.memory));
  return check(vk.BindBufferMemory(device_, out.buffer, out.memory.memory, 0), "placing a buffer");
}
std::string Vulkan::makeImage(uint32_t width, uint32_t height, Pixels pixels, Image& out, VkFormat format) {
  out.width = width; out.height = height; out.pixels = pixels;
  out.format = format ? format : formatOf(pixels);
  const bool color = colorFormat(pixels);
  out.aspect = color ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT | (out.format == VK_FORMAT_D32_SFLOAT_S8_UINT ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
  VkFormatProperties can;
  vk.GetPhysicalDeviceFormatProperties(chip_, out.format, &can);
  if (!(can.optimalTilingFeatures & (color ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT : VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))) return std::string("graphics: this chip cannot draw on ") + name(pixels);
  VkImageCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  i.flags = color ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0;
  i.imageType = VK_IMAGE_TYPE_2D;
  i.format = out.format;
  i.extent = {width, height, 1};
  i.mipLevels = i.arrayLayers = 1;
  i.samples = VK_SAMPLE_COUNT_1_BIT;
  i.tiling = VK_IMAGE_TILING_OPTIMAL;
  i.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | (color ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
  TRY(check(vk.CreateImage(device_, &i, nullptr, &out.image), "making a picture"));
  VkMemoryRequirements need;
  vk.GetImageMemoryRequirements(device_, out.image, &need);
  TRY(allocate(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.memory));
  TRY(check(vk.BindImageMemory(device_, out.image, out.memory.memory, 0), "placing a picture"));
  VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  v.image = out.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = format ? format : viewOf(pixels);
  v.subresourceRange = {out.aspect, 0, 1, 0, 1};
  TRY(check(vk.CreateImageView(device_, &v, nullptr, &out.view), "looking at a picture"));
  // The program has not drawn here yet. Black, so that it is the same every time.
  to(out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  const VkClearColorValue black{};
  const VkClearDepthStencilValue zero{};
  if (color) vk.CmdClearColorImage(commands(), out.image, out.layout, &black, 1, &v.subresourceRange);
  else vk.CmdClearDepthStencilImage(commands(), out.image, out.layout, &zero, 1, &v.subresourceRange);
  return "";
}

// --- the command list ------------------------------------------------------------------------------

std::string Vulkan::waitFor(Frame& f) {
  if (!f.running) return "";
  const Doing doing(Work::Chip);
  const uint64_t seconds = checked_ ? 60 : 5;  // Vulkan's checker is for tests, and there the processor often plays the chip, with other work beside it
  const VkResult r = vk.WaitForFences(device_, 1, &f.done, VK_TRUE, seconds * 1'000'000'000);
  if (r == VK_TIMEOUT) return "graphics: the graphics chip did not finish in " + std::to_string(seconds) + " seconds";
  TRY(check(r, "waiting for the graphics chip"));
  f.running = false;
  if (uint64_t t[2]; tick_ > 0 && vk.GetQueryPoolResults(device_, f.clock, 0, 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
    const uint64_t from = std::max(t[0] & clockMask_, clockEnd_), to = t[1] & clockMask_;  // a list can begin while the chip still draws the one before
    if (to > from) made.chip += uint64_t(double(to - from) * tick_);
    clockEnd_ = to;
  }
  TRY(addUp(f));
  for (Buffer& b : f.data) b.used = 0;
  f.firstData = 0;
  for (VkDescriptorPool p : f.pools) TRY(check(vk.ResetDescriptorPool(device_, p, 0), "emptying a descriptor pool"));
  f.pool = 0;
  for (VkDescriptorPool p : f.oldPools) vk.DestroyDescriptorPool(device_, p, nullptr);
  f.oldPools.clear();
  for (Image& i : f.old) destroy(i);
  f.old.clear();
  for (Buffer& b : f.oldMeshes) destroy(b);
  f.oldMeshes.clear();
  return "";
}
std::string Vulkan::begin() {
  if (recording_) return "";
  Frame& f = frames_[frame_];
  TRY(waitFor(f));
  f.commands = f.both[0];
  for (VkCommandBuffer c : f.both) TRY(check(vk.ResetCommandBuffer(c, 0), "starting a command list"));
  VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
  TRY(check(vk.BeginCommandBuffer(f.commands, &b), "starting a command list"));
  recording_ = true;
  drawsInList_ = 0;
  if (f.counters) vk.CmdResetQueryPool(f.commands, f.counters, 0, COUNTERS);
  f.timed = false;
  if (tick_ > 0) { vk.CmdResetQueryPool(f.commands, f.clock, 0, 2); vk.CmdWriteTimestamp(f.commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, f.clock, 0); }
  settled_ = last_.stencilSet = false;
  if (sets_.size() > MOST_SETS) {  // many of them belong to pictures that are gone
    f.oldPools.insert(f.oldPools.end(), setPools_.begin(), setPools_.end());
    setPools_.clear(); sets_.clear(); setPool_ = 0;
  }
  return "";
}
std::string Vulkan::submit(VkSemaphore wait, VkSemaphore signal) {
  if (!recording_) return check(VK_SUCCESS, "");
  std::lock_guard hold(queueLock_);
  endRendering();
  endClock();
  Frame& f = frames_[frame_];
  recording_ = false;
  TRY(check(vk.EndCommandBuffer(f.commands), "ending a command list"));
  TRY(check(vk.ResetFences(device_, 1, &f.done), "resetting a fence"));
  const VkPipelineStageFlags at = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  s.commandBufferCount = 1; s.pCommandBuffers = &f.commands;
  if (wait) s.waitSemaphoreCount = 1, s.pWaitSemaphores = &wait, s.pWaitDstStageMask = &at;
  if (signal) s.signalSemaphoreCount = 1, s.pSignalSemaphores = &signal;
  TRY(check(vk.QueueSubmit(queue_, 1, &s, f.done), "sending work to the graphics chip"));
  f.running = true;
  frame_ = (frame_ + 1) % LISTS;
  return "";
}
void Vulkan::endClock() {
  Frame& f = frames_[frame_];
  if (tick_ > 0 && !f.timed) vk.CmdWriteTimestamp(f.commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, f.clock, 1);
  f.timed = true;
}
// The window may have no free picture for a while. The drawings do not need one, so the chip gets them before we ask for it.
std::string Vulkan::sendDrawings() {
  endRendering();
  endClock();
  Frame& f = frames_[frame_];
  if (f.commands == f.both[1]) return "";
  TRY(check(vk.EndCommandBuffer(f.commands), "ending a command list"));
  VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  s.commandBufferCount = 1; s.pCommandBuffers = &f.commands;
  TRY(check(vk.QueueSubmit(queue_, 1, &s, VK_NULL_HANDLE), "sending work to the graphics chip"));  // the fence of the rest of this list stands for both
  f.commands = f.both[1];
  VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
  settled_ = last_.stencilSet = false;
  return check(vk.BeginCommandBuffer(f.commands, &b), "starting a command list");
}
std::string Vulkan::makeCounters() {  // most games never count
  Frame& f = frames_[frame_];
  if (f.counters) return "";
  VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  q.queryType = VK_QUERY_TYPE_OCCLUSION; q.queryCount = COUNTERS;
  TRY(check(vk.CreateQueryPool(device_, &q, nullptr, &f.counters), "making counters"));
  endRendering();
  vk.CmdResetQueryPool(f.commands, f.counters, 0, COUNTERS);
  return "";
}
std::string Vulkan::addUp(Frame& f) {  // the chip has done this list
  if (f.counts.empty()) return "";
  std::vector<uint64_t> points(f.counts.size());
  TRY(check(vk.GetQueryPoolResults(device_, f.counters, 0, uint32_t(points.size()), 8 * points.size(), points.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT), "reading counters"));
  for (size_t k = 0; k < points.size(); k++) {
    Count& c = *f.counts[k];
    c.points += points[k];
    if (!--c.waiting && c.ended) c.then(c.points);
  }
  f.counts.clear();
  return "";
}
std::string Vulkan::lookAtCounts(bool all) {
  for (uint32_t k = 0; k < LISTS; k++) {  // the oldest first
    Frame& f = frames_[(uint32_t(frame_) + k) % LISTS];
    if (!f.running || f.counts.empty()) continue;
    if (!all && vk.GetFenceStatus(device_, f.done) == VK_NOT_READY) break;
    TRY(waitFor(f));
  }
  return "";
}
std::string Vulkan::startCount() { count_ = std::make_shared<Count>(); stopCounter(); return ""; }
std::string Vulkan::endCount(std::function<void(uint64_t)> then) {
  stopCounter();
  if (!count_) { then(0); return ""; }  // nothing was asked
  count_->then = std::move(then);
  count_->ended = true;
  if (!count_->waiting) count_->then(count_->points);
  count_ = nullptr;
  return "";
}
std::string Vulkan::counts(bool all) {
  const auto& c = frames_[frame_].counts;
  if (recording_ && std::any_of(c.begin(), c.end(), [](const auto& x) { return x->ended; })) TRY(finish());
  return lookAtCounts(all);
}
std::string Vulkan::finish() { return submit(VK_NULL_HANDLE, VK_NULL_HANDLE); }

// What the chip does with a picture in each of its states. Only that must be done before the next step begins: the chip can already work out where the triangles
// of the next drawing are while it still paints the one before.
struct Use { VkPipelineStageFlags stages; VkAccessFlags reads, writes; };
static Use useOf(VkImageLayout l, VkPipelineStageFlags readers) {
  switch (l) {
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL: return {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL: return {VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0};
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: return {VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT};
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL: case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL: if (readers) return {readers, VK_ACCESS_SHADER_READ_BIT, 0}; break;
    default: break;
  }
  return {VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_MEMORY_WRITE_BIT};  // a new picture, or one of the window
}
void Vulkan::barrier(VkImage image, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to, uint32_t levels, uint32_t layers, VkPipelineStageFlags readBefore, VkPipelineStageFlags readAfter) {
  const Use before = useOf(from, readBefore), after = useOf(to, readAfter);
  VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.srcAccessMask = before.writes;
  b.dstAccessMask = after.reads | after.writes;
  b.oldLayout = from; b.newLayout = to;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {aspect, 0, levels, 0, layers};
  vk.CmdPipelineBarrier(commands(), before.stages, after.stages, 0, 0, nullptr, 0, nullptr, 1, &b);
}
void Vulkan::to(Image& i, VkImageLayout layout, VkPipelineStageFlags readers) {
  const bool paints = layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL || layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  if (i.clearing && !paints) clearNow(i);
  barrier(i.image, i.aspect, i.layout, layout, i.levels, i.layers, i.readers, readers);
  i.layout = layout; i.readers = readers;
}
void Vulkan::clearNow(Image& i) {
  const VkImageAspectFlags what = std::exchange(i.clearing, 0);
  if (!what) return;
  to(i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  const VkImageSubresourceRange all{what, 0, 1, 0, 1};
  if (what & VK_IMAGE_ASPECT_COLOR_BIT) {
    VkClearColorValue v;
    memcpy(v.float32, i.color.data(), sizeof v.float32);
    if (i.pixels == Pixels::Rgba8Srgb) for (int k = 0; k < 3; k++) {  // as when drawing. Our picture itself does not know that it is sRGB
      const float x = std::clamp(i.color[k], 0.0f, 1.0f);
      v.float32[k] = x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1 / 2.4f) - 0.055f;
    }
    vk.CmdClearColorImage(commands(), i.image, i.layout, &v, 1, &all);
  } else vk.CmdClearDepthStencilImage(commands(), i.image, i.layout, &i.depth, 1, &all);
}

std::string Vulkan::picture(const Target& t, Image*& out) {
  Image& i = pictures_[t.address];
  if (i.image && (i.width != t.width || i.height != t.height || i.pixels != t.pixels)) {  // the program uses this memory for something else now
    endRendering();
    frames_[frame_].old.push_back(i);
    i = {};
  }
  if (!i.image) { endRendering(); TRY(makeImage(t.width, t.height, t.pixels, i)); }
  out = &i;
  return "";
}

std::string Vulkan::clear(const Target& color, const float* rgba, const Target& depth, const float* depthValue, const uint32_t* stencilValue) {
  TRY(begin());
  const auto inUse = [&](const Target& t) { return renderingDepth_ == t || std::find(renderingColors_.begin(), renderingColors_.end(), t) != renderingColors_.end(); };
  if ((rgba && inUse(color)) || ((depthValue || stencilValue) && inUse(depth))) endRendering();
  if (rgba) {
    Image* i;
    TRY(picture(color, i));
    i->clearing = VK_IMAGE_ASPECT_COLOR_BIT;
    std::copy(rgba, rgba + 4, i->color.begin());
  }
  if (depthValue || stencilValue) {
    Image* i;
    TRY(picture(depth, i));
    i->clearing |= i->aspect & ((depthValue ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (stencilValue ? VK_IMAGE_ASPECT_STENCIL_BIT : 0));
    if (depthValue) i->depth.depth = std::clamp(*depthValue, 0.0f, 1.0f);
    if (stencilValue) i->depth.stencil = *stencilValue;
  }
  return "";
}

std::string Vulkan::copy(const Target& from, const Target& to) {
  if (from.address == to.address) return "";
  TRY(begin());
  endRendering();
  Image *a, *b;
  TRY(picture(from, a));
  TRY(picture(to, b));
  this->to(*a, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  this->to(*b, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  if (a->format != b->format) return copyPart(*a, {a->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : a->aspect, 0, 0, 1}, *b, {b->aspect, 0, 0, 1}, {}, {from.width, from.height, 1});
  VkImageCopy c{};
  c.srcSubresource = c.dstSubresource = {a->aspect, 0, 0, 1};
  c.extent = {from.width, from.height, 1};
  vk.CmdCopyImage(commands(), a->image, a->layout, b->image, b->layout, 1, &c);
  return "";
}

// --- drawing ---------------------------------------------------------------------------------------

std::string Vulkan::upload(const void* data, size_t size, VkBuffer& buffer, VkDeviceSize& offset) {
  std::vector<Buffer>& all = frames_[frame_].data;
  size_t& first = frames_[frame_].firstData;
  while (first < all.size() && all[first].size - std::min(all[first].size, all[first].used) < 256) first++;  // full
  auto b = std::find_if(all.begin() + ptrdiff_t(first), all.end(), [&](const Buffer& x) { return x.used + size <= x.size; });
  if (b == all.end()) {
    Buffer fresh;
    TRY(makeBuffer(std::max<VkDeviceSize>(4 << 20, size), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, fresh));
    all.push_back(fresh);
    b = all.end() - 1;
  }
  if (data) memcpy(static_cast<uint8_t*>(b->memory.at) + b->used, data, size);  // without data: only room
  buffer = b->buffer;
  offset = b->used;
  b->used = (b->used + size + 255) & ~VkDeviceSize(255);  // no chip needs uniform numbers at a rounder place than this
  return "";
}

VkBlendFactor factor(uint32_t f, bool& known) {
  switch (f) {
    case 0: return VK_BLEND_FACTOR_ZERO; case 1: return VK_BLEND_FACTOR_ONE;
    case 2: return VK_BLEND_FACTOR_SRC_COLOR; case 3: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_SRC_ALPHA; case 5: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_DST_ALPHA; case 7: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 8: return VK_BLEND_FACTOR_DST_COLOR; case 9: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case 13: return VK_BLEND_FACTOR_CONSTANT_COLOR; case 14: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case 19: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case 20: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
  }
  known = false;
  return VK_BLEND_FACTOR_ZERO;
}

std::string Vulkan::setLayout(uint32_t stage, const Shader& s, VkDescriptorSetLayout& out) {
  const uint32_t which = s.blocks | (s.registers ? 1u << REGISTER_BINDING : 0);
  VkDescriptorSetLayout& l = setLayouts_[{stage, which, uint32_t(s.samplings.size())}];
  if (!l) {
    std::vector<VkDescriptorSetLayoutBinding> all;
    for (uint32_t n = 0; n <= REGISTER_BINDING; n++) if (which >> n & 1) all.push_back({n, moves(s) ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VkShaderStageFlags(stage ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT), nullptr});
    for (uint32_t n = 0; n < s.samplings.size(); n++) all.push_back({TEXTURE_BINDING + n, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VkShaderStageFlags(stage ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT), nullptr});
    VkDescriptorSetLayoutCreateInfo i{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    i.bindingCount = uint32_t(all.size()); i.pBindings = all.data();
    TRY(check(vk.CreateDescriptorSetLayout(device_, &i, nullptr, &l), "describing what a shader reads"));
  }
  out = l;
  return "";
}
std::string Vulkan::roomForSet(std::vector<VkDescriptorPool>& pools, size_t& pool, VkDescriptorSetLayout layout, VkDescriptorSet& out) {
  for (int k = 0;; k++) {
    if (pool == pools.size()) {
      const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4096}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 4096}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4096}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 64}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 192}};
      VkDescriptorPoolCreateInfo p{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
      p.maxSets = 1024; p.poolSizeCount = uint32_t(std::size(sizes)); p.pPoolSizes = sizes;
      VkDescriptorPool fresh;
      TRY(check(vk.CreateDescriptorPool(device_, &p, nullptr, &fresh), "making a descriptor pool"));
      pools.push_back(fresh);
    }
    VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pools[pool], 1, &layout};
    const VkResult r = vk.AllocateDescriptorSets(device_, &a, &out);
    if (r == VK_SUCCESS) return "";
    if (k || (r != VK_ERROR_OUT_OF_POOL_MEMORY && r != VK_ERROR_FRAGMENTED_POOL)) return check(r, "making a descriptor set");
    pool++;  // this one is full
  }
}
std::string Vulkan::bindUniforms(const Draw& d, const Way& way) {
  if (d.uniforms.empty() && d.textures.empty()) return "";
  Frame& f = frames_[frame_];
  VkDescriptorSet sets[2];
  uint32_t offsets[2 * (REGISTER_BINDING + 1)], moving = 0;
  for (uint32_t stage = 0; stage < 2; stage++) {
    VkDescriptorBufferInfo places[REGISTER_BINDING + 1];
    uint32_t there = 0;  // which bindings
    for (const Uniform& u : d.uniforms) if (u.stage == stage) {
      VkDescriptorBufferInfo& p = places[u.binding];
      p.range = std::min(u.size, uniformLimit_);
      TRY(upload(u.data, p.range, p.buffer, p.offset));
      there |= 1u << u.binding;
    }
    setKey_.clear();
    setKey_.push_back(uint64_t(way.sets[stage]));
    if (way.moves[stage]) for (uint32_t n = 0; n <= REGISTER_BINDING; n++) if (there >> n & 1) {  // in the order of their numbers, as Vulkan wants the places
      setKey_.push_back(uint64_t(places[n].buffer)); setKey_.push_back(uint64_t(places[n].range) << 8 | n);
      offsets[moving++] = uint32_t(places[n].offset);
      places[n].offset = 0;
    }
    for (size_t n = 0; n < d.textures.size(); n++) if (d.textures[n].stage == stage) {
      setKey_.push_back(lookNumbers_[n][0]); setKey_.push_back(lookNumbers_[n][1] << 32 | d.textures[n].binding); setKey_.push_back(uint64_t(looks_[n].sampler)); setKey_.push_back(uint64_t(looks_[n].imageLayout));
    }
    if (way.moves[stage]) {
      const auto [known, fresh] = sets_.try_emplace(setKey_, VK_NULL_HANDLE);
      if (!fresh && known->second) { sets[stage] = known->second; continue; }
      TRY(roomForSet(setPools_, setPool_, way.sets[stage], known->second));
      sets[stage] = known->second;
    } else TRY(roomForSet(f.pools, f.pool, way.sets[stage], sets[stage]));
    made.sets++;
    std::vector<VkWriteDescriptorSet> writes;
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = sets[stage]; w.descriptorCount = 1;
    w.descriptorType = way.moves[stage] ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    for (uint32_t n = 0; n <= REGISTER_BINDING; n++) if (there >> n & 1) { w.dstBinding = n; w.pBufferInfo = &places[n]; writes.push_back(w); }
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w.pBufferInfo = nullptr;
    for (size_t n = 0; n < d.textures.size(); n++) if (d.textures[n].stage == stage) { w.dstBinding = d.textures[n].binding; w.pImageInfo = &looks_[n]; writes.push_back(w); }
    if (!writes.empty()) vk.UpdateDescriptorSets(device_, uint32_t(writes.size()), writes.data(), 0, nullptr);
  }
  vk.CmdBindDescriptorSets(commands(), VK_PIPELINE_BIND_POINT_GRAPHICS, way.layout, 0, 2, sets, moving, offsets);
  return "";
}

// --- textures --------------------------------------------------------------------------------------

// Does the chip mix the points of such a texture, when it is shown larger or smaller?
bool Vulkan::mixes(VkFormat format) {
  const auto [known, fresh] = mixes_.try_emplace(format, false);
  if (fresh) {
    VkFormatProperties can;
    vk.GetPhysicalDeviceFormatProperties(chip_, format, &can);
    known->second = can.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT && !(fewMixes_ && (format == VK_FORMAT_R32_SFLOAT || format == VK_FORMAT_R32G32_SFLOAT || format == VK_FORMAT_R32G32B32A32_SFLOAT));
  }
  return known->second;
}
// 32 bits to 16. Larger numbers than fit become the largest one.
static uint16_t halfOf(float f) {
  uint32_t v; memcpy(&v, &f, 4);
  const uint32_t sign = v >> 16 & 0x8000;
  v &= 0x7FFFFFFF;
  if (v > 0x7F800000) return uint16_t(sign | 0x7E00);
  if (v == 0x7F800000) return uint16_t(sign | 0x7C00);
  if (v >= 0x477FF000) return uint16_t(sign | 0x7BFF);
  if (v < 0x38800000) return uint16_t(sign | uint32_t(std::lrint(std::ldexp(std::fabs(f), 24))));
  const uint32_t up = v + 0xFFF + (v >> 13 & 1);  // to the nearest, and from the middle to the even one
  return uint16_t(sign | (up - 0x38000000) >> 13);
}

// mixed: the program wants its points mixed.
std::string Vulkan::makeTexture(const Texture& t, Image& out, bool mixed) {
  VkFormat format = formatOf(t.points, t.numbers);
  size_t smaller = 1;
  // Adreno chips do not mix 32 bit numbers, and the console does. Games keep tables for light in them. With 16 bits every chip mixes.
  if (mixed && t.numbers == Form::Float && !mixes(format)) {
    const VkFormat half = format == VK_FORMAT_R32_SFLOAT ? VK_FORMAT_R16_SFLOAT : format == VK_FORMAT_R32G32_SFLOAT ? VK_FORMAT_R16G16_SFLOAT : format == VK_FORMAT_R32G32B32A32_SFLOAT ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_UNDEFINED;
    if (half && mixes(half)) {
      format = half;
      std::vector<uint8_t> less(t.bytes.size() / 2);
      for (size_t k = 0; k + 4 <= t.bytes.size(); k += 4) { float f; memcpy(&f, &t.bytes[k], 4); const uint16_t h = halfOf(f); memcpy(&less[k / 2], &h, 2); }
      t.bytes = std::move(less);
      smaller = 2;
    }
  }
  const bool block = t.points >= Points::Bc1 && t.points <= Points::Bc5, solid = t.shape == TextureKind::Solid, depth = t.points >= Points::Depth16;
  const std::string what = "textures of format " + std::to_string(int(t.points)) + "/" + std::to_string(int(t.numbers));
  if (block && !packed_) return "graphics: this chip cannot read packed textures (BC)";
  VkFormatProperties can;
  vk.GetPhysicalDeviceFormatProperties(chip_, format, &can);
  if (!(can.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) || !(can.optimalTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_DST_BIT)) return "graphics: this chip cannot read " + what;
  out.width = t.width; out.height = t.height; out.format = format;
  out.levels = uint32_t(t.levels.size()); out.layers = t.layers;
  out.aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
  VkImageCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  i.flags = t.shape == TextureKind::Cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
  i.imageType = solid ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
  i.format = format;
  i.extent = {t.width, t.height, t.depth};
  i.mipLevels = out.levels; i.arrayLayers = out.layers;
  i.samples = VK_SAMPLE_COUNT_1_BIT;
  i.tiling = VK_IMAGE_TILING_OPTIMAL;
  i.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  TRY(check(vk.CreateImage(device_, &i, nullptr, &out.image), "making a texture"));
  VkMemoryRequirements need;
  vk.GetImageMemoryRequirements(device_, out.image, &need);
  TRY(allocate(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.memory));
  TRY(check(vk.BindImageMemory(device_, out.image, out.memory.memory, 0), "placing a texture"));
  VkBuffer buffer;
  VkDeviceSize start;
  TRY(upload(t.bytes.data(), t.bytes.size(), buffer, start));
  to(out, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  std::vector<VkBufferImageCopy> parts;
  for (uint32_t n = 0; n < out.levels; n++) {
    VkBufferImageCopy c{};
    c.bufferOffset = start + t.levels[n] / smaller;
    c.imageSubresource = {out.aspect, n, 0, out.layers};
    c.imageExtent = {std::max(1u, t.width >> n), std::max(1u, t.height >> n), std::max(1u, t.depth >> n)};
    parts.push_back(c);
  }
  vk.CmdCopyBufferToImage(commands(), buffer, out.image, out.layout, uint32_t(parts.size()), parts.data());
  to(out, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  t.bytes = {};
  made.textures++;
  return "";
}

std::string Vulkan::sampler(const Sampler& s, bool whole, VkSampler& out) {
  for (const auto& x : lastSamplers_) if (x.made && x.whole == whole && x.how == s) { out = x.made; return ""; }
  TRY(makeSampler(s, whole, out));
  lastSamplers_[oldestSampler_++ % lastSamplers_.size()] = {s, whole, out};
  return "";
}
std::string Vulkan::makeSampler(const Sampler& s, bool whole, VkSampler& out) {
  VkSamplerCreateInfo i{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  VkSamplerAddressMode modes[3];
  for (int k = 0; k < 3; k++) switch (s.outside[k]) {
    case 0: modes[k] = VK_SAMPLER_ADDRESS_MODE_REPEAT; break;
    case 1: modes[k] = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; break;
    case 2: modes[k] = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; break;
    case 3: if (!mirrorsOnce_) return "graphics: this chip cannot mirror a texture only once"; modes[k] = VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE; break;
    default: modes[k] = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  }
  i.addressModeU = modes[0]; i.addressModeV = modes[1]; i.addressModeW = modes[2];
  i.magFilter = s.larger && !whole ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;  // whole numbers are never mixed
  i.minFilter = s.smaller && !whole ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
  i.mipmapMode = s.levels == 2 && !whole ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
  i.mipLodBias = std::clamp(s.moved, -movedLimit_, movedLimit_);
  // Only together with mixing. A program may ask for the nearest point and for this, too: then the console shows sharp points, but Qualcomm's driver mixes them.
  const float slanted = std::min(float(1 << s.slanted), slantedLimit_);
  i.anisotropyEnable = slanted > 1 && i.magFilter == VK_FILTER_LINEAR && i.minFilter == VK_FILTER_LINEAR; i.maxAnisotropy = i.anisotropyEnable ? slanted : 1;
  i.compareEnable = s.compares; i.compareOp = VkCompareOp(s.compare);  // the same numbers
  i.minLod = s.levels ? s.lowest : 0; i.maxLod = s.levels ? s.highest : i.magFilter == i.minFilter ? 0 : 0.25f;  // with 0.25 the chip still knows whether the texture is made larger or smaller
  static constexpr VkBorderColor BORDERS[2][3] = {{VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK, VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE}, {VK_BORDER_COLOR_INT_TRANSPARENT_BLACK, VK_BORDER_COLOR_INT_OPAQUE_BLACK, VK_BORDER_COLOR_INT_OPAQUE_WHITE}};
  i.borderColor = BORDERS[whole][s.border];
  std::string key;
  auto add = [&](const auto& v) { key.append(reinterpret_cast<const char*>(&v), sizeof v); };
  add(modes); add(i.magFilter); add(i.minFilter); add(i.mipmapMode); add(i.mipLodBias); add(i.maxAnisotropy); add(i.compareEnable); add(i.compareOp); add(i.minLod); add(i.maxLod); add(i.borderColor);
  VkSampler& x = samplers_[key];
  if (!x) TRY(check(vk.CreateSampler(device_, &i, nullptr, &x), "making a way of reading textures"));
  out = x;
  return "";
}

// Copies what the program drew on parts of a texture to where the shader looks for it. Only what changed since the last time.
std::string Vulkan::copyPart(const Image& i, const VkImageSubresourceLayers& from, const Image& all, const VkImageSubresourceLayers& into, VkOffset3D at, VkExtent3D size) {
  if (from.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT ? all.format == i.format && i.aspect == all.aspect : all.aspect == VK_IMAGE_ASPECT_COLOR_BIT) {
    if (all.format != i.format && (i.format == VK_FORMAT_R32_SFLOAT || i.format == VK_FORMAT_R32G32_SFLOAT || i.format == VK_FORMAT_R32G32B32A32_SFLOAT) && (all.format == VK_FORMAT_R16_SFLOAT || all.format == VK_FORMAT_R16G16_SFLOAT || all.format == VK_FORMAT_R16G16B16A16_SFLOAT)) {  // see makeTexture
      const VkOffset3D end{int32_t(size.width), int32_t(size.height), 1};
      const VkImageBlit b{from, {{}, end}, into, {at, {at.x + end.x, at.y + end.y, at.z + 1}}};
      vk.CmdBlitImage(commands(), i.image, i.layout, all.image, all.layout, 1, &b, VK_FILTER_NEAREST);
      return "";
    }
    const VkImageCopy c{from, {}, into, at, size};
    vk.CmdCopyImage(commands(), i.image, i.layout, all.image, all.layout, 1, &c);
  } else {  // depth and color cannot be copied to each other directly
    VkBuffer buffer; VkDeviceSize start;
    TRY(upload(nullptr, size_t(i.width) * i.height * 4, buffer, start));
    const VkBufferImageCopy out{start, 0, 0, from, {}, size}, in{start, 0, 0, into, at, size};
    vk.CmdCopyImageToBuffer(commands(), i.image, i.layout, buffer, 1, &out);
    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT};
    vk.CmdPipelineBarrier(commands(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
    vk.CmdCopyBufferToImage(commands(), buffer, all.image, all.layout, 1, &in);
  }
  return "";
}
std::string Vulkan::moveBytes(Image& from, Image& to, const std::shared_ptr<const std::vector<uint32_t>>& words) {
  const VkDeviceSize size = 4 * words->size();
  Buffer& table = tables_[words];
  if (!table.buffer) { TRY(makeBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, table)); memcpy(table.memory.at, words->data(), size); }
  VkBuffer a, b;
  VkDeviceSize atA, atB;
  TRY(upload(nullptr, size, a, atA));
  TRY(upload(nullptr, size, b, atB));
  const VkBufferImageCopy out{atA, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {from.width, from.height, 1}}, in{atB, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {to.width, to.height, 1}};
  vk.CmdCopyImageToBuffer(commands(), from.image, from.layout, a, 1, &out);
  afterSmall(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
  const uint32_t n = uint32_t(words->size()), row = 65536 / 64;
  TRY(runSmall(Reorder, {}, {{{a, atA, size}, {b, atB, size}, {table.buffer, 0, size}}}, &n, 4, std::min(row, (n + 63) / 64), (n + 65535) / 65536));
  afterSmall(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
  vk.CmdCopyBufferToImage(commands(), b, to.image, to.layout, 1, &in);
  return "";
}
std::string Vulkan::putTogether(const TextureUse& u, Image& all) {
  for (const TextureUse::Part& p : u.parts) {
    uint64_t& has = all.parts[p.level | p.layer << 4 | p.y << 17];
    if (has == p.version) continue;
    endRendering();
    Image* i;
    TRY(picture(p.target, i));
    to(*i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    to(all, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const bool solid = u.texture->shape == TextureKind::Solid, depth = i->aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
    const VkImageSubresourceLayers from{depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) : i->aspect, 0, 0, 1}, into{all.aspect, p.level, solid ? 0 : p.layer, 1};
    const VkOffset3D at{0, int32_t(p.y), solid ? int32_t(p.layer) : 0};
    const VkExtent3D size{i->width, i->height, 1};
    if (p.words) TRY(moveBytes(*i, all, p.words)); else TRY(copyPart(*i, from, all, into, at, size));
    to(*i, depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);  // the same draw may also read it directly
    has = p.version;
  }
  if (all.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) to(all, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  return "";
}

std::string Vulkan::prepareTexture(const TextureUse& u, VkDescriptorImageInfo& out, std::array<uint64_t, 2>& number) {
  Image* i;
  if (u.texture) {
    i = &textures_[u.texture->id];
    if (!i->image) { endRendering(); TRY(makeTexture(*u.texture, *i, u.parts.empty() && (u.sampler.larger || u.sampler.smaller))); }
    if (!u.parts.empty()) TRY(putTogether(u, *i));
  } else {
    TRY(picture(u.drawn, i));
    const bool depth = i->aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
    const VkPipelineStageFlags readers = u.stage ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
    if (u.compares && !depth) return "this program cannot draw yet: comparing with a picture that has no depth";
    const VkImageLayout layout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (i->layout != layout || i->clearing || readers & ~i->readers) { endRendering(); to(*i, layout, i->layout == layout ? readers | i->readers : readers); }
  }
  // Which part of a point goes where. A drawn picture can also be seen with and without sRGB.
  const uint32_t key = u.order[0] | u.order[1] << 3 | u.order[2] << 6 | u.order[3] << 9 | uint32_t(u.srgb) << 12 | uint32_t(u.list) << 13;
  if (!i->number) i->number = ++imagesRead_;
  number = {i->number, key};
  VkImageView& view = i->views[key];
  if (!view) {
    static constexpr VkComponentSwizzle PARTS[] = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE};
    VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    v.image = i->image;
    const TextureKind::Shape shape = u.texture ? u.texture->shape : u.list ? TextureKind::Flats : TextureKind::Flat;
    v.viewType = shape == TextureKind::Solid ? VK_IMAGE_VIEW_TYPE_3D : shape == TextureKind::Cube ? VK_IMAGE_VIEW_TYPE_CUBE : shape == TextureKind::Flats ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    v.format = u.srgb ? VK_FORMAT_R8G8B8A8_SRGB : i->format;
    v.components = {PARTS[u.order[0]], PARTS[u.order[1]], PARTS[u.order[2]], PARTS[u.order[3]]};
    v.subresourceRange = {i->aspect & (VK_IMAGE_ASPECT_COLOR_BIT | VK_IMAGE_ASPECT_DEPTH_BIT), 0, i->levels, 0, i->layers};
    TRY(check(vk.CreateImageView(device_, &v, nullptr, &view), "looking at a texture"));
  }
  const bool whole = u.texture && (u.texture->numbers == Form::Uint || u.texture->numbers == Form::Sint);
  if ((u.sampler.larger || u.sampler.smaller || u.sampler.levels == 2) && !whole) {
    if (!mixes(i->format)) {
      if (!rougher || !rougher("this chip takes the nearest point of a texture of Vulkan format " + std::to_string(i->format) + ", and does not mix")) return "graphics: this chip cannot mix the points of a texture of Vulkan format " + std::to_string(i->format);
      Sampler simple = u.sampler;
      simple.larger = simple.smaller = simple.slanted = 0; simple.levels = std::min<uint8_t>(simple.levels, 1);
      out.imageView = view; out.imageLayout = i->layout;
      return sampler(simple, whole, out.sampler);
    }
  }
  out.imageView = view; out.imageLayout = i->layout;
  return sampler(u.sampler, whole, out.sampler);
}

void Vulkan::forget(uint64_t texture) {
  const auto i = textures_.find(texture);
  if (i == textures_.end()) return;
  if (begin().empty()) frames_[frame_].old.push_back(i->second);  // the chip may still be reading it. An error of begin() comes again with the next draw
  textures_.erase(i);
}

VkFormat vertexFormat(const Attribute& a) {
  static constexpr VkFormat ALL[3][3][5] = {  // 8, 16, 32 bits; 1, 2, 4 parts; Unorm, Snorm, Uint, Sint, Float
    {{VK_FORMAT_R8_UNORM, VK_FORMAT_R8_SNORM, VK_FORMAT_R8_UINT, VK_FORMAT_R8_SINT, VK_FORMAT_UNDEFINED},
     {VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8_SINT, VK_FORMAT_UNDEFINED},
     {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SNORM, VK_FORMAT_R8G8B8A8_UINT, VK_FORMAT_R8G8B8A8_SINT, VK_FORMAT_UNDEFINED}},
    {{VK_FORMAT_R16_UNORM, VK_FORMAT_R16_SNORM, VK_FORMAT_R16_UINT, VK_FORMAT_R16_SINT, VK_FORMAT_R16_SFLOAT},
     {VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16_SINT, VK_FORMAT_R16G16_SFLOAT},
     {VK_FORMAT_R16G16B16A16_UNORM, VK_FORMAT_R16G16B16A16_SNORM, VK_FORMAT_R16G16B16A16_UINT, VK_FORMAT_R16G16B16A16_SINT, VK_FORMAT_R16G16B16A16_SFLOAT}},
    {{VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_FORMAT_R32_UINT, VK_FORMAT_R32_SINT, VK_FORMAT_R32_SFLOAT},
     {VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32_SINT, VK_FORMAT_R32G32_SFLOAT},
     {VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_FORMAT_R32G32B32A32_UINT, VK_FORMAT_R32G32B32A32_SINT, VK_FORMAT_R32G32B32A32_SFLOAT}}};
  if (a.parts == 3) return a.kind == Attribute::Uint ? VK_FORMAT_R32G32B32_UINT : a.kind == Attribute::Sint ? VK_FORMAT_R32G32B32_SINT : VK_FORMAT_R32G32B32_SFLOAT;
  return ALL[a.bits / 16][a.parts / 2][a.kind];
}

// REMEMBERED: CMake looks for this word and the next one. If something between them changes, what older versions remembered is not used.
// What belongs to a way of drawing, and nothing else.
template <class Do, class D> void eachPart(Do& with, D& d) {
  with(d.primitive); with(d.attributes); with(d.stride); with(d.instanceStride); with(d.depth.pixels);
  with(d.depthTest); with(d.depthWrite); with(d.depthCompare); with(d.stencil); with(d.offset); with(d.anyDepth); with(d.cullFront); with(d.cullBack); with(d.clockwise);
  for (auto* s : {&d.front, &d.back}) { with(s->compare); with(s->fail); with(s->depthFail); with(s->pass); }
}
Vulkan::Order::Order(Way* w, const Draw& from, const Shader& v, const Shader& p) : way(w), d{}, vertex(v), pixel(p) {
  Pack put; eachPart(put, from);
  Unpack get{put.out}; eachPart(get, d);
  d.colors = from.colors;
}
// The notes have two kinds of pieces: 's', the fingerprint of a shader and the shader, and 'w', the fingerprints of two shaders and the rest.
void Vulkan::note(const Draw& d) {
  if (keep_.empty() || !later_) return;
  Pack way;
  way('w');
  {
    std::lock_guard hold(noting_);
    for (const Shader* s : {d.vertexShader, d.pixelShader}) {
      const uint64_t print = contentOf(*s);
      way(print);
      if (!noted_.insert(print).second) continue;
      Pack put;
      put('s'); put(print); each(put, *s);
      notes_.add(std::move(put.out));
    }
  }
  eachPart(way, d);
  way(uint32_t(d.colors.size()));
  for (const Canvas& c : d.colors) { way(c.target.address != 0); way(c.target.pixels); way(c.channels); way(c.blend); way(c.blendControl); }
  notes_.add(std::move(way.out));
}
void Vulkan::remember() {
  std::unordered_map<uint64_t, Shader> all;
  for (const std::string& piece : notes_.open(keep_ + ".ways")) {
    Unpack get{piece};
    char kind = 0;
    get(kind);
    if (kind == 's') {
      uint64_t print = 0;
      Shader s;
      get(print); each(get, s);
      if (get.all()) all[print] = std::move(s), noted_.insert(print);
      continue;
    }
    uint64_t prints[2]{};
    Draw d{};
    uint32_t colors = 0;
    get(prints[0]); get(prints[1]); eachPart(get, d); get(colors);
    for (uint32_t n = 0; n < colors && get.good && n < 8; n++) {
      Canvas c;
      bool there = false;
      get(there); get(c.target.pixels); get(c.channels); get(c.blend); get(c.blendControl);
      c.target.address = there;  // only whether there is one matters
      d.colors.push_back(c);
    }
    const auto v = all.find(prints[0]), p = all.find(prints[1]);
    if (kind != 'w' || !get.all() || v == all.end() || p == all.end()) continue;
    d.vertexShader = &v->second; d.pixelShader = &p->second;
    Way& way = pipelines_[keyOf(d)];
    if (way.layout || !layout(d, way).empty()) continue;
    way.remembered = true;
    orders_.emplace_back(&way, d, v->second, p->second);
  }
  prints_.clear();  // those shaders go away now
  untried_ = made.remembered = uint32_t(orders_.size());
  if (!untried_) notes_.trust();
}
// REMEMBERED
const std::string& Vulkan::keyOf(const Draw& d) {
  keyRoom_.clear();
  auto add = [&](const auto& v) { keyRoom_.append(reinterpret_cast<const char*>(&v), sizeof v); };
  add(shaderPrint(*d.vertexShader)); add(shaderPrint(*d.pixelShader)); add(d.primitive); add(d.stride); add(d.instanceStride); add(d.depth.pixels);
  add(d.colors.size());
  for (const Canvas& c : d.colors) { add(c.target.pixels); if (c.target.address) add(c.channels), add(c.blend ? c.blendControl : ~0u); }
  if (d.stencil) for (const StencilSide* s : {&d.front, &d.back}) add(s->compare | s->fail << 3 | s->depthFail << 6 | s->pass << 9);
  add(uint32_t(d.depthTest) | uint32_t(d.depthWrite) << 1 | d.depthCompare << 2 | uint32_t(d.cullFront) << 5 | uint32_t(d.cullBack) << 6 | uint32_t(d.clockwise) << 7 | uint32_t(d.stencil) << 8 | uint32_t(d.offset) << 9 | uint32_t(d.anyDepth) << 10);
  for (const Attribute& a : d.attributes) add(a);
  return keyRoom_;
}
std::string Vulkan::layout(const Draw& d, Way& p) {
  TRY(setLayout(0, *d.vertexShader, p.sets[0]));
  TRY(setLayout(1, *d.pixelShader, p.sets[1]));
  VkPipelineLayout& layout = layouts_[{p.sets[0], p.sets[1]}];
  if (!layout) {
    const VkPushConstantRange settings[] = {{VK_SHADER_STAGE_VERTEX_BIT, 0, 8}, {VK_SHADER_STAGE_FRAGMENT_BIT, PIXEL_CONSTANTS, 4}};
    VkPipelineLayoutCreateInfo l{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    l.setLayoutCount = 2; l.pSetLayouts = p.sets;
    l.pushConstantRangeCount = 2; l.pPushConstantRanges = settings;
    TRY(check(vk.CreatePipelineLayout(device_, &l, nullptr, &layout), "making a pipeline layout"));
  }
  p.layout = layout;
  p.moves[0] = moves(*d.vertexShader); p.moves[1] = moves(*d.pixelShader);
  return "";
}
std::string Vulkan::pipeline(const Draw& d, Way*& out) {
  Way& p = pipelines_[keyOf(d)];
  out = &p;
  if (p.layout) return "";
  const Doing doing(Work::Shaders);
  TRY(layout(d, p));
  if (!later_) { prepareNow(d, p); return ""; }
  Order o(&p, d, *d.vertexShader, *d.pixelShader);
  { std::lock_guard hold(ordering_); orders_.push_front(std::move(o)); }  // before the remembered ones: this is needed now
  ordered_.notify_all();  // not every helper takes every order
  return "";
}
void Vulkan::prepareNow(const Draw& d, Way& p) {
  const auto began = std::chrono::steady_clock::now();
  if (slowly_) std::this_thread::sleep_for(std::chrono::milliseconds(slowly_));
  std::string e = prepare(d, p);
  const uint32_t took = uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count());
  if (e.empty() && !p.remembered) note(d);
  made.ways++; made.wayTime += took;
  for (uint32_t most = made.slowestWay; took > most && !made.slowestWay.compare_exchange_weak(most, took);) {}
  { std::lock_guard hold(ordering_); p.error = std::move(e); p.ready = true; }
  readyNow_.notify_all();
  if (p.remembered) { made.early++; if (!--untried_) notes_.trust(); }
}
// A thread of its own. Only prepare() and what it uses may be touched here.
void Vulkan::prepareLater(bool always) {
#if defined(__linux__)
  pthread_setname_np(pthread_self(), "preparing");  // for reports of a crash
  auto gentle = [is = false](bool wanted) mutable { if (is != wanted) setpriority(PRIO_PROCESS, 0, wanted ? 5 : 0), is = wanted; };  // on Linux this is only about this thread
#endif
  for (;;) {
    std::unique_lock hold(ordering_);
    ordered_.wait(hold, [&] { return stop_ || (!orders_.empty() && (always || !started || !orders_.front().way->remembered)); });
    if (stop_) return;
#if defined(__linux__)
    gentle(started && orders_.front().way->remembered);  // the threads that draw go first, but not if a thing is missing in the picture until this is done
#endif
    Order o = std::move(orders_.front());
    orders_.pop_front();
    hold.unlock();
    o.d.vertexShader = &o.vertex; o.d.pixelShader = &o.pixel;
    prepareNow(o.d, *o.way);
  }
}
// Will the program draw this again soon? Then nobody sees for long that it is missing. That is so for things in the 3D world, in a place that the program drew on
// a moment ago as well: many programs take turns with two or three pictures, or draw only in every second one. Everything else must wait: effects over all of the
// picture, which are a few points large, and a picture that is only made once.
bool Vulkan::comesAgain(const Draw& d) {
  if (!d.depth.address || (d.count <= 6 && d.instances == 1)) return false;  // some effects test the depth as well: with one of those missing, the picture was black
  uint32_t address = d.depth.address;
  for (const Canvas& c : d.colors) if (c.target.address) { address = c.target.address; break; }
  const auto i = pictures_.find(address);
  if (i == pictures_.end() || !i->second.image) return false;
  drawnNow(i->second);
  return i->second.drawnBefore && i->second.drawnBefore + 4 >= i->second.drawnAt;
}
std::string Vulkan::prepare(const Draw& d, Way& p) {
  VkPipelineShaderStageCreateInfo stages[2]{};
  VkShaderModule modules[2]{};
  struct Clean { Vulkan& v; VkShaderModule* m; ~Clean() { for (int k = 0; k < 2; k++) v.vk.DestroyShaderModule(v.device_, m[k], nullptr); } } clean{*this, modules};
  for (int k = 0; k < 2; k++) {
    VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    const std::vector<uint32_t>& code = (k ? d.pixelShader : d.vertexShader)->code;
    m.codeSize = 4 * code.size();
    m.pCode = code.data();
    TRY(check(vk.CreateShaderModule(device_, &m, nullptr, &modules[k]), "loading a shader"));
    stages[k] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, k ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT, modules[k], "main", nullptr};
  }
  std::vector<VkVertexInputAttributeDescription> attributes;
  for (const Attribute& a : d.attributes) attributes.push_back({a.slot, a.perInstance, vertexFormat(a), a.offset});
  std::vector<VkVertexInputBindingDescription> bindings;
  if (d.stride) bindings.push_back({0, d.stride, VK_VERTEX_INPUT_RATE_VERTEX});
  if (d.instanceStride) bindings.push_back({1, d.instanceStride, VK_VERTEX_INPUT_RATE_INSTANCE});
  VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0, uint32_t(bindings.size()), bindings.data(), uint32_t(attributes.size()), attributes.data()};
  VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, d.primitive == 1 ? VK_PRIMITIVE_TOPOLOGY_POINT_LIST : d.primitive == 6 ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : d.primitive == 3 ? VK_PRIMITIVE_TOPOLOGY_LINE_STRIP : d.primitive == 2 ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
  VkPipelineViewportStateCreateInfo view{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  view.viewportCount = view.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = (d.cullFront ? VK_CULL_MODE_FRONT_BIT : 0) | (d.cullBack ? VK_CULL_MODE_BACK_BIT : 0);
  raster.frontFace = d.clockwise ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1;
  raster.depthBiasEnable = d.offset;
  raster.depthClampEnable = d.anyDepth;
  if (d.anyDepth && !clampsDepth_) return "graphics: this chip cannot draw without a depth limit";
  VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth.depthTestEnable = d.depthTest; depth.depthWriteEnable = d.depthWrite; depth.depthCompareOp = VkCompareOp(d.depthCompare);  // the same numbers
  if (d.stencil) {  // the same numbers. What it compares with is set for every draw
    auto side = [](const StencilSide& s) { return VkStencilOpState{VkStencilOp(s.fail), VkStencilOp(s.pass), VkStencilOp(s.depthFail), VkCompareOp(s.compare), 0, 0, 0}; };
    depth.stencilTestEnable = VK_TRUE; depth.front = side(d.front); depth.back = side(d.back);
  }
  std::vector<VkPipelineColorBlendAttachmentState> mixes;
  std::vector<VkFormat> colorFormats;
  if (d.colors.size() > mostColors_) return "graphics: this chip cannot draw on " + std::to_string(d.colors.size()) + " pictures at a time";
  for (const Canvas& to : d.colors) {
    VkPipelineColorBlendAttachmentState mix{};
    mix.colorWriteMask = to.target.address ? to.channels : 0;
    colorFormats.push_back(viewOf(to.target.pixels));
    if (to.target.address && to.blend) {
      VkFormatProperties can;
      vk.GetPhysicalDeviceFormatProperties(chip_, viewOf(to.target.pixels), &can);
      if (!(can.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) return std::string("graphics: this chip cannot mix colors on ") + name(to.target.pixels);
      static constexpr VkBlendOp OPS[] = {VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_MIN, VK_BLEND_OP_MAX, VK_BLEND_OP_REVERSE_SUBTRACT};
      const uint32_t c = to.blendControl, a = c >> 29 & 1 ? c >> 16 : c;  // alpha has its own rule only if the program says so
      bool known = (c >> 5 & 7) < 5 && (a >> 5 & 7) < 5;
      mix.blendEnable = VK_TRUE;
      mix.srcColorBlendFactor = factor(c & 31, known); mix.dstColorBlendFactor = factor(c >> 8 & 31, known);
      mix.srcAlphaBlendFactor = factor(a & 31, known); mix.dstAlphaBlendFactor = factor(a >> 8 & 31, known);
      if (!known) return "this program cannot draw yet: a way to mix colors (" + std::to_string(c) + ")";
      mix.colorBlendOp = OPS[c >> 5 & 7]; mix.alphaBlendOp = OPS[a >> 5 & 7];
    }
    mixes.push_back(mix);
  }
  if (!separateMixing_) for (const auto& m : mixes) if (memcmp(&m, &mixes[0], sizeof m)) return "graphics: this chip cannot mix colors in different ways for each picture";
  VkPipelineColorBlendStateCreateInfo colors{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  colors.attachmentCount = uint32_t(mixes.size()); colors.pAttachments = mixes.data();
  const VkDynamicState changing[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK};
  VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, uint32_t(std::size(changing)), changing};
  const VkFormat depthFormat = formatOf(d.depth.pixels);
  VkPipelineRenderingCreateInfo targets{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
  targets.colorAttachmentCount = uint32_t(colorFormats.size()); targets.pColorAttachmentFormats = colorFormats.data();
  targets.depthAttachmentFormat = depthFormat;
  targets.stencilAttachmentFormat = depthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT ? depthFormat : VK_FORMAT_UNDEFINED;
  VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &targets};
  g.stageCount = 2; g.pStages = stages;
  g.pVertexInputState = &input; g.pInputAssemblyState = &assembly; g.pViewportState = &view; g.pRasterizationState = &raster; g.pMultisampleState = &samples;
  g.pDepthStencilState = &depth; g.pColorBlendState = &colors; g.pDynamicState = &dynamic;
  g.layout = p.layout;
  preparing[0] = d.vertexShader->name.c_str(); preparing[1] = d.pixelShader->name.c_str();
  const VkResult made = vk.CreateGraphicsPipelines(device_, kept_, 1, &g, nullptr, &p.pipeline);
  preparing[0] = preparing[1] = nullptr;
  TRY(check(made, "preparing a way of drawing"));
  newWays_++;
  return "";
}

std::string Vulkan::keepMesh(const Draw& d) {
  const auto round = [](VkDeviceSize v) { return (v + 15) & ~VkDeviceSize(15); };
  const VkDeviceSize vertices = round(d.vertices.size()), size = vertices + round(4 * d.indices.size());
  auto s = stores_.find(lastStore_);
  if (s == stores_.end() || s->second.buffer.used + size > s->second.buffer.size) {
    const VkDeviceSize room = std::max(STORE, size);
    if (s != stores_.end() && !s->second.meshes) dropStore(s);
    Store fresh;
    TRY(makeBuffer(room, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, fresh.buffer));
    s = stores_.emplace(++lastStore_, fresh).first;
  }
  Buffer& b = s->second.buffer;
  uint8_t* at = static_cast<uint8_t*>(b.memory.at) + b.used;
  memcpy(at, d.vertices.data(), d.vertices.size());
  if (!d.indices.empty()) memcpy(at + vertices, d.indices.data(), 4 * d.indices.size());
  meshes_[d.mesh] = {s->first, b.used, b.used + vertices, !d.indices.empty()};
  b.used += size;
  s->second.meshes++;
  return "";
}
void Vulkan::dropStore(std::map<uint32_t, Store>::iterator s) {
  frames_[frame_].oldMeshes.push_back(s->second.buffer);  // the chip may still be reading it
  stores_.erase(s);
}
void Vulkan::forgetMesh(uint64_t id) {
  const auto m = meshes_.find(id);
  if (m == meshes_.end()) return;
  const auto s = stores_.find(m->second.store);
  meshes_.erase(m);
  if (!--s->second.meshes && s->first != lastStore_ && begin().empty()) dropStore(s);
}

std::string Vulkan::draw(Draw& d) {
  TRY(begin());
  if (count_) { if (frames_[frame_].counts.size() == COUNTERS) { TRY(finish()); TRY(begin()); } TRY(makeCounters()); }
  const auto elsewhere = [&] {  // it draws on other pictures than the drawing before. In the middle of a picture, a break would cost the chip time
    if (!rendering_ || !(renderingDepth_ == d.depth) || renderingColors_.size() != d.colors.size()) return true;
    for (size_t n = 0; n < d.colors.size(); n++) if (!(renderingColors_[n] == d.colors[n].target)) return true;
    return false;
  };
  if (drawsInList_ >= (checked_ ? 1 : ENOUGH) && !count_ && elsewhere() && (checked_ || chipIdle())) { TRY(finish()); TRY(begin()); made.sent++; }
  drawsInList_++;
  if (d.mesh && !d.meshKept) TRY(keepMesh(d));  // before anything can go wrong: the next draw counts on it
  for (size_t n = 0; n < d.colors.size(); n++) {
    const uint32_t a = d.colors[n].target.address;
    if (a && a == d.depth.address) return "this program cannot draw yet: color and depth in the same place";
    for (size_t k = 0; a && k < n; k++) if (d.colors[k].target.address == a) return "this program cannot draw yet: two colors in the same place";
  }
  Way* found;
  TRY(pipeline(d, found));
  if (!found->ready) {
    if (comesAgain(d)) { made.missed++; return ""; }
    made.waited++;
    const Doing doing(Work::Shaders);
    std::unique_lock hold(ordering_);
    const auto o = std::find_if(orders_.begin(), orders_.end(), [&](const Order& x) { return x.way == found; });
    if (o == orders_.end()) readyNow_.wait(hold, [&] { return found->ready.load(); });  // somebody is at it
    else { orders_.erase(o); hold.unlock(); prepareNow(d, *found); }
  }
  if (!found->error.empty()) return found->error;
  const Way& way = *found;
  VkBuffer vertexBuffer = VK_NULL_HANDLE, instanceBuffer = VK_NULL_HANDLE, indexBuffer = VK_NULL_HANDLE;
  VkDeviceSize vertexAt = 0, instanceAt = 0, indexAt = 0;
  bool indexed = !d.indices.empty();
  const auto kept = d.mesh ? meshes_.find(d.mesh) : meshes_.end();
  if (d.meshKept && kept == meshes_.end()) return "graphics: a mesh that is not kept";
  if (kept != meshes_.end()) {
    vertexBuffer = indexBuffer = stores_[kept->second.store].buffer.buffer;
    vertexAt = kept->second.vertices; indexAt = kept->second.indices; indexed = kept->second.indexed;
  } else if (d.stride) TRY(upload(d.vertices.data(), d.vertices.size(), vertexBuffer, vertexAt));
  if (d.instanceStride) TRY(upload(d.perInstance.data(), d.perInstance.size(), instanceBuffer, instanceAt));
  if (kept == meshes_.end() && indexed) TRY(upload(d.indices.data(), 4 * d.indices.size(), indexBuffer, indexAt));
  Image* depth = nullptr;
  std::vector<Image*>& colors = colorsRoom_;
  std::vector<Target>& targets = targetsRoom_;
  colors.assign(d.colors.size(), nullptr); targets.clear();
  for (size_t n = 0; n < colors.size(); n++) { targets.push_back(d.colors[n].target); if (targets[n].address) { TRY(picture(targets[n], colors[n])); drawnNow(*colors[n]); } }
  if (d.depth.address) { TRY(picture(d.depth, depth)); drawnNow(*depth); }
  looks_.resize(d.textures.size()); lookNumbers_.resize(d.textures.size());
  for (size_t n = 0; n < d.textures.size(); n++) TRY(prepareTexture(d.textures[n], looks_[n], lookNumbers_[n]));  // before drawing starts, because pictures cannot be copied in the middle of it
  if (!rendering_ || renderingColors_ != targets || !(renderingDepth_ == d.depth)) {
    endRendering();
    std::vector<VkRenderingAttachmentInfo> all;
    VkRect2D area{{0, 0}, {~0u, ~0u}};  // the smallest one
    std::vector<Image*> paints = colors;
    paints.push_back(depth);
    for (Image* i : paints) if (i) area.extent = {std::min(area.extent.width, i->width), std::min(area.extent.height, i->height)};
    for (Image* i : paints) if (i && (i->width != area.extent.width || i->height != area.extent.height)) clearNow(*i);  // drawing would clear only a part of it
    for (Image* c : colors) if (c) to(*c, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (depth) to(*depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    for (Image* i : colors) {
      VkRenderingAttachmentInfo c{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
      if (i) c.imageView = i->view, c.imageLayout = i->layout, c.loadOp = i->clearing ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, c.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      if (i && i->clearing) memcpy(c.clearValue.color.float32, i->color.data(), sizeof c.clearValue.color.float32), i->clearing = 0;
      all.push_back(c);
    }
    VkRenderingAttachmentInfo z{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (depth) z.imageView = depth->view, z.imageLayout = depth->layout, z.storeOp = VK_ATTACHMENT_STORE_OP_STORE, z.clearValue.depthStencil = depth->depth;
    VkRenderingAttachmentInfo stencil = z;
    if (depth) {
      z.loadOp = depth->clearing & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
      stencil.loadOp = depth->clearing & VK_IMAGE_ASPECT_STENCIL_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
      depth->clearing = 0;
    }
    VkRenderingInfo r{VK_STRUCTURE_TYPE_RENDERING_INFO};
    r.renderArea = area;
    r.layerCount = 1;
    r.colorAttachmentCount = uint32_t(all.size()); r.pColorAttachments = all.data();
    if (depth) { r.pDepthAttachment = &z; if (depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) r.pStencilAttachment = &stencil; }
    vk.CmdBeginRendering(commands(), &r);
    made.passes++;
    rendering_ = true;
    renderingColors_ = targets; renderingDepth_ = d.depth;
  }
  VkCommandBuffer list = commands();
  // Only what has changed since the last drawing in this list. Every call takes time, and a picture has hundreds of drawings.
  const auto same = [&](auto& last, const auto& now) { const bool is = settled_ && !memcmp(&last, &now, sizeof now); last = now; return is; };
  if (!same(last_.pipeline, way.pipeline)) vk.CmdBindPipeline(list, VK_PIPELINE_BIND_POINT_GRAPHICS, way.pipeline);
  TRY(bindUniforms(d, way));
  const VkViewport view{d.viewport[0], d.viewport[1], d.viewport[2], d.viewport[3], std::clamp(d.viewport[4], 0.0f, 1.0f), std::clamp(d.viewport[5], 0.0f, 1.0f)};
  if (!same(last_.view, view)) vk.CmdSetViewport(list, 0, 1, &view);
  const VkRect2D box{{d.scissor[0], d.scissor[1]}, {uint32_t(d.scissor[2]), uint32_t(d.scissor[3])}};
  if (!same(last_.box, box)) vk.CmdSetScissor(list, 0, 1, &box);
  if (!same(last_.blend, d.blendColor)) vk.CmdSetBlendConstants(list, d.blendColor.data());
  const std::array<float, 3> offset{d.offsetSteps, limitsOffset_ ? d.offsetMost : 0, d.offsetSteep};
  if (!same(last_.offset, offset)) vk.CmdSetDepthBias(list, offset[0], offset[1], offset[2]);
  const std::array<StencilSide, 2> stencil{d.front, d.back};
  static_assert(sizeof stencil == 2 * 7 * 4, "compared byte by byte");
  const bool wasSettled = settled_;
  settled_ = true;
  if (!same(last_.stencil, stencil) || !last_.stencilSet) for (const StencilSide* s : {&d.front, &d.back}) {
    const VkStencilFaceFlags side = s == &d.front ? VK_STENCIL_FACE_FRONT_BIT : VK_STENCIL_FACE_BACK_BIT;
    vk.CmdSetStencilReference(list, side, s->reference); vk.CmdSetStencilCompareMask(list, side, s->mask); vk.CmdSetStencilWriteMask(list, side, s->writeMask);
  }
  last_.stencilSet = true;
  const struct { float half; uint32_t first; } settings{d.halfZ ? 1.0f : 0.0f, d.firstVertex};
  vk.CmdPushConstants(list, way.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 8, &settings);
  vk.CmdPushConstants(list, way.layout, VK_SHADER_STAGE_FRAGMENT_BIT, PIXEL_CONSTANTS, 4, &d.alphaReference);
  if (vertexBuffer && !(wasSettled && last_.vertices == vertexBuffer && last_.verticesAt == vertexAt)) vk.CmdBindVertexBuffers(list, 0, 1, &vertexBuffer, &vertexAt);
  last_.vertices = vertexBuffer; last_.verticesAt = vertexAt;
  if (instanceBuffer) vk.CmdBindVertexBuffers(list, 1, 1, &instanceBuffer, &instanceAt);
  if (count_ && !counting_) {
    Frame& f = frames_[frame_];
    vk.CmdBeginQuery(list, f.counters, uint32_t(f.counts.size()), exactCounts_ ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
    f.counts.push_back(count_);
    count_->waiting++;
    counting_ = true;
  }
  if (!indexed) { vk.CmdDraw(list, d.count, d.instances, 0, 0); last_.indices = VK_NULL_HANDLE; }
  else {
    if (!(wasSettled && last_.indices == indexBuffer && last_.indicesAt == indexAt)) vk.CmdBindIndexBuffer(list, indexBuffer, indexAt, VK_INDEX_TYPE_UINT32);
    last_.indices = indexBuffer; last_.indicesAt = indexAt;
    vk.CmdDrawIndexed(list, d.count, d.instances, 0, 0, 0);
  }
  return "";
}

// --- to the screen ---------------------------------------------------------------------------------

static VkImageBlit whole(uint32_t w, uint32_t h, VkOffset2D at, uint32_t toW, uint32_t toH) {
  VkImageBlit b{};
  b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  b.srcOffsets[1] = {int32_t(w), int32_t(h), 1};
  b.dstOffsets[0] = {at.x, at.y, 0};
  b.dstOffsets[1] = {at.x + int32_t(toW), at.y + int32_t(toH), 1};
  return b;
}

std::string Vulkan::show(const Target& color, bool gamepad, uint32_t width, uint32_t height, bool srgb) {
  TRY(begin());
  endRendering();
  Image* from;
  TRY(picture(color, from));
  Image& screen = gamepad ? gamepad_ : tv_;
  if (gamepad) gamepadNew_ = true;
  if (screen.image && (screen.width != width || screen.height != height)) { frames_[frame_].old.push_back(screen); screen = {}; }
  if (!screen.image) TRY(makeImage(width, height, Pixels::Rgba8, screen));
  VkFormatProperties can;
  vk.GetPhysicalDeviceFormatProperties(chip_, from->format, &can);
  if (!(can.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT)) return std::string("graphics: this chip cannot show ") + name(color.pixels);
  const bool smooth = (from->width != width || from->height != height) && can.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
  to(*from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  to(screen, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  const VkImageBlit b = whole(from->width, from->height, {0, 0}, width, height);
  // The console draws the picture onto the screen's buffer. So sRGB is unpacked when reading, and packed when the buffer holds sRGB. Our own pictures
  // hold the packed numbers and do not know it. If only one side is sRGB, the numbers must change: Vulkan does that when it copies to or from an sRGB image.
  const bool packed = color.pixels == Pixels::Rgba8Srgb;
  if (packed == srgb) { vk.CmdBlitImage(commands(), from->image, from->layout, screen.image, screen.layout, 1, &b, smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST); return ""; }
  Image& between = between_[gamepad];
  const uint32_t w = packed ? from->width : width, h = packed ? from->height : height;
  if (between.image && (between.width != w || between.height != h)) { frames_[frame_].old.push_back(between); between = {}; }
  if (!between.image) TRY(makeImage(w, h, Pixels::Rgba8, between, VK_FORMAT_R8G8B8A8_SRGB));
  to(between, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  const Image& first = packed ? *from : between;
  if (!packed) {
    vk.CmdBlitImage(commands(), from->image, from->layout, between.image, between.layout, 1, &b, smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    to(between, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  }
  Image& second = packed ? between : screen;
  const VkImageCopy same{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {w, h, 1}};  // the numbers as they are
  vk.CmdCopyImage(commands(), first.image, first.layout, second.image, second.layout, 1, &same);
  if (packed) {
    to(between, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    vk.CmdBlitImage(commands(), between.image, between.layout, screen.image, screen.layout, 1, &b, smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
  }
  return "";
}

void Vulkan::destroySwapchain(Window& of) {
  if (of.swapchain) vk.DestroySwapchainKHR(device_, of.swapchain, nullptr);
  of.swapchain = VK_NULL_HANDLE;
  for (VkSemaphore s : of.rendered) vk.DestroySemaphore(device_, s, nullptr);
  of.rendered.clear();
  of.images.clear();
  if (&of == &window_) cycle_ = seenAt_ = 0;
}
std::string Vulkan::makeSwapchain(Window& of) {
  vk.DeviceWaitIdle(device_);
  destroySwapchain(of);
  VkSurfaceCapabilitiesKHR can;
  if (VkResult r = vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(chip_, of.surface, &can); r != VK_SUCCESS) return r == VK_ERROR_SURFACE_LOST_KHR ? "" : check(r, "asking the window");
  if (!(can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return "graphics: this window cannot take finished pictures";
  uint32_t n = 0;
  vk.GetPhysicalDeviceSurfaceFormatsKHR(chip_, of.surface, &n, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(n);
  vk.GetPhysicalDeviceSurfaceFormatsKHR(chip_, of.surface, &n, formats.data());
  if (formats.empty()) return "graphics: this window has no color format";
  VkSurfaceFormatKHR format = formats[0];
  for (const VkSurfaceFormatKHR& f : formats) if (f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM) { format = f; break; }
  of.size = can.currentExtent;
  if (of.size.width == ~0u) of.size = {1920, 1080};
  if (!of.size.width || !of.size.height) return "";
  VkSwapchainCreateInfoKHR s{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  s.surface = of.surface;
  s.minImageCount = std::max(smooth_ && &of == &window_ ? 4u : 3u, can.minImageCount);  // smooth motion gives two at a time
  if (can.maxImageCount) s.minImageCount = std::min(s.minImageCount, can.maxImageCount);
  s.imageFormat = format.format; s.imageColorSpace = format.colorSpace;
  s.imageExtent = of.size;
  s.imageArrayLayers = 1;
  s.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  s.preTransform = can.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : can.currentTransform;  // Android turns the picture if the screen is mounted sideways
  s.compositeAlpha = can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
  s.presentMode = VK_PRESENT_MODE_FIFO_KHR;
  if (&of == &second_) {
    VkPresentModeKHR modes[8];
    uint32_t count = 8;
    vk.GetPhysicalDeviceSurfacePresentModesKHR(chip_, of.surface, &count, modes);
    for (uint32_t k = 0; k < count; k++) if (modes[k] == VK_PRESENT_MODE_MAILBOX_KHR) s.presentMode = modes[k];  // only the newest one counts
  }
  s.clipped = VK_TRUE;
  TRY(check(vk.CreateSwapchainKHR(device_, &s, nullptr, &of.swapchain), "preparing the window"));
  vk.GetSwapchainImagesKHR(device_, of.swapchain, &n, nullptr);
  of.images.resize(n);
  vk.GetSwapchainImagesKHR(device_, of.swapchain, &n, of.images.data());
  for (uint32_t k = 0; k < n; k++) {
    VkSemaphoreCreateInfo i{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore semaphore;
    TRY(check(vk.CreateSemaphore(device_, &i, nullptr, &semaphore), "making a semaphore"));
    of.rendered.push_back(semaphore);
  }
  return "";
}
std::string Vulkan::present(Window& of, Image& picture, uint64_t when) {
  const bool main = &of == &window_;  // the other one may be on a slower screen. It must never hold up the game, so a picture of it is left out when it is busy
  const Doing doing(Work::Chip);
  std::lock_guard hold(queueLock_);
  if (!of.surface || !picture.image) return finish();
  uint32_t n = 0;
  VkSemaphore acquired = VK_NULL_HANDLE;
  VkResult r = VK_ERROR_OUT_OF_DATE_KHR;
  TRY(begin());
  TRY(sendDrawings());
  for (int k = 0; k < 2 && r == VK_ERROR_OUT_OF_DATE_KHR; k++) {
    if (!of.swapchain || k) {
      TRY(finish());
      TRY(makeSwapchain(of));
      if (!of.swapchain) return "";  // the window has no size at the moment
    }
    TRY(begin());  // also waits until this frame's semaphore is free
    acquired = frames_[frame_].acquired;
    const uint64_t from = Timing::ticks();
    r = vk.AcquireNextImageKHR(device_, of.swapchain, main ? 500'000'000 : 0, acquired, VK_NULL_HANDLE, &n);
    made.screen += uint64_t(Timing::milliseconds(Timing::ticks() - from) * 1000);
  }
  if (r == VK_TIMEOUT || r == VK_NOT_READY || r == VK_ERROR_SURFACE_LOST_KHR || r == VK_ERROR_OUT_OF_DATE_KHR) return main ? finish() : "";  // this picture is not shown
  if (r != VK_SUBOPTIMAL_KHR) TRY(check(r, "getting a window picture"));
  endRendering();
  const VkImage window = of.images[n];
  const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  const VkClearColorValue black{};
  barrier(window, all.aspectMask, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  vk.CmdClearColorImage(commands(), window, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
  barrier(window, all.aspectMask, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  to(picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  uint32_t w = of.size.width, h = of.size.height, cutX = 0, cutY = 0;
  const bool wide = uint64_t(w) * picture.height > uint64_t(h) * picture.width;  // the window is wider than the picture
  const Shape shape = main ? shape_.load() : Shape::Whole;
  if (shape == Shape::Whole) {  // as large as fits, in the right shape
    if (wide) w = std::max<uint32_t>(1, uint64_t(h) * picture.width / picture.height);
    else h = std::max<uint32_t>(1, uint64_t(w) * picture.height / picture.width);
  } else if (shape == Shape::Filled) {
    if (wide) cutY = uint32_t((picture.height - uint64_t(picture.width) * h / w) / 2);
    else cutX = uint32_t((picture.width - uint64_t(picture.height) * w / h) / 2);
  }
  VkImageBlit b = whole(picture.width, picture.height, {int32_t(of.size.width - w) / 2, int32_t(of.size.height - h) / 2}, w, h);
  b.srcOffsets[0].x += int32_t(cutX); b.srcOffsets[0].y += int32_t(cutY);
  b.srcOffsets[1].x -= int32_t(cutX); b.srcOffsets[1].y -= int32_t(cutY);
  vk.CmdBlitImage(commands(), picture.image, picture.layout, window, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, sharp_ ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
  barrier(window, all.aspectMask, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
  TRY(submit(acquired, of.rendered[n]));
  VkPresentInfoKHR p{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
  p.waitSemaphoreCount = 1; p.pWaitSemaphores = &of.rendered[n];
  p.swapchainCount = 1; p.pSwapchains = &of.swapchain; p.pImageIndices = &n;
  const VkPresentTimeGOOGLE at{main ? ++presents_ : 0, when};
  const VkPresentTimesInfoGOOGLE times{VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE, nullptr, 1, &at};
  if (timing_ && main) p.pNext = &times;
  r = vk.QueuePresentKHR(queue_, &p);
  bool again = r == VK_ERROR_OUT_OF_DATE_KHR;
  if (r == VK_SUBOPTIMAL_KHR) {  // Android also says this when it only has to turn the picture. Only a new size matters
    VkSurfaceCapabilitiesKHR now;
    again = vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(chip_, of.surface, &now) == VK_SUCCESS && now.currentExtent.width != ~0u &&
            (now.currentExtent.width != of.size.width || now.currentExtent.height != of.size.height);
  }
  if (again) { vk.DeviceWaitIdle(device_); destroySwapchain(of); }
  if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) (main ? shown_ : shownSecond_)++;
  if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) return "";
  return check(r, "showing a picture");
}

// --- smooth motion ---------------------------------------------------------------------------------

std::string Vulkan::runSmall(Small which, const std::array<VkDescriptorImageInfo, 4>& images, const std::array<VkDescriptorBufferInfo, 3>& buffers, const void* numbers, uint32_t size, uint32_t x, uint32_t y) {
  if (!smallSet_) {
    VkDescriptorSetLayoutBinding all[7];
    for (uint32_t k = 0; k < 7; k++) all[k] = {k, k < 3 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : k == 3 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo i{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    i.bindingCount = 7; i.pBindings = all;
    TRY(check(vk.CreateDescriptorSetLayout(device_, &i, nullptr, &smallSet_), "describing what a step reads"));
    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, 32};
    VkPipelineLayoutCreateInfo l{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    l.setLayoutCount = 1; l.pSetLayouts = &smallSet_; l.pushConstantRangeCount = 1; l.pPushConstantRanges = &range;
    TRY(check(vk.CreatePipelineLayout(device_, &l, nullptr, &smallLayout_), "making a pipeline layout"));
  }
  if (!small_[which]) {
    static constexpr struct { const uint32_t* code; size_t size; } CODE[] = {{MATCH, sizeof MATCH}, {BETWEEN, sizeof BETWEEN}, {REORDER, sizeof REORDER}};
    VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    m.codeSize = CODE[which].size; m.pCode = CODE[which].code;
    VkShaderModule module;
    TRY(check(vk.CreateShaderModule(device_, &m, nullptr, &module), "loading a step"));
    VkComputePipelineCreateInfo c{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    c.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
    c.layout = smallLayout_;
    const VkResult r = vk.CreateComputePipelines(device_, kept_, 1, &c, nullptr, &small_[which]);
    vk.DestroyShaderModule(device_, module, nullptr);
    TRY(check(r, "preparing a step"));
  }
  Frame& f = frames_[frame_];
  VkDescriptorSet set;
  TRY(roomForSet(f.pools, f.pool, smallSet_, set));
  VkWriteDescriptorSet writes[7];
  uint32_t n = 0;
  for (uint32_t k = 0; k < 4; k++) if (images[k].imageView) {
    writes[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, k, 0, 1, k < 3 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &images[k], nullptr, nullptr};
    n++;
  }
  for (uint32_t k = 0; k < 3; k++) if (buffers[k].buffer) writes[n++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 4 + k, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffers[k], nullptr};
  vk.UpdateDescriptorSets(device_, n, writes, 0, nullptr);
  vk.CmdBindPipeline(commands(), VK_PIPELINE_BIND_POINT_COMPUTE, small_[which]);
  vk.CmdBindDescriptorSets(commands(), VK_PIPELINE_BIND_POINT_COMPUTE, smallLayout_, 0, 1, &set, 0, nullptr);
  vk.CmdPushConstants(commands(), smallLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, size, numbers);
  vk.CmdDispatch(commands(), x, y, 1);
  return "";
}
void Vulkan::afterSmall(VkPipelineStageFlags next, VkAccessFlags reads, VkPipelineStageFlags before, VkAccessFlags writes) {
  const VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, writes, reads};
  vk.CmdPipelineBarrier(commands(), before, next, 0, 1, &b, 0, nullptr, 0, nullptr);
}
std::string Vulkan::makeStorage(uint32_t width, uint32_t height, VkFormat format, uint32_t levels, VkImageUsageFlags use, Image& out) {
  if (out.image) frames_[frame_].old.push_back(out);
  out = {};
  out.width = width; out.height = height; out.format = format; out.levels = levels; out.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
  VkImageCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  i.imageType = VK_IMAGE_TYPE_2D; i.format = format; i.extent = {width, height, 1}; i.mipLevels = levels; i.arrayLayers = 1;
  i.samples = VK_SAMPLE_COUNT_1_BIT; i.tiling = VK_IMAGE_TILING_OPTIMAL; i.usage = use;
  TRY(check(vk.CreateImage(device_, &i, nullptr, &out.image), "making a picture for smooth motion"));
  VkMemoryRequirements need;
  vk.GetImageMemoryRequirements(device_, out.image, &need);
  TRY(allocate(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.memory));
  TRY(check(vk.BindImageMemory(device_, out.image, out.memory.memory, 0), "placing a picture"));
  VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  v.image = out.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = format;
  v.subresourceRange = {out.aspect, 0, levels, 0, 1};
  return check(vk.CreateImageView(device_, &v, nullptr, &out.view), "looking at a picture");
}
std::string Vulkan::takePast(Image& now) {
  endRendering();
  const uint32_t levels = std::clamp<uint32_t>(uint32_t(std::bit_width(std::min(now.width, now.height))) - 4, FINEST + 1, uint32_t(std::size(ways_)));  // the smallest one has 8 to 16 rows
  Image& p = past_[pastCount_ % 2];
  if (now.width < 64 || now.height < 64) { pastCount_ = 0; return ""; }
  if (!p.image || p.width != now.width || p.height != now.height) {
    pastCount_ = 0;
    for (Image& i : past_) TRY(makeStorage(now.width, now.height, VK_FORMAT_R8G8B8A8_UNORM, levels, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, i));
    return takePast(now);
  }
  to(now, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  p.layout = VK_IMAGE_LAYOUT_UNDEFINED;  // what was in it may go
  to(p, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  const VkImageCopy same{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {p.width, p.height, 1}};
  vk.CmdCopyImage(commands(), now.image, now.layout, p.image, p.layout, 1, &same);
  const auto turn = [&](uint32_t level, VkImageLayout from, VkImageLayout into, VkPipelineStageFlags next, VkAccessFlags reads) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, from == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ? VkAccessFlags(VK_ACCESS_TRANSFER_WRITE_BIT) : 0, reads, from, into, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, p.image, {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1}};
    vk.CmdPipelineBarrier(commands(), VK_PIPELINE_STAGE_TRANSFER_BIT, next, 0, 0, nullptr, 0, nullptr, 1, &b);
  };
  for (uint32_t n = 0; n + 1 < levels; n++) {
    turn(n, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    VkImageBlit b = whole(std::max(1u, p.width >> n), std::max(1u, p.height >> n), {0, 0}, std::max(1u, p.width >> (n + 1)), std::max(1u, p.height >> (n + 1)));
    b.srcSubresource.mipLevel = n; b.dstSubresource.mipLevel = n + 1;
    vk.CmdBlitImage(commands(), p.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, p.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    turn(n, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
  }
  turn(levels - 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
  p.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; p.readers = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
  pastCount_++;
  return "";
}
std::string Vulkan::makeMiddle() {
  const Image &after = past_[(pastCount_ + 1) % 2], &before = past_[pastCount_ % 2];
  const uint32_t w = after.width, h = after.height, levels = after.levels;
  if (!plainSampler_) {
    VkSamplerCreateInfo i{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    i.magFilter = i.minFilter = VK_FILTER_LINEAR; i.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR; i.maxLod = VK_LOD_CLAMP_NONE;
    i.addressModeU = i.addressModeV = i.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    TRY(check(vk.CreateSampler(device_, &i, nullptr, &plainSampler_), "making a way of reading pictures"));
    TRY(makeBuffer(8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, sum_));
  }
  if (middle_.width != w || middle_.height != h) {
    TRY(makeStorage(w, h, VK_FORMAT_R8G8B8A8_UNORM, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, middle_));
    for (uint32_t n = FINEST; n < levels; n++) {
      const uint32_t block = 2u << n;
      TRY(makeStorage((w + block - 1) / block, (h + block - 1) / block, VK_FORMAT_R16G16B16A16_SFLOAT, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, ways_[n]));
      to(ways_[n], VK_IMAGE_LAYOUT_GENERAL);
    }
  }
  const VkMemoryBarrier sum{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
  vk.CmdPipelineBarrier(commands(), VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &sum, 0, nullptr, 0, nullptr);
  vk.CmdFillBuffer(commands(), sum_.buffer, 0, 8, 0);
  const VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
  vk.CmdPipelineBarrier(commands(), VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &ready, 0, nullptr, 0, nullptr);
  const auto look = [&](const Image& i) { return VkDescriptorImageInfo{plainSampler_, i.view, i.layout}; };
  const VkDescriptorBufferInfo numbers{sum_.buffer, 0, 8};
  for (uint32_t n = levels; n-- > FINEST;) {
    const struct { float w, h, level; uint32_t first, last; } push{float(w), float(h), float(n), n + 1 == levels, n == FINEST};
    TRY(runSmall(Match, {look(before), look(after), look(ways_[n + 1 == levels ? n : n + 1]), {VK_NULL_HANDLE, ways_[n].view, VK_IMAGE_LAYOUT_GENERAL}}, {numbers}, &push, sizeof push, (ways_[n].width + 7) / 8, (ways_[n].height + 7) / 8));
    afterSmall(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
  }
  middle_.layout = VK_IMAGE_LAYOUT_UNDEFINED;
  to(middle_, VK_IMAGE_LAYOUT_GENERAL);
  const struct { float w, h, block; } push{float(w), float(h), float(2u << FINEST)};
  return runSmall(Between, {look(before), look(after), look(ways_[FINEST]), {VK_NULL_HANDLE, middle_.view, VK_IMAGE_LAYOUT_GENERAL}}, {numbers}, &push, sizeof push, (w + 7) / 8, (h + 7) / 8);
}
std::string Vulkan::takeOut(Image& i, std::vector<uint8_t>& rgba) {
  endRendering();
  Buffer b;
  struct Clean { Vulkan& v; Buffer& b; ~Clean() { v.destroy(b); } } clean{*this, b};
  TRY(makeBuffer(VkDeviceSize(4) * i.width * i.height, VK_BUFFER_USAGE_TRANSFER_DST_BIT, b));
  to(i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  VkBufferImageCopy c{};
  c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  c.imageExtent = {i.width, i.height, 1};
  vk.CmdCopyImageToBuffer(commands(), i.image, i.layout, b.buffer, 1, &c);
  VkMemoryBarrier seen{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
  vk.CmdPipelineBarrier(commands(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &seen, 0, nullptr, 0, nullptr);
  Frame& f = frames_[frame_];
  TRY(finish());
  TRY(waitFor(f));
  const uint8_t* p = static_cast<const uint8_t*>(b.memory.at);
  rgba.assign(p, p + size_t(4) * i.width * i.height);
  return "";
}
std::string Vulkan::middle(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, uint32_t width, uint32_t height, std::vector<uint8_t>& out) {
  TRY(begin());
  pastCount_ = 0;
  Image i;
  TRY(makeImage(width, height, Pixels::Rgba8, i));
  for (const auto* p : {&before, &after}) {
    VkBuffer buffer; VkDeviceSize at;
    TRY(upload(p->data(), p->size(), buffer, at));
    to(i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const VkBufferImageCopy c{at, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {width, height, 1}};
    vk.CmdCopyBufferToImage(commands(), buffer, i.image, i.layout, 1, &c);
    TRY(takePast(i));
  }
  frames_[frame_].old.push_back(i);
  TRY(makeMiddle());
  pastCount_ = 0;
  return takeOut(middle_, out);
}
// A screen with 120 pictures in a second would show ours for 1 and 3 of its steps, if we did not say when. 0: as soon as possible, one after the other.
uint64_t Vulkan::due(uint64_t step) {
  if (!timing_ || !window_.swapchain) return 0;
  if (!cycle_) {
    VkRefreshCycleDurationGOOGLE c{};
    if (vk.GetRefreshCycleDurationGOOGLE(device_, window_.swapchain, &c) != VK_SUCCESS || !c.refreshDuration) return 0;
    cycle_ = c.refreshDuration;
  }
  if (cycle_ * 3 > step * 2) return 0;  // 60 in a second: each of its steps gets one picture anyway
  uint32_t n = 16;
  VkPastPresentationTimingGOOGLE past[16];
  const VkResult r = vk.GetPastPresentationTimingGOOGLE(device_, window_.swapchain, &n, past);
  if (r == VK_SUCCESS || r == VK_INCOMPLETE) for (uint32_t k = 0; k < n; k++) seenAt_ = std::max(seenAt_, past[k].actualPresentTime);
  const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
  nextAt_ += step;
  const uint64_t soon = now + 4'000'000;  // the chip may still be drawing
  if (nextAt_ < soon || nextAt_ > soon + 2 * step) nextAt_ = soon + step / 2;
  if (!seenAt_ || seenAt_ > nextAt_) return nextAt_;
  return seenAt_ + (nextAt_ - seenAt_ + cycle_ / 2) / cycle_ * cycle_ - cycle_ / 2;  // the middle between two of the screen's steps, so that small errors change nothing
}
std::string Vulkan::swap() {
  TRY(begin());
  // Only for games that make 30 pictures in a second all the time. One that wants 60 and is late for a moment must not get more to do. And where the game itself
  // does not keep its pace, pictures in between make that look worse: every good picture counts for one, every bad one against six. It begins at 20, and ends below 8.
  const uint64_t time = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()), took = time - lastSwap_;
  lastSwap_ = time;
  const double slowest = checked_ ? 1e9 : 45e6;  // Vulkan's checker makes everything slow
  usualSwap_ = took > 2 * slowest ? 0 : usualSwap_ + (double(took) - usualSwap_) / 5;
  const bool slow = usualSwap_ > 28e6 && usualSwap_ < slowest, steady = checked_ || (took > 20'000'000 && took < 43'000'000);
  pace_ = !slow ? 0 : std::clamp(pace_ + (steady ? 1 : -6), 0, 30);
  evenly_ = pace_ >= 20 || (evenly_ && pace_ >= 8);
  if (!smooth_ || !evenly_ || !tv_.image) pastCount_ = 0;
  else TRY(takePast(tv_));
  if (pastCount_ >= 2) {
    const uint64_t step = 16'683'350;
    TRY(makeMiddle());
    TRY(present(window_, middle_, due(step)));
    made.between++;
    TRY(begin());
    TRY(present(window_, tv_, due(step)));
  } else TRY(present(window_, tv_));
  TRY(presentSecond());
  TRY(check(VK_SUCCESS, ""));
  swaps_++;
  TRY(lookAtCounts(false));
  return afterSwap ? afterSwap(*this, swaps_) : "";
}

void Vulkan::loseWindow(bool gamepad) {
  std::lock_guard hold(queueLock_);
  Window& of = gamepad ? second_ : window_;
  if (!of.surface) return;
  vk.DeviceWaitIdle(device_);
  destroySwapchain(of);
  vk.DestroySurfaceKHR(instance_, of.surface, nullptr);
  of.surface = VK_NULL_HANDLE;
}
void Vulkan::newWindow(const std::function<uint64_t(void*, void*)>& make, bool gamepad) {
  loseWindow(gamepad);
  std::lock_guard hold(queueLock_);
  Window& of = gamepad ? second_ : window_;
  if (swapchainPossible_) of.surface = reinterpret_cast<VkSurfaceKHR>(make(instance_, reinterpret_cast<void*>(vk.GetInstanceProcAddr)));
  VkBool32 shows = VK_TRUE;
  if (gamepad && of.surface && (vk.GetPhysicalDeviceSurfaceSupportKHR(chip_, family_, of.surface, &shows) != VK_SUCCESS || !shows)) loseWindow(true);
  if (gamepad) gamepadNew_ = true;
  stale_ = true;
}
void Vulkan::look(Shape shape, bool sharp) { shape_ = shape; sharp_ = sharp; stale_ = true; }
std::string Vulkan::again() {
  if (!tv_.image || !stale_.exchange(false)) return "";
  TRY(begin());
  pastCount_ = 0;
  TRY(present(window_, tv_));
  gamepadNew_ = true;
  return presentSecond();
}
std::string Vulkan::presentSecond() {
  std::lock_guard hold(queueLock_);
  if (!second_.surface || !gamepad_.image || !gamepadNew_) return "";
  gamepadNew_ = false;
  TRY(begin());
  return present(second_, gamepad_);
}

std::string Vulkan::read(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) {
  if (!tv_.image) return "the program has not shown a picture on the TV yet";
  TRY(begin());
  width = tv_.width; height = tv_.height;
  return takeOut(tv_, rgba);
}

}  // namespace

std::unique_ptr<VulkanRenderer> makeVulkan(const VulkanOptions& options, std::string& error) {
  auto v = std::make_unique<Vulkan>();
  error = v->start(options);
  if (!error.empty()) return nullptr;
  return v;
}

}  // namespace rocsu::gfx
