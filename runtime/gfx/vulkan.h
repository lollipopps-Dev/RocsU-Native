// The renderer for Vulkan, the graphics interface of Android and Linux. No Android code in here: whoever has a window passes it in.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "gpu.h"

namespace rocsu::gfx {

struct VulkanOptions {
  bool validate = false;       // let Vulkan's own checker look at every call (needs the Khronos validation layer). Its complaints stop the run
  // For a window: the instance extension it needs, and a function that makes the VkSurfaceKHR (instance, address of vkGetInstanceProcAddr) -> surface, or 0.
  const char* windowExtension = nullptr;
  std::function<uint64_t(void*, void*)> makeWindow;
};

class VulkanRenderer : public Renderer {
 public:
  // The TV's picture as it was at the last swap, 4 bytes for a pixel: red, green, blue, alpha.
  virtual std::string read(std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) = 0;
  // Called after every swap, before the program goes on. The number counts from 1.
  std::function<std::string(VulkanRenderer&, uint32_t number)> afterSwap;
  // The window is about to go away. When this returns, it is not used any more; pictures are still made, but not shown.
  virtual void loseWindow() = 0;
  virtual uint32_t swaps() const = 0, shown() const = 0;  // finished pictures, and how many of them went to the window
  virtual std::string about() const = 0;  // the graphics chip and its driver
};

std::unique_ptr<VulkanRenderer> makeVulkan(const VulkanOptions& options, std::string& error);

}  // namespace rocsu::gfx
