/* RocsU Native's own test of three cores that work at the same time. No Nintendo code. Everything that games use to share work, as fast as it goes, and then the sums must be right. */
typedef unsigned int u32; typedef long long s64; typedef unsigned char u8;
typedef struct { u32 w[0x6A0 / 4]; } __attribute__((aligned(8))) Thread;
typedef struct { u32 w[0x2C / 4]; } Mutex; typedef struct { u32 w[0x24 / 4]; } Event; typedef struct { u32 w[0x20 / 4]; } Semaphore; typedef struct { u32 w[0x3C / 4]; } Queue; typedef struct { u32 w[4]; } Message; typedef struct { u32 w[0x58 / 4]; } __attribute__((aligned(8))) Alarm;
extern void OSReport(const char*, ...); extern int OSCreateThread(Thread*, int (*)(int, void*), int, void*, void*, u32, int, u32), OSResumeThread(Thread*), OSSuspendThread(Thread*), OSJoinThread(Thread*, int*), OSSetThreadPriority(Thread*, int), OSSetThreadAffinity(Thread*, u32);
extern u32 OSGetCoreId(void); extern s64 OSGetSystemTime(void); extern void OSSleepTicks(s64), OSYieldThread(void);
extern void OSInitMutex(Mutex*), OSLockMutex(Mutex*), OSUnlockMutex(Mutex*); extern void OSInitEvent(Event*, int, int), OSSignalEvent(Event*), OSWaitEvent(Event*); extern void OSInitSemaphore(Semaphore*, int); extern int OSWaitSemaphore(Semaphore*), OSSignalSemaphore(Semaphore*);
extern void OSInitMessageQueue(Queue*, Message*, int); extern int OSSendMessage(Queue*, Message*, int), OSReceiveMessage(Queue*, Message*, int); extern void OSCreateAlarm(Alarm*); extern int OSSetPeriodicAlarm(Alarm*, s64, s64, void (*)(Alarm*, void*)), OSCancelAlarm(Alarm*); extern s64 OSGetTime(void);
#define MS 62156
static volatile u32 failures;
#define CHECK(x) do { if (!(x)) { failures++; OSReport("FAILED: line %d: %s\n", __LINE__, #x); } } while (0)
static Thread threads[4]; static u8 stacks[4][8192] __attribute__((aligned(16)));
static void run(int n, int (*f)(int, void*), int a, u32 cores) { CHECK(OSCreateThread(&threads[n], f, a, 0, stacks[n] + sizeof stacks[n], sizeof stacks[n], 16, cores)); CHECK(OSResumeThread(&threads[n]) == 1); }
static int join(int n) { int r = -1; CHECK(OSJoinThread(&threads[n], &r)); return r; }
static u32 add(volatile u32* p, u32 n) { u32 v; __asm__ volatile("1: lwarx %0,0,%1\n add %0,%0,%2\n stwcx. %0,0,%1\n bne- 1b" : "=&r"(v) : "r"(p), "r"(n) : "cr0", "memory"); return v; }
/* a lock of the program's own, as games have them */
static volatile u32 spin; static void take(void) { u32 v; __asm__ volatile("1: lwarx %0,0,%1\n cmpwi %0,0\n bne- 1b\n stwcx. %2,0,%1\n bne- 1b\n isync" : "=&r"(v) : "r"(&spin), "r"(1) : "cr0", "memory"); } static void give(void) { __asm__ volatile("sync" ::: "memory"); spin = 0; }

