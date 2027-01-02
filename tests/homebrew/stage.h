/* What our drawing programs share: the graphics functions, memory, the screens, one picture with depth, a sine. No Nintendo code. */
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
extern void GX2SetVertexUniformReg(u32, u32, const void*), GX2SetPixelUniformReg(u32, u32, const void*), GX2SetVertexUniformBlock(u32, u32, const void*), GX2SetPixelUniformBlock(u32, u32, const void*), GX2SetShaderModeEx(int, u32, u32, u32, u32, u32, u32);

#define LE(x) (((x) & 0xFFu) << 24 | ((x) & 0xFF00u) << 8 | ((x) >> 8 & 0xFF00u) | (x) >> 24)
static u32 color[0x9C / 4], depth[0xAC / 4];

static void surface(u32* s, u32 format, u32 use) { s[0] = 1; s[1] = W; s[2] = H; s[3] = 1; s[4] = 1; s[5] = format; s[7] = use; s[12] = 1; s[0x7C / 4] = 1; GX2CalcSurfaceSizeAndAlignment(s); }
#ifndef ROOM
#define ROOM 32   /* megabytes for all pictures */
#endif
static u32 heap;
static void* get(u32 size, u32 align) { void* p = MEMAllocFromExpHeapEx(heap, size, align); if (!p) FAIL("no memory\n"); return p; }

static f32 wave(f32 t) {  /* a sine; t counts whole turns */
  t -= (f32)(int)t; if (t < 0) t += 1;
  f32 s = 1; if (t >= .5f) { t -= .5f; s = -1; }
  const f32 p = t * (.5f - t);
  return s * 16 * p / (1.25f - 4 * p);
}

static void show(void) { GX2CopyColorBufferToScanBuffer(color, 1); GX2CopyColorBufferToScanBuffer(color, 4); GX2SwapScanBuffers(); GX2Flush(); }

#ifndef PACE
#define PACE 1   /* how many pictures of the screen each of ours stays */
#endif
#ifdef SRGB
#define SCREEN 0x41A  /* the TV and the GamePad get sRGB, so the plain picture must be changed */
#else
#define SCREEN 0x1A
#endif
static void begin(void) {
  u32 size = 0, more = 0, mem2 = MEMGetBaseHeapHandle(1);
  u32 room = ROOM << 20; void* block = MEMAllocFromExpHeapEx(mem2, room, 64);
  if (!block) FAIL("no large memory\n");
  heap = MEMCreateExpHeapEx(block, room, 0);
  static u32 arguments[] = {0}; GX2Init(arguments);
  GX2CalcTVSize(3, 0x1A, 2, &size, &more); if (size != W * H * 4 * 2) FAIL("TV size %u\n", size);
  GX2SetTVBuffer(get(size, 4096), size, 3, SCREEN, 2);
  GX2CalcDRCSize(1, 0x1A, 2, &size, &more); GX2SetDRCBuffer(get(size, 4096), size, 1, SCREEN, 2);
  GX2SetTVScale(W, H); GX2SetDRCScale(W, H); GX2SetTVEnable(1); GX2SetDRCEnable(1); GX2SetSwapInterval(PACE);

  surface(color, 0x1A, 2 | 1); surface(depth, 0x80E, 4);
  if (color[15] != W || color[8] != W * H * 4) FAIL("color size %u %u\n", color[15], color[8]);
  color[9] = (u32)get(color[8], color[14]); depth[9] = (u32)get(depth[8], depth[14]);
  GX2InitColorBufferRegs(color); GX2InitDepthBufferRegs(depth);
}
static void finish(u32 pictures) {
  if (!GX2DrawDone()) FAIL("the graphics did not finish\n");
  GX2WaitForVsync();
  u32 asked = 0, shown = 0; long long when[2]; GX2GetSwapStatus(&asked, &shown, &when[0], &when[1]);
  if (asked != pictures || shown + 2 < asked) FAIL("%u pictures asked for, %u shown\n", asked, shown);
  GX2Shutdown();
  OSReport("%u pictures drawn\n", pictures);
  exit(0);
}
