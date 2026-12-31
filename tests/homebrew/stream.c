/* RocsU Native's own test: music that is streamed. A small ring of memory holds a few blocks of packed sound. While one block plays, the program names
   the next one as the place to go on, counted from that block's own start, and fills the old ones again. Not one sample may be missing. No Nintendo code. */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef signed short s16; typedef long long s64; typedef float f32;
extern void OSReport(const char*, ...), OSSleepTicks(s64), exit(int); extern s64 OSGetSystemTime(void);
typedef struct Voice { u32 w[0x58 / 4]; } Voice;
typedef struct { u16 format, loops; u32 loop, end, at; const void* start; } Offsets;
extern void AXInit(void), AXFreeVoice(Voice*), AXSetVoiceState(Voice*, u32), AXSetVoiceOffsets(Voice*, const Offsets*), AXSetVoiceLoopOffsetEx(Voice*, u32, const void*), AXSetVoiceEndOffsetEx(Voice*, u32, const void*), AXSetVoiceVe(Voice*, const u16*), AXSetVoiceType(Voice*, u32), AXSetVoiceAdpcm(Voice*, const u16*), AXSetVoiceAdpcmLoop(Voice*, const u16*);
extern Voice* AXAcquireVoiceEx(u32, void*, u32); extern int AXSetVoiceDeviceMix(Voice*, u32, u32, const u16*), AXSetVoiceSrcRatio(Voice*, f32), AXRegisterAppFrameCallback(void (*)(void)), AXRegisterDeviceFinalMixCallback(u32, void (*)(void*)), AXUserBegin(void), AXUserEnd(void), AXUserIsProtected(void);
extern u32 AXGetVoiceLoopCount(Voice*), AXGetVoiceCurrentOffsetEx(Voice*, const void*);

#define BLOCKS 4
#define SIZE 512u                    /* bytes: 1024 half bytes, 896 samples, a little more than 9 pieces */
static u8 ring[BLOCKS][SIZE] __attribute__((aligned(64))) = {{1}};
static Voice* volatile voice; static volatile u32 current, rounds, order, heard, missing, wrong, pieces;
static void fill(u32 n) { const u32 v = 1 + n % 7; for (u32 k = 0; k < SIZE; k++) ring[n % BLOCKS][k] = k % 8 ? v * 0x11 : 0x0B; }  /* block n is 2048 times 1 to 7 */
static void queue(u32 n) {           /* block n plays: what comes after it? */
  static const u16 loop[3] = {0x0B, 0, 0};
  const u8 *now = ring[n % BLOCKS], *next = ring[(n + 1) % BLOCKS];
  AXSetVoiceAdpcmLoop(voice, loop);
  if (order) { AXSetVoiceEndOffsetEx(voice, 2 * SIZE - 1, now); AXSetVoiceLoopOffsetEx(voice, 2, next); }
  else { AXSetVoiceLoopOffsetEx(voice, 2, next); AXSetVoiceEndOffsetEx(voice, 2 * SIZE - 1, now); }
}
static void piece(void) {
  pieces++;
  if (!voice || AXUserIsProtected()) return;   /* another thread is in the middle of a change */
  const u32 n = AXGetVoiceLoopCount(voice);
  if (n == rounds) return;
  rounds = n; current++;
  fill(current + BLOCKS - 2);
  queue(current);
}
static volatile u32 last;
static void mix(void* x) {
  const int* left = (*(int***)x)[0];
  if (!voice) return;
  for (u32 k = 0; k < 144; k++) {
    if (!left[k]) { if (last) missing++; continue; }
    const u32 v = (u32)(left[k] + 1024) / 2048;
    if (left[k] < 0 || v > 7) wrong++;
    if (k % 3 == 1) { if (last && v != last && v != last % 7 + 1) wrong++; heard++; last = v; }  /* the other samples are between two */
  }
}
static void play(void) {
  static const u16 loud[2] = {0x8000, 0}, plain[0x28 / 2] = {[17] = 0x0B}; u16 to[6 * 4 * 2] = {0x8000};
  const Offsets o = {0, 1, 2, 2 * SIZE - 1, 2, ring[0]};
  Voice* v = AXAcquireVoiceEx(20, 0, 0);
  if (!v) { OSReport("no voice\n"); exit(1); }
  last = heard = missing = wrong = rounds = current = 0;
  for (u32 n = 0; n < BLOCKS - 1; n++) fill(n);
  AXUserBegin();
  AXSetVoiceType(v, 1); AXSetVoiceOffsets(v, &o); AXSetVoiceAdpcm(v, plain); AXSetVoiceVe(v, loud); AXSetVoiceDeviceMix(v, 0, 0, to); AXSetVoiceSrcRatio(v, 1.0f); AXSetVoiceState(v, 1);
  AXGetVoiceLoopCount(v);
  voice = v; queue(0);
  AXUserEnd();
  /* 200 times, this thread is in the middle of a change when a piece begins. The place in the music must not jump back. */
  const u32 from = pieces;
  for (u32 k = 0; pieces - from < 700; k++) {
    if (k % 5 == 4) { AXUserBegin(); AXSetVoiceEndOffsetEx(v, 2 * SIZE - 1, ring[current % BLOCKS]); const u32 was = pieces; while (pieces == was) OSSleepTicks(62156250 / 2000); AXUserEnd(); }
    OSSleepTicks(62156250 / 500);
  }
  voice = 0; AXSetVoiceState(v, 0); AXFreeVoice(v);
  if (heard < 28000 || missing || wrong || current < 70) OSReport("way %u: %u blocks, %u samples, %u missing, %u wrong\n", order, current, heard, missing, wrong);
  else OSReport("way %u: nothing is missing\n", order);
}
int start(void) {
  AXInit(); AXRegisterDeviceFinalMixCallback(0, mix); AXRegisterAppFrameCallback(piece);
  for (order = 0; order < 2; order++) play();
  exit(0);
}
