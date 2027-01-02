/* RocsU Native's own test of system functions that came later: files at a place, folders, other names, files for a short time, functions that are called
   when a file was read, stopping a thread, locks of streams, the fast memory of a core, the network that is not there, older sound functions, and
   graphics memory that the library gets by itself ("GX2R"). It checks itself, and its output is always the same. No Nintendo code. */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef signed short s16; typedef unsigned long long u64; typedef long long s64;
typedef struct { u32 w[0x6A0 / 4]; } __attribute__((aligned(8))) Thread;
typedef struct Voice { u32 w[0x58 / 4]; } Voice;
typedef struct { u16 format, loops; u32 loop, end, at; const void* start; } Offsets;
extern void OSReport(const char*, ...), exit(int), OSSleepTicks(s64);
extern int OSCreateThread(Thread*, int (*)(int, void*), int, void*, void*, u32, int, u32), OSResumeThread(Thread*), OSSuspendThread(Thread*), OSJoinThread(Thread*, int*), OSIsThreadSuspended(Thread*); extern void OSCancelThread(Thread*), OSTestThreadCancel(void); extern u32 OSGetThreadAffinity(Thread*);
extern void FSTimeToCalendarTime(u64, int*);
extern int FSInit(void), FSAddClient(void*, u32), FSDelClient(void*, u32); extern void FSInitCmdBlock(void*);
extern int FSOpenFile(void*, void*, const char*, const char*, u32*, u32), FSCloseFile(void*, void*, u32, u32), FSReadFile(void*, void*, void*, u32, u32, u32, u32, u32), FSWriteFile(void*, void*, const void*, u32, u32, u32, u32, u32);
extern int FSReadFileWithPos(void*, void*, void*, u32, u32, u32, u32, u32, u32), FSWriteFileWithPos(void*, void*, const void*, u32, u32, u32, u32, u32, u32), FSReadFileWithPosAsync(void*, void*, void*, u32, u32, u32, u32, u32, u32, void*), FSFlushFile(void*, void*, u32, u32);
extern int FSMakeDir(void*, void*, const char*, u32), FSRemove(void*, void*, const char*, u32), FSRename(void*, void*, const char*, const char*, u32), FSGetStat(void*, void*, const char*, u32*, u32);
extern int SAVEInit(void), SAVEInitSaveDir(u8), SAVEMakeDir(void*, void*, u8, const char*, u32), SAVERemove(void*, void*, u8, const char*, u32), SAVERename(void*, void*, u8, const char*, const char*, u32), SAVEOpenFile(void*, void*, u8, const char*, const char*, u32*, u32), SAVEGetStat(void*, void*, u8, const char*, u32*, u32);
extern int TEMPInit(void), TEMPCreateAndInitTempDir(u32, u32, u64*), TEMPShutdownTempDir(u64), TEMPOpenFile(void*, void*, u64, const char*, const char*, u32*, u32), TEMPMakeDir(void*, void*, u64, const char*, u32), TEMPGetStat(void*, void*, u64, const char*, u32*, u32), TEMPRename(void*, void*, u64, const char*, const char*, u32), TEMPRemove(void*, void*, u64, const char*, u32), TEMPGetFreeSpaceSize(void*, void*, u64, u64*, u32);
extern void __ghs_flock_create(u32*), __ghs_flock_destroy(u32), __ghs_flock_file(u32), __ghs_funlock_file(u32); extern int __ghs_ftrylock_file(u32); extern int* __gh_errno_ptr(void); extern void __gh_set_errno(int);
extern void (*__atexit_cleanup)(void); extern void (*__stdio_cleanup)(void);
extern void* LCAlloc(u32); extern void LCDealloc(void*); extern u32 LCGetAllocatableSize(void);
extern void* MEMCreateExpHeapEx(void*, u32, u32); extern void* MEMAllocFromExpHeapEx(void*, u32, int); extern void MEMFreeToExpHeap(void*, void*); extern u32 MEMGetTotalFreeSizeForExpHeap(void*), MEMGetAllocatableSizeForExpHeapEx(void*, int);
extern int Initialize__Q2_2nn2acFv(void), Connect__Q2_2nn2acFv(void), IsApplicationConnected__Q2_2nn2acFPb(u8*), Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam(void*); extern u32 GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result(int*);
extern void AXInit(void), AXQuit(void), AXFreeVoice(Voice*), AXSetVoiceState(Voice*, u32), AXSetVoiceOffsets(Voice*, const Offsets*), AXGetVoiceOffsets(Voice*, Offsets*), AXSetVoiceLoopOffset(Voice*, u32), AXSetVoiceEndOffset(Voice*, u32), AXSetVoiceSamplesAddr(Voice*, const void*);
extern int AXIsInit(void), AXCheckVoiceOffsets(const Offsets*), AXVoiceBegin(Voice*), AXVoiceEnd(Voice*), AXVoiceIsProtected(Voice*), AXSetVoiceMix(Voice*, const void*); extern Voice* AXAcquireVoice(u32, void (*)(Voice*), u32); extern void* AXRegisterFrameCallback(void (*)(void));
extern void AXFXMultiChReverbCallback(int**, void*, u32*);
extern void GX2RSetAllocator(void* (*)(u32, u32, u32), void (*)(u32, void*)), GX2RDestroyBufferEx(u32*, u32), GX2RUnlockBufferEx(u32*, u32), GX2RDestroySurfaceEx(u32*, u32), GX2RUnlockSurfaceEx(u32*, int, u32);
extern int GX2RCreateBuffer(u32*), GX2RCreateSurface(u32*, u32), GX2RCreateSurfaceUserMemory(u32*, void*, void*, u32); extern void *GX2RLockBufferEx(u32*, u32), *GX2RLockSurfaceEx(u32*, int, u32);
extern void GX2InitSampler(u32*, int, int), GX2InitSamplerFilterAdjust(u32*, int, int, int);

