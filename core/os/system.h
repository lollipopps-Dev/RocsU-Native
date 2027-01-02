// The Wii U's system, as far as a program can see it: threads on three processor cores, locks, timers, memory.
//
// There are two ways to run it. In turns: one host thread runs everything, and the three cores take turns. A turn ends at a system function, or after
// a fixed number of jumps back, so the same program takes the same steps every time (only real time differs), and a mistake can be repeated.
// At the same time (`atOnce`): each core has a host thread of its own. The program's code runs without any lock. Everything in this file, and every system
// function, belongs to the core that holds `kernel_`, so those never see each other's half-done work.
#pragma once
#include <array>
#include <condition_variable>
#include <mutex>
#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "../loader/rpx.h"
#include "../ppc/state.h"
#include "files.h"
#include "keyboard.h"
#include "pad.h"

namespace rocsu {

namespace gfx { class Renderer; }
struct Graphics;  // gx2.h
struct Sound;     // sound.h
struct Zip;       // zip.cpp
struct Offline;   // offline.cpp

struct Thread {
  State s{};
  uint32_t addr = 0;            // the program's own OSThread structure
  uint32_t entry = 0, arg1 = 0, arg2 = 0, result = 0;
  int priority = 16, suspended = 0, core = -1;  // core: where it runs right now, or -1. A low priority number goes first
  uint32_t cores = 7;           // bit n: may run on core n
  bool alone = false;           // OSDisableInterrupts: no other thread gets this core, unless this one waits
  bool cancelled = false;       // it must end at the next place where it looks for this
  bool detached = false, waiting = false, done = false, timedOut = false, settling = false;
  uint32_t waitsOn = 0;         // the address of the lock, event, ... it waits for
  const char* waitsFor = "";
  uint32_t errand = 0;          // somebody else does this work for it now, see System::besides
  uint64_t wakeAt = 0;          // or after this time. 0: never
  uint64_t order = 0;           // who became ready first
  uint64_t urgent = 0;          // it belongs to the sound: until this time, it goes on before the others get a turn
  uint32_t tls = 0;             // its own copy of the thread-local variables, if the program has any
  size_t number = 0;            // of its place in System::busy
  bool ready() const { return !waiting && !done && suspended == 0; }
};

constexpr uint32_t USER_NUMBER = 0x80000001;     // our one user
constexpr uint64_t TICKS_PER_SECOND = 62156250;  // a quarter of the bus clock

class System {
 public:
  struct Function {
    const char* name;
    void (*run)(System&, Thread&);
    bool stub = false;          // does less than on a console, on purpose. The log says so
    bool quick = false;         // touches nothing but its own thread and the memory that the program gives it, so it needs no lock. Or it calls later()
  };
  struct Library { const char* name; const Function* functions; };
  // Runs a thread until it reaches a system function or stops. Stop::Limit: long enough, now the others.
  using Runner = std::function<Stop(State&)>;

