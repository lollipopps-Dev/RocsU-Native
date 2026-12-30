/* RocsU Native's own test of the console's system: memory, threads, locks, timers, files. No Nintendo code.
   It checks itself. Its output must be the same every time, in whatever order the threads run. */
typedef unsigned int u32; typedef int s32; typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long long u64; typedef long long s64;
typedef struct { u32 w[0x6A0 / 4]; } __attribute__((aligned(8))) Thread;
typedef struct { u32 w[0x2C / 4]; } Mutex;
typedef struct { u32 w[0x24 / 4]; } Event;
typedef struct { u32 w[0x20 / 4]; } Semaphore;
typedef struct { u32 w[0x1C / 4]; } Cond;
typedef struct { u32 w[0x3C / 4]; } Queue;
typedef struct { u32 w[0x58 / 4]; } __attribute__((aligned(8))) Alarm;
typedef struct { u32 w[4]; } Message;
typedef struct { u32 w[4]; } ThreadQueue;

extern void OSReport(const char*, ...); extern void OSVReport(const char*, __builtin_va_list); extern void COSWarn(int, const char*, ...);
extern int __os_snprintf(char*, u32, const char*, ...);
extern int OSCreateThread(Thread*, int (*)(int, void*), int, void*, void* stackTop, u32 stackSize, int priority, u32 attributes);
extern int OSResumeThread(Thread*), OSSuspendThread(Thread*), OSJoinThread(Thread*, int*), OSGetThreadPriority(Thread*), OSSetThreadPriority(Thread*, int), OSSetThreadAffinity(Thread*, u32), OSIsThreadTerminated(Thread*);
extern Thread* OSGetCurrentThread(void); extern u32 OSGetCoreId(void); extern void OSYieldThread(void), OSExitThread(int), OSSleepTicks(s64), OSSetThreadName(Thread*, const char*), OSSetThreadSpecific(u32, void*);
extern const char* OSGetThreadName(Thread*); extern void* OSGetThreadSpecific(u32); extern void OSInitThreadQueue(ThreadQueue*), OSSleepThread(ThreadQueue*), OSWakeupThread(ThreadQueue*);
extern void OSInitMutex(Mutex*), OSLockMutex(Mutex*), OSUnlockMutex(Mutex*); extern int OSTryLockMutex(Mutex*);
extern void OSFastMutex_Init(Mutex*, const char*), OSFastMutex_Lock(Mutex*), OSFastMutex_Unlock(Mutex*); extern int OSFastMutex_TryLock(Mutex*);
extern void OSInitCond(Cond*), OSWaitCond(Cond*, Mutex*), OSSignalCond(Cond*);
extern void OSInitSemaphore(Semaphore*, int); extern int OSWaitSemaphore(Semaphore*), OSTryWaitSemaphore(Semaphore*), OSSignalSemaphore(Semaphore*);
extern void OSInitEvent(Event*, int, int), OSSignalEvent(Event*), OSSignalEventAll(Event*), OSResetEvent(Event*), OSWaitEvent(Event*); extern int OSWaitEventWithTimeout(Event*, s64);
extern void OSInitRendezvous(u32*); extern int OSWaitRendezvous(u32*, u32);
extern void OSInitMessageQueue(Queue*, Message*, int); extern int OSSendMessage(Queue*, Message*, int), OSReceiveMessage(Queue*, Message*, int);
extern s64 OSGetTime(void), OSGetSystemTime(void); extern void OSTicksToCalendarTime(s64, int*);
extern void OSCreateAlarm(Alarm*), OSSetAlarmUserData(Alarm*, void*); extern void* OSGetAlarmUserData(Alarm*); extern int OSSetAlarm(Alarm*, s64, void (*)(Alarm*, void*)), OSSetPeriodicAlarm(Alarm*, s64, s64, void (*)(Alarm*, void*)), OSCancelAlarm(Alarm*);
extern void* memcpy(void*, const void*, u32); extern void* memmove(void*, const void*, u32); extern void* memset(void*, int, u32); extern void OSBlockMove(void*, const void*, u32, int), OSBlockSet(void*, int, u32), DCZeroRange(void*, u32), DCFlushRange(void*, u32);
extern void* MEMGetBaseHeapHandle(int); extern void* MEMCreateExpHeapEx(void*, u32, u32); extern void* MEMDestroyExpHeap(void*); extern void* MEMAllocFromExpHeapEx(void*, u32, int); extern void MEMFreeToExpHeap(void*, void*); extern u32 MEMGetAllocatableSizeForExpHeapEx(void*, int), MEMGetSizeForMBlockExpHeap(void*);
extern void* MEMCreateFrmHeapEx(void*, u32, u32); extern void* MEMDestroyFrmHeap(void*); extern void* MEMAllocFromFrmHeapEx(void*, u32, int); extern void MEMFreeToFrmHeap(void*, int); extern u32 MEMGetAllocatableSizeForFrmHeapEx(void*, int);
extern void* (*MEMAllocFromDefaultHeap)(u32); extern void* (*MEMAllocFromDefaultHeapEx)(u32, int); extern void (*MEMFreeToDefaultHeap)(void*);
extern int FSInit(void), FSAddClient(void*, u32), FSDelClient(void*, u32), FSGetVolumeState(void*); extern void FSInitCmdBlock(void*);
extern int FSOpenFile(void*, void*, const char*, const char*, u32*, u32), FSCloseFile(void*, void*, u32, u32), FSReadFile(void*, void*, void*, u32, u32, u32, u32, u32), FSWriteFile(void*, void*, const void*, u32, u32, u32, u32, u32), FSSetPosFile(void*, void*, u32, u32, u32);
extern int FSGetStat(void*, void*, const char*, u32*, u32), FSGetStatFile(void*, void*, u32, u32*, u32), FSOpenDir(void*, void*, const char*, u32*, u32), FSReadDir(void*, void*, u32, u32*, u32), FSCloseDir(void*, void*, u32, u32), FSGetCwd(void*, void*, char*, u32, u32), FSGetLastError(void*);
extern void __ghsLock(void), __ghsUnlock(void), __gh_set_errno(int); extern int __gh_get_errno(void); extern void __ghs_mtx_init(void**), __ghs_mtx_dst(void**), __ghs_mtx_lock(void**), __ghs_mtx_unlock(void**);
extern u32* __ghs_flock_ptr(void*); extern void __ghs_flock_file(u32), __ghs_funlock_file(u32); extern struct { u32 w[4]; } _iob[]; extern u16 __gh_FOPEN_MAX; extern void (*__atexit_cleanup)(void);
extern void (*__cpp_exception_init_ptr)(void**); extern void (*__cpp_exception_cleanup_ptr)(void**);
extern u32* OSGetSystemInfo(void); extern int OSDynLoad_Acquire(const char*, u32*), OSDynLoad_FindExport(u32, int, const char*, void*); extern void exit(int); extern int UCOpen(void), UCClose(int), UCReadSysConfig(int, u32, void*);
extern int MCP_Open(void), MCP_GetSysProdSettings(int, u8*);