static volatile u32 failures; static const char* part;
#define CHECK(x) do { if (!(x)) { failures++; OSReport("FAILED: %s, line %d: %s\n", part, __LINE__, #x); } } while (0)
#define PART(name) part = name
static void end(void) { OSReport("%s: %s\n", part, failures ? "FAILED" : "ok"); }
#define MS 62156
static Thread threads[2]; static u8 stacks[2][8192] __attribute__((aligned(16)));
static void run(int n, int (*f)(int, void*), int a) { CHECK(OSCreateThread(&threads[n], f, a, 0, stacks[n] + sizeof stacks[n], sizeof stacks[n], 16, 7)); CHECK(OSResumeThread(&threads[n]) == 1); }
static int join(int n) { int r = 77; CHECK(OSJoinThread(&threads[n], &r)); return r; }

static u32 client[0x1700 / 4] __attribute__((aligned(64))), block[0xA80 / 4] __attribute__((aligned(64))), numbers[64] __attribute__((aligned(64)));
enum { NOT_FOUND = -6, EXISTS = -5, ALL = ~0 };
static volatile u32 heard, heardResult, heardValue;
static void wasRead(void* c, void* b, int result, void* value) { if (c == client && b == block) { heardResult = result; heardValue = *(u32*)value; heard++; } }
static void files(void) {
  PART("files");
  u32 f = 0, stat[0x64 / 4]; static u32 value = 4711;
  CHECK(!FSAddClient(client, 0)); FSInitCmdBlock(block);
  CHECK(!FSOpenFile(client, block, "/vol/content/data/numbers.bin", "r", &f, ALL));
  CHECK(FSReadFileWithPos(client, block, numbers, 4, 8, 400, f, 0, ALL) == 8 && numbers[0] == 100 && numbers[7] == 107);
  CHECK(FSReadFile(client, block, numbers, 4, 1, f, 0, ALL) == 1 && numbers[0] == 108);  /* it goes on from there */
  struct { void (*function)(void*, void*, int, void*); void* value; void* queue; } how = {wasRead, &value, 0};
  CHECK(!FSReadFileWithPosAsync(client, block, numbers, 4, 5, 4000, f, 0, ALL, &how));
  for (int n = 0; !heard && n < 20000; n++) OSSleepTicks(MS);
  CHECK(heard == 1 && heardResult == 5 && heardValue == 4711 && numbers[4] == 1004);
  CHECK(!FSCloseFile(client, block, f, ALL));
  CHECK(!SAVEInit() && !SAVEInitSaveDir(255));
  CHECK(!FSMakeDir(client, block, "/vol/save/common/one", ALL)); CHECK(FSMakeDir(client, block, "/vol/save/common/one", ALL) == EXISTS); CHECK(FSMakeDir(client, block, "/vol/save/common/no/two", ALL) == NOT_FOUND);
  CHECK(!SAVEMakeDir(client, block, 255, "two", ALL));
  CHECK(!SAVEOpenFile(client, block, 255, "one/a", "w", &f, ALL));
  for (u32 k = 0; k < 64; k++) numbers[k] = k;
  CHECK(FSWriteFile(client, block, numbers, 4, 16, f, 0, ALL) == 16); numbers[0] = 99; CHECK(FSWriteFileWithPos(client, block, numbers, 4, 1, 8, f, 0, ALL) == 1); CHECK(!FSFlushFile(client, block, f, ALL) && !FSCloseFile(client, block, f, ALL));
  CHECK(!SAVERename(client, block, 255, "one/a", "two/b", ALL)); CHECK(SAVEGetStat(client, block, 255, "one/a", stat, ALL) == NOT_FOUND); CHECK(!SAVEGetStat(client, block, 255, "two/b", stat, ALL) && stat[4] == 64);
  CHECK(!FSRename(client, block, "/vol/save/common/two/b", "/vol/save/common/b", ALL)); CHECK(!SAVERemove(client, block, 255, "two", ALL)); CHECK(SAVERemove(client, block, 255, "two", ALL) == NOT_FOUND);
  CHECK(!SAVEOpenFile(client, block, 255, "b", "r", &f, ALL)); CHECK(FSReadFile(client, block, numbers, 4, 16, f, 0, ALL) == 16 && numbers[1] == 1 && numbers[2] == 99 && numbers[3] == 3); FSCloseFile(client, block, f, ALL);
  CHECK(!FSRemove(client, block, "/vol/save/common/b", ALL)); CHECK(FSRemove(client, block, "/vol/content/data/small.txt", ALL) != 0); CHECK(!FSGetStat(client, block, "/vol/content/data/small.txt", stat, ALL));
  end();
}
static void temporary(void) {
  PART("temporary files");
  u64 a = 0, b = 0, room = 0; u32 f, stat[0x64 / 4];
  CHECK(!TEMPInit() && !TEMPCreateAndInitTempDir(1 << 20, 0, &a) && !TEMPCreateAndInitTempDir(1 << 20, 0, &b) && a != b);
  CHECK(!TEMPGetFreeSpaceSize(client, block, a, &room, ALL) && room > 1 << 20);
  CHECK(!TEMPMakeDir(client, block, a, "x", ALL) && !TEMPOpenFile(client, block, a, "x/y", "w", &f, ALL)); CHECK(FSWriteFile(client, block, numbers, 4, 3, f, 0, ALL) == 3 && !FSCloseFile(client, block, f, ALL));
  CHECK(!TEMPRename(client, block, a, "x/y", "z", ALL) && !TEMPGetStat(client, block, a, "z", stat, ALL) && stat[4] == 12 && TEMPGetStat(client, block, b, "z", stat, ALL) == NOT_FOUND);
  CHECK(!TEMPRemove(client, block, a, "x", ALL) && !TEMPShutdownTempDir(a) && TEMPGetStat(client, block, a, "z", stat, ALL) == NOT_FOUND && !TEMPShutdownTempDir(b));
  CHECK(!FSDelClient(client, 0));
  end();
}

