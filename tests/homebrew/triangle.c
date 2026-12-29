/* RocsU Native's own first picture: a triangle that turns, and then a still picture that must look exactly like tests/make_triangle.py.
   No Nintendo code. The two shaders are written by hand, as words. WRONG and SHADER are planted mistakes that must be noticed. */
typedef unsigned int u32; typedef int s32; typedef unsigned char u8; typedef unsigned short u16; typedef float f32;
extern void OSReport(const char*, ...), exit(int); extern u32 MEMGetBaseHeapHandle(int); extern void* MEMAllocFromExpHeapEx(u32, u32, int); extern u32 MEMCreateExpHeapEx(void*, u32, u32); extern u32 MEMGetAllocatableSizeForFrmHeapEx(u32, int); extern void* MEMAllocFromFrmHeapEx(u32, u32, int);
extern void GX2Init(u32*), GX2Shutdown(void), GX2CalcTVSize(int, u32, int, u32*, u32*), GX2CalcDRCSize(int, u32, int, u32*, u32*), GX2SetTVBuffer(void*, u32, int, u32, int), GX2SetDRCBuffer(void*, u32, int, u32, int), GX2SetTVEnable(int), GX2SetDRCEnable(int), GX2SetTVScale(u32, u32), GX2SetDRCScale(u32, u32), GX2SetSwapInterval(u32);
extern void GX2CalcSurfaceSizeAndAlignment(void*), GX2InitColorBufferRegs(void*), GX2InitDepthBufferRegs(void*), GX2SetColorBuffer(void*, int), GX2SetDepthBuffer(void*), GX2ClearColor(void*, f32, f32, f32, f32), GX2ClearDepthStencilEx(void*, f32, u8, int), GX2CopyColorBufferToScanBuffer(void*, int), GX2SwapScanBuffers(void), GX2WaitForVsync(void), GX2Flush(void), GX2Invalidate(int, void*, u32), GX2GetSwapStatus(u32*, u32*, void*, void*);
extern int GX2DrawDone(void);
extern void GX2SetDefaultState(void), GX2SetViewport(f32, f32, f32, f32, f32, f32), GX2SetScissor(u32, u32, u32, u32), GX2SetDepthOnlyControl(int, int, int), GX2SetCullOnlyControl(int, int, int), GX2SetColorControl(int, u8, int, int), GX2SetBlendControl(int, int, int, int, int, int, int, int), GX2SetTargetChannelMasks(int, int, int, int, int, int, int, int);
extern u32 GX2CalcFetchShaderSizeEx(u32, int, int); extern void GX2InitFetchShaderEx(void*, void*, u32, const void*, int, int), GX2SetFetchShader(void*), GX2SetVertexShader(void*), GX2SetPixelShader(void*), GX2SetAttribBuffer(u32, u32, u32, const void*), GX2DrawEx(int, u32, u32, u32), GX2DrawIndexedEx(int, u32, int, const void*, u32, u32);
extern void GX2BeginDisplayListEx(void*, u32, int); extern u32 GX2EndDisplayList(void*); extern void GX2CallDisplayList(const void*, u32);

volatile u32 filled = 1;  /* elf2rpl wants some data that is not zero */
#define FAIL(...) do { OSReport("FAILED: " __VA_ARGS__); exit(1); } while (0)
#define W 1280
#define H 720

static u32 color[0x9C / 4], depth[0xAC / 4], vertexShader[0x134 / 4], pixelShader[0xE8 / 4], fetchShader[8];
static u8 fetchCode[256] __attribute__((aligned(256))), list[1024] __attribute__((aligned(64)));
/* Shader code is little-endian in memory, so each word is written backwards here.
   Vertex: call the fetch shader; position = R1; parameter 0 = R2, end. Pixel: color 0 = R0, end. */
