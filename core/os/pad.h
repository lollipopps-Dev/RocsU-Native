// What the user's hands do. The app's thread writes it, the program reads it as the Wii U's GamePad (vpad in libraries.cpp).
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>

namespace rocsu {

class Pad {
 public:
  // The numbers of the Wii U
  enum Button : uint32_t { A = 0x8000, B = 0x4000, X = 0x2000, Y = 0x1000, Left = 0x800, Right = 0x400, Up = 0x200, Down = 0x100, ZL = 0x80, ZR = 0x40, L = 0x20, R = 0x10, Plus = 8, Minus = 4, StickR = 0x20000, StickL = 0x40000 };
  struct Stick { float x = 0, y = 0; };   // -1 to 1; up and right are positive
  struct Now { uint32_t buttons; Stick left, right; };

  void press(uint32_t buttons) {  // all that are down now
    const uint32_t before = down_.exchange(buttons);
    tapped_ |= buttons & ~before;
  }
  void move(Stick left, Stick right) { sticks_ = pack(left) | uint64_t(pack(right)) << 32; }
  // A finger on the GamePad's screen: 0 to 1, from the left and from the top. Only one finger counts, as on the console.
  void touch(float x, float y, bool down) {
    auto part = [](float v) { return uint32_t(std::lround(std::fmin(1.0f, std::fmax(0.0f, std::isfinite(v) ? v : 0.0f)) * 0x7FFF)); };
    const uint32_t now = part(x) | part(y) << 15 | (down ? DOWN : 0), before = finger_.exchange(now);
    if (down && !(before & DOWN)) tap_ = now;
  }
  struct Finger { float x, y; bool down; };
  Finger finger() {  // a tap that is over already still counts once
    const uint32_t now = finger_, tap = tap_.exchange(0), v = now & DOWN || !tap ? now : tap;
    if (v & DOWN) seen_ = v;  // when the finger is gone, the last place that the program saw stays
    return {float(seen_ & 0x7FFF) / 0x7FFF, float(seen_ >> 15 & 0x7FFF) / 0x7FFF, (v & DOWN) != 0};
  }
  void blow(bool on) { blows_ = on; }  // into the microphone
  bool blows() const { return blows_; }

