// The command line. The Android app starts it too, in its own process, so a crash cannot close the app.
// What it can do is written at the top of runtime/commands.cpp. One more option, for tests: with "window" at the end, pictures also go
// through a window that nobody can see (VK_EXT_headless_surface), the same way as to a screen.
#include <unistd.h>
#include <cstring>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "../runtime/commands.h"

int main(int argc, char** argv) {
  rocsu::Host host;
  host.leave = [](int code) { _exit(code); };
  if (argc > 1 && !strcmp(argv[argc - 1], "window")) {
    argc--;
    host.windowExtension = VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME;
    host.makeWindow = [](void* instance, void* find) -> uint64_t {
      VkInstance vk = static_cast<VkInstance>(instance);
      auto make = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(reinterpret_cast<PFN_vkGetInstanceProcAddr>(find)(vk, "vkCreateHeadlessSurfaceEXT"));
      VkHeadlessSurfaceCreateInfoEXT info{};
      info.sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT;
      VkSurfaceKHR made = VK_NULL_HANDLE;
      return make && make(vk, &info, nullptr, &made) == VK_SUCCESS ? uint64_t(made) : 0;
    };
  }
  return rocsu::command(argc, argv, host);
}