#define TICKS_PER_MS 62156
#define ANY 7
static volatile u32 failures; static const char* part;
#define CHECK(x) do { if (!(x)) { failures++; OSReport("FAILED: %s, line %d: %s\n", part, __LINE__, #x); } } while (0)
static void begin(const char* name) { part = name; }
static void end(void) { OSReport("%s: %s\n", part, failures ? "FAILED" : "ok"); }
static int same(const char* a, const char* b) { while (*a && *a == *b) a++, b++; return *a == *b; }

static Thread threads[8]; static u8 stacks[8][8192] __attribute__((aligned(16)));
static void run(int n, int (*f)(int, void*), int a, void* b, int priority, u32 cores) {
  CHECK(OSCreateThread(&threads[n], f, a, b, stacks[n] + sizeof stacks[n], sizeof stacks[n], priority, cores));
  CHECK(OSResumeThread(&threads[n]) == 1);
}
/* A busy computer can be slow at any moment, so nothing here may count on "a millisecond is enough". */
static void untilWaiting(int n) { while (((volatile u8*)&threads[n])[0x324] != 4) OSSleepTicks(TICKS_PER_MS / 4); }
static void untilSuspended(int n) { while (((volatile u32*)&threads[n])[0x328 / 4] != 1) OSSleepTicks(TICKS_PER_MS / 4); }
static int join(int n) { int r = -1; CHECK(OSJoinThread(&threads[n], &r)); return r; }

