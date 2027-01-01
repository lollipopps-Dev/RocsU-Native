// Threads, time and timers. Structure layouts: wut's headers. Behaviour: learned from Cemu's coreinit_Thread and coreinit_Alarm.
#include "system.h"

namespace rocsu {

constexpr uint32_t TAG = 0x320, ATTRIBUTES = 0x325, SUSPENDED = 0x328, PRIORITY = 0x32C, BASE_PRIORITY = 0x330;
// The thread at that place, or null: the program may use the memory of a thread before it creates it, or again after its end.
static Thread* exists(System& o, uint32_t addr) {
  Thread* t = o.find(addr);
  return t && t->done && o.r32(addr + TAG) != 0x74487244 ? nullptr : t;
}
static bool canBe(System& o, uint32_t addr) {
  if (addr >= 0x01000000 && addr <= 0xFFFFFFFF - 0x6A0) return true;
  char s[100];
  snprintf(s, sizeof s, "a thread function got an address that is not a thread: %08X", addr);
  o.fail(s);
  return false;
}
static Thread* which(System& o, uint32_t addr) {
  Thread* t = exists(o, addr);
  if (!t && canBe(o, addr)) {
    char s[100];
    snprintf(s, sizeof s, "a thread function got a thread that was not created: %08X", addr);
    o.fail(s);
  }
  return t;
}
constexpr uint32_t SPECIFIC = 0x57C, EXCEPTIONS = 0x408;

static void setAlarm(System& o, uint32_t a, uint64_t at, uint64_t period, uint32_t callback) {
  o.cancelCallbacks(a);
  o.alarms[a] = {at, period, callback};
  o.w32(a + 0x0C, callback);
  wr64(o.mem, a + 0x18, at + o.since2000() - o.now());
  wr64(o.mem, a + 0x28, period);
  o.w32(a + 0x3C, 1);
}

static void calendar(System& o, uint64_t seconds, uint64_t us, uint32_t year, uint32_t to) {  // since this year began: 1980 or 2000
  seconds = std::min<uint64_t>(seconds, 86400ull * 365 * 8000);  // a wrong time must not take forever
  uint32_t days = uint32_t(seconds / 86400), rest = uint32_t(seconds % 86400), month = 0;
  const uint32_t weekday = (days + (year == 2000 ? 6 : 2)) % 7;  // 1 January 2000 was a Saturday, and in 1980 it was a Tuesday
  auto leap = [](uint32_t y) { return (y % 4 == 0 && y % 100) || y % 400 == 0; };
  while (days >= 365u + leap(year)) days -= 365 + leap(year++);
  const uint32_t yearday = days;
  const uint32_t lengths[12] = {31, 28u + leap(year), 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  while (days >= lengths[month]) days -= lengths[month++];
  const uint32_t v[10] = {rest % 60, rest / 60 % 60, rest / 3600, days + 1, month, year, weekday, yearday, uint32_t(us / 1000), uint32_t(us % 1000)};
  for (int k = 0; k < 10; k++) o.w32(to + 4 * uint32_t(k), v[k]);
}

static void runThread(System& o, Thread& t) {
  t.s.gpr[3] = t.arg1; t.s.gpr[4] = t.arg2;
  t.s.lr = o.functionAddress("coreinit", "rocsuThreadExit");
  t.s.pc = t.entry;
}
static void endThread(System& o, Thread& t) {
  t.result = arg(t, 0);
  const uint32_t clean = o.data("__cpp_exception_cleanup_ptr"), f = clean ? o.r32(clean) : 0;
  if (f && o.r32(t.addr + EXCEPTIONS)) o.call(t, f, t.addr + EXCEPTIONS, 0, "rocsuThreadFinish");
  else o.finish(t);
  if (t.done && &t == &o.main()) o.exit(int(t.result));
}

static void endCancelled(System& o, Thread& t) { answer(t, uint32_t(-1)); endThread(o, t); }

const System::Function THREAD_FUNCTIONS[] = {
  // Our own steps. Their names cannot be imported by a program.
  {"rocsuThreadStart", [](System& o, Thread& t) {
    const uint32_t init = o.data("__cpp_exception_init_ptr"), f = init ? o.r32(init) : 0;
    if (f) o.call(t, f, t.addr + EXCEPTIONS, 0, "rocsuThreadRun"); else runThread(o, t);
  }},
  {"rocsuThreadRun", runThread},
  {"rocsuThreadExit", endThread},
  {"rocsuThreadFinish", [](System& o, Thread& t) { o.finish(t); if (&t == &o.main()) o.exit(int(t.result)); }},
  {"rocsuCallbackDone", [](System& o, Thread& t) { if (!o.nextCallback()) o.wait(t, 0, "timers", true); }},
  {"rocsuPreinitDone", [](System& o, Thread& t) {  // the program may have replaced the heaps
    const uint32_t h = t.result;
    if (o.r32(h)) o.baseHeap[0] = o.r32(h);
    if (o.r32(h + 4)) o.baseHeap[2] = o.r32(h + 4);
    if (o.r32(h + 8)) o.baseHeap[1] = o.r32(h + 8);
    t.s.pc = o.functionAddress("coreinit", "rocsuThreadStart");
  }},

  {"OSCreateThread", [](System& o, Thread& t) {  // thread, entry, two arguments, stack top, stack size, priority, attributes
    const uint32_t addr = arg(t, 0), priority = arg(t, 6), attributes = arg(t, 7) & 0xFF;
    if (priority > 31 || attributes >= 0x20 || !arg(t, 4) || !arg(t, 5)) return answer(t, 0);
    if (Thread* old = o.find(addr); old && !old->done) return o.fail("a thread was created again while it was still running");
    Thread& n = o.create(addr, arg(t, 1), arg(t, 2), arg(t, 3), arg(t, 4), arg(t, 5), int(priority), attributes & 7 ? attributes : attributes | 1u << t.s.coreId);
    n.s.fpscr |= t.s.fpscr & 0xF8;
    n.suspended = 1;
    o.show(n);
    answer(t, 1);
  }},
  {"OSResumeThread", [](System& o, Thread& t) {
    Thread* x = exists(o, arg(t, 0));
    if (!x) {
      if (!canBe(o, arg(t, 0))) return;
      const uint32_t was = o.r32(arg(t, 0) + SUSPENDED);
      if (int32_t(was) > 0) o.w32(arg(t, 0) + SUSPENDED, was - 1);
      return answer(t, was);
    }
    answer(t, uint32_t(x->suspended));
    if (x->suspended > 0 && --x->suspended == 0) o.resumed();
    o.show(*x);
  }},
  {"OSSuspendThread", [](System& o, Thread& t) {
    if (Thread* x = which(o, arg(t, 0))) { answer(t, uint32_t(x->suspended++)); o.show(*x); o.settle(t, *x); }
  }},
  {"OSJoinThread", [](System& o, Thread& t) {
    Thread* x = which(o, arg(t, 0));
    if (!x) return;
    if (x->detached) return answer(t, 0);
    if (!x->done) return o.wait(t, x->addr + 0x368, "waits for the end of a thread", true);
    if (arg(t, 1)) o.w32(arg(t, 1), x->result);
    x->detached = true;  // only once
    wr8(o.mem, x->addr + 0x324, 0);
    answer(t, 1);
  }},
  {"OSDetachThread", [](System& o, Thread& t) { 
    if (Thread* x = exists(o, arg(t, 0))) { x->detached = true; o.wakeAll(x->addr + 0x368); }
    else if (canBe(o, arg(t, 0))) wr8(o.mem, arg(t, 0) + ATTRIBUTES, rd8(o.mem, arg(t, 0) + ATTRIBUTES) | 8);
  }},
  {"OSExitThread", endThread},
  {"OSCancelThread", [](System& o, Thread& t) {  // it ends when it asks with OSTestThreadCancel, and this thread at once
    Thread* x = exists(o, arg(t, 0));
    if (x == &t) return endCancelled(o, t);
    if (x) x->cancelled = true; else canBe(o, arg(t, 0));
  }},
  {"OSTestThreadCancel", [](System& o, Thread& t) { if (t.cancelled) endCancelled(o, t); }},
  {"OSIsThreadSuspended", [](System& o, Thread& t) {
    if (Thread* x = exists(o, arg(t, 0))) answer(t, x->suspended > 0);
    else if (canBe(o, arg(t, 0))) answer(t, int32_t(o.r32(arg(t, 0) + SUSPENDED)) > 0);
  }},
  {"OSGetThreadAffinity", [](System& o, Thread& t) {
    if (Thread* x = exists(o, arg(t, 0))) answer(t, x->cores);
    else if (canBe(o, arg(t, 0))) answer(t, rd8(o.mem, arg(t, 0) + ATTRIBUTES) & 7);
  }},
  {"OSIsThreadTerminated", [](System& o, Thread& t) { 
    if (Thread* x = exists(o, arg(t, 0))) answer(t, x->done);
    else if (canBe(o, arg(t, 0))) answer(t, 1);
  }},
  {"OSGetCurrentThread", [](System&, Thread& t) { answer(t, t.addr); }, false, true},
  {"OSGetCoreId", [](System&, Thread& t) { answer(t, t.s.coreId); }, false, true},
  {"OSYieldThread", [](System& o, Thread& t) { o.yield(t); }},
  {"OSSleepTicks", [](System& o, Thread& t) { o.wait(t, 0, "sleeps", false, o.now() + std::max<uint64_t>(1, arg64(t, 0))); }},
  {"OSGetThreadPriority", [](System& o, Thread& t) { 
    if (Thread* x = exists(o, arg(t, 0))) answer(t, uint32_t(x->priority));
    else if (canBe(o, arg(t, 0))) answer(t, o.r32(arg(t, 0) + BASE_PRIORITY));
  }},
  {"OSSetThreadPriority", [](System& o, Thread& t) {
    if (arg(t, 1) > 31) return answer(t, 0);
    if (Thread* x = exists(o, arg(t, 0))) { x->priority = int(arg(t, 1)); o.show(*x); o.resumed(); answer(t, 1); }
    else if (canBe(o, arg(t, 0))) { o.w32(arg(t, 0) + PRIORITY, arg(t, 1)); o.w32(arg(t, 0) + BASE_PRIORITY, arg(t, 1)); answer(t, 1); }
  }},
  {"OSSetThreadAffinity", [](System& o, Thread& t) {
    const uint32_t addr = arg(t, 0), cores = arg(t, 1) & 7;
    if (!cores) return answer(t, 0);
    if (Thread* x = exists(o, addr)) { x->cores = cores; o.resumed(); }
    else if (!canBe(o, addr)) return;
    wr8(o.mem, addr + ATTRIBUTES, (rd8(o.mem, addr + ATTRIBUTES) & ~7u) | cores);  // creating the thread sets it anew
    answer(t, 1);
  }},
  {"OSSetThreadName", [](System& o, Thread& t) { o.w32(arg(t, 0) + 0x5C0, arg(t, 1)); }},
  {"OSGetThreadName", [](System& o, Thread& t) { answer(t, o.r32(arg(t, 0) + 0x5C0)); }},
  {"OSSetThreadSpecific", [](System& o, Thread& t) { if (arg(t, 0) < 16) o.w32(t.addr + SPECIFIC + 4 * arg(t, 0), arg(t, 1)); }},
  {"OSGetThreadSpecific", [](System& o, Thread& t) { answer(t, arg(t, 0) < 16 ? o.r32(t.addr + SPECIFIC + 4 * arg(t, 0)) : 0); }, false, true},
  {"OSInitThreadQueue", [](System& o, Thread& t) { for (uint32_t k = 0; k < 4; k++) o.w32(arg(t, 0) + 4 * k, 0); }},
  {"OSSleepThread", [](System& o, Thread& t) { o.wait(t, arg(t, 0), "sleeps in a queue", false); }},
  {"OSWakeupThread", [](System& o, Thread& t) { o.wakeAll(arg(t, 0)); }},

  {"OSGetTime", [](System& o, Thread& t) { answer64(t, o.since2000()); }, false, true},
  {"OSGetSystemTime", [](System& o, Thread& t) { answer64(t, o.now()); }, false, true},
  {"OSGetTick", [](System& o, Thread& t) { answer(t, uint32_t(o.since2000())); }, false, true},
  {"OSTicksToCalendarTime", [](System& o, Thread& t) { calendar(o, arg64(t, 0) / TICKS_PER_SECOND, arg64(t, 0) % TICKS_PER_SECOND * 1000000 / TICKS_PER_SECOND, 2000, arg(t, 2)); }},
  {"FSTimeToCalendarTime", [](System& o, Thread& t) { calendar(o, arg64(t, 0) / 1000000, arg64(t, 0) % 1000000, 1980, arg(t, 2)); }},  // the time of a file

  {"OSDisableInterrupts", [](System&, Thread& t) { const bool was = !t.alone; t.alone = true; answer(t, was); }, false, true},  // nobody else on this core, until the other one
  {"OSRestoreInterrupts", [](System& o, Thread& t) { const bool was = !t.alone; t.alone = !arg(t, 0); if (!was && !t.alone) { if (o.quickly()) { t.alone = true; return o.later(); } o.resumed(); } answer(t, was); }, false, true},
  {"OSEnableInterrupts", [](System& o, Thread& t) { const bool was = !t.alone; t.alone = false; o.resumed(); answer(t, was); }},

  {"OSCreateAlarm", [](System& o, Thread& t) {
    if (!o.range(arg(t, 0), 0x58)) return;
    o.alarms.erase(arg(t, 0));
    for (uint32_t k = 0; k < 0x58; k += 4) o.w32(arg(t, 0) + k, 0);
    o.w32(arg(t, 0), 0x614C724D);
  }},
  {"OSSetAlarmUserData", [](System& o, Thread& t) { o.w32(arg(t, 0) + 0x38, arg(t, 1)); }},
  {"OSGetAlarmUserData", [](System& o, Thread& t) { answer(t, o.r32(arg(t, 0) + 0x38)); }},
  {"OSSetAlarm", [](System& o, Thread& t) {  // alarm, ticks from now, function
    if (int64_t(arg64(t, 2)) > 0) setAlarm(o, arg(t, 0), o.now() + arg64(t, 2), 0, arg(t, 4));
    answer(t, 1);
  }},
  {"OSSetPeriodicAlarm", [](System& o, Thread& t) {  // alarm, first time (since 2000), ticks between, function
    const uint64_t period = arg64(t, 4), offset = o.since2000() - o.now(), now = o.now();
    if (int64_t(period) <= 0) return answer(t, 0);
    int64_t first = int64_t(arg64(t, 2) - offset);
    if (first < int64_t(now)) first += int64_t((uint64_t(int64_t(now) - first) / period + 1) * period);
    setAlarm(o, arg(t, 0), uint64_t(first), period, arg(t, 6));
    answer(t, 1);
  }},
  {"OSSetAlarmTag", [](System& o, Thread& t) { o.w32(arg(t, 0) + 0x10, arg(t, 1)); }},
  {"OSCancelAlarms", [](System& o, Thread& t) {  // all with this tag
    if (!arg(t, 0) || arg(t, 0) == 0xFFFFFFFF) return;
    for (auto a = o.alarms.begin(); a != o.alarms.end();) {
      if (o.r32(a->first + 0x10) != arg(t, 0)) { ++a; continue; }
      o.cancelCallbacks(a->first);
      o.w32(a->first + 0x3C, 0);
      a = o.alarms.erase(a);
    }
  }},
  {"OSCancelAlarm", [](System& o, Thread& t) {
    o.cancelCallbacks(arg(t, 0));
    const bool was = o.alarms.erase(arg(t, 0));
    o.w32(arg(t, 0) + 0x3C, 0);
    answer(t, was);
  }},
  {nullptr, nullptr}};

}  // namespace rocsu
