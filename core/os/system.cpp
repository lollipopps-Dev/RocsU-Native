#include "system.h"
#include "sound.h"
#include <algorithm>
#include <cstring>
#include <utility>
#include <ctime>
#include <thread>
#include "../ppc/decode.h"
#include "../timing.h"
#include "../ppc/interpreter.h"

namespace rocsu {

static const System::Function* findFunction(const Import& i) {
  if (i.isData) return nullptr;
  for (const System::Library* l = LIBRARIES; l->name; l++)
    if (i.module == l->name) for (const System::Function* f = l->functions; f->name; f++) if (i.name == f->name) return f;
  return nullptr;
}
// Variables. All start as zero, except the ones that prepareMemory() fills in.
static const char* const VARIABLES[] = {"MEMAllocFromDefaultHeap", "MEMAllocFromDefaultHeapEx", "MEMFreeToDefaultHeap", "_iob", "__gh_FOPEN_MAX",
                                        "__atexit_cleanup", "__stdio_cleanup", "environ", "__cpp_exception_init_ptr", "__cpp_exception_cleanup_ptr"};
bool systemHas(const Import& i) {
  if (!i.isData) return i.name.rfind("rocsu", 0) != 0 && findFunction(i);
  if (i.module != "coreinit") return false;
  for (const char* v : VARIABLES) if (i.name == v) return true;
  return false;
}

System::System(const Rpx& program, uint8_t* m, Runner run) : mem(m), program_(program), run_(std::move(run)), imports_(program.imports), start_(std::chrono::steady_clock::now()) {
  for (const Import& i : imports_) { functions_.push_back(findFunction(i)); if (const Function* f = functions_.back(); f && f->quick && functions_.size() <= COUNTED) quick_[functions_.size() - 1] = f; }
  const time_t utc = time(nullptr);
  struct tm local{};
  localtime_r(&utc, &local);
  const int64_t local1970 = int64_t(utc) + local.tm_gmtoff;  // the console's clock shows local time
  startOfTime_ = uint64_t(std::max<int64_t>(0, local1970 - 946684800)) * TICKS_PER_SECOND;  // the console counts from the year 2000
}

uint64_t System::now() const {
  return TICKS_PER_SECOND + ticksFromNs(uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start_).count()) - rested_);
}
void System::rest() {
  const Doing doing(Work::Idle);
  const auto since = std::chrono::steady_clock::now();
  graphicsNews(true);  // from here on, only this thread uses the graphics
  while (pause_ && error_.empty()) {
    if (whileResting) if (std::string e = whileResting(); !e.empty()) return fail(e);
    std::unique_lock hold(restLock_);
    rest_.wait_for(hold, std::chrono::milliseconds(50), [this] { return !pause_; });
  }
  rested_ += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - since).count());
}
void System::message(const std::string& s) {
  messageCount_++;
  if (messages_) { fwrite(s.data(), 1, s.size(), stdout); fflush(stdout); }
}
std::string System::text(uint32_t a, size_t most) const {
  std::string s;
  for (uint64_t p = a; a && p < 1ull << 32 && s.size() < most && mem[p]; p++) s += char(mem[p]);
  return s;
}
uint32_t System::reserve(uint32_t size, uint32_t align) {
  const uint32_t a = (reserved_ + align - 1) & ~(align - 1);
  if (size > SYSTEM_END - a) { fail("the system's own memory is full"); return SYSTEM_AREA; }
  reserved_ = a + size;
  return a;
}
uint32_t System::data(const char* name) const {
  for (const Import& i : imports_) if (i.isData && i.module == "coreinit" && i.name == name) return i.addr;
  return 0;
}
uint32_t System::functionAddress(const std::string& module, const std::string& name) {
  for (const Import& i : imports_) if (!i.isData && i.module == module && i.name == name) return i.addr;
  Import i;
  i.module = module;
  i.name = name;
  i.addr = IMPORT_BASE + uint32_t(imports_.size()) * IMPORT_STEP;
  if (i.addr >= IMPORT_DATA_BASE) { fail("too many system functions"); return IMPORT_BASE; }
  functions_.push_back(findFunction(i));
  imports_.push_back(i);
  return i.addr;
}