/* --- memory ------------------------------------------------------------------------------------ */
static u8 arena[65536] __attribute__((aligned(64)));
static u32 seed = 1; static u32 chance(u32 n) { seed = seed * 1103515245 + 12345; return (seed >> 16) % n; }
static void memory(void) {
  begin("memory");
  u8 b[300];
  for (int i = 0; i < 300; i++) b[i] = i;
  memmove(b + 10, b, 100); CHECK(b[10] == 0 && b[109] == 99 && b[110] == 110);
  OSBlockMove(b, b + 10, 100, 1); CHECK(b[0] == 0 && b[99] == 99);
  CHECK(memcpy(b + 200, b, 50) == b + 200 && b[249] == 49); CHECK(memset(b, 7, 5) == b && b[4] == 7 && b[5] == 5); OSBlockSet(b, 9, 3); CHECK(b[2] == 9 && b[3] == 7);
  memset(arena, 1, 256); DCZeroRange(arena + 40, 30); CHECK(arena[31] == 1 && arena[32] == 0 && arena[95] == 0 && arena[96] == 1);

  /* 3000 random steps: pieces must be aligned, inside, never overlap, and all come back at the end */
  void* h = MEMCreateExpHeapEx(arena, sizeof arena, 0); CHECK(h);
  const u32 all = MEMGetAllocatableSizeForExpHeapEx(h, 4); CHECK(all > 65000 && all < 65536);
  static u8* piece[40]; static u32 size[40]; int got = 0;
  for (int step = 0; step < 3000; step++) {
    int k = chance(40);
    if (piece[k]) {
      for (u32 i = 0; i < size[k]; i++) if (piece[k][i] != (u8)(k + 1)) { CHECK(!"a piece was overwritten"); break; }
      MEMFreeToExpHeap(h, piece[k]); piece[k] = 0; continue;
    }
    int align = 4 << chance(8); u32 n = 1 + chance(chance(4) ? 200 : 6000);
    u8* p = MEMAllocFromExpHeapEx(h, n, chance(2) ? align : -align);
    if (!p) { CHECK(MEMGetAllocatableSizeForExpHeapEx(h, align) < n + 4); continue; }
    CHECK(((u32)p & (align - 1)) == 0 && p >= arena && p + n <= arena + sizeof arena); CHECK(MEMGetSizeForMBlockExpHeap(p) >= n);
    memset(p, k + 1, n); piece[k] = p; size[k] = n; got++;
  }
  for (int k = 0; k < 40; k++) if (piece[k]) MEMFreeToExpHeap(h, piece[k]);
  CHECK(got > 1000); CHECK(MEMGetAllocatableSizeForExpHeapEx(h, 4) == all); CHECK(!MEMAllocFromExpHeapEx(h, all + 1, 4)); CHECK(MEMAllocFromExpHeapEx(h, all, 4)); CHECK(!MEMAllocFromExpHeapEx(h, 1, 4));
  CHECK(MEMDestroyExpHeap(h) == h);

  memset(arena, 5, sizeof arena);
  void* f = MEMCreateFrmHeapEx(arena, 4096, 1); u32 room = MEMGetAllocatableSizeForFrmHeapEx(f, 4);  /* 1: give out zeroed memory */
  u8 *a = MEMAllocFromFrmHeapEx(f, 100, 64), *z = MEMAllocFromFrmHeapEx(f, 100, -64);
  CHECK(a && z && a < z && !((u32)a & 63) && !((u32)z & 63) && a[0] == 0 && z[99] == 0 && z + 100 <= arena + 4096); CHECK(!MEMAllocFromFrmHeapEx(f, 4000, 4));
  MEMFreeToFrmHeap(f, 1); CHECK(MEMAllocFromFrmHeapEx(f, 100, 64) == a); MEMFreeToFrmHeap(f, 3); CHECK(MEMGetAllocatableSizeForFrmHeapEx(f, 4) == room); MEMDestroyFrmHeap(f);

  u32* d = MEMAllocFromDefaultHeap(1000000); u32* e = MEMAllocFromDefaultHeapEx(100, 4096); CHECK(d && e && !((u32)d & 63) && !((u32)e & 4095)); d[249999] = 3; MEMFreeToDefaultHeap(d); MEMFreeToDefaultHeap(e);
  CHECK(MEMGetBaseHeapHandle(0) && MEMGetBaseHeapHandle(1) && MEMGetBaseHeapHandle(8) && !MEMGetBaseHeapHandle(5)); CHECK(MEMAllocFromFrmHeapEx(MEMGetBaseHeapHandle(0), 1 << 20, 256)); CHECK(MEMAllocFromFrmHeapEx(MEMGetBaseHeapHandle(8), 1 << 20, 256));
  end();
}

