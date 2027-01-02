// The renderer for Vulkan, the graphics interface of Android and Linux. No Android code in here: whoever has a window passes it in.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "gpu.h"

namespace rocsu::gfx {

struct VulkanOptions {
  bool validate = false;       // let Vulkan's own checker look at every call (needs the Khronos validation layer). Its complaints stop the run
  void* library = nullptr;     // an open Vulkan library, to use this one and not the system's
  // For a window: the instance extension it needs, and a function that makes the VkSurfaceKHR (instance, address of vkGetInstanceProcAddr) -> surface, or 0.
  const char* windowExtension = nullptr;
  std::function<uint64_t(void*, void*)> makeWindow;
  std::string keep;            // a file for the work that the driver does with shaders. The next run of the same game then need not wait for it again
                               // With `later`, also <keep>.ways: every way of drawing, to prepare them all when the next run starts
  // Prepare new ways of drawing in other threads. Until one is ready, a drawing that comes again in the next picture anyway may be missing, so that
  // nothing stands still. Tests that compare single pictures leave this off.
  bool later = false;
  bool fewMixes = false;       // for tests: as if this chip could not mix the points of 32 bit textures. Many phone chips cannot
  uint32_t slowly = 0;         // for tests: every preparation takes so many milliseconds longer
};

extern thread_local const char* preparing[2];  // the names of the shaders that the driver gets ready in this thread now, or null. For reports of a crash

class VulkanRenderer : public Renderer {
 public:
  // The TV's picture as it was at the last swap, 4 bytes for a pixel: red, green, blue, alpha.
  virtual std::string read(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) = 0;
  // Called after every swap, before the program goes on. The number counts from 1.
  std::function<std::string(VulkanRenderer&, uint32_t number)> afterSwap;
  // The window is about to go away. When this returns, it is not used any more; pictures are still made, but not shown.
  virtual void loseWindow(bool gamepad = false) = 0;  // gamepad: the second window, for the GamePad's picture. There is none at the start
  // Another window, made as in VulkanOptions. Any thread may call this.
  virtual void newWindow(const std::function<uint64_t(void*, void*)>& make, bool gamepad = false) = 0;
  // How the TV's picture fills the window. Any thread may call this.
  enum class Shape { Whole, Stretched, Filled };  // all of it with black bars; pulled to the window's shape; or without bars, and its edges are cut off
  virtual void look(Shape shape, bool sharp) = 0;
  // Shows the last picture once more if the window or the look is new. For while the program rests; only its own thread may call this.
  virtual std::string again() = 0;
  // Smooth motion: while a program makes 30 pictures in a second, show one more between each two of them. Any thread may call this.
  virtual void smooth(bool on) = 0;
  // For tests: that picture between two others, 4 bytes for each point.
  virtual std::string middle(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, uint32_t width, uint32_t height, std::vector<uint8_t>& out) = 0;
  virtual uint32_t swaps() const = 0, shown() const = 0, shownSecond() const = 0;  // finished pictures, and how many of them went to the window
  // Writes VulkanOptions::keep if there is something new and nothing more came for a while, or at the end. Call it every few seconds, from any thread.
  virtual void save(bool end = false) = 0;
  std::atomic<bool> started{false};  // the program runs. Before that, remembered ways of drawing are prepared
  // Since the start. Times in microseconds. ways: prepared ways of drawing. missed: drawings left out for a moment. memory: asked the driver for more.
  // sent: lists that an idle chip got in the middle of a picture. screen: microseconds of waiting for a free picture of the window
  struct Made { std::atomic<uint32_t> ways{0}, wayTime{0}, slowestWay{0}, missed{0}, waited{0}, textures{0}, memory{0}, remembered{0}, early{0}, sets{0}, passes{0}, between{0}; std::atomic<uint64_t> chip{0}, sent{0}, screen{0}; } made;  // waited: a picture waited for a new way of drawing. chip: how long the chip itself worked  // remembered: ways of the last runs. early: how many of them are ready. sets: lists of what a shader reads, made new. passes: how often the chip began to draw on other pictures made;
  virtual std::string about() const = 0;  // the graphics chip and its driver
};

std::unique_ptr<VulkanRenderer> makeVulkan(const VulkanOptions& options, std::string& error);

}  // namespace rocsu::gfx
