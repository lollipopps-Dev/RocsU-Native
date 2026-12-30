// Where the time of a run goes. The program's thread is always in exactly one of these; changing costs a few nanoseconds.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>

namespace rocsu {

enum class Work { Game, System, Commands, Memory, Textures, Vertices, Shaders, Drawing, Chip, Idle, Count };
constexpr const char* WORK_NAMES[] = {"game code", "system", "graphics commands", "looking for changes in memory", "textures", "vertices", "shaders", "drawing", "waiting for the graphics chip", "idle"};

class Timing {
 public:
  static uint64_t ticks() {
#if defined(__aarch64__)
    uint64_t t;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t));
    return t;
#else
    return uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
#endif
  }
  static double milliseconds(uint64_t ticks) {
#if defined(__aarch64__)
    uint64_t perSecond;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(perSecond));
    return double(ticks) * 1000 / double(perSecond);
#else
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::duration(ticks)).count();
#endif
  }
  // Only the program's thread may call this. Returns what it did before.
  static Work change(Work to) {
    const uint64_t now = ticks();
    if (last_) spent[int(current_)].store(spent[int(current_)].load(std::memory_order_relaxed) + now - last_, std::memory_order_relaxed);
    last_ = now;
    const Work before = current_;
    current_ = to;
    return before;
  }
  static inline std::atomic<uint64_t> spent[int(Work::Count)]{};  // any thread may read these
 private:
  static inline Work current_ = Work::System;
  static inline uint64_t last_ = 0;
};
struct Doing {  // until the end of the block
  explicit Doing(Work w) : before(Timing::change(w)) {}
  ~Doing() { Timing::change(before); }
  Doing(const Doing&) = delete;
  const Work before;
};

}  // namespace rocsu
