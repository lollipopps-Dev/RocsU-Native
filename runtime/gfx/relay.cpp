// Between the thread that reads the program's drawings and the one that tells the graphics chip about them. The first only puts jobs in a row here, and goes
// on with the next drawing while this one is carried out. The second never looks at the program's memory: all that it needs is in the job.
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>
#include "../../core/timing.h"
#include "gpu.h"

namespace rocsu::gfx {
namespace {

struct Job {
  enum Kind { DrawIt, Clear, Copy, Show, Forget, ForgetMesh, Swap, Finish, Count, Counted, Counts } kind = Finish;
  Draw draw{};
  std::vector<uint8_t> numbers;  // the uniforms, one after the other
  Target a, b;
  std::optional<std::array<float, 4>> color;
  std::optional<float> depth;
  std::optional<uint32_t> stencil;
  bool gamepad = false, srgb = false;
  uint32_t width = 0, height = 0;
  uint64_t id = 0;
  std::function<void(uint64_t)> then;
};

class Relay final : public Renderer {
 public:
  explicit Relay(std::unique_ptr<Renderer> to) : to_(std::move(to)), jobs_(JOBS) {
    to_->rougher = [this](const std::string& what) { return rougher && rougher(what); };
    worker_ = std::thread([this] { work(); });
  }
  ~Relay() override {
    { std::lock_guard hold(lock_); stop_ = true; }
    more_.notify_one();
    worker_.join();
  }
  std::string draw(Draw& d) override {
    Job& j = next(Job::DrawIt);
    std::swap(j.draw, d);  // their room for vertices goes back and forth, so nobody has to ask for memory
    size_t size = 0;
    for (const Uniform& u : j.draw.uniforms) size += u.size;
    j.numbers.resize(size);
    size = 0;
    for (Uniform& u : j.draw.uniforms) { memcpy(&j.numbers[size], u.data, u.size); u.data = &j.numbers[size]; size += u.size; }
    give();
    return "";
  }
  std::string clear(const Target& color, const float* rgba, const Target& depth, const float* depthValue, const uint32_t* stencilValue) override {
    Job& j = next(Job::Clear);
    j.a = color; j.b = depth;
    j.color.reset(); j.depth.reset(); j.stencil.reset();
    if (rgba) j.color = {rgba[0], rgba[1], rgba[2], rgba[3]};
    if (depthValue) j.depth = *depthValue;
    if (stencilValue) j.stencil = *stencilValue;
    give();
    return "";
  }
  std::string copy(const Target& from, const Target& to) override { Job& j = next(Job::Copy); j.a = from; j.b = to; give(); return ""; }
  std::string show(const Target& color, bool gamepad, uint32_t width, uint32_t height, bool srgb) override {
    Job& j = next(Job::Show);
    j.a = color; j.gamepad = gamepad; j.width = width; j.height = height; j.srgb = srgb;
    give();
    return "";
  }
  void forget(uint64_t texture) override { next(Job::Forget).id = texture; give(); }
  bool keepsMeshes() const override { return to_->keepsMeshes(); }
  void forgetMesh(uint64_t id) override { next(Job::ForgetMesh).id = id; give(); }
  std::string swap() override {
    next(Job::Swap); give();
    swaps_++;
    waitUntil([this] { return swaps_ <= shown_ + 1; });  // at most one picture ahead, or the buttons would answer late
    std::lock_guard hold(lock_);
    return error_;
  }
  std::string finish() override { next(Job::Finish); give(); std::lock_guard hold(lock_); return error_; }
  std::string startCount() override { next(Job::Count); give(); return ""; }
  std::string endCount(std::function<void(uint64_t)> then) override { next(Job::Counted).then = std::move(then); give(); return ""; }
  std::string counts(bool all) override { next(Job::Counts).gamepad = all; give(); return ""; }
  std::string settle() override {
    wake();
    waitUntil([this] { return done_ == given_; });
    std::lock_guard hold(lock_);
    return error_;
  }