  // How the device moves, as Android's sensors tell it. turned: how the picture is turned on the screen (Android's Display.getRotation).
  // The Wii U counts "down" as positive, also in the axes of the GamePad: x to the right, y into the table, z to the player.
  struct Motion { float force[3] = {0, -1, 0}, change = 0, turning[3] = {}, angle[3] = {}, axes[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; };
  enum class Sense { Force, Turning, Place };  // m/s2; radians in a second; a quaternion x y z w
  void feel(Sense what, const float* v, int turned, uint64_t nanoseconds) {
    for (int k = 0; k < (what == Sense::Place ? 4 : 3); k++) if (!std::isfinite(v[k])) return;
    // to the right, out of the screen, to the player
    auto see = [turned](const float* d, float* s) {
      s[0] = turned == 0 ? d[0] : turned == 1 ? -d[1] : turned == 2 ? -d[0] : d[1];
      s[2] = -(turned == 0 ? d[1] : turned == 1 ? d[0] : turned == 2 ? -d[1] : -d[0]);
      s[1] = d[2];
    };
    std::lock_guard hold(moves_);
    float s[3];
    if (what == Sense::Force) {
      see(v, s);
      const float now[3] = {s[0] / 9.80665f, -s[1] / 9.80665f, s[2] / 9.80665f};
      motion_.change = std::hypot(now[0] - motion_.force[0], now[1] - motion_.force[1], now[2] - motion_.force[2]);
      for (int k = 0; k < 3; k++) motion_.force[k] = now[k];
    } else if (what == Sense::Turning) {
      see(v, s);
      const float all = 6.2831853f, now[3] = {-s[0] / all, s[1] / all, -s[2] / all};  // 1: once around in a second
      const float seconds = turnedAt_ && nanoseconds > turnedAt_ && nanoseconds - turnedAt_ < 200000000 ? float(nanoseconds - turnedAt_) / 1e9f : 0;
      turnedAt_ = nanoseconds;
      for (int k = 0; k < 3; k++) motion_.angle[k] += now[k] * seconds, motion_.turning[k] = now[k];
    } else {
      const float x = v[0], y = v[1], z = v[2], w = v[3];
      const float r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)}, {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)}, {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}};
      float a[3][3];  // the three directions of the picture, in the room: east, north, up
      for (int k = 0; k < 3; k++) { float s2[3]; see(r[k], s2); for (int j = 0; j < 3; j++) a[j][k] = s2[j]; }
      if (!facing_) {  // where the player looks at first is "ahead"
        const float far = std::hypot(a[0][0], a[0][1]);
        if (far > 0.1f) right_[0] = a[0][0] / far, right_[1] = a[0][1] / far, facing_ = true;
      }
      for (int j = 0; j < 3; j++) {
        const float in[3] = {a[j][0] * right_[0] + a[j][1] * right_[1], a[j][2], a[j][0] * right_[1] - a[j][1] * right_[0]};
        for (int k = 0; k < 3; k++) motion_.axes[j][k] = (j == 1) != (k == 1) ? -in[k] : in[k];
      }
    }
  }
  void still() { std::lock_guard hold(moves_); motion_.change = 0; turnedAt_ = 0; for (float& f : motion_.turning) f = 0; }  // nobody measures any more
  void flat() { std::lock_guard hold(moves_); motion_ = {}; facing_ = false; turnedAt_ = 0; }                               // as on a table
  Motion motion() { std::lock_guard hold(moves_); return motion_; }

  // Vibration: the program gives bits, 120 for a second. false: too many are waiting.
  bool shake(const uint8_t* bits, uint32_t count) {
    std::lock_guard hold(shaking_);
    const auto now = std::chrono::steady_clock::now();
    const uint64_t playing = !cut_ && until_ > now ? uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(until_ - now).count()) * 120 / 1000 : 0;
    if (playing + bits_.size() + count > 5 * 120) return false;
    for (uint32_t k = 0; k < count; k++) bits_.push_back(bits[k / 8] >> (k % 8) & 1);
    news_.notify_all();
    return true;
  }
  void calm() { std::lock_guard hold(shaking_); bits_.clear(); if (std::chrono::steady_clock::now() < until_) cut_ = true; news_.notify_all(); }
  void noMoreShaking() { std::lock_guard hold(shaking_); closed_ = true; news_.notify_all(); }
  struct Shake { int milliseconds; int strength; };  // 0 milliseconds: stop now. Less than 0: it is over
  Shake nextShake() {  // waits for it. Quick changes between on and off are a weaker vibration
    using Clock = std::chrono::steady_clock;
    std::unique_lock hold(shaking_);
    for (;;) {
      const auto now = Clock::now();
      if (closed_) return {-1, 0};
      if (cut_) { cut_ = false; until_ = now; return {0, 0}; }
      if (now < until_) { news_.wait_until(hold, until_); continue; }
      if (bits_.empty()) { news_.wait(hold); continue; }
      const bool on = bits_.front();
      uint32_t length = 0, ons = 0, gap = 0;
      for (; length < bits_.size() && (bits_[length] || (on && gap < 3)) == on; length++) if (bits_[length]) ons++, gap = 0; else gap++;
      if (on) length -= gap;
      bits_.erase(bits_.begin(), bits_.begin() + length);
      until_ = (now - until_ < std::chrono::milliseconds(20) ? until_ : now) + std::chrono::microseconds(length * 1000000 / 120);
      if (on) return {int(length * 1000 / 120), int(std::max(1u, 255 * ons / length))};
    }
  }

  // For the program's own checks. A button that went down since the last one counts as down, even if it is up again: no press gets lost.
  Now take() {
    Now n{(down_ | tapped_.exchange(0)) & 0x7FFFF, unpack(uint32_t(sticks_)), unpack(uint32_t(sticks_ >> 32))};
    // The console also makes four buttons of each stick, for menus
    auto four = [&](Stick s, uint32_t left, uint32_t right, uint32_t up, uint32_t down) { if (s.x < -0.5f) n.buttons |= left; if (s.x > 0.5f) n.buttons |= right; if (s.y > 0.5f) n.buttons |= up; if (s.y < -0.5f) n.buttons |= down; };
    four(n.left, 0x40000000, 0x20000000, 0x10000000, 0x08000000);
    four(n.right, 0x04000000, 0x02000000, 0x01000000, 0x00800000);
    return n;
  }

 private:
  static uint32_t pack(Stick s) {
    if (!(std::isfinite(s.x) && std::isfinite(s.y))) return 0;
    const float far = std::hypot(s.x, s.y), still = 0.12f;  // a stick that nobody touches is never exactly in the middle
    if (far < still) return 0;
    const float to = std::fmin(1.0f, (far - still) / (0.96f - still)) / far;
    return uint16_t(int16_t(std::lround(s.x * to * 32767))) | uint32_t(uint16_t(int16_t(std::lround(s.y * to * 32767)))) << 16;
  }
  static Stick unpack(uint32_t v) { return {float(int16_t(v)) / 32767, float(int16_t(v >> 16)) / 32767}; }
  static constexpr uint32_t DOWN = 1u << 31;
  std::atomic<uint32_t> down_{0}, tapped_{0}, finger_{0}, tap_{0};
  std::atomic<bool> blows_{false};
  uint32_t seen_ = 0;  // only for finger()
  std::atomic<uint64_t> sticks_{0};
  std::mutex moves_, shaking_;
  Motion motion_;
  float right_[2] = {1, 0};
  bool facing_ = false, cut_ = false, closed_ = false;
  uint64_t turnedAt_ = 0;
  std::deque<bool> bits_;
  std::condition_variable news_;
  std::chrono::steady_clock::time_point until_{};
};

}  // namespace rocsu