void System::prepareMemory() {
  uint32_t end = 0x10000000;
  for (const Section& s : program_.sections)
    if ((s.flags & SHF_ALLOC) && s.addr >= 0x10000000 && s.addr < 0x50000000) end = std::max(end, s.addr + s.size);
  createBaseHeaps(*this, end);
  auto pointer = [&](const char* variable, const char* function) { if (uint32_t a = data(variable)) w32(a, functionAddress("coreinit", function)); };
  pointer("MEMAllocFromDefaultHeap", "rocsuDefaultAlloc");
  pointer("MEMAllocFromDefaultHeapEx", "rocsuDefaultAllocEx");
  pointer("MEMFreeToDefaultHeap", "rocsuDefaultFree");
  constexpr uint32_t STREAMS = 100;
  if (uint32_t a = data("_iob")) { w32(a + 12, 1); w32(a + 28, 2 | 1 << 18); w32(a + 44, 2 | 2 << 18); }  // in, out, errors
  if (uint32_t a = data("__gh_FOPEN_MAX")) wr16(mem, a, STREAMS);
  streamLocks = reserve(4 * STREAMS);
  streamMutexes = reserve(0x2C * (STREAMS + 1));  // the last one is for the whole library
  for (uint32_t k = 0; k <= STREAMS; k++) { if (k < STREAMS) w32(streamLocks + 4 * k, k); initMutex(*this, streamMutexes + 0x2C * k, 0); }
  systemInfo = reserve(0x20);
  w32(systemInfo, 248625000);        // bus clock
  w32(systemInfo + 4, 1243125000);   // core clock
  wr64(mem, systemInfo + 8, startOfTime_);
  w32(systemInfo + 16, 512 << 10); w32(systemInfo + 20, 2 << 20); w32(systemInfo + 24, 512 << 10);  // the cores' caches
  w32(systemInfo + 28, 5);
}

// --- threads ---------------------------------------------------------------------------------------

Thread* System::find(uint32_t addr) { for (auto& t : threads_) if (t->addr == addr) return t.get(); return nullptr; }

Thread& System::create(uint32_t addr, uint32_t entry, uint32_t a, uint32_t b, uint32_t stackTop, uint32_t stackSize, int priority, uint32_t attributes) {
  Thread* t = find(addr);  // the same structure may be used again for a new thread
  if (!t) threads_.push_back(std::make_unique<Thread>()), t = threads_.back().get();
  for (Thread*& c : current_) if (c == t) c = nullptr;
  if (t->tls) freeTls_.push_back(t->tls);
  *t = Thread{};
  State& s = t->s;
  s.mem = mem;
  s.clock = [](const void* o) { return static_cast<const System*>(o)->now(); };
  s.clockOwner = this;
  // As at the start of every thread on the console: number formats 2 to 5 are bytes and halves, tiny numbers count as zero.
  s.gqr[2] = 0x00040004; s.gqr[3] = 0x00050005; s.gqr[4] = 0x00060006; s.gqr[5] = 0x00070007;
  s.fpscr = 4;
  s.gpr[1] = (stackTop & ~15u) - 16;
  s.gpr[2] = program_.smallData2;
  s.gpr[13] = program_.smallData;
  s.pc = functionAddress("coreinit", "rocsuThreadStart");
  t->addr = addr;
  t->entry = entry; t->arg1 = a; t->arg2 = b;
  t->priority = priority;
  t->cores = attributes & 7 ? attributes & 7 : 7;
  t->detached = attributes & 8;
  t->order = ++order_;
  if (program_.tlsSize) {  // it gets them here and not when it first asks, so that asking needs no lock
    if (freeTls_.empty()) t->tls = reserve(program_.tlsSize, program_.tlsAlign);
    else t->tls = freeTls_.back(), freeTls_.pop_back();
    memcpy(mem + t->tls, mem + program_.tlsStart, program_.tlsSize);
  }
  for (size_t k = 0; k < threads_.size(); k++) if (threads_[k].get() == t) t->number = k;
  memset(mem + addr, 0, 0x6A0);
  w32(addr, 0x4F53436F); w32(addr + 4, 0x6E747874);  // "OSContxt"
  w32(addr + 0x320, 0x74487244);                     // "tHrD"
  wr8(mem, addr + 0x325, attributes);
  wr16(mem, addr + 0x326, uint32_t(threads_.size()));
  w32(addr + 0x394, stackTop); w32(addr + 0x398, stackTop - stackSize); w32(addr + 0x39C, entry);
  if (stackSize >= 64) { w32(s.gpr[1], 0); w32(stackTop - stackSize, 0xDEADBABE); }  // the mark at the end of a stack
  show(*t);
  return *t;
}
void System::show(Thread& t) {
  wr8(mem, t.addr + 0x324, t.done ? 8 : t.waiting ? 4 : t.core >= 0 ? 2 : 1);
  w32(t.addr + 0x328, uint32_t(t.suspended));
  w32(t.addr + 0x32C, uint32_t(t.priority));
  w32(t.addr + 0x330, uint32_t(t.priority));
}
void System::finish(Thread& t) {
  t.done = true;
  if (t.tls) { freeTls_.push_back(t.tls); t.tls = 0; }
  w32(t.addr + 0x334, t.result);
  show(t);
  wakeAll(t.addr + 0x368);
  news();
}