#define LE(x) (((x) & 0xFFu) << 24 | ((x) & 0xFF00u) << 8 | ((x) >> 8 & 0xFF00u) | (x) >> 24)
static u32 vertexCode[] __attribute__((aligned(256))) = {0, LE(0x89800000u), LE(0x0000A03Cu), LE(0x94000688u), LE(0x00014000u), LE(0x94200688u)};
#ifdef SHADER
static u32 pixelCode[] __attribute__((aligned(256))) = {LE(0x00000001u), LE(0x94200688u)};  /* one that RocsU does not know */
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

static void surface(u32* s, u32 format, u32 use) { s[0] = 1; s[1] = W; s[2] = H; s[3] = 1; s[4] = 1; s[5] = format; s[7] = use; s[12] = 1; s[0x7C / 4] = 1; GX2CalcSurfaceSizeAndAlignment(s); }
static u32 heap;
static void* get(u32 size, u32 align) { void* p = MEMAllocFromExpHeapEx(heap, size, align); if (!p) FAIL("no memory\n"); return p; }

static f32 wave(f32 t) {  /* a sine; t counts whole turns */
  t -= (f32)(int)t; if (t < 0) t += 1;
  f32 s = 1; if (t >= .5f) { t -= .5f; s = -1; }
  const f32 p = t * (.5f - t);
  return s * 16 * p / (1.25f - 4 * p);
}

static void state(void) {
  GX2SetDefaultState();
  GX2SetColorBuffer(color, 0); GX2SetDepthBuffer(depth);
  GX2SetViewport(0, 0, W, H, 0, 1); GX2SetScissor(0, 0, W, H);
  GX2SetCullOnlyControl(0, 0, 1);  /* counter-clockwise is the front; do not draw the back */
  GX2SetFetchShader(fetchShader); GX2SetVertexShader(vertexShader); GX2SetPixelShader(pixelShader);
}
static void show(void) { GX2CopyColorBufferToScanBuffer(color, 1); GX2CopyColorBufferToScanBuffer(color, 4); GX2SwapScanBuffers(); GX2Flush(); }

int start(void) {
  u32 size = 0, more = 0, mem2 = MEMGetBaseHeapHandle(1);
  u32 room = 32 << 20; void* block = MEMAllocFromExpHeapEx(mem2, room, 64);
  if (!block) FAIL("no large memory\n");
  heap = MEMCreateExpHeapEx(block, room, 0);
  static u32 arguments[] = {0}; GX2Init(arguments);
  GX2CalcTVSize(3, 0x1A, 2, &size, &more); if (size != W * H * 4 * 2) FAIL("TV size %u\n", size);
  GX2SetTVBuffer(get(size, 4096), size, 3, 0x1A, 2);
  GX2CalcDRCSize(1, 0x1A, 2, &size, &more); GX2SetDRCBuffer(get(size, 4096), size, 1, 0x1A, 2);
  GX2SetTVScale(W, H); GX2SetDRCScale(W, H); GX2SetTVEnable(1); GX2SetDRCEnable(1); GX2SetSwapInterval(1);

  surface(color, 0x1A, 2 | 1); surface(depth, 0x80E, 4);
  if (color[15] != W || color[8] != W * H * 4) FAIL("color size %u %u\n", color[15], color[8]);
  color[9] = (u32)get(color[8], color[14]); depth[9] = (u32)get(depth[8], depth[14]);
  GX2InitColorBufferRegs(color); GX2InitDepthBufferRegs(depth);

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
    Vertex* v = turning + 3 * n;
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
  }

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
  if (!GX2DrawDone()) FAIL("the graphics did not finish\n");
  GX2WaitForVsync();
  u32 asked = 0, shown = 0; long long when[2]; GX2GetSwapStatus(&asked, &shown, &when[0], &when[1]);
  if (asked != 240 || shown + 2 < asked) FAIL("%u pictures asked for, %u shown\n", asked, shown);
  GX2Shutdown();
  OSReport("240 pictures drawn\n");
  exit(0);
}
