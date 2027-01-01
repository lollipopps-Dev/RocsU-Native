/* RocsU Native's own test of questions to the graphics chip: how many points of a drawing can be seen? And with NEWS: does the program hear of each new
   picture of the screen, of each picture shown, and of places in its commands? It checks itself. No Nintendo code. The shaders are those of triangle.c. */
#include "stage.h"
extern long long OSGetTime(void); extern void OSSleepTicks(long long), GX2QueryBegin(int, void*), GX2QueryEnd(int, void*), GX2SetEventCallback(int, void (*)(u32, void*), void*), GX2SubmitUserTimeStamp(void*, unsigned long long, int, int), GX2SetClearDepth(void*, f32), GX2SetClearStencil(void*, u8);
extern int GX2QueryGetOcclusionResult(void*, unsigned long long*);
#define MS 62156

static u32 vertexShader[0x134 / 4], pixelShader[0xE8 / 4], fetchShader[8];
static u8 fetchCode[256] __attribute__((aligned(256)));
static u32 vertexCode[] __attribute__((aligned(256))) = {0, LE(0x89800000u), LE(0x0000A03Cu), LE(0x94000688u), LE(0x00014000u), LE(0x94200688u)};
static u32 pixelCode[] __attribute__((aligned(256))) = {0, LE(0x94200688u)};
typedef struct { f32 x, y, z, r, g, b, a; } Vertex;
static Vertex all[6 * 4] __attribute__((aligned(64)));
static const short boxes[6][5] = {{200, 200, 400, 400, 0},  /* a wall, and behind it: hidden, half hidden, and three beside it. x, y, width, height, how far */
                                  {250, 250, 100, 100, 1}, {500, 300, 200, 100, 1}, {700, 50, 50, 50, 1}, {800, 50, 50, 50, 1}, {900, 50, 70, 10, 1}};
static void prepare(void) {
  begin();
  static const u32 inputs[16] = {0, 0, 0, 0x811, 0, 0, 0x00010205, 3,  1, 0, 12, 0x813, 0, 0, 0x00010203, 3};
  GX2InitFetchShaderEx(fetchShader, fetchCode, 2, inputs, 0, 0);
  vertexShader[0] = 3; vertexShader[3] = 1; vertexShader[0x10] = 2; vertexShader[0x11] = 0; vertexShader[0x12] = 1; vertexShader[0xD0 / 4] = sizeof vertexCode; vertexShader[0xD4 / 4] = (u32)vertexCode;
  pixelShader[0] = 1; pixelShader[1] = 2; pixelShader[2] = 1; pixelShader[4] = 1; pixelShader[0x94 / 4] = 15; pixelShader[0xA4 / 4] = sizeof pixelCode; pixelShader[0xA8 / 4] = (u32)pixelCode;
  for (int n = 0; n < 6; n++) for (int k = 0; k < 4; k++) {
    Vertex* v = &all[4 * n + k]; const short* b = boxes[n];
    v->x = (b[0] + (k == 1 || k == 2 ? b[2] : 0)) / (W / 2.f) - 1; v->y = 1 - (b[1] + (k >= 2 ? b[3] : 0)) / (H / 2.f); v->z = b[4] * .5f; v->r = n * .2f; v->g = v->a = 1;
  }
  GX2Invalidate(0x42, fetchCode, sizeof fetchCode); GX2Invalidate(0x40, all, sizeof all);
}
static void state(void) {
  GX2SetDefaultState();
  GX2SetColorBuffer(color, 0); GX2SetDepthBuffer(depth);
  GX2SetViewport(0, 0, W, H, 0, 1); GX2SetScissor(0, 0, W, H);
  GX2SetFetchShader(fetchShader); GX2SetVertexShader(vertexShader); GX2SetPixelShader(pixelShader);
  GX2SetAttribBuffer(0, sizeof all, sizeof *all, all);
  GX2SetClearDepth(depth, 1); GX2SetClearStencil(depth, 0);
  GX2ClearColor(color, 0, 0, .1f, 1); GX2ClearDepthStencilEx(depth, 1, 0, 3);
}
static void box(int n) { GX2DrawEx(0x13, 4, 4 * n, 1); }