/* --- text -------------------------------------------------------------------------------------- */
static void list(const char* f, ...) { __builtin_va_list v; __builtin_va_start(v, f); OSVReport(f, v); __builtin_va_end(v); }
static void text(void) {
  begin("text"); char b[64];
  OSReport("%d %5d|%-5d|%05d %u %x %#X %c %s %8s|%-8s|%.2s %%\n", -1, 42, 42, 42, 4000000000u, 255, 255, 'A', "text", "right", "left", "cut");
  OSReport("%d %.3f %lld %d %.1f %llx %d %d %d %.2f %s\n", 1, 2.5, -5000000000ll, 3, 4.25, 0x123456789ABCDEFull, 5, 6, 7, 8.125, "stack");
  list("%d %.3f %lld %d %.1f %llx %d %d %d %.2f %s\n", 1, 2.5, -5000000000ll, 3, 4.25, 0x123456789ABCDEFull, 5, 6, 7, 8.125, "stack");
  COSWarn(1, "%*d|%-*d|%.*f\n", 6, 42, 6, 42, 2, 1.005);
  CHECK(__os_snprintf(b, 5, "%s", "too long") == 8 && same(b, "too "));
  end();
}

/* --- threads ----------------------------------------------------------------------------------- */
static volatile u32 counter, started; static volatile int order[64], at; static ThreadQueue sleepers;
static int add(int n, void* p) {
  float f = n; CHECK(OSGetCurrentThread() == (Thread*)p); OSSetThreadSpecific(3, (void*)(n * 100));
  for (int i = 0; i < 50; i++) { f = f * 1.5f + n; OSYieldThread(); f = (f - n) / 1.5f; }
  CHECK(f > n - 0.1f && f < n + 0.1f); CHECK((int)OSGetThreadSpecific(3) == n * 100); return n * n;
}
static int whichCore(int want, void* p) { for (int i = 0; i < 20; i++) { CHECK(OSGetCoreId() == want); OSYieldThread(); } return 0; }
static int note(int n, void* p) { order[at++] = n; return 0; }
static int leave(int n, void* p) { OSExitThread(n + 1); return 0; }
static int sleeper(int n, void* p) { started++; OSSleepThread(&sleepers); counter++; return 0; }
static int suspended(int n, void* p) { started = 1; OSSuspendThread(OSGetCurrentThread()); counter = 77; return 0; }
static int exceptions; static void beginThread(void** g) { *g = (void*)0x1234; exceptions++; } static void endThread(void** g) { CHECK(*g == (void*)0x1234); exceptions += 100; }
/* Waiting in a loop without calling the system. The others must get their turn anyway. */
static volatile u32 turn, late;
static int answers(int n, void* p) { for (u32 k = 1; k < 400; k += 2) { while (turn != k) {} turn = k + 1; } return 5; }
static int spins(int n, void* p) { while (!late) {} return late; }
static int sleeps(int n, void* p) { OSSleepTicks(TICKS_PER_MS); late = 6; return 7; }
static void rings0(Alarm* a, void* c) { turn = 1000; }
static void spinning(void) {
  begin("waiting without the system"); static Alarm alarm; turn = 0;
  run(1, answers, 0, 0, 16, 7); for (u32 k = 0; k < 400; k += 2) { while (turn != k) {} turn = k + 1; } CHECK(join(1) == 5 && turn == 400);
  OSCreateAlarm(&alarm); OSSetAlarm(&alarm, TICKS_PER_MS, rings0); while (turn != 1000) {}
  run(2, sleeps, 0, 0, 10, 2); run(3, spins, 0, 0, 20, 2); CHECK(join(3) == 6 && join(2) == 7);  /* one core: the more important thread takes over when it wakes up */
  end();
}
static void threading(void) {
  begin("threads");
  for (int round = 0; round < 5; round++) {
    for (int i = 0; i < 8; i++) run(i, add, i + 1, &threads[i], 10 + i, ANY);
    for (int i = 0; i < 8; i++) CHECK(join(i) == (i + 1) * (i + 1));
  }
  for (int c = 0; c < 3; c++) run(c, whichCore, c, 0, 16, 1 << c);
  for (int c = 0; c < 3; c++) join(c);
  /* on one core, the lowest priority number goes first */
  OSSetThreadPriority(OSGetCurrentThread(), 1); at = 0;
  for (int i = 0; i < 4; i++) run(i, note, i, 0, 20 - i, 2);
  CHECK(at == 0); for (int i = 0; i < 4; i++) join(i);
  CHECK(at == 4 && order[0] == 3 && order[1] == 2 && order[2] == 1 && order[3] == 0); OSSetThreadPriority(OSGetCurrentThread(), 16); CHECK(OSGetThreadPriority(OSGetCurrentThread()) == 16);
  run(0, leave, 41, 0, 16, ANY); CHECK(join(0) == 42 && OSIsThreadTerminated(&threads[0]));
  OSInitThreadQueue(&sleepers); started = counter = 0; for (int i = 0; i < 6; i++) run(i, sleeper, i, 0, 5, 1);
  for (int i = 0; i < 6; i++) untilWaiting(i); OSSleepTicks(TICKS_PER_MS * 2); CHECK(started == 6 && counter == 0); OSWakeupThread(&sleepers); for (int i = 0; i < 6; i++) join(i); CHECK(counter == 6);
  started = 0; run(0, suspended, 0, 0, 5, 1); while (!started) OSSleepTicks(TICKS_PER_MS / 4); untilSuspended(0); CHECK(counter == 6); CHECK(OSResumeThread(&threads[0]) == 1); join(0); CHECK(counter == 77);
  OSSetThreadName(&threads[0], "name"); CHECK(same(OSGetThreadName(&threads[0]), "name"));
  CHECK(!OSCreateThread(&threads[0], note, 0, 0, stacks[1], 4096, 32, 0));
  /* a game may set up a thread before it creates it, also where another one was before */
  static Thread later; Thread* both[2] = {&later, &threads[0]}; memset(&threads[0], 0, sizeof(Thread));
  for (int i = 0; i < 2; i++) {
    Thread* x = both[i];
    CHECK(OSSetThreadAffinity(x, 4) == 1 && ((u8*)x)[0x325] == 4 && ((u8*)x)[0x324] == 0); CHECK(OSSetThreadPriority(x, 9) == 1 && OSGetThreadPriority(x) == 9); CHECK(OSIsThreadTerminated(x) && OSResumeThread(x) == 0);
  }
  run(0, whichCore, 1, 0, 16, 2); join(0);
  __cpp_exception_init_ptr = beginThread; __cpp_exception_cleanup_ptr = endThread; run(0, leave, 1, 0, 16, ANY); CHECK(join(0) == 2); __cpp_exception_init_ptr = 0; __cpp_exception_cleanup_ptr = 0; CHECK(exceptions == 101);
  end();
}