static volatile u32 turns, stream, went;
static int endless(int a, void* b) { for (;;) { turns++; OSTestThreadCancel(); OSSleepTicks(MS); } }
static int tries(int a, void* b) { return __ghs_ftrylock_file(stream); }
static void system(void) {
  PART("threads and time");
  int when[10];
  FSTimeToCalendarTime(12010ull * 86400 * 1000000 + 3601500250ull, when);
  CHECK(when[0] == 1 && when[1] == 0 && when[2] == 1 && when[3] == 18 && when[4] == 10 && when[5] == 2012 && when[6] == 0 && when[7] == 322 && when[8] == 500 && when[9] == 250);
  CHECK(OSCreateThread(&threads[0], endless, 0, 0, stacks[0] + sizeof stacks[0], sizeof stacks[0], 16, 2)); CHECK(OSIsThreadSuspended(&threads[0]) && OSGetThreadAffinity(&threads[0]) == 2);
  OSResumeThread(&threads[0]); CHECK(!OSIsThreadSuspended(&threads[0])); while (turns < 3) OSSleepTicks(MS);
  OSCancelThread(&threads[0]); CHECK(join(0) == -1);
  __gh_set_errno(5); CHECK(*__gh_errno_ptr() == 5);
  u32 one, two; __ghs_flock_create(&one); __ghs_flock_create(&two); CHECK(one != two); stream = one;
  __ghs_flock_file(one); CHECK(!__ghs_ftrylock_file(one)); run(0, tries, 0); CHECK(join(0) == -1); __ghs_funlock_file(one); __ghs_funlock_file(one);
  run(0, tries, 0); CHECK(join(0) == 0); __ghs_flock_destroy(one); __ghs_flock_destroy(two);
  end();
  PART("memory");
  const u32 all = LCGetAllocatableSize(); u8 *a = LCAlloc(1000), *b = LCAlloc(512);
  CHECK(all == 16384 && a && b - a == 1024 && !((u32)a & 31) && LCGetAllocatableSize() == all - 1536); a[0] = 1; b[511] = 2; CHECK(a[0] == 1 && b[511] == 2);
  LCDealloc(a); LCDealloc(b); CHECK(LCGetAllocatableSize() == all && !LCAlloc(all + 1));
  static u8 arena[16384] __attribute__((aligned(64))); void* heap = MEMCreateExpHeapEx(arena, sizeof arena, 0); const u32 before = MEMGetTotalFreeSizeForExpHeap(heap);
  void *x = MEMAllocFromExpHeapEx(heap, 2000, 4), *y = MEMAllocFromExpHeapEx(heap, 2000, 4); MEMFreeToExpHeap(heap, x);
  CHECK(MEMGetTotalFreeSizeForExpHeap(heap) > MEMGetAllocatableSizeForExpHeapEx(heap, 4) + 1900 && MEMGetTotalFreeSizeForExpHeap(heap) < before); MEMFreeToExpHeap(heap, y); CHECK(MEMGetTotalFreeSizeForExpHeap(heap) == before);
  end();
  PART("no network");
  u8 on = 1; int r;
  CHECK(Initialize__Q2_2nn2acFv() >= 0 && Connect__Q2_2nn2acFv() < 0 && IsApplicationConnected__Q2_2nn2acFPb(&on) >= 0 && !on);
  r = Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam(arena); CHECK(r < 0 && GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result(&r) / 10000 == 115);
  end();
}