static volatile u32 total, inside, plain, locked, ready[3], stop, beats, moved; static Mutex lock; static Event ping, pong; static Semaphore jobs, done; static Queue queue; static Message room[8]; static volatile u32 work[64], first, last;
static int atomics(int n, void* p) { CHECK(OSGetCoreId() == n); for (int i = 0; i < 20000; i++) { add(&total, 1); if (i % 8 == 0) { take(); CHECK(++inside == 1); plain++; inside--; give(); } } return 0; }
static int mutexes(int n, void* p) { for (int i = 0; i < 12000; i++) { OSLockMutex(&lock); if (i % 5 == 0) { OSLockMutex(&lock); OSUnlockMutex(&lock); } u32 v = locked; for (volatile int k = 0; k < i % 16; k++) {} locked = v + 1; OSUnlockMutex(&lock); } return 0; }
/* Two cores want a new lock at the same moment, again and again. Nobody gives it back later, so a wake-up that gets lost is never made up for: then it stands still. */
static Mutex once; static volatile u32 here[2];
static void meet(int n, u32 i) { __asm__ volatile("sync"); here[n] = i; while (here[!n] < i) {} __asm__ volatile("sync"); }
static int pairs(int n, void* p) { for (u32 i = 0; i < 20000; i++) { if (!n) OSInitMutex(&once); meet(n, 2 * i + 1); OSLockMutex(&once); for (volatile u32 k = 0; k < i % 7; k++) {} OSUnlockMutex(&once); meet(n, 2 * i + 2); } return 0; }
static int answers(int n, void* p) { for (int i = 0; i < 2000; i++) { OSWaitEvent(&ping); plain++; OSSignalEvent(&pong); } return 0; }
static int worker(int n, void* p) { u32 sum = 0; for (;;) { OSWaitSemaphore(&jobs); u32 k = work[(add(&first, 1) - 1) & 63]; if (!k) return sum; for (volatile u32 i = 0; i < k % 50; i++) {} sum += k; OSSignalSemaphore(&done); } }
static int sender(int n, void* p) { for (int i = 0; i < 2000; i++) { Message m = {{n, i, n ^ i, 0}}; OSSendMessage(&queue, &m, 1); } return 0; }
static int endless(int n, void* p) { while (!stop) { moved++; if (n) OSGetCoreId(); } return 9; }
/* As LEGO City Undercover does while it loads: thousands of copies in a row, and the graphics chip should know about each. */
extern void* OSBlockMove(void*, const void*, u32, int); extern void DCFlushRange(void*, u32); static u8 pile[2][65536] __attribute__((aligned(64)));
static int copies(int n, void* p) { u32 k = 0; while (!stop) { moved++; pile[n][k & 32767] = k; OSBlockMove(pile[n] + 32768, pile[n], 32768, 1); CHECK(pile[n][32768 + (k & 32767)] == (u8)k); DCFlushRange(pile[n], 4096); k++; } return 0; }
static void beat(Alarm* a, void* c) { beats++; }
/* So much work that taking turns would need three times as long as one core alone. */
static int busy(int n, void* p) { u32 h = n; for (u32 i = 0; i < 3000000; i++) h = h * 31 + (h >> 7) + i; return h; }

