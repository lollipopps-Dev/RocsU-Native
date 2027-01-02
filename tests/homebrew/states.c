/* What games do around their drawings: two graphics states that remember their settings, a copy of a drawn picture, shapes that Vulkan does not have, and copies
   of pictures in memory between two orders of their points. There is one still picture that must look exactly like tests/make_states.py. No Nintendo code.
   WRONG is a planted mistake. LEAVEOUT also draws things that RocsU cannot draw yet: with "skip" they are left out and listed. */
#define ROOM 112
#include "stage.h"
extern void GX2SetupContextStateEx(void*, int), GX2SetContextState(void*), GX2GetContextStateDisplayList(void*, void*, u32*), GX2CopySurface(void*, u32, u32, void*, u32, u32), GX2SetLineWidth(f32), GX2ResolveAAColorBuffer(void*, void*, u32, u32), GX2ConvertDepthBufferToTextureSurface(void*, void*, u32, u32), GX2ExpandDepthBuffer(void*);
extern void GX2SetSpecialState(int, int), GX2SetDepthStencilControl(int, int, int, int, int, int, int, int, int, int, int, int, int), GX2SetPolygonControl(int, int, int, int, int, int, int, int, int), GX2SetGeometryShader(void*), GX2SetStreamOutEnable(int), GX2SampleTopGPUCycle(void*), GX2SampleBottomGPUCycle(void*), GX2CalcDepthBufferHiZInfo(void*, u32*, u32*), GX2CalcColorBufferAuxInfo(void*, u32*, u32*);
extern void GX2SetGeometryUniformBlock(u32, u32, const void*), GX2SetGeometryShaderInputRingBuffer(void*, u32), GX2SetGeometryShaderOutputRingBuffer(void*, u32); extern u32 GX2CalcGeometryShaderInputRingBufferSize(u32), GX2TempGetGPUVersion(void), GX2GetVertexShaderGPRs(void*), GX2GetVertexShaderStackEntries(void*);

static u32 vertexShader[0x134 / 4], pixelShader[0xE8 / 4], fetchShader[8];
static u8 fetchCode[256] __attribute__((aligned(256)));
/* as in triangle.c: position and color go through as they are */
static u32 vertexCode[] __attribute__((aligned(256))) = {0, LE(0x89800000u), LE(0x0000A03Cu), LE(0x94000688u), LE(0x00014000u), LE(0x94200688u)};
static u32 pixelCode[] __attribute__((aligned(256))) = {0, LE(0x94200688u)};
static u8 stateA[0xA100] __attribute__((aligned(256))), stateB[0xA100] __attribute__((aligned(256)));
static u32 other[0x9C / 4], around[0x9C / 4], smooth[0x9C / 4], memory[3][0x74 / 4];

typedef struct { f32 x, y, z, r, g, b, a; } Vertex;
#define BOX(x0, y0, x1, y1, ...) {x0, y0, 0, __VA_ARGS__}, {x0, y1, 0, __VA_ARGS__}, {x1, y1, 0, __VA_ARGS__}, {x1, y0, 0, __VA_ARGS__}
static Vertex all[] __attribute__((aligned(64))) = {
  /* 0 */ BOX(100, 100, 300, 300, 1, 0, 0, 1), BOX(200, 200, 800, 400, 1, 1, 1, .5f),
  /* 8 */ BOX(100, 450, 300, 650, 0, 0, 1, .5f),
  /* 12: two strips */ {700, 100, 0, 0, 1, 0, 1}, {700, 200, 0, 0, 1, 0, 1}, {800, 100, 0, 0, 1, 0, 1}, {800, 200, 0, 0, 1, 0, 1}, {900, 100, 0, 0, 1, 1, 1}, {900, 200, 0, 0, 1, 1, 1}, {1000, 100, 0, 0, 1, 1, 1}, {1000, 200, 0, 0, 1, 1, 1},
  /* 20: a strip of quads */ {700, 300, 0, 1, 0, 1, 1}, {700, 400, 0, 1, 0, 1, 1}, {850, 300, 0, 1, 0, 1, 1}, {850, 400, 0, 1, 0, 1, 1}, {1000, 300, 0, 1, 0, 1, 1}, {1000, 400, 0, 1, 0, 1, 1},
  /* 26: a line, and a closed one */ {600, 500.5f, 0, 1, 1, 1, 1}, {1300, 500.5f, 0, 1, 1, 1, 1}, {700.5f, 500, 0, 1, .5f, 0, 1}, {900.5f, 500, 0, 1, .5f, 0, 1}, {900.5f, 700, 0, 1, .5f, 0, 1}, {700.5f, 700, 0, 1, .5f, 0, 1},
  /* 32 */ BOX(1100, 500, 1200, 700, 1, 1, 0, 1),
  /* 36 */ BOX(0, 0, 1280, 720, 1, 0, 0, 1),
};
static const u16 strips[] __attribute__((aligned(32))) = {0, 1, 2, 3, 0xFFFF, 4, 5, 6, 7};

