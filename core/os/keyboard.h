// The console's keyboard on the screen. The program asks for a text here (keyboard.cpp), and the app asks the user, with Android's own keyboard.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>

namespace rocsu {

class Keyboard {
 public:
  struct Ask { uint32_t number = 0; std::u16string text, hint; uint32_t most = 0; bool hidden = false; };  // number 0: nothing to type any more. text: what is there already. hidden: a password

  // --- the program's side
  uint32_t show(Ask a) { std::lock_guard hold(lock_); ask_ = std::move(a); ask_.number = ++last_; answered_ = 0; news_.notify_all(); return last_; }
  void hide() { std::lock_guard hold(lock_); if (!ask_.number) return; ask_ = {}; changes_++; news_.notify_all(); }
  bool answered(uint32_t number, std::u16string& text, bool& ok) { std::lock_guard hold(lock_); if (answered_ != number) return false; text = text_; ok = ok_; return true; }

  // --- the user's side, any thread
  // Waits until there is something else to show than the last time. `seen` is the caller's, and begins with 0.
  Ask next(uint64_t& seen) {
    std::unique_lock hold(lock_);
    news_.wait(hold, [&] { return seen != state(); });
    seen = state();
    return ask_;
  }
  void answer(uint32_t number, std::u16string text, bool ok) {  // ok: false, if the user does not want to type
    std::lock_guard hold(lock_);
    if (!number || ask_.number != number) return;  // the program does not want it any more
    text_ = std::move(text); ok_ = ok; answered_ = number;
  }

 private:
  uint64_t state() const { return uint64_t(last_) << 32 | changes_; }
  std::mutex lock_;
  std::condition_variable news_;
  Ask ask_;
  uint32_t last_ = 0, changes_ = 0, answered_ = 0;
  std::u16string text_;
  bool ok_ = false;
};

}  // namespace rocsu
