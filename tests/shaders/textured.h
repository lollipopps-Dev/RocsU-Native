// The shaders of tests/homebrew/textured.c, in C. scripts/make_test_shaders.py makes textured.inc from them, with LLVM's compiler.
typedef float float4 __attribute__((ext_vector_type(4)));
#define UNIFORM(n) ((__attribute__((address_space(8 + n))) const float4*)0)
void out(float4 value, int place, int kind) __asm__("llvm.r600.store.swizzle");
float4 read(float4 at, int dx, int dy, int dz, int texture, int sampler, int x, int y, int z, int w) __asm__("llvm.r600.tex");

void textured_vertex(float4 number, float4 place, float4 at) {  // place.w: how bright this side is
  __attribute__((address_space(8))) const float4* view = UNIFORM(0);  // 0-2: to the screen. 3: how much of the picture is on one side
  const float4 p = {place.x, place.y, place.z, 1};
  out((float4){p.x * view[0].x + p.y * view[0].y + p.z * view[0].z + view[0].w, p.x * view[1].x + p.y * view[1].y + p.z * view[1].z + view[1].w, p.x * view[2].x + p.y * view[2].y + p.z * view[2].z + view[2].w, 1}, 60, 1);
  out((float4){at.x * view[3].x + view[3].y, at.y * view[3].x + view[3].y, place.w, 0}, 0, 2);
}

void textured_pixel(float4 at) {
  float4 c = read(at, 0, 0, 0, 0, 0, 1, 1, 1, 1);
  c.x *= at.z; c.y *= at.z; c.z *= at.z;
  out(c, 0, 0);
}
