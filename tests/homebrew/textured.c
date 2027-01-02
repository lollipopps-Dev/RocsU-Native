/* Three cubes with pictures on them, a small screen that shows a drawing of its own, and two smaller sizes of one picture. The cubes turn, and then there is a
   still picture that must look exactly like tests/make_textured.py. This program shuffles its pictures by itself, in the way the Wii U wants them (written from
   AMD's public description of these chips, not from RocsU's code). Shaders: tests/shaders/textured.h. No Nintendo code. WRONG is a planted mistake: one wrong point. */
#include "stage.h"
#include "../shaders/textured.inc"
extern void GX2InitTextureRegs(void*), GX2SetPixelTexture(void*, u32), GX2InitSampler(void*, int, int), GX2InitSamplerZMFilter(void*, int, int), GX2InitSamplerLOD(void*, f32, f32, f32), GX2SetPixelSampler(void*, u32), GX2SetSurfaceSwizzle(void*, u32);
extern u32 GX2GetSurfaceSwizzle(void*), GX2GetSurfaceMipPitch(void*, u32), GX2GetSurfaceFormatBits(u32), GX2SurfaceIsCompressed(u32);

static u32 fetchShader[8], vertexShader[0x134 / 4], pixelShader[0xE8 / 4], samplers[3][3];
static u8 fetchCode[256] __attribute__((aligned(256)));
static u32 code[2][256] __attribute__((aligned(256)));
typedef struct { f32 place[4], at[4]; } Vertex;
static Vertex cube[36] __attribute__((aligned(64))), square[4] __attribute__((aligned(64))) = {{{0, 0, 0, 1}, {0, 0}}, {{0, 1, 0, 1}, {0, 1}}, {{1, 0, 0, 1}, {1, 0}}, {{1, 1, 0, 1}, {1, 1}}};
static u8 forBlocks[2048] __attribute__((aligned(256)));
static u32 small[0x9C / 4], smallDepth[0xAC / 4], textures[6][0x9C / 4];
enum { COLORS, PACKED, GREY, SIZES, DRAWN, WORDS };
#ifdef BYTES
extern void GX2SetPolygonControl(int, int, int, int, int, int, int, int, int), GX2SetPolygonOffset(f32, f32, f32, f32, f32);
static u32 words[0x9C / 4];  /* a quarter of the points, four bytes each */
#endif