static volatile u32 pieces, protectedInside; static Voice* volatile voice;
static void piece(void) { pieces++; if (voice && AXVoiceIsProtected(voice)) protectedInside++; }
static void waitPieces(u32 n) { const u32 from = pieces; for (int k = 0; pieces - from < n && k < 20000; k++) OSSleepTicks(MS); CHECK(pieces - from >= n); }
static int other(int a, void* b) { return AXVoiceIsProtected(voice) * 2 + (AXVoiceBegin(voice) == -1); }
static void sound(void) {
  PART("sound");
  static s16 samples[4096] __attribute__((aligned(64)));
  CHECK(!AXIsInit()); AXInit(); CHECK(AXIsInit());
  CHECK(!AXRegisterFrameCallback(piece)); waitPieces(3);
  Voice* v = AXAcquireVoice(5, 0, 0); CHECK(v);
  Offsets o = {10, 1, 100, 2000, 0, samples}, now; AXSetVoiceOffsets(v, &o); CHECK(AXCheckVoiceOffsets(&o));
  AXSetVoiceLoopOffset(v, 200); AXSetVoiceEndOffset(v, 3000); AXGetVoiceOffsets(v, &now); CHECK(now.loop == 200 && now.end == 3000 && now.at == 0);
  waitPieces(3); AXSetVoiceSamplesAddr(v, samples + 64); AXGetVoiceOffsets(v, &now); CHECK(now.start == samples + 64 && now.at == (u32)-64 && now.end == 3000 - 64);  /* the same sound, counted from another place */
  waitPieces(3); AXGetVoiceOffsets(v, &now); CHECK(now.start == samples + 64 && now.at == (u32)-64 && now.end == 3000 - 64);  /* and still so after the next pieces of sound */
  o.start = (void*)0x1FFFFF00; CHECK(!AXCheckVoiceOffsets(&o));
  voice = v;
  CHECK(AXVoiceBegin(v) == 1 && AXVoiceBegin(v) == 2 && !AXVoiceIsProtected(v)); run(0, other, 0); CHECK(join(0) == 3); waitPieces(2); CHECK(protectedInside);
  CHECK(AXVoiceEnd(v) == 1 && AXVoiceEnd(v) == 0); run(0, other, 0); CHECK(join(0) == 0); voice = 0;
  u16 mix[16] = {0x8000, 0, 0x4000, 0}; CHECK(!AXSetVoiceMix(v, mix));
  AXFreeVoice(v); CHECK(AXRegisterFrameCallback(0) == piece);
  int echo[2][96], *channels[2] = {echo[0], echo[1]}; u32 info[2] = {2, 96}; for (int k = 0; k < 96; k++) echo[0][k] = echo[1][k] = k; AXFXMultiChReverbCallback(channels, 0, info); CHECK(!echo[0][95] && !echo[1][50]);
  AXQuit(); end();
}