/* --- locks ------------------------------------------------------------------------------------- */
static Mutex lock, fast; static Event event; static Semaphore room, full; static Cond cond; static Queue queue; static Message messages[4]; static u32 meeting[4]; static volatile u32 shared, inside, ring[4], readAt, writeAt, turn;
static int locked(int n, void* p) {
  for (int i = 0; i < 100; i++) {
    if (n & 1) OSLockMutex(&lock); else while (!OSTryLockMutex(&lock)) OSYieldThread();
    OSLockMutex(&lock); CHECK(++inside == 1); u32 v = shared; if (i % 7 == 0) OSYieldThread(); shared = v + 1; inside--; OSUnlockMutex(&lock); OSUnlockMutex(&lock);
    OSFastMutex_Lock(&fast); v = counter; if (i % 5 == 0) OSYieldThread(); counter = v + 1; OSFastMutex_Unlock(&fast);
    __ghsLock(); v = started; OSYieldThread(); started = v + 1; __ghsUnlock();
  } return 0;
}
static int make(int n, void* p) { for (int i = 1; i <= 100; i++) { OSWaitSemaphore(&room); ring[writeAt++ & 3] = i; OSSignalSemaphore(&full); } return 0; }
static int use(int n, void* p) { u32 sum = 0; for (int i = 1; i <= 100; i++) { OSWaitSemaphore(&full); u32 v = ring[readAt++ & 3]; CHECK(v == i); sum += v; OSSignalSemaphore(&room); } return sum; }
static int waiter(int n, void* p) { OSWaitEvent(&event); OSLockMutex(&lock); counter++; OSUnlockMutex(&lock); return 0; }
static int meet(int core, void* p) { for (int i = 0; i < core * 3; i++) OSYieldThread(); OSLockMutex(&lock); counter++; OSUnlockMutex(&lock); CHECK(OSWaitRendezvous(meeting, 7)); CHECK(counter == 3); return 0; }
static int inTurn(int n, void* p) { for (int i = 0; i < 20; i++) { OSLockMutex(&lock); while (turn % 3 != n) OSWaitCond(&cond, &lock); turn++; OSSignalCond(&cond); OSUnlockMutex(&lock); } return 0; }
static int send(int n, void* p) { for (int i = 0; i < 60; i++) { Message m = {{n, i, n * i, 0}}; CHECK(OSSendMessage(&queue, &m, 1)); } return 0; }
static int receive(int n, void* p) { u32 last[2] = {0, 0}, count = 0; for (int i = 0; i < 120; i++) { Message m; CHECK(OSReceiveMessage(&queue, &m, 1)); CHECK(m.w[0] < 2 && m.w[1] == last[m.w[0]] && m.w[2] == m.w[0] * m.w[1]); last[m.w[0]]++; count++; } return count; }
static int signalLater(int ms, void* p) { OSSleepTicks(TICKS_PER_MS * ms); OSSignalEvent(&event); return 0; }
static void locks(void) {
  begin("locks");
  OSInitMutex(&lock); OSFastMutex_Init(&fast, "fast"); shared = counter = started = inside = 0;
  for (int i = 0; i < 6; i++) run(i, locked, i, 0, 16, 1 << i % 3); for (int i = 0; i < 6; i++) join(i);
  CHECK(shared == 600 && counter == 600 && started == 600); CHECK(OSTryLockMutex(&lock)); OSUnlockMutex(&lock); CHECK(OSFastMutex_TryLock(&fast)); OSFastMutex_Unlock(&fast);
  OSInitSemaphore(&room, 4); OSInitSemaphore(&full, 0); readAt = writeAt = 0; run(0, make, 0, 0, 16, ANY); run(1, use, 0, 0, 16, ANY); join(0); CHECK(join(1) == 5050); CHECK(OSTryWaitSemaphore(&full) == 0 && OSTryWaitSemaphore(&room) == 4);
  /* events: "auto" lets one through, "manual" everybody */
  OSInitEvent(&event, 0, 1); OSSignalEvent(&event); CHECK(OSWaitEventWithTimeout(&event, 0) && !OSWaitEventWithTimeout(&event, 0));  /* an early signal is kept, for one thread */
  counter = 0; for (int i = 0; i < 4; i++) run(i, waiter, 0, 0, 5, ANY);
  OSSleepTicks(TICKS_PER_MS); CHECK(counter == 0); for (u32 i = 1; i <= 3; i++) { OSSignalEvent(&event); while (counter < i) OSSleepTicks(TICKS_PER_MS / 4); OSSleepTicks(TICKS_PER_MS); CHECK(counter == i); } OSSignalEventAll(&event); for (int i = 0; i < 4; i++) join(i); CHECK(counter == 4);
  OSInitEvent(&event, 0, 0); for (int i = 0; i < 4; i++) run(i, waiter, 0, 0, 5, ANY); OSSignalEvent(&event); for (int i = 0; i < 4; i++) join(i); CHECK(counter == 8); OSWaitEvent(&event); OSResetEvent(&event);
  CHECK(!OSWaitEventWithTimeout(&event, 0)); s64 t = OSGetSystemTime(); CHECK(!OSWaitEventWithTimeout(&event, 3000000)); CHECK(OSGetSystemTime() - t >= 3 * TICKS_PER_MS); run(0, signalLater, 1, 0, 5, ANY); CHECK(OSWaitEventWithTimeout(&event, 20000000000ll)); join(0);
  for (int k = 0; k < 10; k++) { OSInitRendezvous(meeting); counter = 0; for (int c = 0; c < 3; c++) run(c, meet, c, 0, 16, 1 << c); for (int c = 0; c < 3; c++) join(c); }
  OSInitCond(&cond); turn = 0; for (int i = 0; i < 3; i++) run(i, inTurn, i, 0, 16, ANY); for (int i = 0; i < 3; i++) join(i); CHECK(turn == 60);
  OSInitMessageQueue(&queue, messages, 4); run(0, send, 0, 0, 16, ANY); run(1, send, 1, 0, 16, ANY); run(2, receive, 0, 0, 16, ANY); join(0); join(1); CHECK(join(2) == 120);
  Message m = {{1}}, r; CHECK(!OSReceiveMessage(&queue, &r, 0)); for (int i = 1; i <= 4; i++) { m.w[0] = i; CHECK(OSSendMessage(&queue, &m, i == 4 ? 2 : 0)); } CHECK(!OSSendMessage(&queue, &m, 0)); u32 seen = 0; while (OSReceiveMessage(&queue, &r, 0)) seen = seen * 10 + r.w[0]; CHECK(seen == 4123);
  end();
}

