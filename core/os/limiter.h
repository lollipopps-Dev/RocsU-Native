// Many sounds together can be louder than the speaker's largest number. Cutting that off crackles. So all of it gets quieter in that moment, and slowly comes
// back after it. What is not too loud stays exactly as it is.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace rocsu {

class Limiter {
 public:
  // `read(channel, k)` gives a sample of any size, `out` gets left and right in turns.
  template <typename Read> void run(uint32_t count, Read read, int16_t* out) {
    int64_t top = 0;
    for (uint32_t k = 0; k < count; k++) for (uint32_t c = 0; c < 2; c++) top = std::max(top, std::abs(int64_t(read(c, k))));
    const float fits = top > 32767 ? 32767.0f / float(top) : 1.0f, before = now_;
    now_ = std::min(fits, before + 0.004f);  // from half to full again in 0.4 seconds
    for (uint32_t k = 0; k < count; k++) {
      const float t = std::min(1.0f, float(k + 1) / 24), level = before + (now_ - before) * t;  // half a millisecond, so that the step cannot be heard
      for (uint32_t c = 0; c < 2; c++) {
        const int32_t v = read(c, k);
        out[2 * k + c] = int16_t(level == 1 ? std::clamp(v, -32768, 32767) : int32_t(std::clamp(std::lround(float(v) * level), -32768L, 32767L)));
      }
    }
  }
  bool quieter() const { return now_ < 1; }

 private:
  float now_ = 1;
};

}  // namespace rocsu