static u32 used = 1; extern void exit(int);  /* our tool wants a data section that is not empty */
void start(void) {
  OSInitMutex(&lock);
  for (int c = 0; c < 3; c++) run(c, atomics, c, 1 << c); for (int c = 0; c < 3; c++) join(c);
  CHECK(total == 60000 && plain == 7500); OSReport("one memory for all: %s\n", failures ? "FAILED" : "ok");
  for (int c = 0; c < 4; c++) run(c, mutexes, c, c < 3 ? 1 << c : 7); for (int c = 0; c < 4; c++) join(c);
  CHECK(locked == 48000); run(0, pairs, 0, 1); run(1, pairs, 1, 2); join(0); join(1); OSReport("locks: %s\n", failures ? "FAILED" : "ok");
  OSInitEvent(&ping, 0, 1); OSInitEvent(&pong, 0, 1); plain = 0; run(0, answers, 0, 4); for (u32 i = 1; i <= 2000; i++) { OSSignalEvent(&ping); OSWaitEvent(&pong); CHECK(plain == i); } join(0); OSReport("to and fro: %s\n", failures ? "FAILED" : "ok");
  OSInitSemaphore(&jobs, 0); OSInitSemaphore(&done, 0); for (int c = 0; c < 3; c++) run(c, worker, c, 1 << c);
  u32 all = 0; for (u32 round = 0; round < 300; round++) { u32 n = 1 + round % 20; for (u32 i = 0; i < n; i++) { u32 k = round * 20 + i + 1; work[last++ & 63] = k; all += k; OSSignalSemaphore(&jobs); } for (u32 i = 0; i < n; i++) OSWaitSemaphore(&done); }
  for (int c = 0; c < 3; c++) { work[last++ & 63] = 0; } for (int c = 0; c < 3; c++) OSSignalSemaphore(&jobs); for (int c = 0; c < 3; c++) all -= join(c); CHECK(all == 0); OSReport("jobs: %s\n", failures ? "FAILED" : "ok");
  OSInitMessageQueue(&queue, room, 8); run(0, sender, 0, 1); run(1, sender, 1, 2); run(2, sender, 2, 4); u32 next[3] = {0, 0, 0}; for (int i = 0; i < 6000; i++) { Message m; OSReceiveMessage(&queue, &m, 1); CHECK(m.w[0] < 3 && m.w[1] == next[m.w[0]] && m.w[2] == (m.w[0] ^ m.w[1])); next[m.w[0]]++; } for (int c = 0; c < 3; c++) join(c); OSReport("messages: %s\n", failures ? "FAILED" : "ok");
  /* after OSSuspendThread, a thread on another core stands still */
  for (int n = 0; n < 2; n++) { stop = 0; run(0, endless, n, 4); for (int i = 0; i < 100; i++) { u32 from = moved; while (moved == from) {} CHECK(OSSuspendThread(&threads[0]) == 0); from = moved; for (volatile int k = 0; k < 500; k++) {} CHECK(moved == from); CHECK(OSResumeThread(&threads[0]) == 1); } stop = 1; CHECK(join(0) == 9); } OSReport("standing still: %s\n", failures ? "FAILED" : "ok");
  static Alarm alarm; OSCreateAlarm(&alarm); OSSetPeriodicAlarm(&alarm, OSGetTime(), MS / 4, beat); stop = 0; run(0, endless, 0, 1); run(1, endless, 1, 4); for (int i = 0; i < 40; i++) OSSleepTicks(MS / 2); stop = 1; join(0); join(1); OSCancelAlarm(&alarm); CHECK(beats >= 10); OSReport("timers beside work: %s\n", failures ? "FAILED" : "ok");
  /* threads that copy all the time must not keep the others from the system */
  stop = 0; run(0, copies, 0, 1); run(2, copies, 1, 4); s64 worst = 0, sum = 0; for (int i = 0; i < 20000; i++) { const s64 from = OSGetSystemTime(); OSSignalSemaphore(&done); const s64 took = OSGetSystemTime() - from; sum += took; if (took > worst) worst = took; } stop = 1; join(0); join(2);
  OSReport("the longest wait for the system: %d us, all together %d us\n", (int)((float)(u32)worst * 1000.f / MS), (int)((float)(u32)sum * 1000.f / MS));
  s64 t = OSGetSystemTime(); run(1, busy, 1, 2); int right = join(1); s64 alone = OSGetSystemTime() - t;
  t = OSGetSystemTime(); for (int c = 0; c < 3; c++) run(c, busy, 1, 1 << c); for (int c = 0; c < 3; c++) CHECK(join(c) == right); s64 together = OSGetSystemTime() - t;
  OSReport("%s\n", failures ? "SOMETHING FAILED" : "ALL PARTS OK"); OSReport("three times the work took %d%% of the time\n", (int)((float)(u32)(together >> 8) * 100.f / (float)(u32)(alone >> 8))); exit(failures ? 1 : used - 1);
}
