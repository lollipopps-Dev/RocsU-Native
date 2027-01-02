/* Three lit cubes that turn, and then a still picture that must look exactly like tests/make_cube.py. Its shaders are made by LLVM's compiler from
   tests/shaders/cube.h and get their numbers in both ways a Wii U has: two cubes from uniform registers, one from uniform blocks. No Nintendo code. WRONG is a planted mistake.
   LATER: one cube appears in the middle of the run, as when something happens in a game. */
#include "stage.h"
#include "../shaders/cube.inc"
#ifdef LATER
#define PICTURES 480  /* enough time for its shaders, even on a very busy machine */
#else
#define PICTURES 180
#endif

static u32 fetchShader[8], vertexShader[2][0x134 / 4], pixelShader[2][0xE8 / 4];
static u8 fetchCode[256] __attribute__((aligned(256)));
static u32 code[4][256] __attribute__((aligned(256)));
typedef struct { signed char place[4], normal[4]; } Vertex;
static Vertex cube[36] __attribute__((aligned(64)));
static f32 copies[3][4] __attribute__((aligned(64))) = {{-1.5f, 0, 1.5f, 0}, {1.5f, 0, -1.5f, 1}, {1.5f, 0, 1.5f, 2}};  /* where, and which color */
/* The uniform numbers. Vertex: 0-2 how the cubes are turned, 3 where the light comes from, 8-10 from the world to the screen. Pixel: 0-1 light, 8-10 colors. */
static f32 forVertex[16][4] = {{1}, {0, 1}, {0, 0, 1}, {.48f, .8f, .36f}, {0}, {0}, {0}, {0}, {.125f, 0, -.125f}, {-1 / 9.f, .25f, -1 / 9.f, 1 / 6.f}, {-.05f, -.05f, -.05f, .5f}};
static f32 forPixel[16][4] = {{.25f, .2f, .3f}, {.75f, 3}, {0}, {0}, {0}, {0}, {0}, {0}, {1, .45f, .3f}, {.35f, .85f, .5f}, {.4f, .6f, 1}};
static u32 blocks[122][2][2][64] __attribute__((aligned(256)));  /* blocks are little-endian in memory, and the chip reads whole 256 bytes */

static void makeCube(void) {
  Vertex* v = cube;
  for (int axis = 0; axis < 3; axis++) for (int side = 1; side >= -1; side -= 2) {
    static const signed char corners[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    for (int k = 0; k < 6; k++, v++) {  /* counter-clockwise, seen from outside */
      v->place[axis] = side; v->place[(axis + 1) % 3] = corners[k][0] * side; v->place[(axis + 2) % 3] = corners[k][1]; v->place[3] = 1;
      v->normal[axis] = 127 * side;
    }
  }
}
static u32* makeCode(int n, const u32* from, u32 size) { if (size > sizeof code[n]) FAIL("shader size %u\n", size); for (u32 k = 0; k < size / 4; k++) code[n][k] = LE(from[k]); return code[n]; }

static void draw(int picture) {
  GX2SetDefaultState();
  GX2SetColorBuffer(color, 0); GX2SetDepthBuffer(depth);
  GX2SetViewport(0, 0, W, H, 0, 1); GX2SetScissor(0, 0, W, H); GX2SetCullOnlyControl(0, 0, 1);
  GX2ClearColor(color, .02f, .07f, .16f, 1); GX2ClearDepthStencilEx(depth, 1, 0, 3);
  GX2SetFetchShader(fetchShader);
  GX2SetAttribBuffer(0, sizeof cube, sizeof *cube, cube);
  /* two copies with registers */
  GX2SetShaderModeEx(0, 48, 64, 0, 0, 200, 192);
  GX2SetVertexShader(vertexShader[0]); GX2SetPixelShader(pixelShader[0]);
  GX2SetVertexUniformReg(0, 64, forVertex); GX2SetPixelUniformReg(0, 32, forPixel); GX2SetPixelUniformReg(32, 32, forPixel[8]);
  GX2SetAttribBuffer(1, 32, 16, copies); GX2DrawEx(4, 36, 0, 2);
#ifdef LATER
  if (picture < 60) { show(); return; }  /* the third cube comes later, and its shaders are new then */
#endif
  /* the third with blocks */
  u32 (*b)[2][64] = blocks[picture];
  for (int k = 0; k < 64; k++) { b[0][k / 32][k % 32] = LE(((u32*)forVertex)[k]); b[1][k / 32][k % 32] = LE(((u32*)forPixel)[k]); }
  GX2Invalidate(0x44, b, sizeof *blocks);
  GX2SetShaderModeEx(1, 48, 64, 0, 0, 200, 192);
  GX2SetVertexShader(vertexShader[1]); GX2SetPixelShader(pixelShader[1]);
  for (int k = 0; k < 2; k++) { GX2SetVertexUniformBlock(k, 128, b[0][k]); GX2SetPixelUniformBlock(k, 128, b[1][k]); }
  GX2SetAttribBuffer(1, 16, 16, copies[2]); GX2DrawEx(4, 36, 0, 1);
  show();
}

int start(void) {
  begin();
  /* location, buffer, offset, format (whole numbers -127..127 as they are; as -1..1; four with a point), per copy, one step for each copy, order, byte order */
  static const u32 inputs[24] = {0, 0, 0, 0xA0A, 0, 0, 0x00010203, 3,  1, 0, 4, 0x20A, 0, 0, 0x00010203, 3,  2, 1, 0, 0x813, 1, 1, 0x00010203, 3};
  if (GX2CalcFetchShaderSizeEx(3, 0, 0) > sizeof fetchCode) FAIL("fetch shader size\n");
  GX2InitFetchShaderEx(fetchShader, fetchCode, 3, inputs, 0, 0);
  for (int k = 0; k < 2; k++) {
    u32 *v = vertexShader[k], *p = pixelShader[k];
    v[0] = 8; v[2] = 1 << 1; v[3] = 1; v[4] = 0 | 1 << 8; v[0x10] = 3; v[0x11] = 0; v[0x12] = 1; v[0x13] = 2;
    v[0xD0 / 4] = k ? sizeof vertexBlocks : sizeof vertexRegisters; v[0xD4 / 4] = (u32)makeCode(k, k ? vertexBlocks : vertexRegisters, v[0xD0 / 4]); v[0xD8 / 4] = k;
    p[0] = 8; p[1] = 2; p[2] = 2; p[4] = 2; p[5] = 0; p[6] = 1; p[0x94 / 4] = 15;
    p[0xA4 / 4] = k ? sizeof pixelBlocks : sizeof pixelRegisters; p[0xA8 / 4] = (u32)makeCode(2 + k, k ? pixelBlocks : pixelRegisters, p[0xA4 / 4]); p[0xAC / 4] = k;
  }
  makeCube();
  GX2Invalidate(0x42, fetchCode, sizeof fetchCode); GX2Invalidate(0x42, code, sizeof code); GX2Invalidate(0x40, cube, sizeof cube); GX2Invalidate(0x40, copies, sizeof copies);
  for (int n = 0; n < PICTURES; n++) {
    const f32 t = n < 120 ? n / 120.f : 0, s = wave(t), c = wave(t + .25f);
    f32 (*m)[4] = forVertex;
    m[0][0] = n < 120 ? c : 1; m[0][2] = s; m[2][0] = -s; m[2][2] = n < 120 ? c : 1;
#ifdef WRONG
    m[3][2] = .4f;  /* the light comes from a slightly different place */
#endif
    draw(n < 120 ? n : 120);
  }
  finish(PICTURES);
}
