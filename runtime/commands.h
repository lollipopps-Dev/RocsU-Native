// Everything RocsU can do with a program, as commands with options. Used by the command line and by the app's game screen.
#pragma once
#include <cstdint>
#include <functional>

namespace rocsu {

class Pad;
namespace gfx { class VulkanRenderer; }

struct Host {
  // Ends the run with this result. Must not return: another thread may still look at the run's variables.
  std::function<void(int)> leave;
  // A window, if there is one. See VulkanOptions.
  const char* windowExtension = nullptr;
  std::function<uint64_t(void*, void*)> makeWindow;
  std::function<void(std::function<void()>)> reporter;  // gets a function that writes down how far the run is. Any thread may call it
  Pad* pad = nullptr;  // buttons and sticks, from any thread
  std::function<void(gfx::VulkanRenderer*)> started;  // the renderer is ready; and with nullptr: it is about to go away
};
int command(int argc, char** argv, const Host& host);  // the list is at the top of commands.cpp

}  // namespace rocsu