  System(const Rpx& program, uint8_t* mem, Runner run);
  ~System();
  void setRunner(Runner run) { run_ = std::move(run); }
  Files* files = nullptr;       // what /vol/content and /vol/save are
  gfx::Renderer* renderer = nullptr;  // makes the pictures. Without one, a program that draws stops at GX2Init
  Keyboard* keyboard = nullptr; // where the user types. Without it, every text that a program asks for is "RocsU"
  Pad* pad = nullptr;           // the user's hands. Without them, nobody touches the GamePad
  bool atOnce = false;          // the three cores run at the same time. Not with shuffle()
  bool skipDraws = false;       // leave out what we cannot draw yet, and write it down, instead of stopping
  bool doubts = false;          // for tests: the graphics check what they have kept
  std::function<void(const std::string&)> firstSkip;
  std::function<void(Graphics&)> graphicsStarted;
  // The program rests, and its clock stands still, until pause(false). Any thread may call this.
  void pause(bool on) { { std::lock_guard hold(restLock_); pause_ = on; } rest_.notify_all(); }
  bool paused() const { return pause_; }
  std::function<void(const int16_t*, uint32_t)> speaker;  // gets the finished sound for the TV: left and right, 48000 times in a second
  // For the log: how far the sound comes, since somebody set these to 0. Voices that started, the most at a time that play or wait for the end of a change,
  // how often the program was told that something is being changed, and the loudest sample in the sound data, after the voices' volume, and all together.
  struct SoundCounts { std::atomic<uint32_t> started, playing, waiting, busy, data, voices, mixed;
    // For every playing voice and piece of sound: all of them, those that repeat, with nothing but zeros in their data, with volume 0, and those whose place is before
    // the start that the program counts from. Then pieces in which something played but nothing could be heard, and the most of them in a row.
    std::atomic<uint32_t> voicePieces, repeating, zeros, noVolume, below, silent, silentInARow, limited; } soundCounts{};
  uint32_t silentNow = 0;                                 // so many silent pieces until now
  // For the log as well: slides of the volume that went too far, pieces of sound that began more than 3 ms late, and pieces left out.
  std::atomic<uint32_t> slidTooFar{0}, latePieces{0}, lostPieces{0};
  struct Busy { std::atomic<uint32_t> thread, core; std::atomic<int32_t> priority; std::atomic<uint64_t> ticks; } busy[32]{};  // the time of each thread, in Timing::ticks
  std::string slowCalls();                                // since the start: the functions that took more than 4 ms, because others may have waited for them
  std::string longestIn(bool tell);                       // since the last time: where the time in system functions went, if somebody wants to know. Always for the same thread
  std::string mostCalled(double pictures);                // since the last time: the functions that the program calls most
  std::atomic<uint32_t> loudest[2] = {};                  // of the TV and the GamePad since somebody set this to 0. The most is 32768
  std::function<std::string()> whileResting;  // called by the program's thread, several times a second, while the program rests
  void tellThreads() { tell_ = true; }  // writes down soon what every thread waits for. Any thread may call this
  std::string play();           // runs the program to its end. Returns an error text, or ""
  void showMessages(bool on) { messages_ = on; }  // the program's own messages can hold game text: not in a log by default
  void shuffle(uint32_t seed) { shuffle_ = seed; }  // for tests: another order of threads for every number. 0: always the same
  uint32_t chance(uint32_t n) { shuffle_ ^= shuffle_ << 13; shuffle_ ^= shuffle_ >> 17; shuffle_ ^= shuffle_ << 5; return shuffle_ % n; }
  // Stops the run, with success, when the program calls this function, like "gx2.GX2Init". It is a mistake to end before that.
  void until(const std::string& function, uint32_t mostSeconds) { until_ = function; mostSeconds_ = mostSeconds; }
  bool reached() const { return reached_; }
  uint64_t calls() const { return calls_; }
  double seconds() const { return double(now() - TICKS_PER_SECOND) / double(TICKS_PER_SECOND); }
  std::string trail() const;                   // the last calls to the system: names and addresses, for the log
  std::string used() const;                    // every system function that was called, and how often
  int exitCode() const { return exitCode_; }
  unsigned messageCount() const { return messageCount_; }
  const std::vector<std::string>& stubs() const { return stubs_; }
  std::function<void(const char*)> firstStub;                 // hears about each of them when it is used for the first time

  // --- for the system functions -----------------------------------------------------------------
  uint8_t* const mem;
  uint32_t r32(uint32_t a) const { return rd32(mem, a); }
  void w32(uint32_t a, uint32_t v) { wr32(mem, a, v); }
  // For quick functions, which run without the lock. quickly: this one does. later: it needs the lock after all, so it has changed nothing and will run again.
  bool quickly() const { return quickly_; }
  void later() { declined_ = true; }
  void aside(const std::function<void()>& work);  // for longer work of a system function that only needs the program's memory: the other cores go on
  // For work that can take longer than a picture: another thread of ours does it, and the program's other threads go on, also those on the same core. `t` waits for
  // it, if there is one. Then `then` runs, with the lock. Works with the same key are done one after the other.
  void besides(Thread* t, uint32_t key, std::function<void()> work, std::function<void()> then);
  std::string errands() const;  // for the log: how many, and how long
  // May a thread wait for this address? "No" is certain if the caller has changed what they wait for before, both with seq_cst.
  bool mayWait(uint32_t on) const { return waitingAt_[waitingAt(on)].load(std::memory_order_seq_cst); }
  void wakeOneQuickly(uint32_t on) { if (!quickly_) { wakeOne(on); return; } enter(); wakeOne(on); leave(); }
  void stopWaiting(Thread& t);
  void fail(const std::string& why) {
    const bool alone = !quickly_;  // or this core has no lock
    if (!alone) enter();
    if (error_.empty()) error_ = why;
    if (!alone) { news(); leave(); }
  }
  void exit(int code) { exited_ = true; exitCode_ = code; }
  bool range(uint32_t a, uint64_t size) { if (a + size <= 1ull << 32) return true; fail("a memory function got a size that is too large"); return false; }
  uint64_t graphicsTime() const;                   // when the graphics have something to tell, or 0
  std::array<uint32_t, 2> graphicsMemory{};        // functions of the program that give memory for pictures, and take it back
  void graphicsNews(bool all);                     // an error of the thread for graphics is our error. all: when it has done everything so far
  void touched(uint32_t address, uint64_t bytes);  // this memory has changed, and the graphics chip should see it. Quick functions may call this, too
  void tellTouched();                              // for the functions for graphics, before every command
  void message(const std::string& s);
  std::string text(uint32_t a, size_t most = 4096) const;