 private:
  static constexpr uint64_t JOBS = 2048;
  // A picture can have thousands of drawings, and waking a thread takes longer than to describe one. So the numbers are changed without a lock, and a sleeping
  // worker is only woken when there is enough to do, or for something that is not a drawing. The end of every list of commands is such a thing.
  static constexpr uint64_t ENOUGH = 64;
  Job& next(Job::Kind kind) {  // room for one more
    if (given_ - done_ >= JOBS) { wake(); waitUntil([this] { return given_ - done_ < JOBS / 2; }); }
    Job& j = jobs_[given_ % JOBS];
    j.kind = kind;
    drawing_ = kind == Job::DrawIt || kind == Job::Clear || kind == Job::Forget || kind == Job::ForgetMesh;
    return j;
  }
  void give() {
    given_.fetch_add(1);
    if (sleeping_ && (!drawing_ || given_ - done_ >= ENOUGH)) wake();
  }
  void wake() {
    if (!sleeping_) return;
    { std::lock_guard hold(lock_); woken_ = true; }
    more_.notify_one();
  }
  template <class F> void waitUntil(F&& right) {
    if (right()) return;
    const Doing doing(Work::Chip);
    std::unique_lock hold(lock_);
    waiting_.exchange(true);
    less_.wait(hold, right);
    waiting_.exchange(false);
  }
  std::string carryOut(Job& j) {
    switch (j.kind) {
      case Job::DrawIt: {
        std::string e = to_->draw(j.draw);
        j.draw.textures.clear();  // they may go now
        constexpr size_t LARGE = 1 << 16;  // keep the usual room, but not that of the largest draw in every job
        if (j.draw.vertices.capacity() > LARGE) std::vector<uint8_t>().swap(j.draw.vertices);
        if (j.draw.indices.capacity() > LARGE / 4) std::vector<uint32_t>().swap(j.draw.indices);
        if (j.draw.perInstance.capacity() > LARGE) std::vector<uint8_t>().swap(j.draw.perInstance);
        if (j.numbers.capacity() > LARGE) std::vector<uint8_t>().swap(j.numbers);
        return e;
      }
      case Job::Clear: return to_->clear(j.a, j.color ? j.color->data() : nullptr, j.b, j.depth ? &*j.depth : nullptr, j.stencil ? &*j.stencil : nullptr);
      case Job::Copy: return to_->copy(j.a, j.b);
      case Job::Show: return to_->show(j.a, j.gamepad, j.width, j.height, j.srgb);
      case Job::Forget: to_->forget(j.id); return "";
      case Job::ForgetMesh: to_->forgetMesh(j.id); return "";
      case Job::Swap: { std::string e = to_->swap(); Timing::here(); if (e.empty() && pictureDone) pictureDone(); return e; }
      case Job::Finish: return to_->finish();
      case Job::Count: return to_->startCount();
      case Job::Counted: return to_->endCount(std::move(j.then));
      case Job::Counts: return to_->counts(j.gamepad);
    }
    return "";
  }
  void work() {
    Timing::lane = 2;
    if (Timing::begins) Timing::begins();
    Timing::change(Work::Idle);
    bool broken = false;  // after an error, nothing else is carried out
    for (;;) {
      if (given_ == done_) {
        std::unique_lock hold(lock_);
        woken_ = false;
        sleeping_.exchange(true);
        if (!stop_ && given_ == done_) more_.wait(hold, [this] { return stop_ || woken_; });
        sleeping_.exchange(false);
        if (stop_ && given_ == done_) return;
        continue;
      }
      Job& j = jobs_[done_ % JOBS];
      const bool optional = j.kind == Job::DrawIt || j.kind == Job::Clear || j.kind == Job::Copy || j.kind == Job::Show, picture = j.kind == Job::Swap;
      if (!broken) {
        std::string e;
        {
          const Doing doing(Work::Drawing);
          e = carryOut(j);
          if (!e.empty() && optional && leftOut && leftOut(e, j.kind == Job::DrawIt)) e.clear();
        }
        if (!e.empty()) { broken = true; std::lock_guard hold(lock_); error_ = e; }
      }
      if (picture) shown_.fetch_add(1);
      done_.fetch_add(1);  // from here on, the job belongs to the other thread
      if (waiting_ && (picture || given_ == done_ || given_ - done_ == JOBS / 2 - 1)) { { std::lock_guard hold(lock_); } less_.notify_all(); }
    }
  }

  std::unique_ptr<Renderer> to_;
  std::vector<Job> jobs_;
  std::mutex lock_;
  std::condition_variable more_, less_;
  alignas(64) std::atomic<uint64_t> given_{0};
  alignas(64) std::atomic<uint64_t> done_{0};
  std::atomic<uint64_t> shown_{0};
  std::atomic<bool> sleeping_{false}, waiting_{false};  // changed with exchange: then no processor can look at the other thread's numbers before its own are seen
  uint64_t swaps_ = 0;
  bool drawing_ = false;                 // what next() gave room for
  bool stop_ = false, woken_ = false;    // with the lock
  std::string error_;
  std::thread worker_;
};

}  // namespace
std::unique_ptr<Renderer> makeRelay(std::unique_ptr<Renderer> to) { return std::make_unique<Relay>(std::move(to)); }

}  // namespace rocsu::gfx
