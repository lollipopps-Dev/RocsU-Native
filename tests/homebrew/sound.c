/* RocsU Native's own test of the sound library: not what it sounds like (nothing can be heard yet), but when things happen. No Nintendo code.
   It checks itself. All counting is done in pieces of sound (3 ms each), so that a slow computer gives the same result. */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef signed short s16; typedef long long s64; typedef float f32;
extern void OSReport(const char*, ...), OSSleepTicks(s64), exit(int); extern s64 OSGetSystemTime(void);
typedef struct Voice { u32 w[0x58 / 4]; } Voice;
typedef struct { u16 format, loops; u32 loop, end, at; const void* start; } Offsets;
extern void AXInit(void), AXQuit(void), AXFreeVoice(Voice*), AXSetVoiceState(Voice*, u32), AXSetVoiceOffsets(Voice*, const Offsets*), AXGetVoiceOffsets(Voice*, Offsets*), AXSetVoicePriority(Voice*, u32), AXSetVoiceLoop(Voice*, u32), AXSetVoiceEndOffsetEx(Voice*, u32, const void*);
extern Voice* AXAcquireVoiceEx(u32, void (*)(Voice*, u32, u32), u32); extern int AXSetVoiceSrcRatio(Voice*, f32), AXRegisterAppFrameCallback(void (*)(void)), AXDeregisterAppFrameCallback(void (*)(void)), AXUserBegin(void), AXUserEnd(void), AXUserIsProtected(void);
extern u32 AXGetVoiceCurrentOffsetEx(Voice*, const void*), AXGetVoiceLoopCount(Voice*); extern int AXRegisterAuxCallback(u32, u32, u32, void (*)(int**, void*, u32*), void*), AXRegisterDeviceFinalMixCallback(u32, void (*)(void*));
extern void AXComputeLpfCoefs(u32, u16*, u16*); extern int AXDecodeAdpcmData(const void*, void*, int, s16*); extern void AXFXSetHooks(void*, void*), AXFXGetHooks(void**, void**);
#define FAIL(...) do { OSReport("line %d: ", __LINE__); OSReport(__VA_ARGS__); exit(1); } while (0)
#define SECOND 62156250ll

static s16 samples[4096] __attribute__((aligned(64)));
static volatile u32 pieces, played, inside;    /* since the start of the program; while `watched` played; what AXUserBegin says inside of a callback */
static Voice* volatile watched; static volatile u32 stopAt, place, loops, first;
static void piece(void) {
  pieces++;
  if (AXUserBegin() == -2 && AXUserEnd() == -2 && !AXUserIsProtected()) inside++;
  Voice* v = watched;
  if (!v || played == stopAt) return;
  if (v->w[1] != 1) { if (played) { stopAt = played; place = v->w[(0x34 + 12) / 4]; } return; }
  if (!played && AXGetVoiceCurrentOffsetEx(v, samples) == first) return;   /* asked to play, but AXUserEnd was not there yet */
  loops = AXGetVoiceLoopCount(v);
  if (++played == stopAt) place = AXGetVoiceCurrentOffsetEx(v, samples);
}
/* Like the sound code of a game: works on its voices in here, but not while another thread is in the middle of a change. */
static Voice* volatile later; static volatile u32 busy;
static void careful(void) { if (AXUserIsProtected()) { busy++; return; } if (later) { AXSetVoiceState(later, 1); later = 0; } }
static void waitPieces(u32 n) { const u32 from = pieces; const s64 start = OSGetSystemTime(); while (pieces - from < n) { OSSleepTicks(SECOND / 500); if (OSGetSystemTime() - start > 60 * SECOND) FAIL("no sound pieces: %u\n", pieces); } }

