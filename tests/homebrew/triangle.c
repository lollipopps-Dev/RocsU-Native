/* RocsU Native's own first picture: a triangle that turns, and then a still picture that must look exactly like tests/make_triangle.py.
   No Nintendo code. The two shaders are written by hand, as words. WRONG and SHADER are planted mistakes that must be noticed. */
#include "stage.h"
extern long long OSGetTime(void);

static u32 vertexShader[0x134 / 4], pixelShader[0xE8 / 4], fetchShader[8];
static u8 fetchCode[256] __attribute__((aligned(256))), list[1024] __attribute__((aligned(64)));
/* Shader code is little-endian in memory, so each word is written backwards here.
   Vertex: call the fetch shader; position = R1; parameter 0 = R2, end. Pixel: color 0 = R0, end. */
static u32 vertexCode[] __attribute__((aligned(256))) = {0, LE(0x89800000u), LE(0x0000A03Cu), LE(0x94000688u), LE(0x00014000u), LE(0x94200688u)};
#ifdef SHADER
static u32 pixelCode[] __attribute__((aligned(256))) = {LE(0x00000003u), LE(0x81000000u), 0, LE(0x94200688u), 0, 0, 0x12345678u, 0, 0, 0};  /* it reads vertices by itself: RocsU cannot do that yet */
#else
static u32 pixelCode[] __attribute__((aligned(256))) = {0, LE(0x94200688u)};
#endif

typedef struct { f32 x, y, z, r, g, b, a; } Vertex;
/* In points of the screen; `place` turns that into what the graphics chip wants. */
static Vertex still[] __attribute__((aligned(64))) = {
  {640, 120, 0, 1, 0, 0, 1}, {400, 600, 0, 0, 0, 1, 1}, {880, 600, 0, 0, 1, 0, 1},                                        /* the triangle */
  {200, 300, .5f, .25f, .3f, .4f, 1}, {200, 420, .5f, .25f, .3f, .4f, 1}, {1080, 420, .5f, .5f, .3f, .4f, 1}, {1080, 300, .5f, .5f, .3f, .4f, 1},  /* a bar behind it */
  {100, 50, 0, 1, 0, 1, 1}, {200, 250, 0, 1, 0, 1, 1}, {0, 250, 0, 1, 0, 1, 1},                                           /* seen from behind: must not appear */
  {560, 440, 0, 1, 1, 1, .5f}, {560, 560, 0, 1, 1, 1, .5f}, {720, 560, 0, 1, 1, 1, .5f}, {720, 440, 0, 1, 1, 1, .5f},     /* half white, cut off at 680 */
};
static Vertex turning[300 * 3] __attribute__((aligned(64)));
static u16 quad[] __attribute__((aligned(32))) = {0, 1, 2, 0, 2, 3};
static void place(Vertex* v, int n) { for (; n--; v++) { v->x = v->x / (W / 2) - 1; v->y = 1 - v->y / (H / 2); } }


static void state(void) {
  GX2SetDefaultState();
  GX2SetColorBuffer(color, 0); GX2SetDepthBuffer(depth);
  GX2SetViewport(0, 0, W, H, 0, 1); GX2SetScissor(0, 0, W, H);
  GX2SetCullOnlyControl(0, 0, 1);  /* counter-clockwise is the front; do not draw the back */
  GX2SetFetchShader(fetchShader); GX2SetVertexShader(vertexShader); GX2SetPixelShader(pixelShader);
}