/* --- timers ------------------------------------------------------------------------------------ */
static Alarm once, again, never; static volatile s64 rang; static volatile u32 rings, neverRings;
static void ring1(Alarm* a, void* c) { rang = OSGetSystemTime(); CHECK(OSGetAlarmUserData(a) == (void*)55); OSSignalEvent(&event); } static void ring2(Alarm* a, void* c) { if (++rings == 5) { OSCancelAlarm(a); OSSignalEvent(&event); } } static void ring3(Alarm* a, void* c) { neverRings++; }
static void timers(void) {
  begin("timers");
  s64 t = OSGetSystemTime(); OSSleepTicks(2 * TICKS_PER_MS); CHECK(OSGetSystemTime() - t >= 2 * TICKS_PER_MS);
  u32 hi, lo, hi2; do { __asm__ volatile("mftbu %0; mftb %1; mftbu %2" : "=r"(hi), "=r"(lo), "=r"(hi2)); } while (hi != hi2); CHECK(((u64)hi << 32 | lo) >= t + 2 * TICKS_PER_MS); /* the processor's own clock, and it must move */ u32 now; do __asm__ volatile("mftb %0" : "=r"(now)); while (now - lo < TICKS_PER_MS / 10);
  OSInitEvent(&event, 0, 1); OSCreateAlarm(&once); OSSetAlarmUserData(&once, (void*)55); t = OSGetSystemTime(); OSSetAlarm(&once, 2 * TICKS_PER_MS, ring1); OSWaitEvent(&event); CHECK(rang - t >= 2 * TICKS_PER_MS); CHECK(!OSCancelAlarm(&once));
  OSCreateAlarm(&never); int late = -1; do { late++; neverRings = 0; OSSetAlarm(&never, 2 * TICKS_PER_MS, ring3); if (OSCancelAlarm(&never)) break; OSSleepTicks(TICKS_PER_MS); } while (late < 1000);  /* too late: it rang already. Try again */
  CHECK(late < 1000);
  OSCreateAlarm(&again); t = OSGetTime(); OSSetPeriodicAlarm(&again, t, TICKS_PER_MS, ring2); OSWaitEvent(&event); CHECK(OSGetTime() - t >= 5 * TICKS_PER_MS); OSSleepTicks(3 * TICKS_PER_MS); CHECK(rings == 5); CHECK(neverRings == 0);
  int c[10]; OSTicksToCalendarTime(759941234ll * 62156250 + 62156250 / 2, c); OSReport("date %d-%02d-%02d %02d:%02d:%02d.%03d day %d of the week, %d of the year\n", c[5], c[4] + 1, c[3], c[2], c[1], c[0], c[8], c[6], c[7]);
  end();
}