static void common(void) {
  GX2SetDepthOnlyControl(0, 0, 7); GX2SetViewport(0, 0, W, H, 0, 1);
  GX2SetFetchShader(fetchShader); GX2SetVertexShader(vertexShader); GX2SetPixelShader(pixelShader);
  GX2SetAttribBuffer(0, 32 * sizeof *all, sizeof *all, all);  /* too little: the last boxes are behind this end. Some games do that, and a console draws them */
}
/* A shader writes the vertices of the last box into memory, in two parts. They were upside down. Nothing is drawn meanwhile. Then the box is drawn with them. */
extern void GX2SetStreamOutBuffer(u32, void*), GX2SetStreamOutContext(u32, void*, int), GX2SaveStreamOutContext(u32, void*), GX2SetRasterizerClipControl(int, int);
static u32 streamShader[0x134 / 4], rawFetch[8], stream[8], filledUntil;
static u8 rawFetchCode[256] __attribute__((aligned(256)));
static Vertex made[6] __attribute__((aligned(256)));
/* y = -y; then x, y, z go to place 0, and the color to place 3 of each vertex */
static u32 streamCode[] __attribute__((aligned(256))) = {0, LE(0x89800000u), LE(4u), LE(0xA0000000u), LE(0x00008000u), LE(0x90007003u), LE(0x00010003u), LE(0x9020F003u), LE(0x80001401u), LE(0x20200C90u)};
/* The same with numbers of 16 bits as input. */
static u32 halfFetch[8], halfStream[8]; static u8 halfFetchCode[256] __attribute__((aligned(256))); static Vertex fromHalves __attribute__((aligned(256)));
static const u16 halves[4] __attribute__((aligned(64))) = {0x3800, 0xBD00, 0x4200, 0x3C00};  /* 0.5, -1.25, 3, 1 */
static void streamed(void) {
  GX2SetVertexShader(streamShader); GX2SetFetchShader(halfFetch); GX2SetAttribBuffer(0, sizeof halves, sizeof halves, halves);
  GX2SetStreamOutBuffer(0, halfStream); GX2SetStreamOutEnable(1); GX2SetRasterizerClipControl(0, 1); GX2SetStreamOutContext(0, halfStream, 1); GX2DrawEx(1, 1, 0, 1);
  GX2SetFetchShader(fetchShader); GX2SetAttribBuffer(0, sizeof all, sizeof *all, all);
  GX2SetVertexShader(streamShader); GX2SetStreamOutBuffer(0, stream); GX2SetStreamOutEnable(1); GX2SetRasterizerClipControl(0, 1);
  GX2SetStreamOutContext(0, stream, 1); GX2DrawEx(1, 2, 32, 1); GX2SaveStreamOutContext(0, stream);
  GX2SetStreamOutContext(0, stream, 1);   /* from the start again, and then back to where it was */
  GX2SetStreamOutContext(0, stream, 0); GX2DrawEx(1, 4, 34, 1);   /* only two of these four have room */
  GX2SetStreamOutContext(0, stream, 1); GX2DrawEx(0x13, 4, 32, 1);   /* the same as a square: each corner once, in this order */
  GX2SetStreamOutEnable(0); GX2SetRasterizerClipControl(1, 1);
  GX2SetVertexShader(vertexShader); GX2SetFetchShader(rawFetch); GX2SetAttribBuffer(0, sizeof made, sizeof *made, made);
  GX2DrawEx(0x13, 4, 0, 1);
  GX2SetFetchShader(fetchShader); GX2SetAttribBuffer(0, sizeof all, sizeof *all, all);
}
/* A picture of points in rows goes into the chip's order and back. */
static void copies(void) {
  static const u32 modes[3] = {16, 4, 2};
  for (int k = 0; k < 3; k++) {
    u32* s = memory[k];
    s[0] = 1; s[1] = 100; s[2] = 60; s[3] = s[4] = 1; s[5] = 0x1A; s[7] = 1; s[12] = modes[k];
    GX2CalcSurfaceSizeAndAlignment(s); s[9] = (u32)get(s[8], s[14]);
  }
  static u32 back[0x74 / 4]; for (int k = 0; k < 0x74 / 4; k++) back[k] = memory[0][k]; back[9] = (u32)get(back[8], back[14]);
  u32 *from = (u32*)memory[0][9], *to = (u32*)back[9], pitch = back[15];
  for (u32 k = 0; k < back[8] / 4; k++) from[k] = k * 2654435761u, to[k] = 0;
  GX2CopySurface(memory[0], 0, 0, memory[1], 0, 0);   /* at once: one of them is in plain rows */
  GX2CopySurface(memory[1], 0, 0, memory[2], 0, 0);   /* in the list of commands */
  if (!GX2DrawDone()) FAIL("copies\n");
  if (*(u32*)memory[1][9] != from[0] || ((u32*)memory[1][9])[4] == from[4]) FAIL("the order of the points\n");
  GX2CopySurface(memory[2], 0, 0, back, 0, 0);
  for (u32 y = 0; y < 60; y++) for (u32 x = 0; x < 100; x++) if (to[y * pitch + x] != from[y * pitch + x]) FAIL("point %u, %u is wrong after the copies\n", x, y);
}
static void small(void) {
  u32 a = 0, b = 0; long long t[2] = {5, 5}; static u8 block[256] __attribute__((aligned(256)));
  GX2CalcDepthBufferHiZInfo(depth, &a, &b); if (!a || !b) FAIL("hi-z\n");
  GX2CalcColorBufferAuxInfo(color, &a, &b); if (!a || !b) FAIL("aux\n");
  GX2SampleTopGPUCycle(&t[0]); GX2SampleBottomGPUCycle(&t[1]); if (!GX2DrawDone()) FAIL("time\n"); if (t[0] == 5 || t[1] != -1) FAIL("times\n");
  GX2SetGeometryUniformBlock(0, 256, block); GX2SetGeometryShaderInputRingBuffer(block, 256); GX2SetGeometryShaderOutputRingBuffer(block, 256);
  if (GX2CalcGeometryShaderInputRingBufferSize(3) != 3 * 4 * 4096 || GX2TempGetGPUVersion() != 2 || GX2GetVertexShaderGPRs(vertexShader) != 3 || GX2GetVertexShaderStackEntries(vertexShader)) FAIL("numbers\n");
  GX2ConvertDepthBufferToTextureSurface(depth, depth, 0, 0); GX2ExpandDepthBuffer(depth);
}