static u8 room[1 << 20] __attribute__((aligned(4096))); static u32 used, given, lastFlags, lastAlign; static void* taken;
static void* give(u32 flags, u32 size, u32 align) { lastFlags = flags; lastAlign = align; used = (used + align - 1) & -align; void* p = room + used; used += size; if (used > sizeof room) return 0; given++; return p; }
static void take(u32 flags, void* p) { lastFlags = flags; taken = p; given--; }
static void graphics(void) {
  PART("graphics memory");
  u32 b[4] = {0x10 | 0x1800, 12, 11, 0};   /* vertices: 11 of 12 bytes */
  CHECK(GX2RCreateBuffer(b) && b[3] && !(b[3] & 63) && b[0] >> 29 == 1); ((u8*)b[3])[131] = 1; GX2RDestroyBufferEx(b, 0); CHECK(!b[3]);  /* from the usual memory */
  GX2RSetAllocator(give, take);
  CHECK(GX2RCreateBuffer(b) && b[3] == (u32)room && used == 192 && given == 1 && lastAlign == 64 && lastFlags == b[0]);
  CHECK(GX2RLockBufferEx(b, 0) == room && b[0] >> 30 & 1); GX2RUnlockBufferEx(b, 0); CHECK(!(b[0] >> 30 & 1));
  GX2RDestroyBufferEx(b, 1 << 20); CHECK(!b[3] && taken == room && !given && lastFlags >> 20 & 1); GX2RDestroyBufferEx(b, 0); CHECK(!given);
  u32 s[0x74 / 4] = {1, 64, 64, 1, 3, 0x1A}; s[12] = 1;
  CHECK(GX2RCreateSurface(s, 1 | 0x1800) && given == 1 && s[9] && s[8] == 64 * 64 * 4 && s[11] == s[9] + s[8] && !(s[9] & (s[14] - 1)) && lastAlign == s[14]);
  CHECK(GX2RLockSurfaceEx(s, 0, 0) == (void*)s[9]); GX2RUnlockSurfaceEx(s, 0, 0); GX2RDestroySurfaceEx(s, 0); CHECK(!given && !s[9]);
  used = sizeof room; CHECK(!GX2RCreateSurface(s, 1) && !s[9] && !s[11]);   /* no memory left */
  CHECK(GX2RCreateSurfaceUserMemory(s, room, room + 65536, 1) && s[9] == (u32)room && s[11] == (u32)room + 65536 && !(s[7] >> 29)); taken = 0; GX2RDestroySurfaceEx(s, 0); CHECK(!s[9] && !taken);
  u32 sampler[3]; GX2InitSampler(sampler, 0, 1); GX2InitSamplerFilterAdjust(sampler, 1, 5, 2); CHECK(sampler[2] == (1u << 31 | 1 << 14 | 5 << 15 | 2 << 18));
  end();
}
static void first(void) { CHECK(!went++); }
static void second(void) { CHECK(went++ == 1); OSReport("end: %s\n", failures ? "FAILED" : "ok"); }
int start(void) { files(); temporary(); system(); sound(); graphics(); __atexit_cleanup = first; __stdio_cleanup = second; part = "end"; exit(failures ? 1 : 0); }