/* Plays until it ends or until piece `stop`. */
static void play(u32 format, u32 again, u32 loop, u32 end, u32 at, f32 speed, u32 stop) {
  Voice* v = AXAcquireVoiceEx(5, 0, 0); if (!v || v->w[1]) FAIL("no voice\n");
  const Offsets o = {format, again, loop, end, at, samples};
  watched = 0; played = 0; stopAt = stop; first = at;
  if (AXUserBegin() != 1) FAIL("AXUserBegin\n");
  AXSetVoiceOffsets(v, &o); AXSetVoiceSrcRatio(v, speed); AXSetVoiceState(v, 1);
  watched = v;
  waitPieces(3); if (AXGetVoiceCurrentOffsetEx(v, samples) != at) FAIL("it started before AXUserEnd\n");
  if (played || v->w[1] != 1) FAIL("%u pieces were counted before AXUserEnd\n", played);   /* the program already sees "playing" */
  if (AXUserEnd()) FAIL("AXUserEnd\n");
  const s64 start = OSGetSystemTime();
  while (played < stopAt) { OSSleepTicks(SECOND / 500); if (OSGetSystemTime() - start > 60 * SECOND) FAIL("a voice stands still: %u of %u\n", played, stopAt); }
  watched = 0; AXSetVoiceState(v, 0); AXFreeVoice(v);
}

static volatile u32 dropped, value, reason;
static void drop(Voice* v, u32 x, u32 why) { dropped++; value = x; reason = why; if (v->w[0x1C / 4] != 1) FAIL("the wrong voice was dropped\n"); }
static volatile u32 auxes, mixes; static u32 mine = 77;
static void aux(int** channel, void* x, u32* info) { if (info[0] != 6 || info[1] != 96 || x != &mine) FAIL("aux callback\n"); for (int c = 0; c < 6; c++) for (int k = 0; k < 96; k++) { if (channel[c][k]) FAIL("no silence\n"); channel[c][k] = 5; } auxes++; }
static void mix(void* x) { int** channel = *(int***)x; const u16* n = (u16*)x + 2; if (n[0] != 6 || n[1] != 144 || n[2] != 1 || n[3] != 6 || (u32)channel[1] - (u32)channel[0] != 576) FAIL("final mix %u %u %u %u\n", n[0], n[1], n[2], n[3]); mixes++; }

static void unpacking(void) {
  static const u8 packed[] = {0x00, 0x12, 0x34, 0x56, 0x7F, 0xED, 0xCB, 0xA9,  0x11, 0x12, 0x34};   /* 14 small samples; then 4, each times 2 and added to the one before; then again from the second of them, times 1 */
  static const s16 right[] = {1, 2, 3, 4, 5, 6, 7, -1, -2, -3, -4, -5, -6, -7,  -5, -1, 5, 13,  -7, -4, 0};
  static u32 info[0x60 / 4]; s16 out[21];
  info[0] = 18; info[1] = 22; info[3] = 1 << 16; info[4] = 16 + 2 + 1; info[5] = 21; info[6] = 0;   /* 0x1C: numbers for the guesses */
  ((s16*)info)[0x20 / 2] = 2048;
  ((u16*)info)[0x44 / 2] = 0x10; ((s16*)info)[0x46 / 2] = -9;
  if (AXDecodeAdpcmData(packed, info, 21, out) != 21) FAIL("unpacking: count\n");
  for (int k = 0; k < 21; k++) if (out[k] != right[k]) FAIL("unpacking: sample %d is %d\n", k, out[k]);
}