/* --- files ------------------------------------------------------------------------------------- */
static u8 client[0x1700], block[0xA80]; static char big[70000]; static u32 stat[0x64 / 4], entry[0x164 / 4];
static void files(void) {
  begin("files"); u32 h = 0, d = 0; char b[32];
  CHECK(FSInit() == 0 && FSAddClient(client, 0) == 0); FSInitCmdBlock(block); CHECK(FSGetVolumeState(client) == 1); CHECK(FSGetCwd(client, block, b, sizeof b, ~0u) == 0 && b[0] == '/');
  CHECK(FSOpenFile(client, block, "/vol/content/Data/Numbers.BIN", "r", &h, 0) == 0);   /* the real name is data/numbers.bin */
  CHECK(FSGetStatFile(client, block, h, stat, 0) == 0 && stat[4] == 200000); u32 n, at = 0, wrong = 0;
  while ((s32)(n = FSReadFile(client, block, big, 4, 17000, h, 0, 0)) > 0) { for (u32 i = 0; i < n; i++) wrong += ((u32*)big)[i] != at + i; at += n; } CHECK(at == 50000 && !wrong);
  CHECK(FSSetPosFile(client, block, h, 199990, 0) == 0); CHECK(FSReadFile(client, block, big, 4, 100, h, 0, 0) == 2); CHECK(FSSetPosFile(client, block, h, 65534, 0) == 0); CHECK(FSReadFile(client, block, big, 1, 6, h, 0, 0) == 6 && big[1] == (char)(16383 & 255) && big[5] == 0); CHECK(FSCloseFile(client, block, h, 0) == 0);
  CHECK(FSGetStat(client, block, "/vol/content/data", stat, 0) == 0 && stat[0] == 0x80000000 && stat[4] == 0); CHECK(FSGetStat(client, block, "/vol/content/data/../data/small.txt", stat, 0) == 0 && stat[4] == 6);
  CHECK(FSOpenFile(client, block, "/vol/content/none", "r", &h, 8) == -6 && FSGetLastError(client) == -0x30017); CHECK(FSOpenFile(client, block, "/vol/content/data", "r", &h, ~0u) == -7); CHECK(FSOpenDir(client, block, "/vol/content/data/small.txt", &d, ~0u) == -8);
  CHECK(FSOpenFile(client, block, "/vol/content/../../../../../../etc/passwd", "r", &h, ~0u) == -6 && FSOpenFile(client, block, "/etc/passwd", "r", &h, ~0u) == -6 && FSOpenFile(client, block, "/vol/content/link", "r", &h, ~0u) == -6); /* nothing outside */
  CHECK(FSOpenFile(client, block, "/vol/content/data/small.txt", "w", &h, ~0u) == -10);  /* the game itself is never changed */
  CHECK(FSOpenDir(client, block, "/vol/content/data", &d, 0) == 0); u32 count = 0, bytes = 0; while (FSReadDir(client, block, d, entry, 0) == 0) { count++; bytes += entry[4]; CHECK(((char*)entry)[0x64]); } CHECK(count == 3 && bytes == 200006); CHECK(FSCloseDir(client, block, d, 0) == 0);
  CHECK(FSOpenFile(client, block, "/vol/save/slot", "w+", &h, 0) == 0); CHECK(FSWriteFile(client, block, "hello save", 1, 10, h, 0, 0) == 10); CHECK(FSSetPosFile(client, block, h, 6, 0) == 0); memset(b, 0, 32); CHECK(FSReadFile(client, block, b, 1, 20, h, 0, 0) == 4 && same(b, "save")); FSCloseFile(client, block, h, 0);
  CHECK(FSOpenFile(client, block, "/vol/save/slot", "a", &h, 0) == 0); CHECK(FSWriteFile(client, block, "!", 1, 1, h, 0, 0) == 1); FSCloseFile(client, block, h, 0); CHECK(FSGetStat(client, block, "/vol/save/slot", stat, 0) == 0 && stat[4] == 11);
  FSDelClient(client, 0); end();
}