  uint64_t now() const;         // ticks since the console was switched on
  uint64_t since2000() const { return now() + startOfTime_; }

  // Waiting. After wait(), the thread sleeps until wake() on the same address, or a time. Then it either goes on after the
  // call (`again` false: whoever woke it has done the work), or makes the same call once more.
  void wait(Thread& t, uint32_t on, const char* what, bool again, uint64_t until = 0);
  Thread* wakeOne(uint32_t on, const std::function<bool(const Thread&)>& only = {});
  void wakeAll(uint32_t on);
  bool anyWaiting(uint32_t on) const;
  void yield(Thread& t) { t.order = ++order_; current_[t.core] = nullptr; news(); }

  Thread* find(uint32_t addr);
  Thread& create(uint32_t addr, uint32_t entry, uint32_t a, uint32_t b, uint32_t stackTop, uint32_t stackSize, int priority, uint32_t attributes);
  void resumed() { news(); }
  void settle(Thread& by, const Thread& t);  // waits until a thread that was suspended has really stopped on its core
  void finish(Thread& t);
  void show(Thread& t);         // writes a thread's state where the program can see it
  void call(Thread& t, uint32_t function, uint32_t a, uint32_t b, const char* then);  // then: one of our own functions

  struct Alarm { uint64_t at, period; uint32_t callback; };
  std::map<uint32_t, Alarm> alarms;
  void cancelCallbacks(uint32_t alarm);
  bool nextCallback();
  // Calls a function of the program soon, in the thread for such things.
  void callLater(uint32_t function, const std::array<uint32_t, 4>& with) { due_.push_back({function, 0, with}); if (callbacks_->waiting) nextCallback(); }

  uint32_t reserve(uint32_t size, uint32_t align = 16);  // memory of the system itself
  uint32_t data(const char* name) const;                 // where a variable of the system is, or 0 if the program does not use it
  uint32_t functionAddress(const std::string& module, const std::string& name);
  struct Handle {
    std::shared_ptr<OpenFile> file;       // or, for a folder: (shared, because one thread can close what another is reading)
    std::vector<FolderEntry> entries;
    uint64_t at = 0;
    bool canRead = false, canWrite = false, append = false;
  };
  std::map<uint32_t, Handle> handles;
  uint32_t lastHandle = 0;
  FileError lastFileError = FileError::None;
  std::string folder = "/";                              // where paths without a first "/" start
  std::vector<std::string> libraries;                    // opened while running

  // The smaller libraries (libraries.cpp)
  struct ProcUiCall { uint32_t when, function, value; int32_t priority; };
  std::vector<ProcUiCall> procUiCalls;
  struct Chain { std::deque<std::pair<uint32_t, uint32_t>> left; uint32_t back = 0; };
  std::map<uint32_t, Chain> chains;                      // for each thread: functions of the program that still have to run
  uint64_t nextTemporary = 1;                            // the number of the next folder for temporary files
  std::array<std::array<uint8_t, 32>, 3> lockedCache{};  // for each core, in blocks of 512 bytes: 0 free, 1 used, 2 the last block of a piece
  bool procUi = false, saveReady = false, remotes = false;
  bool dims = true;            // the program wants the screen to get darker after a while
  uint32_t onErrors[16] = {};  // the functions that it wants to be called after an error, by kind
  uint32_t savePath = 0, twoPaths = 0;
  uint32_t reserveOnce(uint32_t& at, uint32_t size) { return at ? at : at = reserve(size); }
  uint64_t nextPad = 0;
  struct Typing {  // the keyboard on the screen (keyboard.cpp)
    bool active = false, hidden = false, okAllowed = true;
    uint32_t number = 0;                                 // of the question that the user has not answered yet
    bool waits = false, decided = false, ok = false;     // the answer: not told yet, told, and which button
    uint64_t until = 0;
    std::u16string text, hint;
    uint32_t most = 0, receiver = 0, buffer = 0, bufferSize = 0, string = 0, change = 0, fontWork = 0, wordWork = 0;
    int32_t mostForReceiver = -1;
  } typing;
  uint32_t lastButtons = 0;     // what the program saw at its last look
  struct Mic { bool ready = false, open = false; uint32_t samples = 0, size = 0, read = 0, write = 0, state[9] = {}, random = 1; float low = 0; uint64_t since = 0; } mic;
  std::shared_ptr<Graphics> gx2;                         // after GX2Init
  std::shared_ptr<Sound> sound;                          // after AXInit
  std::shared_ptr<Zip> zip;                              // data that is being unpacked
  std::shared_ptr<Offline> offline;                      // the network that is not there
  uint32_t font = 0;                                     // where the font is
  bool homeSign = false;        // the "no HOME menu" sign is on
  std::set<std::string> lookedUp;  // functions that the program asked for while running, and that we do not have
  uint32_t effectMemory[2] = {};                         // the program's functions that give effects their memory