int start(void) {
  const s64 begin = OSGetSystemTime();   /* before the sound starts: the test may be interrupted at any place */
  AXInit(); AXInit();
  if (AXRegisterAppFrameCallback(piece)) FAIL("callback\n");
  waitPieces(20);
  const u32 made = pieces;
  if (made * 3 > (u32)(OSGetSystemTime() - begin) / 62156 + 1) FAIL("the sound is too fast\n");
  if (inside < 20 || AXUserIsProtected() || AXUserEnd() != -3) FAIL("inside %u\n", inside);
  OSReport("pieces: ok\n");

  play(0xA, 0, 0, 959, 0, 1, 1000);    OSReport("960 samples: %u whole pieces, then it stopped at %u\n", played, place);
  play(0xA, 0, 0, 960, 0, 1, 1000);    OSReport("961 samples: %u whole pieces, then it stopped at %u\n", played, place);
  play(0xA, 1, 100, 999, 0, 2, 10);    OSReport("a loop, twice as fast: %u after %u pieces, %u rounds\n", place, played, loops);
  play(0, 0, 0, 16 * 20 - 1, 2, 1, 1); OSReport("packed sound: %u after one piece\n", place);
  play(0, 0, 0, 16 * 20 - 1, 2, 1, 1000); OSReport("packed sound: %u whole pieces\n", played);
  play(0x19, 1, 0, 9, 3, .5f, 7);      OSReport("a very short loop: %u\n", place);

  if (AXRegisterAppFrameCallback(careful)) FAIL("callback\n");
  { Voice* v = AXAcquireVoiceEx(5, 0, 0); const Offsets o = {0xA, 1, 0, 959, 0, samples}; AXSetVoiceOffsets(v, &o);
    AXUserBegin(); const u32 was = busy; later = v; waitPieces(5); if (!later || busy - was < 3 || !AXUserIsProtected()) FAIL("changed while another thread was busy\n");
    AXUserEnd(); waitPieces(6); if (later || v->w[1] != 1 || !AXGetVoiceCurrentOffsetEx(v, samples)) FAIL("the program's own sound function could not start a sound\n"); AXFreeVoice(v); }
  AXDeregisterAppFrameCallback(careful);
  OSReport("started by a careful program: ok\n");

  Voice* all[96];
  for (int k = 0; k < 96; k++) if (!(all[k] = AXAcquireVoiceEx(k == 40 ? 1 : 3, drop, 1000 + k))) FAIL("only %d voices\n", k);
  if (AXAcquireVoiceEx(1, 0, 0)) FAIL("a voice too many\n");
  if (AXAcquireVoiceEx(2, drop, 5) != all[40] || dropped != 1 || value != 1040 || reason) FAIL("dropping: %u, %u\n", dropped, value);
  AXSetVoicePriority(all[7], 1); if (AXAcquireVoiceEx(2, 0, 0) != all[7] || value != 1007) FAIL("priority\n");
  for (int k = 0; k < 96; k++) AXFreeVoice(all[k]);
  OSReport("voices: ok\n");

  if (AXRegisterAuxCallback(0, 0, 1, aux, &mine) || AXRegisterAuxCallback(0, 0, 3, aux, 0) != -5 || AXRegisterAuxCallback(0, 1, 0, aux, 0) != -2 || AXRegisterDeviceFinalMixCallback(0, mix)) FAIL("callbacks\n");
  waitPieces(10); if (auxes < 8 || mixes < 8) FAIL("called %u and %u times\n", auxes, mixes);
  AXRegisterAuxCallback(0, 0, 1, 0, 0); AXRegisterDeviceFinalMixCallback(0, 0);
  if (AXDeregisterAppFrameCallback(mix) != -16) FAIL("a callback that was never there\n");
  OSReport("callbacks: ok\n");

  Offsets o = {0xA, 0, 0, 500, 10, samples}; Voice* v = AXAcquireVoiceEx(9, 0, 0);
  AXSetVoiceOffsets(v, &o); AXSetVoiceEndOffsetEx(v, 300, samples + 100); AXSetVoiceLoop(v, 1); AXGetVoiceOffsets(v, &o);
  if (o.start != samples + 100 || o.end != 300 || (int)o.at != -90 || o.loops != 1 || AXGetVoiceCurrentOffsetEx(v, samples) != 10) FAIL("another start: %u %d\n", o.end, o.at);
  unpacking();
  u16 a, b; AXComputeLpfCoefs(8000, &a, &b); if (a != 23987 || b != 8780) FAIL("filter %u %u\n", a, b);
  void *x, *y; AXFXSetHooks(mix, aux); AXFXGetHooks(&x, &y); if (x != mix || y != aux) FAIL("hooks\n");
  OSReport("calculations: ok\n");

  AXQuit(); OSSleepTicks(SECOND / 50); const u32 n = pieces; OSSleepTicks(SECOND / 20); if (pieces != n) FAIL("sound after the end\n");
  AXInit(); AXRegisterAppFrameCallback(piece); waitPieces(5);
  OSReport("ALL PARTS OK\n");
  exit(0);
}
