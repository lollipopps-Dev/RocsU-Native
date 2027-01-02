// Which pictures took too long, and what the threads did in that time. An average hides them: 59 quick pictures and one of 200 ms are not smooth.
#pragma once
#include <algorithm>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "../core/timing.h"

namespace rocsu {

class SlowPictures {
 public:
  static constexpr int NEWS = 5;
  static constexpr const char* NEWS_NAMES[NEWS] = {"shaders", "ways of drawing", "textures", "pieces of graphics memory", "drawings missing for a moment"};
  static constexpr double SLOW = 25, VERY_SLOW = 50;  // ms. A smooth picture takes 16.7
  using News = uint32_t[NEWS];                        // how many since the start of the run

  // After every picture, from the thread that made it.
  // more: hears after every picture if it was slow, and can say why.
  void done(const News& news, const std::function<std::string(bool)>& more = {}) {
    Seen now;
    now.at = Timing::ticks();
    for (int l = 0; l < Timing::LANES; l++) for (int k = 0; k < WORKS; k++) now.spent[l][k] = Timing::spent[l][k].load(std::memory_order_relaxed);
    std::copy(news, news + NEWS, now.news);
    std::lock_guard hold(lock_);
    const double since = last_.at ? Timing::milliseconds(now.at - last_.at) : 0;
    const std::string extra = more ? more(since > SLOW && since < 3000) : "";
    if (last_.at) {
      const double ms = Timing::milliseconds(now.at - last_.at);
      if (ms < 3000) {  // more than that is a pause
        all_++;
        slow_ += ms > SLOW; verySlow_ += ms > VERY_SLOW;
        if (ms > SLOW && (worst_.size() < MOST || ms > worst_.back().ms)) {
          worst_.push_back({ms, describe(last_, now) + extra});
          std::sort(worst_.begin(), worst_.end(), [](const One& a, const One& b) { return a.ms > b.ms; });
          if (worst_.size() > MOST) worst_.pop_back();
        }
      }
    }
    last_ = now;
  }
  // About the pictures since the last report.
  std::string report() {
    std::lock_guard hold(lock_);
    char b[128];
    snprintf(b, sizeof b, "%u of %u pictures took more than %.0f ms, %u more than %.0f ms", slow_, all_, SLOW, verySlow_, VERY_SLOW);
    std::string s = b;
    if (!worst_.empty()) s += ". The slowest:";
    for (const One& w : worst_) { snprintf(b, sizeof b, "\n    %.0f ms: ", w.ms); s += b + w.why; }
    worst_.clear();
    all_ = slow_ = verySlow_ = 0;
    return s;
  }

 private:
  static constexpr int WORKS = int(Work::Count);
  static constexpr size_t MOST = 5;
  struct Seen { uint64_t at = 0, spent[Timing::LANES][WORKS]{}; uint32_t news[NEWS]{}; };
  struct One { double ms; std::string why; };
  static std::string describe(const Seen& a, const Seen& b) {
    static constexpr const char* WHO[] = {"the game", "reading its drawings", "telling the chip", "the game on core 0", "the game on core 2"};
    std::string s;
    char t[96];
    for (int l = 0; l < Timing::LANES; l++) {
      std::string mine;
      for (int k = 0; k < WORKS; k++) {
        const double ms = Timing::milliseconds(b.spent[l][k] - a.spent[l][k]);
        if (Work(k) == Work::Idle || ms < 1.5) continue;
        snprintf(t, sizeof t, "%s%s %.0f", mine.empty() ? "" : ", ", WORK_NAMES[k], ms);
        mine += t;
      }
      if (!mine.empty()) s += (s.empty() ? "" : "; ") + std::string(WHO[l]) + ": " + mine;
    }
    std::string fresh;
    for (int k = 0; k < NEWS; k++) if (const uint32_t n = b.news[k] - a.news[k]) snprintf(t, sizeof t, "%s%u %s", fresh.empty() ? "" : ", ", n, NEWS_NAMES[k]), fresh += t;
    return s + (fresh.empty() ? "" : "; new: " + fresh);
  }

  std::mutex lock_;
  Seen last_;
  uint32_t all_ = 0, slow_ = 0, verySlow_ = 0;
  std::vector<One> worst_;
};

}  // namespace rocsu