void System::wait(Thread& t, uint32_t on, const char* what, bool again, uint64_t until) {
  stopWaiting(t);
  if (on) waitingAt_[waitingAt(on)].fetch_add(1, std::memory_order_seq_cst);
  t.waiting = true;
  t.timedOut = false;
  t.waitsOn = on;
  t.waitsFor = what;
  t.wakeAt = until;
  t.order = ++order_;
  t.urgent = 0;
  if (!again) t.s.pc = t.s.lr;
  show(t);
}
void System::stopWaiting(Thread& t) {
  if (t.waitsOn) waitingAt_[waitingAt(t.waitsOn)].fetch_sub(1, std::memory_order_seq_cst);
  if (!t.waiting) return;
  t.waiting = false; t.wakeAt = 0; t.waitsOn = 0;
  show(t);
}
Thread* System::wakeOne(uint32_t on, const std::function<bool(const Thread&)>& only) {
  if (!on || !mayWait(on)) return nullptr;
  Thread* best = nullptr;
  for (auto& t : threads_)
    if (t->waiting && t->waitsOn == on && (!only || only(*t)) && (!best || t->priority < best->priority || (t->priority == best->priority && t->order < best->order))) best = t.get();
  if (!best) return nullptr;
  stopWaiting(*best);
  best->order = ++order_;
  // On a console the sound has a core that is free in time. Here the cores take turns, so what the sound wakes up must not wait for the rest of the game.
  if (!atOnce && sound && running_ && (running_->addr == sound->thread || running_->urgent)) best->urgent = now() + TICKS_PER_SECOND / 500;
  show(*best);
  news();
  return best;
}
void System::wakeAll(uint32_t on) { while (wakeOne(on)) {} }
bool System::anyWaiting(uint32_t on) const { if (mayWait(on)) for (auto& t : threads_) if (t->waiting && t->waitsOn == on) return true; return false; }

void System::call(Thread& t, uint32_t function, uint32_t a, uint32_t b, const char* then) {
  t.s.gpr[3] = a; t.s.gpr[4] = b;
  t.s.lr = functionAddress("coreinit", then);
  t.s.pc = function;
}

// --- timers ----------------------------------------------------------------------------------------

void System::timers() {
  graphicsNews(false);
  const uint64_t time = now();
  for (auto& t : threads_)
    if (t->waiting && t->wakeAt && t->wakeAt <= time) { stopWaiting(*t); t->order = ++order_; t->timedOut = true; show(*t); news(); }
  while (true) {  // the earliest first, so they run in the right order
    auto next = alarms.end();
    for (auto a = alarms.begin(); a != alarms.end(); ++a) if (a->second.at <= time && (next == alarms.end() || a->second.at < next->second.at)) next = a;
    if (next == alarms.end()) break;
    due_.push_back({next->second.callback, next->first});
    if (next->second.period) next->second.at += std::max<uint64_t>(1, (time - next->second.at) / next->second.period + 1) * next->second.period;
    else { w32(next->first + 0x3C, 0); alarms.erase(next); }
  }
  if (callbacks_->waiting && !due_.empty()) nextCallback();
}
bool System::nextCallback() {
  while (!due_.empty()) {
    const Callback c = due_.front();
    due_.pop_front();
    if (!c.function) continue;
    stopWaiting(*callbacks_);
    call(*callbacks_, c.function, c.alarm ? c.alarm : c.with[0], c.alarm ? callbacks_->addr : c.with[1], "rocsuCallbackDone");
    if (!c.alarm) callbacks_->s.gpr[5] = c.with[2], callbacks_->s.gpr[6] = c.with[3];
    news();
    return true;
  }
  return false;
}
void System::cancelCallbacks(uint32_t alarm) { due_.erase(std::remove_if(due_.begin(), due_.end(), [&](const Callback& c) { return c.alarm == alarm; }), due_.end()); }

// --- taking turns ----------------------------------------------------------------------------------