#ifdef NEWS
static volatile u32 beats, flips, places, last; static u32 mine = 5;
static void onBeat(u32 what, void* with) { if (what != 2 || with != &mine) FAIL("news %u\n", what); beats++; }
static void onFlip(u32 what, void* with) { if (what != 3) FAIL("news %u\n", what); flips++; }
static volatile unsigned long long done[2];
static void onPlace(u32 what, void* with) { if (what != 1) FAIL("news %u\n", what); places++; last = (u32)done[1]; }
int start(void) {
  prepare();
  GX2SetEventCallback(2, onBeat, &mine); GX2SetEventCallback(3, onFlip, 0); GX2SetEventCallback(1, onPlace, 0);
  for (u32 n = 1; n <= 20; n++) {
    state(); box(0);
    GX2SubmitUserTimeStamp(done, n, 0, 0); GX2SubmitUserTimeStamp(done + 1, n, 1, 1);
    show();
    if (n % 4 == 0) { for (int k = 0; done[1] != n && k < 20000; k++) OSSleepTicks(MS / 4); if (done[0] != n || done[1] != n) FAIL("the number %u did not come\n", n); }
  }
  for (int k = 0; (places < 20 || flips < 20) && k < 20000; k++) OSSleepTicks(MS / 4);
  if (places != 20 || flips != 20 || last != 20 || beats < 15) FAIL("%u places, %u pictures, %u beats\n", places, flips, beats);
  const u32 now = beats; OSSleepTicks(200 * MS); if (beats - now < 5) FAIL("the screen stands still\n");
  GX2SetEventCallback(2, 0, 0); OSSleepTicks(50 * MS); const u32 then = beats; OSSleepTicks(50 * MS); if (beats != then) FAIL("unwanted news\n");
  finish(20);
}
#else
static u32 answers[1500][16] __attribute__((aligned(64)));
static u32 answer(u32* q, int way) {  /* 0: ask again and again, 1: sleep in between, 2: it must be there */
  unsigned long long n = ~0ull;
  const long long from = OSGetTime();
  while (!GX2QueryGetOcclusionResult(q, &n)) { if (way == 2 || OSGetTime() - from > 20000ll * MS) FAIL("no answer\n"); if (way) OSSleepTicks(MS / 4); }
  return (u32)n;
}
static int round;
static void expect(int n, u32 is, u32 right) { if (is != right) FAIL("question %d: %u points, not %u, round %d\n", n, is, right, round); }
int start(void) {
  prepare();
  for (int n = 0; n < 30; n++) {
    round = n; u32 (*q)[16] = answers + 8 * (n % 3);
    state();
    GX2QueryBegin(0, q[0]); box(0); GX2QueryEnd(0, q[0]);
    GX2QueryBegin(0, q[1]); box(1); GX2QueryEnd(0, q[1]);
    box(5);  /* nobody asks about this one */
    GX2QueryBegin(0, q[2]); box(2); GX2QueryEnd(0, q[2]);
    GX2QueryBegin(0, q[3]); box(3); GX2SetTargetChannelMasks(0, 0, 0, 0, 0, 0, 0, 0); box(4); GX2QueryEnd(0, q[3]);  /* without colors: the chip must begin again in between */
    GX2QueryBegin(0, q[4]); GX2QueryEnd(0, q[4]);
    if (n % 3 == 2) show();
    const int chip = n % 3;  /* without a question for the chip, GX2DrawDone may return before the answers are there. But whoever asks then must get them */
    if (chip) { q[5][9] = 1; GX2QueryBegin(2, q[5]); } GX2SetDepthOnlyControl(0, 0, 7); box(3); if (n % 3 == 1) show(); box(1); if (chip) GX2QueryEnd(2, q[5]);
    if (n % 3 == 0) { show(); GX2DrawDone(); }
    GX2Flush();
    static const u32 right[5] = {160000, 0, 10000, 5000, 0};
    for (int k = 0; k < 5; k++) expect(k, answer(q[4 - k], n % 3 ? n & 1 : 2), right[4 - k]);
    GX2DrawDone(); if (!chip) continue;
    if (q[5][9]) FAIL("done, but without the answer\n");
    expect(5, LE(((volatile u32*)q[5])[2]), 12500);
  }
  state();
  for (int n = 0; n < 1500; n++) { GX2QueryBegin(0, answers[n]); box(n % 5 + 1); GX2QueryEnd(0, answers[n]); }  /* more than fit into one list */
  show();
  static const u32 right[5] = {10000, 20000, 2500, 2500, 700};
  for (int n = 0; n < 1500; n++) expect(n, answer(answers[n], 1), n < 5 ? right[n] : 0);
  GX2SetClearDepth(depth, .25f); if (*(f32*)&depth[0x88 / 4] != .25f) FAIL("clear depth\n");
  OSReport("every question has the right answer\n");
  finish(31);
}
#endif
