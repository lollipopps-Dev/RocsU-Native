/* RocsU Native's own test: a game changes its sounds in a thread of its own, once for every piece of sound. It must get its turn before the next piece,
   also when all three cores are busy with other things. Otherwise volumes slide too far, and the sound goes on and off. No Nintendo code. */
typedef unsigned int u32; typedef long long s64;
extern void OSReport(const char*, ...), OSSleepTicks(s64), exit(int), AXInit(void), OSInitSemaphore(void*, int); extern s64 OSGetSystemTime(void);
extern int AXRegisterAppFrameCallback(void (*)(void)), OSCreateThread(void*, void*, int, void*, void*, u32, int, u32), OSResumeThread(void*), OSSignalSemaphore(void*), OSWaitSemaphore(void*);
static u32 threads[4][0x6A0 / 4] __attribute__((aligned(64))), stacks[4][0x1000] __attribute__((aligned(64))), semaphore[16];
static volatile u32 asked, answered, late, spin[3], some = 1000;   /* elf2rpl wants a data section */
static void piece(void) { if (asked != answered) late++; asked++; OSSignalSemaphore(semaphore); }
static int changes(void) { for (;;) { OSWaitSemaphore(semaphore); for (u32 k = 0; k < some; k++) OSGetSystemTime(); answered++; } }
static int busy(int n) { for (;;) if (++spin[n] % 50 == 0) OSGetSystemTime(); }
int start(void) {
  s64 began = OSGetSystemTime();                    /* the work of one piece is what this machine can do in 0.6 ms, or 500 calls: enough for several turns */
  for (u32 k = 0; k < 1000; k++) OSGetSystemTime();
  u32 took = (u32)(OSGetSystemTime() - began);
  some = took ? 62156u / took * 640 + 62156u % took * 640 / took : 500;
  if (some > 500) some = 500;
  if (some < 100) some = 100;
  OSInitSemaphore(semaphore, 0);
  OSCreateThread(threads[3], changes, 0, 0, stacks[3] + 0x1000, 0x4000, 4, 1 << 2); OSResumeThread(threads[3]);
  for (int n = 0; n < 3; n++) { OSCreateThread(threads[n], busy, n, 0, stacks[n] + 0x1000, 0x4000, 20, 1 << n); OSResumeThread(threads[n]); }
  AXInit(); AXRegisterAppFrameCallback(piece);
  while (asked < 300) OSSleepTicks(62156250 / 500);
  if (late * 5 > asked) OSReport("too late for %u of %u pieces\n", late, asked);
  else OSReport("in time\n");
  if (!spin[0] && !spin[1] && !spin[2]) OSReport("the others never ran\n");
  exit(0);
}