Thread* System::pick(int core) {
  Thread* now = current_[core];
  if (now && !(now->ready() && (now->cores >> core & 1))) { now->core = -1; now = current_[core] = nullptr; }
  if (now && now->alone) return now;
  Thread* best = now;
  for (auto& t : threads_) {
    if (!t->ready() || !(t->cores >> core & 1) || (t->core >= 0 && t.get() != now)) continue;
    if (!best || t->priority < best->priority || (best != now && t->priority == best->priority && t->order < best->order)) best = t.get();
  }
  if (best != now) {
    if (now) { now->core = -1; now->s.reserveValid = 0; news(); }  // another core may take it
    if (best) { best->core = core; best->s.coreId = uint32_t(core); }
    current_[core] = best;
    if (best) show(*best);
  }
  return best;
}

// Goes on with the program as long as it only calls quick functions, and there is no news.
void System::runQuick(Thread& t, Stop& r, uint32_t seen) {
  for (int k = 0; k < 64 && (r == Stop::None || r == Stop::Jump) && news_.load(std::memory_order_relaxed) == seen; k++) {
    const uint32_t at = t.s.pc - IMPORT_BASE, n = at / IMPORT_STEP;
    const Function* f = n < COUNTED && at % IMPORT_STEP == 0 ? quick_[n].load(std::memory_order_relaxed) : nullptr;
    if (!f || !until_.empty()) return;
    quickly_ = true;
    f->run(*this, t);
    quickly_ = false;
    if (std::exchange(declined_, false)) return;
    t.s.pc = t.s.lr;
    calls_.fetch_add(1, std::memory_order_relaxed);
    recent_[n].fetch_add(1, std::memory_order_relaxed);
    quickCalls_[n].fetch_add(1, std::memory_order_relaxed);
    // A function can end with a jump to a quick one. Then it returns to whoever called the function, and for the first function of a thread or a callback, that is the system.
    if (t.s.pc >= IMPORT_BASE && t.s.pc < IMPORT_END) { r = Stop::None; continue; }
    r = run_(t.s);
  }
}

std::string System::turn(Thread& t) {
  const int core = t.core;
  turnOver_[core] = false;
  running_ = &t;
  struct Clock {
    Busy& b; const uint64_t from = Timing::ticks();
    ~Clock() { b.ticks.fetch_add(Timing::ticks() - from, std::memory_order_relaxed); }
  } clock{busy[t.number % std::size(busy)]};
  clock.b.thread.store(t.addr, std::memory_order_relaxed); clock.b.core.store(uint32_t(t.core), std::memory_order_relaxed); clock.b.priority.store(t.priority, std::memory_order_relaxed);
  const int most = shuffle_ ? 1 + int(chance(8)) : 64;
  t.s.reserveValid = 0;  // others ran in between
  for (int calls = 0; calls < most && !turnOver_[core] && t.ready() && error_.empty() && !exited_; calls++) {
    if (t.s.pc < IMPORT_BASE || t.s.pc >= IMPORT_END) {
      const bool alone = !atOnce || shuffle_;
      const uint32_t seen = news_;
      if (!alone) leave();
      Timing::change(Work::Game);
      Stop r = run_(t.s);
      if (!alone) runQuick(t, r, seen);
      Timing::change(Work::System);
      if (!alone) enter();
      if (r == Stop::Limit) return "";
      if (r != Stop::None && r != Stop::Jump) {
        char b[128];
        const uint32_t w = r32(t.s.pc);  // only its kind goes in the log, not the whole word
        snprintf(b, sizeof b, "stopped (reason %u) at %08X, instruction kind %u/%u", uint32_t(r), t.s.pc, w >> 26, w >> 1 & 1023);
        return b;
      }
      continue;
    }
    const size_t n = (t.s.pc - IMPORT_BASE) / IMPORT_STEP;
    if (n >= imports_.size() || (t.s.pc - IMPORT_BASE) % IMPORT_STEP) return "jump to a system function that is not there";
    const uint32_t from = t.s.lr;
    const uint64_t steps = steps_;
    Step& last = trail_[(steps + TRAIL - 1) % TRAIL];
    if (steps && last.function == n && last.from == from && last.thread == t.addr) last.times++;
    else {
      Step& step = trail_[steps % TRAIL];
      step.function = uint32_t(n); step.from = from; step.thread = t.addr; step.times = 1;
      steps_ = steps + 1;
    }
    calls_.fetch_add(1);
    if (count_.size() <= n) count_.resize(imports_.size());
    count_[n]++;
    if (n < COUNTED) recent_[n].fetch_add(1, std::memory_order_relaxed);
    if (!until_.empty() && until_ == imports_[n].module + "." + imports_[n].name) { reached_ = exited_ = true; return ""; }
    const Function* f = functions_[n];
    if (!f) return "this game cannot run yet: the system function " + imports_[n].module + "." + imports_[n].name + " is missing";
    if (f->stub) {
      if (told_.size() <= n) told_.resize(n + 1);
      if (!told_[n]) { told_[n] = true; stubs_.push_back(f->name); if (firstStub) firstStub(f->name); }
    }
    const uint32_t pc = t.s.pc;
    const uint64_t began = Timing::ticks();
    f->run(*this, t);
    const uint64_t took = Timing::ticks() - began;
    if (n < COUNTED) { spentIn_[n].fetch_add(took, std::memory_order_relaxed); lockedCalls_[n].fetch_add(1, std::memory_order_relaxed); }
    if (Timing::milliseconds(took) > 4) { std::lock_guard hold(slowLock_); Slow& s = slow_[n]; s.times++; s.longest = std::max(s.longest, took); }
    if (t.s.pc == pc && !t.waiting && !t.done) t.s.pc = t.s.lr;  // a handler that waits or jumps has set it already
  }
  return error_;
}

