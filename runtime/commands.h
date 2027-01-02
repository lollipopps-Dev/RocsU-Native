// Everything RocsU can do with a program, as commands with options. Used by the command line and by the app's game screen.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace rocsu {

class Keyboard;
class Pad;
class Speaker;
namespace gfx { class VulkanRenderer; }

struct Host {
  // Ends the run with this result. Must not return: another thread may still look at the run's variables.
  std::function<void(int)> leave;
  // A window, if there is one. See VulkanOptions.
  const char* windowExtension = nullptr;
  std::function<uint64_t(void*, void*)> makeWindow;
  // Opens Vulkan with a graphics driver of the user's, a file, and returns the library; or nullptr and why not. Without it, `driver=` is refused.
  std::function<void*(const std::string& file, std::string& why)> openDriver;
  // What the user can do with a running program, from any thread. It gets this when the program starts, and empty ones when it ends.
  struct Numbers { double seconds; uint32_t pictures; uint64_t draws, leftOut; uint32_t between; };  // between: made by smooth motion
  struct Controls {
    std::function<void()> report;  // writes down how far the run is
    std::function<void(bool)> pause;
    std::function<Numbers()> numbers;
  };
  std::function<void(Controls)> controls;
  Speaker* speaker = nullptr;  // finished sound goes in here
  Keyboard* keyboard = nullptr;  // where the user types, if a program asks for it
  Pad* pad = nullptr;  // buttons and sticks, from any thread
  std::function<void()> pictureDone;  // after every picture, from the thread that made it
  std::function<void(gfx::VulkanRenderer*)> started;  // the renderer is ready; and with nullptr: it is about to go away
};
int command(int argc, char** argv, const Host& host);  // the list is at the top of commands.cpp

}  // namespace rocsu
