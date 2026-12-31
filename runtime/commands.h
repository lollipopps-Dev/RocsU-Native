// Everything RocsU can do with a program, as commands with options. Used by the command line and by the app's game screen.
#pragma once
#include <cstdint>
#include <functional>

namespace rocsu {

class Pad;
class Speaker;
namespace gfx { class VulkanRenderer; }

struct Host {
  // Ends the run with this result. Must not return: another thread may still look at the run's variables.
  std::function<void(int)> leave;
  // A window, if there is one. See VulkanOptions.
  const char* windowExtension = nullptr;
  std::function<uint64_t(void*, void*)> makeWindow;
  // What the user can do with a running program, from any thread. It gets this when the program starts, and empty ones when it ends.
  struct Numbers { double seconds; uint32_t pictures; uint64_t draws, leftOut; };
  struct Controls {
    std::function<void()> report;  // writes down how far the run is
    std::function<void(bool)> pause;
    std::function<Numbers()> numbers;
  };
  std::function<void(Controls)> controls;
  Speaker* speaker = nullptr;  // finished sound goes in here
  Pad* pad = nullptr;  // buttons and sticks, from any thread
  std::function<void()> pictureDone;  // after every picture, from the thread that made it
  std::function<void(gfx::VulkanRenderer*)> started;  // the renderer is ready; and with nullptr: it is about to go away
};
int command(int argc, char** argv, const Host& host);  // the list is at the top of commands.cpp

}  // namespace rocsu