int start(void) {
  begin();
  static const u32 inputs[16] = {0, 0, 0, 0x811, 0, 0, 0x00010205, 3,  1, 0, 12, 0x813, 0, 0, 0x00010203, 3};
  GX2InitFetchShaderEx(fetchShader, fetchCode, 2, inputs, 0, 0);
  vertexShader[0] = 3; vertexShader[3] = 1; vertexShader[0x10] = 2; vertexShader[0x11] = 0; vertexShader[0x12] = 1; vertexShader[0xD0 / 4] = sizeof vertexCode; vertexShader[0xD4 / 4] = (u32)vertexCode;
  pixelShader[0] = 1; pixelShader[1] = 2; pixelShader[2] = 1; pixelShader[4] = 1; pixelShader[0x94 / 4] = 15; pixelShader[0xA4 / 4] = sizeof pixelCode; pixelShader[0xA8 / 4] = (u32)pixelCode;
  for (int k = 0; k < sizeof all / sizeof *all; k++) { all[k].x = all[k].x / (W / 2) - 1; all[k].y = 1 - all[k].y / (H / 2); }
  GX2Invalidate(0x42, fetchCode, sizeof fetchCode); GX2Invalidate(0x40, all, sizeof all);
  /* The other picture is the second size of the second layer of a larger one. The layers and sizes around it get other colors, and must not touch it. */
  other[0] = 5; other[1] = 2 * W; other[2] = 2 * H; other[3] = 3; other[4] = 3; other[5] = 0x1A; other[7] = 2 | 1; other[12] = 4; other[13] = 5 << 8;
  GX2CalcSurfaceSizeAndAlignment(other); other[9] = (u32)get(other[8], other[14]); other[11] = (u32)get(other[10], other[14]);
  for (int k = 0; k < 0x9C / 4; k++) around[k] = other[k];
  other[0x74 / 4] = 1; other[0x78 / 4] = 1; other[0x7C / 4] = 1; around[0x7C / 4] = 3; GX2InitColorBufferRegs(other); GX2InitColorBufferRegs(around);
#ifdef LEAVEOUT
  smooth[0] = 6; smooth[1] = W; smooth[2] = H; smooth[3] = smooth[4] = 1; smooth[5] = 0x1A; smooth[6] = 1; smooth[7] = 2 | 1; smooth[12] = 4; smooth[0x7C / 4] = 1;
  GX2CalcSurfaceSizeAndAlignment(smooth); smooth[9] = (u32)get(smooth[8], smooth[14]); GX2InitColorBufferRegs(smooth);
#endif
  for (int k = 0; k < 0x134 / 4; k++) streamShader[k] = vertexShader[k];
  streamShader[0xD0 / 4] = sizeof streamCode; streamShader[0xD4 / 4] = (u32)streamCode; streamShader[0x110 / 4] = 1; streamShader[0x114 / 4] = sizeof *made;
  static const u32 raw[16] = {0, 0, 0, 0x811, 0, 0, 0x00010205, 0,  1, 0, 12, 0x813, 0, 0, 0x00010203, 0};
  GX2InitFetchShaderEx(rawFetch, rawFetchCode, 2, raw, 0, 0); GX2Invalidate(0x42, rawFetchCode, sizeof rawFetchCode);
  for (int k = 32; k < 36; k++) all[k].y = -all[k].y;
  GX2Invalidate(0x40, all, sizeof all);
  static const u32 half[16] = {0, 0, 0, 0x80F, 0, 0, 0x00010203, 3,  1, 0, 0, 0x80F, 0, 0, 0x00010203, 3};
  GX2InitFetchShaderEx(halfFetch, halfFetchCode, 2, half, 0, 0); GX2Invalidate(0x42, halfFetchCode, sizeof halfFetchCode); GX2Invalidate(0x40, (void*)halves, sizeof halves);
  halfStream[0] = sizeof fromHalves; halfStream[1] = (u32)&fromHalves; halfStream[2] = sizeof fromHalves;
  stream[0] = 4 * sizeof *made; stream[1] = (u32)made; stream[2] = sizeof *made; stream[7] = (u32)&filledUntil;
  copies(); small();

  /* State A mixes colors on the other picture, on the left side only. State B draws on the right side of the screen's picture. Everything is set once. */
  GX2SetupContextStateEx(stateA, 1); common();
  GX2SetColorBuffer(other, 0); GX2SetColorControl(0xCC, 1, 0, 1); GX2SetBlendControl(0, 4, 5, 0, 0, 0, 0, 0);
#ifdef WRONG
  GX2SetScissor(0, 0, 639, H);
#else
  GX2SetScissor(0, 0, 640, H);
#endif
  GX2SetupContextStateEx(stateB, 1); common(); GX2SetColorBuffer(color, 0); GX2SetLineWidth(1);
  u32 list = 0, size = 0; GX2GetContextStateDisplayList(stateA, &list, &size); if (list < (u32)stateA || list & 31 || !size || size & 31 || list + size > (u32)stateA + sizeof stateA) FAIL("the list of a state\n");

  for (int n = 0; n < 20; n++) {
    GX2SetContextState(stateA);
#ifdef LEAVEOUT   /* the same, by way of a picture with smoothed edges */
    GX2ClearColor(other, 1, 1, 1, 1); GX2ClearColor(smooth, .1f, .1f, .15f, 1); GX2ResolveAAColorBuffer(smooth, other, 1, 1);
#else
    GX2ClearColor(other, .1f, .1f, .15f, 1);
#endif
    GX2DrawEx(0x13, 8, 0, 1);
    GX2SetContextState(stateB);
    GX2ClearColor(color, 0, .5f, 0, 1); GX2SetScissor(640, 0, 640, H);
    if (n & 1) GX2CallDisplayList((void*)list, size); else GX2SetContextState(stateA);   /* two ways for the same */
    GX2DrawEx(5, 4, 8, 1);
    around[0x74 / 4] = 0; GX2ClearColor(around, 1, 0, 1, 1); around[0x74 / 4] = 2; GX2ClearColor(around, 1, 1, 0, 1);
    around[0x74 / 4] = 1; around[0x7C / 4] = 1; GX2ClearColor(around, 0, 1, 1, 1); around[0x78 / 4] = 2; GX2ClearColor(around, 0, 1, 1, 1); around[0x78 / 4] = 0; around[0x7C / 4] = 3;
    GX2CopySurface(other, 1, 1, color, 0, 0);
    GX2SetContextState(stateB);
    GX2DrawIndexedEx(6, 9, 4, strips, 12, 1);
    GX2SetPolygonControl(0, 0, 0, 1, 2, 2, 0, 0, 0);   /* each side has its own way of drawing, and both are filled: nothing special */
    GX2DrawEx(0x14, 6, 20, 1);
    GX2SetPolygonControl(0, 0, 1, 1, 2, 0, 0, 0, 0); GX2SetSpecialState(5, 1); GX2SetSpecialState(5, 0); GX2SetCullOnlyControl(0, 0, 0);
    GX2DrawEx(2, 2, 26, 1);
    GX2SetScissor(640, 540, 640, 100); GX2DrawEx(0x12, 4, 28, 1);
    GX2SetContextState(0); GX2SetScissor(0, 0, 10, 10);   /* nobody remembers this */
    GX2SetContextState(stateB); streamed();
#ifdef LEAVEOUT
    GX2SetScissor(0, 0, W, H);
    GX2SetPolygonControl(0, 0, 0, 1, 0, 0, 0, 0, 0); GX2DrawEx(0x13, 4, 36, 1); GX2SetCullOnlyControl(0, 0, 0);
    GX2SetSpecialState(7, 1); GX2DrawEx(0x13, 4, 36, 1); GX2SetSpecialState(7, 0);
    
    static u32 geometry[0xC0 / 4]; geometry[2] = 1; geometry[0x4C / 4] = geometry[0x54 / 4] = sizeof vertexCode; geometry[0x50 / 4] = geometry[0x58 / 4] = (u32)vertexCode;
    GX2SetShaderModeEx(2, 48, 64, 0, 0, 200, 192); GX2SetGeometryShader(geometry); GX2DrawEx(0x13, 4, 36, 1); GX2SetShaderModeEx(0, 48, 64, 0, 0, 200, 192); GX2SetVertexShader(vertexShader);
#endif
    show();
  }
  if (!GX2DrawDone()) FAIL("the last one\n");
  for (u32 k = 0; k < 4 * 7; k++) if (((u32*)made)[k] != (LE(((u32*)&all[32])[k]) ^ (k % 7 == 1 ? 0x80 : 0))) FAIL("stream out changed number %u\n", k);
  static const f32 numbers[7] = {.5f, 1.25f, 3, .5f, -1.25f, 3, 1};
  for (int k = 0; k < 7; k++) if (((u32*)&fromHalves)[k] != LE(((u32*)numbers)[k])) FAIL("stream out with 16 bit numbers: number %d is %08X\n", k, ((u32*)&fromHalves)[k]);
  if (filledUntil != 2 * sizeof *made || *(u32*)&made[4]) FAIL("stream out: %u\n", filledUntil);
  finish(20);
}
