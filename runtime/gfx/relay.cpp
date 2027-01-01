// Between the thread that reads the program's drawings and the one that tells the graphics chip about them. The first only puts jobs in a row here, and goes
// on with the next drawing while this one is carried out. The second never looks at the program's memory: all that it needs is in the job.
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
    const Doing doing(Work::Chip);
    std::unique_lock hold(lock_);
    swaps_++;
    less_.wait(hold, [this] { return swaps_ <= shown_ + 1; });  // at most one picture ahead, or the buttons would answer late
    return error_;
  }
  std::string finish() override { next(Job::Finish); give(); std::lock_guard hold(lock_); return error_; }
  std::string startCount() override { next(Job::Count); give(); return ""; }
  std::string endCount(std::function<void(uint64_t)> then) override { next(Job::Counted).then = std::move(then); give(); return ""; }
  std::string counts(bool all) override { next(Job::Counts).gamepad = all; give(); return ""; }
  std::string settle() override {
    const Doing doing(Work::Chip);
    std::unique_lock hold(lock_);
    less_.wait(hold, [this] { return done_ == given_; });
    return error_;
  }

 private:
  static constexpr uint64_t JOBS = 2048;
  Job& next(Job::Kind kind) {  // room for one more
    if (std::unique_lock hold(lock_); given_ - done_ >= JOBS) {
      const Doing doing(Work::Chip);
      less_.wait(hold, [this] { return given_ - done_ < JOBS / 2; });
    }
    Job& j = jobs_[given_ % JOBS];
    j.kind = kind;
    return j;
  }
  void give() {
    bool sleeps;
    { std::lock_guard hold(lock_); given_++; sleeps = sleeping_; }
    if (sleeps) more_.notify_one();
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
    std::unique_lock hold(lock_);
    for (;;) {
      if (given_ == done_) {
        if (stop_) return;
        sleeping_ = true;
        more_.wait(hold, [this] { return stop_ || given_ != done_; });
        sleeping_ = false;
        continue;
      }
      Job& j = jobs_[done_ % JOBS];
      const bool go = error_.empty(), optional = j.kind == Job::DrawIt || j.kind == Job::Clear || j.kind == Job::Copy || j.kind == Job::Show;
      hold.unlock();
      std::string e;
      if (go) {
        const Doing doing(Work::Drawing);
        e = carryOut(j);
        if (!e.empty() && optional && leftOut && leftOut(e, j.kind == Job::DrawIt)) e.clear();
      }
      hold.lock();
      if (!e.empty()) error_ = e;
      done_++;
      if (j.kind == Job::Swap) shown_++;
      if (j.kind == Job::Swap || given_ == done_ || given_ - done_ == JOBS / 2 - 1) less_.notify_all();
    }
  }

  std::unique_ptr<Renderer> to_;
  std::vector<Job> jobs_;
  std::mutex lock_;
  std::condition_variable more_, less_;
  uint64_t given_ = 0, done_ = 0, swaps_ = 0, shown_ = 0;
  bool stop_ = false, sleeping_ = false;
  std::string error_;
  std::thread worker_;
};

}  // namespace
std::unique_ptr<Renderer> makeRelay(std::unique_ptr<Renderer> to) { return std::make_unique<Relay>(std::move(to)); }

}  // namespace rocsu::gfx