  uint32_t baseHeap[3] = {};                             // MEM1, MEM2, foreground
  std::array<bool, 100> streamUsed{true, true, true};    // the locks for input, output and errors are always there
  uint32_t streamLocks = 0, streamMutexes = 0, systemInfo = 0;
  Thread& main() { return *threads_[0]; }
  uint32_t entry() const { return program_.entry; }

 private:
  void prepareMemory();
  Thread* pick(int core);
  void timers();
  std::string threadList() const;
  std::string place(const Thread& t) const;  // where it is, and what a loop without system calls keeps reading. Only addresses
  std::string turn(Thread& t);
  std::string takeTurns();
  std::string runAtOnce();
  void runCore(int core);
  uint64_t nextTime() const;    // when something happens by itself, or 0
  void enter();                 // takes the lock
  void leave();                 // gives it back, and wakes up the cores that have nothing to do, if there is news for them
  void sleep(int core, uint64_t until);  // until there is news, or until that time. 0: only news
  // Something has changed that can make another thread the right one to run.
  void news() { for (bool& over : turnOver_) over = true; news_.fetch_add(1, std::memory_order_release); tellOthers_ = true; }

  const Rpx& program_;
  Runner run_;
  std::vector<Import> imports_;                // the program's, and the ones we added
  std::vector<const Function*> functions_;     // what each of them runs, or null
  std::vector<bool> told_;
  std::vector<std::string> stubs_;
  std::vector<std::unique_ptr<Thread>> threads_;
  Thread* current_[3] = {};
  Thread* callbacks_ = nullptr;                // our own thread that runs the program's timer functions
  struct Callback { uint32_t function, alarm; std::array<uint32_t, 4> with{}; };  // no alarm: then these are its arguments
  std::deque<Callback> due_;
  uint64_t order_ = 0;
  bool turnOver_[3] = {}, exited_ = false, messages_ = false;
  static inline thread_local bool quickly_ = false, declined_ = false;
  std::atomic<uint32_t> waitingAt_[1024] = {};  // how many threads wait for something at such an address. Changed with the lock, read without it
  static size_t waitingAt(uint32_t address) { return (address >> 2 ^ address >> 12) & 1023; }
  std::mutex kernel_;
  std::mutex touchLock_;                       // only for touches_, and never for longer than a moment
  std::vector<std::pair<uint32_t, uint32_t>> touches_;  // where, and how many bytes
  std::atomic<size_t> touchCount_{0};
  std::condition_variable wakeUp_;
  std::atomic<uint32_t> news_{0};
  bool tellOthers_ = false, asleep_[3] = {};
  int waiting_ = 0;                            // so many cores need wakeUp_
  uint64_t sleepsUntil_[3] = {};
  int exitCode_ = 0;
  uint32_t shuffle_ = 0;
  std::atomic<uint64_t> calls_{0}, steps_{0};
  static constexpr size_t TRAIL = 48;
  struct Step { std::atomic<uint32_t> function{0}, from{0}, thread{0}, times{0}; };  // also read by the thread that watches for a freeze
  Step trail_[TRAIL];
  static constexpr size_t COUNTED = 4096;
  struct Slow { uint32_t times = 0; uint64_t longest = 0; };
  std::map<size_t, Slow> slow_;
  std::mutex slowLock_;
  std::atomic<uint32_t> recent_[COUNTED] = {}; // calls since the last mostCalled()
  std::atomic<const Function*> quick_[COUNTED] = {};  // those of functions_ that are quick
  std::atomic<uint64_t> spentIn_[COUNTED] = {};   // Timing::ticks in each function, but not in quick calls
  std::atomic<uint32_t> lockedCalls_[COUNTED] = {};
  std::vector<std::pair<uint64_t, uint32_t>> before_ = std::vector<std::pair<uint64_t, uint32_t>>(COUNTED);  // both, when longestIn() looked last
  std::atomic<uint64_t> quickCalls_[COUNTED] = {};
  void runQuick(Thread& t, Stop& r, uint32_t seen);
  Thread* running_ = nullptr;
  std::vector<uint64_t> count_;                // calls of each function
  std::string until_;
  uint32_t mostSeconds_ = 0;
  bool reached_ = false;
  unsigned messageCount_ = 0;
  std::string error_;
  std::atomic<bool> tell_{false};
  struct Errand { uint32_t number, key; Thread* thread; std::function<void()> work, then; };
  std::deque<Errand> errands_;
  std::vector<uint32_t> errandKeys_;           // that somebody is working on
  std::vector<std::thread> helpers_;
  std::mutex errandLock_;
  std::condition_variable errandNews_;
  bool errandsEnd_ = false;
  uint32_t lastErrand_ = 0;
  int openErrands_ = 0;                        // with the kernel's lock
  std::atomic<uint32_t> errandsDone_{0}, longestErrand_{0};  // microseconds
  void runErrands();
  uint32_t reserved_ = SYSTEM_AREA;
  std::vector<uint32_t> freeTls_;  // thread-local variables of threads that have ended
  uint64_t startOfTime_ = 0;
  std::chrono::steady_clock::time_point start_;
  std::atomic<bool> pause_{false};
  std::atomic<uint64_t> rested_{0};  // nanoseconds
  std::mutex restLock_;
  std::condition_variable rest_;
  void rest();

