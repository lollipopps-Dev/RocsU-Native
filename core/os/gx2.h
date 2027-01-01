// What GX2 remembers between calls. The functions are in gx2.cpp; drawing is done by runtime/gfx, in a thread of its own.
// As on the console, the graphics chip works while the program goes on. A program that must know that something is done asks (GX2DrawDone, flips).
#pragma once
#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../../runtime/gfx/gpu.h"
#include "../../runtime/gfx/tiling.h"

namespace rocsu {

struct Graphics {
  Graphics(uint8_t* mem, gfx::Renderer& r) : gpu(mem, r), worker_([this] { work(); }) {}
  ~Graphics() { stop(); }
  // Lists are numbered from 1. They are carried out one after the other.
  uint64_t submit(std::vector<uint32_t>&& commands);  // returns its number
  bool done(uint64_t number) const { return done_.load(std::memory_order_acquire) >= number; }
  uint64_t submitted() const { return submitted_; }
  void waitForAll();       // the calling thread stands still until every list is done
  bool failed() const { return failed_; }
  std::string error();     // after failed()
  std::string stop();      // carries out what is left and ends the thread. Returns the error, or ""
  std::atomic<uint32_t> late{0};                    // for tests: milliseconds that every list takes longer
  gfx::Gpu gpu;
  std::vector<uint32_t> list;                       // commands that the graphics chip has not seen yet
  struct DisplayList { uint32_t at = 0, size = 0, used = 0; } display[3];  // for each core: commands go here instead
  uint32_t swapInterval = 1, swaps = 0, flips = 0;
  struct Flip { uint64_t at, list; };
  std::deque<Flip> pending;                         // when each requested picture becomes visible, and the list that must be done before
  // Pictures that the program reads and writes in plain rows (GX2AllocateTilingApertureEx): what the picture is, where the rows are, and how they were.
  struct Plain { bool used = false; gfx::Surface s; gfx::Level l; uint32_t at = 0, size = 0, pitch = 0, height = 0, image = 0, swizzle = 0, level = 0, layer = 0; std::vector<uint8_t> was; };
  std::array<Plain, 32> plain;
  std::map<uint32_t, uint64_t> waiting;             // threads that wait for a list (GX2DrawDone)
  std::map<uint32_t, uint32_t> flipWaiting;         // threads that wait until so many pictures were visible
  uint64_t lastFlip = 0;
  struct Event { uint32_t function = 0, with = 0; } events[5];  // what the program wants to be told: it is drawing, it has drawn, a new picture of the screen, a finished picture is shown, a list is full
  uint64_t nextBeat = 0;                            // when to tell about the screen
  uint32_t told[2] = {}, toldFlips = 0;             // how many it has heard of
  bool expects = false;                             // it will hear from the graphics chip
  // Questions "can this be seen?": in which order they were asked, and up to where GX2DrawDone promised the answers. We wait for a promised answer only
  // when the program wants it. So the program can go on with the next picture while the chip still draws.
  std::map<uint32_t, uint64_t> questions;
  uint64_t question = 0, promised = 0;
  std::atomic<bool> promises{false};
  bool strict = false;                              // some answers are read in a way that we do not see: then GX2DrawDone waits for them
  std::map<uint32_t, uint32_t> painted;             // where the chip may have drawn, and how many bytes
  std::atomic<uint64_t> asked{0};                              // the last list that asks for counted points
  uint64_t beat = 0;                                // when the screen began to count its pictures: it moves with a picture that comes too late
  uint64_t due = 0;                                 // when the last requested picture should have been visible
  uint32_t lateFlips = 0;
  std::map<uint32_t, uint32_t> lateSeen;            // for each thread that waits for the screen: lateFlips at that time

 private:
  void work();
  std::mutex lock_;
  std::condition_variable more_, less_;
  std::deque<std::vector<uint32_t>> lists_;
  bool stop_ = false;
  std::atomic<bool> failed_{false};
  std::string error_;
  uint64_t submitted_ = 0;
  std::atomic<uint64_t> done_{0};
  std::thread worker_;                              // the last one: everything else is there when it starts
};

}  // namespace rocsu