int start(void) {
  begin();

  /* location, buffer, offset, format, per vertex, -, order of the parts, byte order (as usual) */
  static const u32 inputs[16] = {0, 0, 0, 0x811, 0, 0, 0x00010205, 3,  1, 0, 12, 0x813, 0, 0, 0x00010203, 3};
  if (GX2CalcFetchShaderSizeEx(2, 0, 0) > sizeof fetchCode) FAIL("fetch shader size\n");
  GX2InitFetchShaderEx(fetchShader, fetchCode, 2, inputs, 0, 0);
  vertexShader[0] = 3; vertexShader[3] = 1; vertexShader[0x10] = 2; vertexShader[0x11] = 0; vertexShader[0x12] = 1; vertexShader[0xD0 / 4] = sizeof vertexCode; vertexShader[0xD4 / 4] = (u32)vertexCode;
  pixelShader[0] = 1; pixelShader[1] = 2; pixelShader[2] = 1; pixelShader[4] = 1; pixelShader[0x94 / 4] = 15; pixelShader[0xA4 / 4] = sizeof pixelCode; pixelShader[0xA8 / 4] = (u32)pixelCode;
  GX2Invalidate(0x42, fetchCode, sizeof fetchCode);

  state();
  GX2ClearColor(color, 0, 0, 0, 1); show();  /* picture 1: only a cleared screen */

  /* 179 pictures with a turning triangle */
  for (int n = 0; n < 179; n++) {
#ifdef AGAIN
    Vertex* v = turning;  /* the same memory for every picture, so the program must wait until the graphics chip has read it */
#else
    Vertex* v = turning + 3 * n;
#endif
    const f32 back = .5f + .5f * wave(n / 179.f);
    for (int k = 0; k < 3; k++) {
      const f32 t = n / 120.f + k / 3.f;
      v[k].x = 640 + 280 * wave(t); v[k].y = 360 - 280 * wave(t + .25f); v[k].z = 0;
      v[k].r = k == 0; v[k].g = k == 2; v[k].b = k == 1; v[k].a = 1;
    }
    const Vertex keep = v[1]; v[1] = v[2]; v[2] = keep;  /* counter-clockwise */
    place(v, 3); GX2Invalidate(0x40, v, 3 * sizeof *v);
    state();
    GX2ClearColor(color, .02f, .05f + .05f * back, .12f + .1f * back, 1); GX2ClearDepthStencilEx(depth, 1, 0, 3);
    GX2SetAttribBuffer(0, 3 * sizeof *v, sizeof *v, v); GX2DrawEx(4, 3, 0, 1);
    show();
#ifdef AGAIN
    if (n & 1) { if (!GX2DrawDone()) FAIL("the graphics did not finish\n"); }
    else for (;;) { u32 asked, shown; long long when[2]; GX2GetSwapStatus(&asked, &shown, &when[0], &when[1]); if (shown == asked) break; GX2WaitForFlip(); }
    for (int k = 0; k < 3; k++) v[k].x = v[k].y = v[k].r = 77;
#endif
  }

#ifdef LATE
  /* Quick pictures come 60 times in a second. When each takes 20 ms, 50 must come, and not 30. After one slow picture, quick ones must be quick again.
     Programs wait in three ways: until a picture is visible, for the next one to become visible, or for the screen. */
  extern void GX2WaitForVsync(void);
  static const int work[4] = {0, 20, 10, 13};  /* ms for each picture. In the last two, every 25th takes 45 */
  for (int way = 0; way < 3; way++) for (int part = 0; part < 4; part++) {
    long long from = 0;
    for (int n = 0; n < 60; n++) {
      if (n == 10) from = OSGetTime();
      const long long begun = OSGetTime();
      const int ms = part >= 2 && n % 25 == 12 ? 45 : work[part];
      state(); GX2ClearColor(color, 0, 0, 0, 1);
      while (OSGetTime() - begun < 62156 * ms) ;
      show();
      if (way == 0) for (;;) { u32 asked, shown; long long when[2]; GX2GetSwapStatus(&asked, &shown, &when[0], &when[1]); if (shown == asked) break; GX2WaitForFlip(); }
      if (way == 1) GX2WaitForFlip();
      if (way == 2) GX2WaitForVsync();
    }
    OSReport("%d\n", 50 * 60699 / (int)((OSGetTime() - from) >> 10));  /* pictures in a second */
  }
  exit(0);
#endif
#ifdef OFTEN
  /* What stays the same for a few pictures may be kept, but every change must be seen: vertices, then indices, then vertices without a place. */
  static u16 order[6] __attribute__((aligned(64)));
  for (int n = 0; n < 96; n++) {
    if (n % 6 == 0) { for (int k = 0; k < 4; k++) turning[k].x = (k & 1 ? 300 : 100) + n, turning[k].y = k & 2 ? 500 : 200, turning[k].z = 0, turning[k].r = turning[k].a = 1; place(turning, 4); GX2Invalidate(0x40, turning, 4 * sizeof *turning); }
    if (n % 9 == 0) { for (int k = 0; k < 6; k++) order[k] = (u16)((k * (n / 9 + 1) + n) % 4); GX2Invalidate(0x40, order, sizeof order); }
    Vertex* alone = turning + 600;  /* changes only twice, and the program names no address */
    if (n == 0) { for (int k = 0; k < 3; k++) alone[k].x = 700 + 100 * (k == 1), alone[k].y = 200 + 100 * (k == 2), alone[k].z = 0, alone[k].g = alone[k].a = 1; place(alone, 3); GX2Invalidate(0x40, alone, 3 * sizeof *alone); }
    if (n == 39 || n == 78) { alone[1].x += .25f; GX2Invalidate(0x40, 0, 0xFFFFFFFF); }
    state();
    GX2ClearColor(color, 0, 0, 0, 1);
    GX2SetAttribBuffer(0, 4 * sizeof *turning, sizeof *turning, turning); GX2DrawIndexedEx(4, 6, 4, order, 0, 1);
    GX2SetAttribBuffer(0, 3 * sizeof *alone, sizeof *alone, alone); GX2DrawEx(4, 3, 0, 1);
    show();
    if (!GX2DrawDone()) FAIL("the graphics did not finish\n");
  }
#endif
  /* The still picture, 60 times. Its drawing is in a display list, like most things in a game. */
#ifdef WRONG
  still[2].x = 879;  /* one point too narrow */
#endif
  place(still, sizeof still / sizeof *still); GX2Invalidate(0x40, still, sizeof still);
  GX2BeginDisplayListEx(list, sizeof list, 1);
  GX2SetAttribBuffer(0, sizeof still, sizeof *still, still);
  GX2DrawEx(4, 3, 0, 1);
  GX2DrawIndexedEx(4, 6, 4, quad, 3, 1);
  GX2DrawEx(4, 3, 7, 1);
  GX2SetDepthOnlyControl(0, 0, 7); GX2SetScissor(0, 0, 680, H);
  GX2SetColorControl(0xCC, 1, 0, 1); GX2SetBlendControl(0, 4, 5, 0, 0, 0, 0, 0);
  GX2DrawIndexedEx(4, 6, 4, quad, 10, 1);
  const u32 used = GX2EndDisplayList(list);
  if (!used || used & 31) FAIL("display list %u\n", used);
  for (int n = 0; n < 60; n++) {
    state();
    GX2ClearColor(color, .1f, .1f, .15f, 1); GX2ClearDepthStencilEx(depth, 1, 0, 3);
    GX2CallDisplayList(list, used);
    show();
  }
#ifdef OFTEN
  finish(336);
#else
  finish(240);
#endif
}