std::string System::trail() const {
  std::string s = "the last calls to the system, the newest at the end:";
  const uint64_t end = steps_;
  for (uint64_t k = end > TRAIL ? end - TRAIL : 0; k < end; k++) {
    const Step& x = trail_[k % TRAIL];
    char b[64];
    snprintf(b, sizeof b, ", called from %08X, thread %08X", x.from.load(), x.thread.load());
    s += "\n  " + imports_[x.function].name + b;
    if (x.times > 1) s += ", " + std::to_string(x.times) + " times";
  }
  return s;
}
std::string System::slowCalls() {
  std::vector<std::pair<Slow, size_t>> all;
  { std::lock_guard hold(slowLock_); for (const auto& [n, s] : slow_) all.push_back({s, n}); }  // not the lock of the system functions: a paused program keeps that
  std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first.longest > b.first.longest; });
  std::string text;
  for (size_t k = 0; k < std::min<size_t>(6, all.size()); k++) {
    char b[48];
    snprintf(b, sizeof b, " %ux, longest %.0f ms", all[k].first.times, Timing::milliseconds(all[k].first.longest));
    text += (k ? "; " : "") + imports_[all[k].second].name + b;
  }
  return text.empty() ? "none" : text;
}
std::string System::longestIn(bool tell) {
  struct One { double ms; uint32_t calls; size_t n; };
  std::vector<One> all;
  const size_t end = std::min(COUNTED, std::min(imports_.size(), before_.size()));
  for (size_t n = 0; n < end; n++) {
    const uint64_t spent = spentIn_[n].load(std::memory_order_relaxed);
    const uint32_t calls = lockedCalls_[n].load(std::memory_order_relaxed);
    if (tell && calls != before_[n].second) if (const double ms = Timing::milliseconds(spent - before_[n].first); ms >= 2) all.push_back({ms, calls - before_[n].second, n});
    before_[n] = {spent, calls};
  }
  std::sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.ms > b.ms; });
  std::string s;
  for (size_t k = 0; k < std::min<size_t>(4, all.size()); k++) {
    char b[48];
    snprintf(b, sizeof b, " %.0f ms in %u calls", all[k].ms, all[k].calls);
    s += (k ? ", " : "; system functions: ") + imports_[all[k].n].name + b;
  }
  return s;
}
std::string System::mostCalled(double pictures) {
  std::vector<std::pair<uint32_t, size_t>> all;
  for (size_t n = 0; n < std::min(COUNTED, imports_.size()); n++) if (const uint32_t c = recent_[n].exchange(0)) all.push_back({c, n});
  std::sort(all.rbegin(), all.rend());
  std::string s;
  for (size_t k = 0; k < std::min<size_t>(8, all.size()); k++) s += (k ? ", " : "") + imports_[all[k].second].name + " " + std::to_string(uint32_t(all[k].first / pictures + 0.5));
  return s;
}
std::string System::used() const {
  std::map<std::string, uint64_t> names;
  for (size_t n = 0; n < imports_.size(); n++) {
    const uint64_t times = (n < count_.size() ? count_[n] : 0) + (n < COUNTED ? quickCalls_[n].load() : 0);
    if (times && imports_[n].name.rfind("rocsu", 0) != 0) names[imports_[n].module + "." + imports_[n].name] += times;
  }
  std::string s = "system functions called: " + std::to_string(names.size());
  for (auto& [name, times] : names) s += "\n  " + name + " x" + std::to_string(times);
  return s;
}
std::string System::place(const Thread& t) const {
  char b[64];
  const auto inCode = [&](uint32_t a) { for (const Section& c : program_.sections) if ((c.flags & SHF_EXEC) && a - c.addr < c.size) return true; return false; };
  std::string s;
  const uint32_t n = (t.s.pc - IMPORT_BASE) / IMPORT_STEP;
  if (t.s.pc >= IMPORT_BASE && n < imports_.size()) s = ", in " + imports_[n].name;
  else { snprintf(b, sizeof b, ", at %08X", t.s.pc); s = b; }
  uint32_t top = t.s.gpr[1];  // the way there: every function leaves a chain on the stack
  for (int k = 0; k < 6; k++) {
    const uint32_t next = r32(top & ~3u);
    if (next <= top || next - top > 1 << 20 || !inCode(r32((next & ~3u) + 4))) break;
    snprintf(b, sizeof b, "%s%08X", k ? " " : ", called from ", r32((next & ~3u) + 4)); s += b;
    top = next;
  }
  if (!t.ready() || !inCode(t.s.pc)) return s;
  State copy = t.s;  // go on for a moment, without changing anything
  std::set<uint32_t> reads;
  for (int k = 0; k < 200 && inCode(copy.pc); k++) {
    const Insn i{r32(copy.pc)};
    const Op op = decode(i.w);
    const Kind kind = info(op).kind;
    if (op == Op::Unknown || op == Op::SC || op == Op::STWCX_RC || op == Op::DCBZ || kind == Kind::STORE || kind == Kind::FSTORE || kind == Kind::PSQ) return s;  // more than waiting
    if (kind == Kind::LOAD) reads.insert((i.a() ? copy.gpr[i.a()] : 0) + (strchr(info(op).regs, 'B') ? copy.gpr[i.b()] : uint32_t(i.simm())));
    if (step(copy, i.w) != Stop::None) return s;
  }
  if (!inCode(copy.pc) || reads.empty() || reads.size() > 8) return s;
  s += ", in a loop that reads";
  for (uint32_t a : reads) { snprintf(b, sizeof b, " %08X", a); s += b; }
  return s;
}
std::string System::threadList() const {
  std::string s;
  for (auto& t : threads_) {
    if (t->done || t.get() == callbacks_) continue;
    char b[160];
    snprintf(b, sizeof b, "\n  thread %08X, priority %d: %s", t->addr, t->priority, t->waiting ? t->waitsFor : t->suspended ? "suspended" : "ready to run");
    s += b;
    if (t->waitsOn) { snprintf(b, sizeof b, " %08X", t->waitsOn); s += b; }
    s += place(*t);
  }
  return s;
}