static void makeCube(void) {
  static const f32 light[3][2] = {{.8f, .5f}, {1, .4f}, {.65f, .5f}};
  Vertex* v = cube;
  for (int axis = 0; axis < 3; axis++) for (int side = 1; side >= -1; side -= 2) {
    static const signed char corners[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    for (int k = 0; k < 6; k++, v++) {  /* counter-clockwise, seen from outside */
      v->place[axis] = side; v->place[(axis + 1) % 3] = v->at[0] = corners[k][0] * side; v->place[(axis + 2) % 3] = v->at[1] = corners[k][1]; v->place[3] = light[axis][side < 0];
    }
  }
}

/* Where an element of a picture is. Eight by eight elements are one tile; the order inside depends on their size. */
static u32 inTile(u32 x, u32 y, u32 bits) {
  const u32 x0 = x & 1, x1 = x >> 1 & 1, x2 = x >> 2 & 1, y0 = y & 1, y1 = y >> 1 & 1, y2 = y >> 2 & 1;
  if (bits == 8) return x0 | x1 << 1 | x2 << 2 | y1 << 3 | y0 << 4 | y2 << 5;
  if (bits == 32) return x0 | x1 << 1 | y0 << 2 | x2 << 3 | y1 << 4 | y2 << 5;
  return x0 | y0 << 1 | x1 << 2 | x2 << 3 | y1 << 4 | y2 << 5;  /* 64 */
}
static u32 where(u32 mode, u32 pitch, u32 bits, u32 swizzle, u32 x, u32 y) {
  const u32 tile = inTile(x, y, bits) * bits / 8;
  if (mode == 2) return (pitch / 8 * (y / 8) + x / 8) * 8 * bits + tile;
  if (mode != 4) FAIL("layout %u\n", mode);
  /* The tiles are spread over 2 channels ("pipes") with 4 banks each. A block of 4 by 2 tiles has one tile in each. */
  const u32 pipe = ((x >> 3 ^ y >> 3) ^ swizzle) & 1, bank = ((y >> 5 ^ x >> 3) & 1 | (y >> 4 ^ x >> 4) << 1 & 2) ^ swizzle >> 1 & 3;
  const u32 block = (pitch / 32 * (y / 16) + x / 32) * 32 * 16 * bits / 8, in = tile + block / 8;
  return (in >> 8) << 11 | bank << 9 | pipe << 8 | in & 255;
}

extern void* OSBlockMove(void*, const void*, u32, int); extern void DCFlushRange(const void*, u32);
static u32* make(int n, u32 width, u32 levels, u32 format, u32 parts, u32 swizzle) {
  u32* t = textures[n];
  t[0] = 1; t[1] = t[2] = width; t[3] = 1; t[4] = levels; t[5] = format; t[7] = 1;
  if (swizzle) GX2SetSurfaceSwizzle(t, swizzle);
  GX2CalcSurfaceSizeAndAlignment(t);
  if (GX2GetSurfaceSwizzle(t) != swizzle) FAIL("swizzle\n");
  t[9] = (u32)get(t[8], t[14]); if (t[10]) t[11] = (u32)get(t[10], t[14]);
  t[0x78 / 4] = levels; t[0x80 / 4] = 1; t[0x84 / 4] = parts;
  GX2InitTextureRegs(t);
  return t;
}
/* Puts one size of a picture into memory. */
static void fill(const u32* t, u32 level, void (*element)(u8*, u32, u32)) {
  const u32 bits = GX2GetSurfaceFormatBits(t[5]) * (GX2SurfaceIsCompressed(t[5]) ? 16 : 1), until = t[13] >> 16 & 255, side = (t[1] >> level) / (GX2SurfaceIsCompressed(t[5]) ? 4 : 1);
  u8* start = (u8*)(level ? t[11] + (level > 1 ? t[16 + level - 1] : 0) : t[9]);
  for (u32 y = 0; y < side; y++) for (u32 x = 0; x < side; x++) element(start + where(level < until ? t[12] : 2, GX2GetSurfaceMipPitch((void*)t, level), bits, level < until ? t[13] >> 8 & 7 : 0, x, y), x, y);
}
static void colors(u8* p, u32 x, u32 y) {
  p[0] = (x ^ y) * 4; p[1] = 64 + x * 2; p[2] = 255 - y * 3; p[3] = 255;
#ifdef WRONG
  if (x == 30 && y == 33) p[1] ^= 64;
#endif
}
static void packed(u8* p, u32 x, u32 y) {  /* 4x4 points: two colors, and which one where */
  const u32 a = (31 - x) << 11 | y * 4 << 5 | 8, b = x << 11 | 20 << 5 | (31 - y);
  p[0] = a; p[1] = a >> 8; p[2] = b; p[3] = b >> 8; p[4] = p[5] = 0x50; p[6] = p[7] = 0x05;
}
static void rings(u8* p, u32 x, u32 y) { const int a = x - 32, b = y - 32; p[0] = 255 - (a * a + b * b) / 8; }
static void largeRings(u8* p, u32 x, u32 y) { rings(p, x / 4, y / 4); }
static void floats(u8* p, u32 x, u32 y) { union { f32 f; u32 u; } v; rings(p, x, y); v.f = p[0] / 255.f; for (int k = 0; k < 4; k++) p[k] = v.u >> 8 * k; }
static void largest(u8* p, u32 x, u32 y) { p[0] = 255; p[1] = p[2] = 0; p[3] = 255; }
static void half(u8* p, u32 x, u32 y) { p[0] = x * 2; p[1] = y * 2; p[2] = 128; p[3] = 255; }
static void quarter(u8* p, u32 x, u32 y) { p[0] = x * 4; p[1] = 255 - y * 4; p[2] = 0; p[3] = 255; }

static void view(f32 x0, f32 x2, f32 xw, f32 y0, f32 y1, f32 y2, f32 yw, f32 z, f32 part, f32 middle, f32 c, f32 s) {
  const f32 v[4][4] = {{x0 * c - x2 * s, 0, x0 * s + x2 * c, xw}, {y0 * c - y2 * s, y1, y0 * s + y2 * c, yw}, {z * c - z * s, z, z * s + z * c, .5f}, {part, middle}};
  GX2SetVertexUniformReg(0, 16, v);
}
static void onScreen(int texture, f32 x, f32 y, f32 size) {
  const f32 v[4][4] = {{size / (W / 2), 0, 0, x / (W / 2) - 1}, {0, -size / (H / 2), 0, 1 - y / (H / 2)}, {0, 0, 0, .5f}, {1, 0}};
  GX2SetVertexUniformReg(0, 16, v);
  GX2SetPixelTexture(textures[texture], 0); GX2DrawEx(6, 4, 0, 1);
}
#ifdef BYTES  /* The grey picture is made as some games do it: drawn with four bytes at a time on a smaller picture, and then read as one with single bytes. */
static void drawWords(void) {
  static const f32 v[4][4] = {{2, 0, 0, -1}, {0, -2, 0, 1}, {0, 0, 0, .5f}, {1, 0}};
  GX2SetColorBuffer(words, 0); GX2SetViewport(0, 0, words[1], words[2], 0, 1); GX2SetScissor(0, 0, words[1], words[2]);
  GX2ClearColor(words, 1, 0, 1, 0);
  GX2SetDepthOnlyControl(0, 0, 7); GX2SetCullOnlyControl(0, 0, 0);
  GX2SetAttribBuffer(0, sizeof square, sizeof *square, square);
  GX2SetVertexUniformReg(0, 16, v);
  GX2SetPixelTexture(textures[WORDS], 0); GX2DrawEx(6, 4, 0, 1);
  GX2SetDepthOnlyControl(1, 1, 1);
}
#endif
static void start3d(u32* c, u32* d, u32 w, u32 h, f32 r, f32 g, f32 b) {
  GX2SetColorBuffer(c, 0); GX2SetDepthBuffer(d); GX2SetViewport(0, 0, w, h, 0, 1); GX2SetScissor(0, 0, w, h);
  GX2ClearColor(c, r, g, b, 1); GX2ClearDepthStencilEx(d, 1, 0, 3);
  GX2SetCullOnlyControl(0, 0, 1);
  GX2SetAttribBuffer(0, sizeof cube, sizeof *cube, cube);
}
extern void GX2SetupContextStateEx(void*, int), GX2SetContextState(void*);
static void draw(f32 c, f32 s) {
  GX2SetDefaultState();
  GX2SetFetchShader(fetchShader); GX2SetShaderModeEx(0, 48, 64, 0, 0, 200, 192); GX2SetVertexShader(vertexShader); GX2SetPixelShader(pixelShader);
  GX2SetPixelSampler(samplers[0], 0);
#ifdef BYTES
  drawWords();
#endif
  /* the picture for the small screen */
#ifdef TALL  /* as two pictures, one below the other. Games do that with shadows */
  for (int n = 0; n < 2; n++) {
    static u32 half[0x9C / 4];
    for (int k = 0; k < 0x9C / 4; k++) half[k] = small[k];
    half[2] = 128; half[9] = small[9] + n * small[8] / 2; GX2InitColorBufferRegs(half);
    start3d(half, smallDepth, 256, 128, .4f, .2f, .1f);
    GX2SetViewport(0, n * -128.f, 256, 256, 0, 1);
    view(.3125f, -.3125f, 0, -.15625f, .3515625f, -.15625f, 0, -.05f, 10 / 64.f, .5f, c, -s);
    GX2SetPixelTexture(textures[COLORS], 0); GX2DrawEx(4, 36, 0, 1);
  }
#else
  start3d(small, smallDepth, 256, 256, .4f, .2f, .1f);
  view(.3125f, -.3125f, 0, -.15625f, .3515625f, -.15625f, 0, -.05f, 10 / 64.f, .5f, c, -s);
  GX2SetPixelTexture(textures[COLORS], 0); GX2DrawEx(4, 36, 0, 1);
#endif
  GX2Invalidate(0x40, (void*)small[9], small[8]);
  /* everything */
  start3d(color, depth, W, H, .02f, .07f, .16f);
  static const f32 places[3][2] = {{-.71875f, .3f}, {-.25f, -.2f}, {.234375f, .3f}};  /* 180,252  480,432  790,252 */
#ifdef CROWD  /* to measure speed: as many small drawings as The Wind Waker HD has. Each has another mesh, picture and place of its shaders than the one before. Not a picture to compare */
#define DRAWINGS 6000
  static Vertex meshes[250][36] __attribute__((aligned(64))); static u32 kinds[60][0x9C / 4], codes[40][512] __attribute__((aligned(256))), shaders[2][40][0x134 / 4]; static int ready;
  if (!ready++) {
    for (int k = 0; k < 250; k++) for (int n = 0; n < 36; n++) { meshes[k][n] = cube[n]; meshes[k][n].at[0] += k / 250.f; }
    for (int k = 0; k < 60; k++) { textures[k % 3][13] = 0; make(COLORS + k % 3, 64, 1, k % 3 == 0 ? 0x1A : k % 3 == 1 ? 0x31 : 1, k % 3 == 2 ? 5 : 0x00010203, k & 7); fill(textures[k % 3], 0, k % 3 == 0 ? colors : k % 3 == 1 ? packed : rings); for (int n = 0; n < 0x9C / 4; n++) kinds[k][n] = textures[k % 3][n]; }
    for (int k = 0; k < 40; k++) for (int side = 0; side < 2; side++) {
      for (int n = 0; n < 256; n++) codes[k][side * 256 + n] = code[side][n];
      codes[k][side * 256 + 255] = k;
      for (int n = 0; n < (side ? 0xE8 : 0x134) / 4; n++) shaders[side][k][n] = side ? pixelShader[n] : vertexShader[n];
      shaders[side][k][(side ? 0xA4 : 0xD0) / 4] = 1024; shaders[side][k][(side ? 0xA8 : 0xD4) / 4] = (u32)(codes[k] + side * 256);
    }
    GX2Invalidate(0x42, codes, sizeof codes); GX2Invalidate(0x40, meshes, sizeof meshes);
  }
  for (int k = 0; k < DRAWINGS; k++) {
    if (k % 4 == 0) { GX2SetVertexShader(shaders[0][k / 4 % 40]); GX2SetPixelShader(shaders[1][k / 4 % 40]); GX2SetPixelSampler(samplers[0], 0); GX2SetDepthOnlyControl(1, 1, 1); }
    GX2SetAttribBuffer(0, sizeof *meshes, sizeof **meshes, meshes[k % 250]);
    view(.0125f, -.0125f, places[k % 3][0], -1 / 90.f, .025f, -1 / 90.f, places[k % 3][1], -.05f, 20 / 64.f, .5f, c, s);
    if (k % 3 == 0) GX2Invalidate(0x44, (void*)&forBlocks[k % 1024], 256);  /* numbers for the shaders, that it has just written */
    GX2SetPixelTexture(kinds[k * 7 % 60], 0); GX2DrawEx(4, 36, 0, 1);
  }
  GX2SetVertexShader(vertexShader); GX2SetPixelShader(pixelShader);
#endif
#ifdef HEAVY  /* to measure speed: as much work as in a real game. Not a picture to compare */
  static Vertex many[1512] __attribute__((aligned(64))); static u8 states[2][0xA100] __attribute__((aligned(256))); static int ready;
  if (!ready++) { for (int k = 0; k < 1512; k++) many[k] = cube[k % 36]; for (int k = 0; k < 2; k++) GX2SetupContextStateEx(states[k], 0); }
  for (int k = 0; k < 180; k++) {
    if (k % 15 == 0) {
      GX2SetContextState(states[k / 15 & 1]); GX2SetColorBuffer(color, 0); GX2SetDepthBuffer(depth); GX2SetViewport(0, 0, W, H, 0, 1); GX2SetScissor(0, 0, W, H);
      GX2SetFetchShader(fetchShader); GX2SetShaderModeEx(0, 48, 64, 0, 0, 200, 192); GX2SetVertexShader(vertexShader); GX2SetPixelShader(pixelShader); GX2SetPixelSampler(samplers[0], 0);
      GX2SetAttribBuffer(0, sizeof many, sizeof *many, many);
    }
    view(.0125f, -.0125f, places[k % 3][0], -1 / 90.f, .025f, -1 / 90.f, places[k % 3][1], -.05f, 20 / 64.f, .5f, c, s);
    GX2SetPixelTexture(textures[k % 3], 0); GX2DrawEx(4, 1512, 0, 1);
  }
  GX2SetContextState(0);
#endif
  for (int k = 0; k < 3; k++) {
    view(.125f, -.125f, places[k][0], -1 / 9.f, .25f, -1 / 9.f, places[k][1], -.05f, 20 / 64.f, .5f, c, s);
#ifdef FLOATS  /* and its points are mixed */
    if (k == 2) GX2SetPixelSampler(samplers[2], 0);
#endif
    GX2SetPixelTexture(textures[k], 0); GX2DrawEx(4, 36, 0, 1);
  }
  GX2SetCullOnlyControl(0, 0, 0); GX2SetDepthOnlyControl(0, 0, 7);
  GX2SetAttribBuffer(0, sizeof square, sizeof *square, square);
#ifdef BYTES  /* Three times in the same place. Only the fronts of triangles are moved away. The second one shows its back, so it stays; the third one is behind it. */
  GX2SetDepthOnlyControl(1, 1, 3); GX2SetPolygonOffset(1000, 0, 0, 0, 0);
  const int front = 0;
  GX2SetPolygonControl(front, 0, 0, 0, 2, 2, 0, 0, 0); onScreen(COLORS, 960, 56, 256);
  GX2SetPolygonControl(!front, 0, 0, 0, 2, 2, 1, 0, 0); onScreen(DRAWN, 960, 56, 256);
  GX2SetPolygonControl(front, 0, 0, 0, 2, 2, 1, 0, 0); onScreen(COLORS, 960, 56, 256);
  GX2SetPolygonControl(front, 0, 0, 0, 2, 2, 0, 0, 0); GX2SetDepthOnlyControl(0, 0, 7);
#else
  onScreen(DRAWN, 960, 56, 256);
#endif
  GX2SetPixelSampler(samplers[1], 0);
  onScreen(SIZES, 960, 400, 128); onScreen(SIZES, 1120, 400, 64);
  show();
}

int start(void) {
  begin();
  static const u32 inputs[16] = {0, 0, 0, 0x813, 0, 0, 0x00010203, 3,  1, 0, 16, 0x813, 0, 0, 0x00010203, 3};
  if (GX2CalcFetchShaderSizeEx(2, 0, 0) > sizeof fetchCode) FAIL("fetch shader size\n");
  GX2InitFetchShaderEx(fetchShader, fetchCode, 2, inputs, 0, 0);
  u32 *v = vertexShader, *p = pixelShader;
  if (sizeof vertexRegisters > sizeof *code || sizeof pixelRegisters > sizeof *code) FAIL("shader size\n");
  for (u32 k = 0; k < sizeof vertexRegisters / 4; k++) code[0][k] = LE(vertexRegisters[k]);
  for (u32 k = 0; k < sizeof pixelRegisters / 4; k++) code[1][k] = LE(pixelRegisters[k]);
  v[0] = 8; v[2] = 0 << 1; v[3] = 1; v[4] = 0; v[0x10] = 2; v[0x11] = 0; v[0x12] = 1; v[0xD0 / 4] = sizeof vertexRegisters; v[0xD4 / 4] = (u32)code[0];
  p[0] = 8; p[1] = 2; p[2] = 1; p[4] = 1; p[5] = 0; p[0x94 / 4] = 15; p[0xA4 / 4] = sizeof pixelRegisters; p[0xA8 / 4] = (u32)code[1];
#ifdef TALL  /* and the shaders are in buffers that the library made: nothing says where the code is, except the buffer's description at the end */
  v[0x128 / 4] = 4; v[0x12C / 4] = v[0xD0 / 4] / 4; v[0x130 / 4] = v[0xD4 / 4]; v[0xD0 / 4] = v[0xD4 / 4] = 0;
  p[0xDC / 4] = 4; p[0xE0 / 4] = p[0xA4 / 4] / 4; p[0xE4 / 4] = p[0xA8 / 4]; p[0xA4 / 4] = p[0xA8 / 4] = 0;
#endif
  makeCube();

  /* the pictures */
  fill(make(COLORS, 64, 1, 0x1A, 0x00010203, 3), 0, colors);
  fill(make(PACKED, 64, 1, 0x31, 0x00010203, 6), 0, packed);
#ifdef FLOATS  /* the same numbers with 32 bits */
  fill(make(GREY, 64, 1, 0x80E, 0x00000005, 0), 0, floats);
#elif defined BYTES  /* four times as large, because small pictures have room at their sides. It looks the same */
  fill(make(GREY, 256, 1, 1, 0x00000005, 0), 0, largeRings);
#else
  fill(make(GREY, 64, 1, 1, 0x00000005, 0), 0, rings);
#endif
#ifdef BYTES
  for (int k = 0; k < 2; k++) {  /* the same memory with four bytes for each point, to read it; and another one to draw on */
    u32* s = k ? words : textures[WORDS];
    s[0] = 1; s[1] = s[2] = 256 / 2; s[3] = s[4] = 1; s[5] = 0x1A; s[7] = 3; s[12] = textures[GREY][12]; s[13] = textures[GREY][13]; GX2CalcSurfaceSizeAndAlignment(s);
    if (s[8] != textures[GREY][8]) FAIL("the two pictures are not equally large: %u, %u\n", s[8], textures[GREY][8]);
    s[9] = k ? (u32)get(s[8], s[14]) : textures[GREY][9]; s[0x7C / 4] = 1;
    if (k) { GX2InitColorBufferRegs(s); break; }
    GX2Invalidate(0x40, (void*)s[9], s[8]);
    s[0x78 / 4] = s[0x80 / 4] = 1; s[0x7C / 4] = 0; s[0x84 / 4] = 0x00010203; GX2InitTextureRegs(s);
  }
  textures[GREY][9] = words[9]; GX2InitTextureRegs(textures[GREY]);
  if (words[12] != 4) FAIL("layout\n");
#endif
  u32* sizes = make(SIZES, 256, 3, 0x1A, 0x00010203, 5);
  fill(sizes, 0, largest); fill(sizes, 1, half); fill(sizes, 2, quarter);
  /* a picture to draw on, and a texture that looks at it */
  for (int k = 0; k < 2; k++) {
    u32* s = k ? smallDepth : small;
    s[0] = 1; s[1] = s[2] = 256; s[3] = s[4] = 1; s[5] = k ? 0x80E : 0x1A; s[7] = k ? 4 : 3; s[0x7C / 4] = 1;
    GX2CalcSurfaceSizeAndAlignment(s); s[9] = (u32)get(s[8], s[14]);
  }
  GX2InitColorBufferRegs(small); GX2InitDepthBufferRegs(smallDepth);
  u32* t = textures[DRAWN];
  for (int k = 0; k < 0x74 / 4; k++) t[k] = small[k];
  t[0x78 / 4] = t[0x80 / 4] = 1; t[0x84 / 4] = 0x00010203; GX2InitTextureRegs(t);
  GX2InitSampler(samplers[0], 0, 0); GX2InitSampler(samplers[1], 2, 0); GX2InitSampler(samplers[2], 0, 1); GX2InitSamplerZMFilter(samplers[1], 1, 1); GX2InitSamplerLOD(samplers[1], 0, 13, 0);

  GX2Invalidate(0x42, fetchCode, sizeof fetchCode); GX2Invalidate(0x42, code, sizeof code); GX2Invalidate(0x40, cube, sizeof cube); GX2Invalidate(0x40, square, sizeof square);
  /* A texture has wrong points in many small places, until just before the picture that is looked at. Who does not listen to what the program says finds that out too late. */
  u8* points = (u8*)textures[COLORS][9]; const u32 size = textures[COLORS][8]; u8* right = (u8*)get(size, 64);
  OSBlockMove(right, points, size, 0);
  for (u32 k = 0; k < size; k++) if (k % 260 >= 64 && k % 260 < 224) points[k] = 0x55;
  DCFlushRange(points, size);
  for (int n = 0; n < 180; n++) { const f32 t = n / 120.f; if (n == 149) { GX2DrawDone(); OSBlockMove(points, right, size, 1); } if (n < 120) draw(wave(t + .25f), wave(t)); else draw(1, 0); }
  finish(180);
}
