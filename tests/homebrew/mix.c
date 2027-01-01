/* RocsU Native's own test of what sounds sound like: plays small made-up sounds, looks at the finished sound, and compares it with its own calculation. No Nintendo code. */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef signed short s16; typedef long long s64; typedef float f32;
extern void OSReport(const char*, ...), OSSleepTicks(s64), exit(int); extern s64 OSGetSystemTime(void);
typedef struct Voice { u32 w[0x58 / 4]; } Voice;
typedef struct { u16 format, loops; u32 loop, end, at; const void* start; } Offsets;
typedef struct { u16 now; s16 step; } Level;
extern void AXInit(void), AXQuit(void), AXFreeVoice(Voice*), AXSetVoiceState(Voice*, u32), AXSetVoiceOffsets(Voice*, const Offsets*), AXSetVoiceSrcType(Voice*, u32), AXSetVoiceVe(Voice*, const Level*), AXSetVoiceType(Voice*, u32),
  AXSetVoiceAdpcm(Voice*, const void*), AXSetVoiceAdpcmLoop(Voice*, const void*), AXSetVoiceLpf(Voice*, const void*), AXSetVoiceBiquad(Voice*, const void*);
extern Voice* AXAcquireVoiceEx(u32, void (*)(Voice*, u32, u32), u32); extern int AXSetVoiceSrcRatio(Voice*, f32), AXSetVoiceDeviceMix(Voice*, u32, u32, const Level*), AXUserBegin(void), AXUserEnd(void);
extern int AXRegisterAuxCallback(u32, u32, u32, void (*)(int**, void*, u32*), void*), AXRegisterDeviceFinalMixCallback(u32, void (*)(void*)), AXSetAuxReturnVolume(u32, u32, u32, u16), AXSetDeviceVolume(u32, u32, u16);
extern void MIXInit(void), MIXSetSoundMode(u32), MIXAssignChannel(Voice*), MIXReleaseChannel(Voice*), MIXInitInputControl(Voice*, s16, u32), MIXSetInput(Voice*, s16), MIXInitDeviceControl(Voice*, u32, u32, const s16*, u32), MIXSetDeviceAux(Voice*, u32, u32, u32, s16), MIXUpdateSettings(void);
#define FAIL(...) do { OSReport("line %d: ", __LINE__); OSReport(__VA_ARGS__); exit(1); } while (0)
#define SECOND 62156250ll
#define PIECES 6
#define N (PIECES * 96)
#define N48 (PIECES * 144)

static volatile u32 armed, got, gotPad, begun; static int heard[3][N48];   /* TV left, TV right, GamePad left */
static void tv(void* x) {
  int** c = *(int***)x;
  if (!armed) return;
  if (!begun) for (int k = 0; k < 144; k++) if (c[0][k] || c[1][k]) begun = 1;
  if (!begun || got == PIECES) return;
  for (int k = 0; k < 144; k++) heard[0][144 * got + k] = c[0][k], heard[1][144 * got + k] = c[1][k];
  got++;
}
static void gamepad(void* x) {   /* always after the TV */
  int** c = *(int***)x;
  if (!armed || !begun || gotPad == PIECES) return;
  for (int k = 0; k < 144; k++) heard[2][144 * gotPad + k] = c[0][k];
  gotPad++;
}