  static constexpr uint32_t SYSTEM_AREA = 0x01800000, SYSTEM_END = 0x02000000;  // below the program, free on a console too
};

inline uint64_t ticksFromNs(uint64_t ns) { return ns / 1000000000 * TICKS_PER_SECOND + ns % 1000000000 * TICKS_PER_SECOND / 1000000000; }

// Does a function or variable exist here?
bool systemHas(const Import& i);

// The lists, by subject. Each ends with an empty name.
extern const System::Function THREAD_FUNCTIONS[], LOCK_FUNCTIONS[], MEMORY_FUNCTIONS[], FILE_FUNCTIONS[], RUNTIME_FUNCTIONS[], GX2_FUNCTIONS[], SOUND_FUNCTIONS[], EFFECT_FUNCTIONS[], SOUND_HELPERS[], GRAPHICS_HELPERS[],
  ZIP_FUNCTIONS[], KEYBOARD_FUNCTIONS[], NN_ACT[], NN_AC[], NN_FP[], NN_OLV[], NN_BOSS[], NN_NDM[], NSYSNET[], CURL[];
extern const System::Library LIBRARIES[];

// What a handler reads and answers.
inline uint32_t arg(const Thread& t, int n) { return t.s.gpr[3 + n]; }
inline uint64_t arg64(const Thread& t, int n) { return uint64_t(t.s.gpr[3 + n]) << 32 | t.s.gpr[4 + n]; }  // n: 0, 2, 4, 6
inline uint32_t onStack(const System& o, const Thread& t, int n) { return o.r32(t.s.gpr[1] + 8 + 4 * uint32_t(n)); }  // after the first eight
inline void answer(Thread& t, uint32_t v) { t.s.gpr[3] = v; }
inline void answer64(Thread& t, uint64_t v) { t.s.gpr[3] = uint32_t(v >> 32); t.s.gpr[4] = uint32_t(v); }

// memory.cpp
void createBaseHeaps(System& o, uint32_t firstFree);
uint32_t expAlloc(System& o, uint32_t heap, uint32_t size, int32_t align);
void expFree(System& o, uint32_t heap, uint32_t block);
// locks.cpp
void initMutex(System& o, uint32_t m, uint32_t name);
void lockMutex(System& o, Thread& t, uint32_t m);
void tryMutex(System& o, Thread& t, uint32_t m);  // answers 1 or 0
void unlockMutex(System& o, Thread& t, uint32_t m);
// filesystem.cpp
void renameFile(System& o, Thread& t, uint32_t from, uint32_t to, uint32_t handled);
// text.cpp: printf, with the program's own arguments
std::string format(System& o, const Thread& t, uint32_t text, int firstArg);
std::string formatList(System& o, uint32_t text, uint32_t list);

}  // namespace rocsu
