// The shaders of tests/homebrew/cube.c, in C. scripts/make_test_shaders.py makes cube.inc from them, with LLVM's compiler.
typedef float float4 __attribute__((ext_vector_type(4)));
#define UNIFORM(n) ((__attribute__((address_space(8 + n))) const float4*)0)
void out(float4 value, int place, int kind) __asm__("llvm.r600.store.swizzle");

static float dot3(float4 a, float4 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

void cube_vertex(float4 number, float4 place, float4 normal, float4 where) {
  __attribute__((address_space(8))) const float4* turn = UNIFORM(0);  // 0-2: how the cubes are turned. 3: where the light comes from
  __attribute__((address_space(9))) const float4* view = UNIFORM(1);  // 0-2: from the world to the screen
  const float4 p = {dot3(turn[0], place) + where.x, dot3(turn[1], place) + where.y, dot3(turn[2], place) + where.z, 1};
  const float4 n = {dot3(turn[0], normal), dot3(turn[1], normal), dot3(turn[2], normal), 0};
  float light = dot3(n, turn[3]);
  if (light < 0) light = 0;
  out((float4){dot3(view[0], p) + view[0].w, dot3(view[1], p) + view[1].w, dot3(view[2], p) + view[2].w, 1}, 60, 1);
  out((float4){light, where.w, 0, 0}, 0, 2);
  out(place, 1, 2);
}

void cube_pixel(float4 lit, float4 p) {
  __attribute__((address_space(8))) const float4* shine = UNIFORM(0);  // 0: light from everywhere. 1: how strong the light is
  __attribute__((address_space(9))) const float4* color = UNIFORM(1);
  const float first = lit.y < 0.5f ? 1 : 0, last = lit.y > 1.5f ? 1 : 0;  // no `if`: LLVM would make one read by index of it, which has another instruction
  float4 c = color[0] * first + color[1] * (1 - first - last) + color[2] * last;
  float dark = 0, step = 1;
  for (int k = 0; k < (int)shine[1].y; k++) { step *= dot3(p, p) * 0.3f; dark += step; }
  c = c * (shine[0] + lit.x * shine[1].x) * (1 - dark * 0.1f);
  c.w = 1;
  out(c, 0, 0);
}