std::string System::play() {
  for (const Reloc& r : program_.relocs)  // a variable cannot stop the program when it is used, so look now
    for (const Import& i : program_.imports) if (i.isData && r.target == i.addr && !systemHas(i)) return "this game cannot run yet: the system variable " + i.module + "." + i.name + " is missing";
  prepareMemory();
  const uint32_t size = std::min(0x400000u, std::max(0x100000u, (program_.stackSize + 0xFFFF) & ~0xFFFFu)), stack = reserve(size), small = reserve(0x10000);
  const uint32_t name = reserve(16), arguments = reserve(8);
  memcpy(mem + name, "program.rpx", 12);
  w32(arguments, name);
  Thread& m = create(reserve(0x6A0), program_.entry, 1, arguments, stack + size, size, 16, 2);  // programs start on core 1
  Thread& c = create(reserve(0x6A0), 0, 0, 0, small + 0x10000, 0x10000, -1, 7);
  callbacks_ = &c;
  if (Timing::begins) Timing::begins();
  c.waiting = true;
  c.waitsFor = "timers";
  // A program may have a function that runs before everything else, to change the heaps.
  for (const Export& e : program_.exports) if (!e.isData && e.name == "__preinit_user") {
    const uint32_t heaps = reserve(12);
    w32(heaps, baseHeap[0]); w32(heaps + 4, baseHeap[2]); w32(heaps + 8, baseHeap[1]);
    m.s.gpr[5] = heaps + 8;
    call(m, e.addr, heaps, heaps + 4, "rocsuPreinitDone");
    m.result = heaps;
    break;
  }
  if (std::string e = atOnce && !shuffle_ ? runAtOnce() : takeTurns(); !e.empty()) return e;
  if (error_.empty() && !until_.empty() && !reached_) return "the program ended with " + std::to_string(exitCode_) + " before it reached " + until_;
  return error_;
}

