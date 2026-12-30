// Where the time of a run goes. Two threads count: the program's and the one for graphics. Each is always in exactly one of these; changing costs a few nanoseconds.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>

namespace rocsu {

enum class Work { Game, System, Commands, FindTextures, FindShaders, Memory, Textures, Vertices, Shaders, Drawing, Chip, Idle, Count };
constexpr const char* WORK_NAMES[] = {"game code", "system", "graphics commands", "finding textures", "finding shaders", "looking for changes in memory", "textures", "vertices", "shaders", "drawing", "waiting for the graphics chip", "idle"};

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
  // Returns what this thread did before.
  static Work change(Work to) {
    const uint64_t now = ticks();
    if (std::atomic<uint64_t>& s = spent[lane][int(current_)]; last_) s.store(s.load(std::memory_order_relaxed) + now - last_, std::memory_order_relaxed);
    last_ = now;
    const Work before = current_;
    current_ = to;
    return before;
  }
  static inline thread_local int lane = 0;                                   // 0: the program, 1: graphics. Other threads must not count
  static inline std::atomic<uint64_t> spent[2][int(Work::Count)]{};  // any thread may read these
 private:
  static inline thread_local Work current_ = Work::System;
  static inline thread_local uint64_t last_ = 0;
};
struct Doing {  // until the end of the block
  explicit Doing(Work w) : before(Timing::change(w)) {}
  ~Doing() { Timing::change(before); }
  Doing(const Doing&) = delete;
  const Work before;
};

}  // namespace rocsu