static s16 samples[1024] __attribute__((aligned(64))); static u8 packed[1024] __attribute__((aligned(64)));
static f32 want[3][N];
static Level levels[6][4], padLevels[4][4];
static Voice* voice(void) { Voice* v = AXAcquireVoiceEx(5, 0, 0); if (!v) FAIL("no voice\n"); const Level full = {0x8000, 0}; AXSetVoiceVe(v, &full); return v; }
static int mixed;   /* snd_user has set how loud it is */
static void listen(Voice* v) {
  for (int a = 0; a < 3; a++) for (int k = 0; k < N48; k++) heard[a][k] = 0;
  OSSleepTicks(SECOND / 50);   /* quiet again */
  got = gotPad = begun = 0; armed = 1;
  if (!mixed) AXSetVoiceDeviceMix(v, 0, 0, levels[0]), AXSetVoiceDeviceMix(v, 1, 0, padLevels[0]);
  AXSetVoiceState(v, 1);
  if (AXUserEnd()) FAIL("AXUserEnd\n");
  const s64 start = OSGetSystemTime();
  while (gotPad < PIECES) { OSSleepTicks(SECOND / 300); if (OSGetSystemTime() - start > 60 * SECOND) FAIL("nothing to hear\n"); }
  armed = 0; AXSetVoiceState(v, 0); AXFreeVoice(v);
}
static int down(f32 v) { int i = (int)v; return i > v ? i - 1 : i; }
static void compare(const char* name) {
  f32 most = 0;
  for (int a = 0; a < 3; a++) {
    f32 before = 0;
    for (int k = 0; k < N; k += 2) {
      const f32 x = want[a][k], y = want[a][k + 1], three[3] = {(before * 2 + x) / 3, x, (y * 2 + x) / 3};
      for (int n = 0; n < 3; n++) {
        const int h = heard[a][k / 2 * 3 + n], w = down(three[n]);
        if (h - w > 1 || w - h > 1) FAIL("%s: channel %d, sample %d is %d, not %d\n", name, a, k / 2 * 3 + n, h, w);
        if (three[n] > most) most = three[n];
      }
      before = y;
    }
  }
  if (most < 1000) FAIL("%s: the test is too quiet to say much\n", name);
  OSReport("%s: ok\n", name);
}
static void all(u16 left, u16 right, u16 pad) { for (int c = 0; c < 6; c++) for (int b = 0; b < 4; b++) { levels[c][b].now = levels[c][b].step = 0; if (c < 4) padLevels[c][b] = levels[c][b]; } levels[0][0].now = left; levels[1][0].now = right; padLevels[0][0].now = pad; }
static void place(Voice* v, u32 format, u32 again, u32 loop, u32 end, u32 at, const void* from) { const Offsets o = {format, again, loop, end, at, from}; AXSetVoiceOffsets(v, &o); }

static u32 delayed; static volatile f32 half = .5f;   /* one number with a value: the program needs a data section */
static void effect(int** c, void* x, u32* info) { for (int k = 0; k < 96; k++) { if (c[0][k]) delayed++; c[0][k] = -c[0][k]; } }
static void quiet(int** c, void* x, u32* info) { for (int k = 0; k < 96; k++) c[0][k] = (int)(c[0][k] * half); }