uint64_t System::nextTime() const {
  uint64_t next = 0;
  for (auto& t : threads_) if (t->waiting && t->wakeAt && (!next || t->wakeAt < next)) next = t->wakeAt;
  for (auto& [a, alarm] : alarms) if (!next || alarm.at < next) next = alarm.at;
  if (const uint64_t g = graphicsTime(); g && (!next || g < next)) next = g;
  return next;
}

std::string System::takeTurns() {
  while (error_.empty() && !exited_) {
    if (pause_) { rest(); continue; }
    timers();
    Timing::here();
    if (tell_.exchange(false)) fprintf(stderr, "The threads:%s\n%s\n", threadList().c_str(), trail().c_str());
    if (!until_.empty() && seconds() > mostSeconds_) return until_ + " was not reached in " + std::to_string(mostSeconds_) + " seconds. The threads:" + threadList();
    bool any = false;
    const int first = shuffle_ ? int(chance(3)) : 0;
    for (int n = 0; n < 3 && !exited_; n++) {
      const int core = (first + n) % 3;
      if (shuffle_ && !chance(3)) { any = true; continue; }  // this core is slow today
      Thread* t = pick(core);
      if (!t) continue;
      any = true;
      if (std::string e = turn(*t); !e.empty()) return e;
      if (sound && !shuffle_) while (!exited_ && error_.empty() && t->ready() && current_[core] == t && (t->addr == sound->thread ? t->urgent = now() + TICKS_PER_SECOND / 500 : t->urgent) && now() < t->urgent && pick(core) == t)
        if (std::string e = turn(*t); !e.empty()) return e;
      if (t->core >= 0 && current_[core] != t) t->core = -1;  // it gave up its place
    }
    if (any || exited_) continue;
    uint64_t next = nextTime();
    if (!next) return "all threads wait for each other:" + threadList();
    if (!until_.empty()) next = std::min(next, now() + TICKS_PER_SECOND / 10);  // so that we notice when the time is up
    const Doing doing(Work::Idle);
    if (const uint64_t time = now(); next > time) std::this_thread::sleep_for(std::chrono::nanoseconds((next - time) * 1000000000 / TICKS_PER_SECOND + 1));
  }
  return "";
}

// --- all cores at the same time --------------------------------------------------------------------