/* --- the rest ---------------------------------------------------------------------------------- */
static void bye(void) { OSReport("cleaned up\n"); }
static void rest(void) {
  begin("rest"); void* m; __ghs_mtx_init(&m); __ghs_mtx_lock(&m); __ghs_mtx_lock(&m); __ghs_mtx_unlock(&m); __ghs_mtx_unlock(&m); __ghs_mtx_dst(&m); CHECK(!m); __gh_set_errno(12); CHECK(__gh_get_errno() == 12);
  CHECK(__gh_FOPEN_MAX == 100); __ghs_flock_file(*__ghs_flock_ptr(&_iob[1])); __ghs_funlock_file(*__ghs_flock_ptr(&_iob[1])); CHECK(OSGetSystemInfo()[0] == 248625000);
  u32 lib; int (*f)(char*, u32, const char*, ...); char b[8]; CHECK(OSDynLoad_Acquire("coreinit.rpl", &lib) == 0 && OSDynLoad_FindExport(lib, 0, "__os_snprintf", &f) == 0); f(b, 8, "%d", 77); CHECK(same(b, "77"));
  /* the window for error messages: there, and hidden */
  int (*state)(void) = 0, (*code)(void) = 0; void (*version)(int) = 0; CHECK(OSDynLoad_Acquire("erreula.rpl", &lib) == 0);
  OSDynLoad_FindExport(lib, 0, "ErrEulaSetVersion__3RplFi", &version); OSDynLoad_FindExport(lib, 0, "ErrEulaGetStateErrorViewer__3RplFv", &state); OSDynLoad_FindExport(lib, 0, "ErrEulaGetResultCode__3RplFv", &code);
  version(2); CHECK(state() == 0 && code() == -1);
  struct { char name[64]; u32 access, type, error, size; void* to; } s[2]; u32 v[2] = {99, 99}; memset(s, 0, sizeof s); __os_snprintf(s[0].name, 64, "cafe.language"); __os_snprintf(s[1].name, 64, "cafe.nothing"); s[0].size = s[1].size = 4; s[0].to = &v[0]; s[1].to = &v[1];
  int u = UCOpen(); CHECK(UCReadSysConfig(u, 2, s) != 0 && v[0] == 1 && !s[0].error && s[1].error && v[1] == 99); UCClose(u); u8 p[0x46]; CHECK(MCP_GetSysProdSettings(MCP_Open(), p) == 0 && p[3] == 4);  /* our made-up game is European */
  end(); __atexit_cleanup = bye;
}

void start(void) { memory(); text(); threading(); locks(); timers(); spinning(); files(); rest(); OSReport(failures ? "SOMETHING FAILED\n" : "ALL PARTS OK\n"); exit(failures ? 1 : 0); }
