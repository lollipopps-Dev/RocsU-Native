// Between the console and the speaker of this device. The console makes a piece of sound every 3 ms, but not at perfectly even times, and its clock is not
// exactly the speaker's. So some sound waits here, and it is played a tiny bit faster or slower to keep that amount. One thread puts in, another takes out.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rocsu {

class Speaker {
 public:
  static constexpr uint32_t RATE = 48000, WAITING = RATE * 5 / 100, ROOM = 1 << 15;  // 50 ms wait here
  // Two numbers for every moment: left and right.
  void put(const int16_t* from, uint32_t count) {
    const uint64_t in = in_.load(std::memory_order_relaxed);
    if (in + count > out_.load(std::memory_order_acquire) + ROOM) return;  // nobody listens
    for (uint32_t k = 0; k < 2 * count; k++) all_[(2 * in + k) % (2 * ROOM)] = from[k];
    in_.store(in + count, std::memory_order_release);
  }
  void take(int16_t* to, uint32_t count) {
    const uint64_t in = in_.load(std::memory_order_acquire);
    uint64_t out = out_.load(std::memory_order_relaxed);
    if (in - out > 5 * WAITING) out = in - WAITING;  // far behind, for example after a long stop
    if (quiet_ && in - out >= WAITING) quiet_ = false;
    off_ += ((double(in - out) - WAITING) / WAITING - off_) * 0.02;  // slowly: a change of speed is a change of pitch, and half of a percent is not heard
    const double step = 1 + std::clamp(off_ * 0.02, -0.005, 0.005);
    for (uint32_t k = 0; k < count; k++, to += 2) {
      if (!quiet_ && in - out < 2) quiet_ = true, gaps++;  // too late: nothing left. Collect some first, or it would crackle
      for (int side = 0; side < 2; side++) {
        if (quiet_) last_[side] *= 0.995f;  // no sudden step, that would be a click
        else last_[side] = float(all_[(2 * out + side) % (2 * ROOM)] * (1 - part_) + all_[(2 * out + 2 + side) % (2 * ROOM)] * part_);
        to[side] = int16_t(std::lround(last_[side]));
      }
      if (quiet_) continue;
      part_ += step;
      while (part_ >= 1) part_ -= 1, out++;
      if (out > in) out = in;
    }
    out_.store(out, std::memory_order_release);
  }
  std::atomic<uint32_t> gaps{0}, missed{0};  // missed: how often the device itself had nothing to play

 private:
  std::vector<int16_t> all_ = std::vector<int16_t>(2 * ROOM);
  std::atomic<uint64_t> in_{0}, out_{0};
  double part_ = 0, off_ = 0;
  float last_[2] = {};
  bool quiet_ = true;
};

}  // namespace rocsu