static void relax() {
#if defined(__aarch64__)
  __asm__ volatile("yield");
#elif defined(__x86_64__)
  __builtin_ia32_pause();
#endif
}
void System::enter() {
  if (kernel_.try_lock()) return;
  const Doing doing(Work::Turns);
  for (int k = 0; k < 200; k++) { relax(); if (kernel_.try_lock()) return; }  // most system functions are done in less than a millionth of a second
  kernel_.lock();
}
void System::leave() {
  const bool tell = tellOthers_ && waiting_;
  tellOthers_ = false;
  kernel_.unlock();
  if (tell) wakeUp_.notify_all();
}
void System::sleep(int core, uint64_t until) {
  const Doing doing(Work::Idle);
  asleep_[core] = true;
  sleepsUntil_[core] = until ? until : ~0ull;
  const uint32_t seen = news_;
  leave();
  // Cores often wait for each other for a moment only, and waking up a sleeping host thread takes longer than that.
  for (const uint64_t from = Timing::ticks(); news_.load(std::memory_order_acquire) == seen && Timing::milliseconds(Timing::ticks() - from) < 0.03;) for (int k = 0; k < 20; k++) relax();
  std::unique_lock hold(kernel_);
  if (news_ == seen) {
    waiting_++;
    const auto told = [&] { return news_ != seen; };
    if (!until) wakeUp_.wait(hold, told);
    else if (const uint64_t time = now(); until > time) wakeUp_.wait_for(hold, std::chrono::nanoseconds((until - time) * 1000000000 / TICKS_PER_SECOND + 1), told);
    waiting_--;
  }
  hold.release();  // it stays locked
  asleep_[core] = false;
}
void System::aside(const std::function<void()>& work) {
  const bool gives = atOnce && !shuffle_;
  if (gives) leave();
  work();
  if (gives) enter();
}
// Only when the cores run at the same time. Otherwise the order of everything must stay the same.
void System::besides(Thread* t, uint32_t key, std::function<void()> work, std::function<void()> then) {
  if (!atOnce || shuffle_) { work(); then(); return; }
  if (t) { wait(*t, 0, "waits for a file", false); t->errand = ++lastErrand_; } else ++lastErrand_;
  openErrands_++;
  {
    std::lock_guard hold(errandLock_);
    errands_.push_back({lastErrand_, key, t, std::move(work), std::move(then)});
    if (helpers_.size() < 3) helpers_.emplace_back([this] { runErrands(); });
  }
  errandNews_.notify_one();
}
void System::runErrands() {
  Timing::lane = -1;
  for (;;) {
    Errand e;
    {
      std::unique_lock hold(errandLock_);
      const auto next = [this] { return std::find_if(errands_.begin(), errands_.end(), [this](const Errand& x) { return std::find(errandKeys_.begin(), errandKeys_.end(), x.key) == errandKeys_.end(); }); };
      errandNews_.wait(hold, [&] { return errandsEnd_ || next() != errands_.end(); });
      if (errandsEnd_) return;
      const auto n = next();
      e = std::move(*n);
      errands_.erase(n);
      errandKeys_.push_back(e.key);
    }
    const uint64_t began = Timing::ticks();
    e.work();
    const uint32_t took = uint32_t(Timing::milliseconds(Timing::ticks() - began) * 1000);
    errandsDone_++;
    if (took > longestErrand_) longestErrand_ = took;  // almost: two at the same time may forget one
    kernel_.lock();
    openErrands_--;
    if (!e.thread || (e.thread->errand == e.number && e.thread->waiting)) {  // or the program has ended that thread meanwhile
      if (e.thread) { stopWaiting(*e.thread); e.thread->errand = 0; e.thread->order = ++order_; show(*e.thread); }
      e.then();
    }
    news();
    leave();
    { std::lock_guard hold(errandLock_); errandKeys_.erase(std::find(errandKeys_.begin(), errandKeys_.end(), e.key)); }
    errandNews_.notify_all();
  }
}
std::string System::errands() const { return std::to_string(errandsDone_) + " larger pieces of files read or written beside the game, the longest in " + std::to_string((longestErrand_ + 500) / 1000) + " ms"; }
System::~System() {
  { std::lock_guard hold(errandLock_); errandsEnd_ = true; }
  errandNews_.notify_all();
  for (std::thread& t : helpers_) t.join();
}
void System::settle(Thread& by, const Thread& t) {
  if (!atOnce || shuffle_ || &by == &t) return;
  by.settling = true;  // it runs no code of the program itself. So two threads that suspend each other do not wait for ever
  while (t.suspended && t.core >= 0 && !t.settling && error_.empty() && !exited_) {
    leave();
    std::this_thread::yield();
    enter();
  }
  by.settling = false;
}

void System::runCore(int core) {
  const auto over = [this] { return exited_ || !error_.empty(); };
  enter();
  while (!over()) {
    const bool othersSleep = asleep_[(core + 1) % 3] && asleep_[(core + 2) % 3];
    if (pause_) {  // the last core that stops does the resting, and holds the lock for all that time
      if (othersSleep) { rest(); news(); } else sleep(core, now() + TICKS_PER_SECOND / 100);
      continue;
    }
    timers();
    Timing::here();
    if (tell_.exchange(false)) fprintf(stderr, "The threads:%s\n%s\n", threadList().c_str(), trail().c_str());
    if (!until_.empty() && seconds() > mostSeconds_) { fail(until_ + " was not reached in " + std::to_string(mostSeconds_) + " seconds. The threads:" + threadList()); break; }
    if (Thread* t = pick(core)) {
      if (std::string e = turn(*t); !e.empty()) fail(e);
      if (t->core >= 0 && current_[core] != t) t->core = -1;  // it gave up its place
      continue;
    }
    uint64_t next = nextTime();
    if (!next && othersSleep && !openErrands_ && std::none_of(threads_.begin(), threads_.end(), [](const auto& t) { return t->ready(); })) { fail("all threads wait for each other:" + threadList()); break; }
    if (!until_.empty()) next = next ? std::min(next, now() + TICKS_PER_SECOND / 10) : now() + TICKS_PER_SECOND / 10;
    // One core that wakes up for the next timer is enough. Cores that work look at the timers after every turn.
    bool kept = false;
    for (int k = 0; k < 3; k++) kept |= k != core && asleep_[k] && sleepsUntil_[k] <= next;
    sleep(core, kept ? 0 : next);
  }
  news();
  leave();
}
std::string System::runAtOnce() {
  std::thread others[2];
  for (int k = 0; k < 2; k++) others[k] = std::thread([this, k] {
    Timing::lane = 3 + k;
    if (Timing::begins) Timing::begins();
    runCore(k ? 2 : 0);
    Timing::change(Work::Idle);
  });
  runCore(1);  // programs start there
  for (std::thread& t : others) t.join();
  return "";
}

}  // namespace rocsu
