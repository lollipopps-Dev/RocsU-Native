// What the user's hands do. The app's thread writes it, the program reads it as the Wii U's GamePad (vpad in libraries.cpp).
#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>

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
};

}  // namespace rocsu
