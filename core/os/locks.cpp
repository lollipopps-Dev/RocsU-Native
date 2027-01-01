// Everything threads use to wait for each other. Layouts: wut's headers. Behaviour: learned from Cemu's coreinit_Synchronization
// and coreinit_MessageQueue. Who waits is kept in System; owners and counts are in the program's memory, where it can look.
#include "system.h"

namespace rocsu {

constexpr uint32_t OWNER = 0x1C, COUNT = 0x20;

void initMutex(System& o, uint32_t m, uint32_t name) {
  if (!o.range(m, 0x2C)) return;
  for (uint32_t k = 0; k < 0x2C; k += 4) o.w32(m + k, 0);
  o.w32(m, 0x6D557458);
  o.w32(m + 4, name);
}
static bool tryLock(System& o, Thread& t, uint32_t m) {
  const uint32_t owner = o.r32(m + OWNER);
  if (owner && owner != t.addr) return false;
  o.w32(m + OWNER, t.addr);
  o.w32(m + COUNT, owner ? o.r32(m + COUNT) + 1 : 1);
  return true;
}
void lockMutex(System& o, Thread& t, uint32_t m) { if (!tryLock(o, t, m)) o.wait(t, m, "waits for a lock", true); }
void unlockMutex(System& o, Thread& t, uint32_t m) {
  if (o.r32(m + OWNER) != t.addr) return;  // not ours: the console ignores that too
  const uint32_t count = o.r32(m + COUNT) - 1;
  o.w32(m + COUNT, count);
  if (count) return;
  o.w32(m + OWNER, 0);
  o.wakeOne(m);
}
static void lock(System& o, Thread& t) { lockMutex(o, t, arg(t, 0)); }
static void unlock(System& o, Thread& t) { unlockMutex(o, t, arg(t, 0)); }
void tryMutex(System& o, Thread& t, uint32_t m) { answer(t, tryLock(o, t, m)); }
static void tryIt(System& o, Thread& t) { tryMutex(o, t, arg(t, 0)); }

// Events
constexpr uint32_t VALUE = 0x0C, MODE = 0x20;
static bool take(System& o, uint32_t e) {
  if (!o.r32(e + VALUE)) return false;
  if (o.r32(e + MODE) == 1) o.w32(e + VALUE, 0);  // "auto": one signal lets one thread through
  return true;
}
static void signal(System& o, uint32_t e, bool all) {
  if (o.r32(e + VALUE)) return;
  const bool automatic = o.r32(e + MODE) == 1;
  if (!automatic || !o.anyWaiting(e)) o.w32(e + VALUE, 1);
  while (Thread* w = o.wakeOne(e)) { answer(*w, 1); if (automatic && !all) break; }
}

// Rendezvous: threads on different cores wait until all of them are there.
static bool allThere(System& o, uint32_t r, uint32_t cores) {
  for (uint32_t c = 0; c < 3; c++) if ((cores >> c & 1) && !o.r32(r + 4 * c)) return false;
  return true;
}

// Message queues
constexpr uint32_t SENDERS = 0x0C, RECEIVERS = 0x1C;
static void copyMessage(System& o, uint32_t to, uint32_t from) { for (uint32_t k = 0; k < 16; k += 4) o.w32(to + k, o.r32(from + k)); }

const System::Function LOCK_FUNCTIONS[] = {
  {"OSInitMutex", [](System& o, Thread& t) { initMutex(o, arg(t, 0), 0); }},
  {"OSInitMutexEx", [](System& o, Thread& t) { initMutex(o, arg(t, 0), arg(t, 1)); }},
  {"OSLockMutex", lock},
  {"OSTryLockMutex", tryIt},
  {"OSUnlockMutex", unlock},
  {"OSFastMutex_Init", [](System& o, Thread& t) { initMutex(o, arg(t, 0), arg(t, 1)); o.w32(arg(t, 0), 0x664D7458); }},
  {"OSFastMutex_Lock", lock},
  {"OSFastMutex_TryLock", tryIt},
  {"OSFastMutex_Unlock", unlock},

  {"OSInitCond", [](System& o, Thread& t) { for (uint32_t k = 0; k < 0x1C; k += 4) o.w32(arg(t, 0) + k, 0); o.w32(arg(t, 0), 0x634E6456); }},
  {"OSWaitCond", [](System& o, Thread& t) {  // gives the lock back, sleeps, and takes the lock again as often as before
    const uint32_t m = arg(t, 1);
    if (o.r32(m + OWNER) != t.addr) return o.fail("OSWaitCond without owning the lock");
    t.result = o.r32(m + COUNT);
    o.w32(m + COUNT, 1);
    unlockMutex(o, t, m);
    o.wait(t, arg(t, 0), "waits for a condition", false);
    t.s.gpr[3] = m;
    t.s.pc = o.functionAddress("coreinit", "rocsuCondLock");
  }},
  {"rocsuCondLock", [](System& o, Thread& t) {
    if (!tryLock(o, t, arg(t, 0))) return o.wait(t, arg(t, 0), "waits for a lock", true);
    o.w32(arg(t, 0) + COUNT, t.result);
  }},
  {"OSSignalCond", [](System& o, Thread& t) { o.wakeAll(arg(t, 0)); }},

  {"OSInitSemaphore", [](System& o, Thread& t) {
    for (uint32_t k = 0; k < 0x20; k += 4) o.w32(arg(t, 0) + k, 0);
    o.w32(arg(t, 0), 0x73506852);
    o.w32(arg(t, 0) + 0x0C, arg(t, 1));
  }},
  {"OSWaitSemaphore", [](System& o, Thread& t) {
    const uint32_t s = arg(t, 0), n = o.r32(s + 0x0C);
    if (int32_t(n) <= 0) return o.wait(t, s, "waits for a semaphore", true);
    o.w32(s + 0x0C, n - 1);
    answer(t, n);
  }},
  {"OSTryWaitSemaphore", [](System& o, Thread& t) {
    const uint32_t s = arg(t, 0), n = o.r32(s + 0x0C);
    if (int32_t(n) > 0) o.w32(s + 0x0C, n - 1);
    answer(t, n);
  }},
  {"OSSignalSemaphore", [](System& o, Thread& t) {
    const uint32_t s = arg(t, 0), n = o.r32(s + 0x0C);
    o.w32(s + 0x0C, n + 1);
    o.wakeOne(s);
    answer(t, n);
  }},

  {"OSInitEvent", [](System& o, Thread& t) {
    const uint32_t e = arg(t, 0);
    for (uint32_t k = 0; k < 0x24; k += 4) o.w32(e + k, 0);
    o.w32(e, 0x65566E54);
    o.w32(e + VALUE, arg(t, 1) != 0);
    o.w32(e + MODE, arg(t, 2));
  }},
  {"OSSignalEvent", [](System& o, Thread& t) { signal(o, arg(t, 0), false); }},
  {"OSSignalEventAll", [](System& o, Thread& t) { signal(o, arg(t, 0), true); }},
  {"OSResetEvent", [](System& o, Thread& t) { o.w32(arg(t, 0) + VALUE, 0); }},
  {"OSWaitEvent", [](System& o, Thread& t) { if (!take(o, arg(t, 0))) o.wait(t, arg(t, 0), "waits for an event", false); }},
  {"OSWaitEventWithTimeout", [](System& o, Thread& t) {  // nanoseconds. 0: only look
    const uint32_t e = arg(t, 0);
    const uint64_t ns = arg64(t, 2);
    if (take(o, e)) return answer(t, 1);
    answer(t, 0);  // stays, unless a signal comes first
    if (ns) o.wait(t, e, "waits for an event", false, int64_t(ns) < 0 ? 0 : o.now() + ticksFromNs(ns) + 1);
  }},

  {"OSInitRendezvous", [](System& o, Thread& t) { for (uint32_t k = 0; k < 16; k += 4) o.w32(arg(t, 0) + k, 0); }},
  {"OSWaitRendezvous", [](System& o, Thread& t) {
    const uint32_t r = arg(t, 0), cores = arg(t, 1);
    o.w32(r + 4 * t.s.coreId, 1);
    while (Thread* w = o.wakeOne(r, [&](const Thread& x) { return allThere(o, r, x.s.gpr[4]); })) answer(*w, 1);
    if (allThere(o, r, cores)) answer(t, 1);
    else o.wait(t, r, "waits for threads on other cores", false);
  }},

  {"OSInitMessageQueue", [](System& o, Thread& t) {
    const uint32_t q = arg(t, 0);
    for (uint32_t k = 0; k < 0x3C; k += 4) o.w32(q + k, 0);
    o.w32(q, 0x6D536751);
    o.w32(q + 0x2C, arg(t, 1));
    o.w32(q + 0x30, arg(t, 2));
  }},
  {"OSSendMessage", [](System& o, Thread& t) {  // flags: 1 wait for room, 2 to the front
    const uint32_t q = arg(t, 0), flags = arg(t, 2), size = o.r32(q + 0x30), used = o.r32(q + 0x38);
    if (used >= size) {
      if (flags & 1) return o.wait(t, q + SENDERS, "waits for room in a message queue", true);
      return answer(t, 0);
    }
    uint32_t first = o.r32(q + 0x34), at;
    if (flags & 2) o.w32(q + 0x34, at = first = (first + size - 1) % size);
    else at = (first + used) % size;
    copyMessage(o, o.r32(q + 0x2C) + 16 * at, arg(t, 1));
    o.w32(q + 0x38, used + 1);
    o.wakeOne(q + RECEIVERS);
    answer(t, 1);
  }},
  {"OSReceiveMessage", [](System& o, Thread& t) {
    const uint32_t q = arg(t, 0), size = o.r32(q + 0x30), used = o.r32(q + 0x38), first = o.r32(q + 0x34);
    if (!used) {
      if (arg(t, 2) & 1) return o.wait(t, q + RECEIVERS, "waits for a message", true);
      return answer(t, 0);
    }
    copyMessage(o, arg(t, 1), o.r32(q + 0x2C) + 16 * first);
    o.w32(q + 0x34, (first + 1) % size);
    o.w32(q + 0x38, used - 1);
    o.wakeOne(q + SENDERS);
    answer(t, 1);
  }},
  {nullptr, nullptr}};

}  // namespace rocsu