int start(void) {
  for (int k = 0; k < 1024; k++) samples[k] = (s16)((k * 7919 + 1234) % 40000 - 20000);
  AXInit();
  if (AXRegisterDeviceFinalMixCallback(0, tv) || AXRegisterDeviceFinalMixCallback(1, gamepad)) FAIL("callbacks\n");

  all(0x8000, 0x4000, 0x2000); AXUserBegin(); Voice* v = voice();
  AXSetVoiceSrcType(v, 0); place(v, 0xA, 0, 0, 499, 0, samples); listen(v);
  for (int k = 0; k < N; k++) { const f32 s = k < 500 ? samples[k] : 0; want[0][k] = s; want[1][k] = s / 2; want[2][k] = s / 4; }
  compare("as it is");

  AXUserBegin(); v = voice(); all(0x8000, 0x4000, 0);
  AXSetVoiceSrcType(v, 1); AXSetVoiceSrcRatio(v, 1.375f); place(v, 0xA, 1, 100, 299, 0, samples); listen(v);
  for (int k = 0; k < N; k++) {
    const u32 at = (k + 1) * 1408, n = at >> 10; f32 two[2];   /* 1.375 = 1408 / 1024 */
    for (int j = 0; j < 2; j++) { int i = (int)n - 2 + j; while (i > 299) i -= 200; two[j] = i < 0 ? 0 : samples[i]; }
    const f32 part = (at & 1023) / 1024.0f, s = two[0] + (two[1] - two[0]) * part;
    want[0][k] = s; want[1][k] = s / 2; want[2][k] = 0;
  }
  compare("another speed, and a loop");

  for (int k = 0; k < 1024; k++) ((signed char*)packed)[k] = (signed char)(k * 57 + 33);
  AXUserBegin(); v = voice();
  AXSetVoiceSrcType(v, 0); place(v, 0x19, 1, 50, 149, 7, packed); listen(v);
  for (int k = 0, i = 7; k < N; k++) { const f32 s = ((signed char*)packed)[i] * 256; want[0][k] = s; want[1][k] = s / 2; want[2][k] = 0; i = i == 149 ? 50 : i + 1; }
  compare("8 bits");

  /* ADPCM: blocks of 8 bytes: one byte with the size and the kind of guess, then 14 corrections */
  u16 guess[20] = {0}; static const s16 kinds[16] = {0, 0, 2048, 0, 3000, -1100, 1800, -900}; u16 again[3];
  for (int k = 0; k < 16; k++) guess[k] = (u16)kinds[k];
  for (int k = 0; k < 1024; k++) packed[k] = k % 8 ? k * 91 + k / 8 : (k / 8 % 4) << 4 | (6 + k / 8 % 3);
  guess[17] = packed[0];
  for (int stream = 0; stream < 2; stream++) {
    AXUserBegin(); v = voice();
    AXSetVoiceSrcType(v, 0); AXSetVoiceType(v, stream); place(v, 0, 1, 16 * 3 + 2, 16 * 20 + 9, 2, packed);
    AXSetVoiceAdpcm(v, guess);
    again[0] = packed[24]; again[1] = (u16)-1500; again[2] = 700; AXSetVoiceAdpcmLoop(v, again);
    listen(v);
    int one = 0, two = 0, head = packed[0];
    for (int k = 0, i = 2; k < N; k++) {
      if (i % 16 == 0) head = packed[i / 2], i += 2;
      int half = packed[i / 2] >> (i & 1 ? 0 : 4) & 15; if (half > 7) half -= 16;
      int s = (kinds[head / 16 * 2] * one + kinds[head / 16 * 2 + 1] * two + (half << (head & 15)) * 2048 + 1024) >> 11;
      if (s > 32767) s = 32767; if (s < -32768) s = -32768;
      two = one; one = s; want[0][k] = s; want[1][k] = s / 2.0f; want[2][k] = 0;
      if (i == 16 * 20 + 9) { i = 16 * 3 + 2; head = packed[24]; if (!stream) one = -1500, two = 700; } else i++;
    }
    compare(stream ? "packed, a stream" : "packed");
  }

  AXUserBegin(); v = voice(); all(0x1000, 0, 0); levels[0][0].step = 0x20; levels[1][0].now = 0x8000;
  { const Level l = {0, 0x30}; AXSetVoiceVe(v, &l); } AXSetVoiceSrcType(v, 0); place(v, 0xA, 1, 0, 1023, 0, samples); listen(v);
  for (int k = 0; k < N; k++) { const f32 s = samples[k] * (0x30 * (k + 1) / 32768.0f); want[0][k] = s * ((0x1000 + 0x20 * (k + 1)) / 32768.0f); want[1][k] = s; want[2][k] = 0; }
  compare("louder and louder");

  AXUserBegin(); v = voice(); all(0x8000, 0, 0);
  { static const u16 low[] = {1, 1000, 20000, 12767}; static const s16 filter[] = {0x200, 100, -200, 300, -400, 9000, 3000, -2000, 5000, -3000}; AXSetVoiceLpf(v, low); AXSetVoiceBiquad(v, filter); }
  AXSetVoiceSrcType(v, 0); place(v, 0xA, 0, 0, 1023, 0, samples); listen(v);
  f32 x1 = 100, x2 = -200, y1 = 300, y2 = -400, low = 1000;
  for (int k = 0; k < N; k++) {
    const f32 x = samples[k], y = (9000 * x + 3000 * x1 - 2000 * x2 + 5000 * y1 - 3000 * y2) / 16384;
    x2 = x1; x1 = x; y2 = y1; y1 = y; low = (20000 * y + 12767 * low) / 32767; want[0][k] = low; want[1][k] = want[2][k] = 0;
  }
  compare("filters");

  /* snd_user's mixer: tenths of a decibel. In the middle both sides lose 30, and the fader takes 60. The GamePad: all the way to the left. */
  mixed = 1; MIXInit(); MIXSetSoundMode(1);
  for (int round = 0; round < 2; round++) {
    static const s16 tvSide[2][7] = {{-960, -960, -960, 64, 127, -60, 0}, {-960, -960, -960, 127, 127, 0, 0}}, padSide[7] = {-960, -960, -960, 0, 127, 0, 0};
    AXUserBegin(); v = voice(); AXSetVoiceSrcType(v, 0); place(v, 0xA, 1, 0, 1023, 0, samples);
    MIXAssignChannel(v); MIXInitInputControl(v, 0, 0); MIXInitDeviceControl(v, 0, 0, tvSide[round], 0); MIXInitDeviceControl(v, 1, 0, padSide, 0); MIXSetDeviceAux(v, 0, 0, 1, -960);
    if (round) MIXSetInput(v, -200);
    MIXUpdateSettings(); MIXUpdateSettings(); MIXReleaseChannel(v); listen(v);
    for (int k = 0; k < N; k++) { const f32 s = samples[k]; want[0][k] = round ? 0 : s * (11626 / 32768.0f); want[1][k] = round ? s * (3276 / 32768.0f) : want[0][k]; want[2][k] = round ? want[1][k] : s; }
    compare(round ? "the mixer, right, and not so loud" : "the mixer");
  }
  mixed = 0;

  /* Left: only what the effect makes of it, one piece later, at a quarter. Right: directly. The GamePad has its own effect. */
  if (AXRegisterAuxCallback(0, 0, 1, effect, 0) || AXRegisterAuxCallback(1, 0, 2, quiet, 0) || AXSetAuxReturnVolume(0, 0, 1, 0x2000)) FAIL("effects\n");
  AXUserBegin(); v = voice(); all(0, 0x8000, 0); levels[0][2].now = 0x8000; padLevels[0][3].now = 0x8000;
  AXSetVoiceSrcType(v, 0); place(v, 0xA, 0, 0, 1023, 0, samples); listen(v);
  for (int k = 0; k < N; k++) { const f32 s = k < 96 ? 0 : samples[k - 96]; want[0][k] = -s / 4; want[1][k] = samples[k]; want[2][k] = s / 2; }
  if (!delayed) FAIL("the effect was not used\n");
  compare("effects");
  AXRegisterAuxCallback(0, 0, 1, 0, 0); AXRegisterAuxCallback(1, 0, 2, 0, 0);

  /* Too loud for the speaker: the file must hold the largest number, not wrap around. The test script looks at that. */
  for (int k = 0; k < 1024; k++) samples[k] = 30000;
  AXUserBegin(); v = voice(); all(0x8000, 0x8000, 0); Voice* w = voice(); AXSetVoiceDeviceMix(w, 0, 0, levels[0]); AXSetVoiceSrcType(w, 0); place(w, 0xA, 1, 0, 1023, 0, samples); AXSetVoiceState(w, 1);
  AXSetVoiceSrcType(v, 0); place(v, 0xA, 1, 0, 1023, 0, samples); listen(v); AXSetVoiceState(w, 0); AXFreeVoice(w);
  if (heard[0][300] != 60000) FAIL("two together: %d\n", heard[0][300]);
  /* The whole TV at a quarter, the GamePad as before. */
  if (AXSetDeviceVolume(0, 0, 0x2000) || !AXSetDeviceVolume(5, 0, 0)) FAIL("the TV's volume\n");
  AXUserBegin(); v = voice(); all(0x8000, 0x8000, 0); AXSetVoiceSrcType(v, 0); place(v, 0xA, 1, 0, 1023, 0, samples); listen(v);
  if (heard[0][300] != 7500) FAIL("a quarter: %d\n", heard[0][300]);
  OSReport("ALL PARTS OK\n");
  exit(0);
}
