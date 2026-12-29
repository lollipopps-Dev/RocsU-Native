// Small programs in C that run twice: here on the processor, and as a pixel shader. LLVM's compiler, which knows nothing about RocsU, makes the
// shader (scripts/make_test_shaders.py). Both must give the same answers. Each gets 8 numbers for every point and the uniform numbers u and v.
// Add a program: write it here, add it to CASES, run the script.
#pragma once
#ifdef __R600__
#define UNIFORM __attribute__((address_space(8))) const
#define UNIFORM2 __attribute__((address_space(9))) const
#else
#define UNIFORM const
#define UNIFORM2 const
#endif
#define INPUTS float a, float b, float c, float d, float e, float f, float g, float h, UNIFORM float* u, UNIFORM2 float* v
#define PROGRAM(type, name) static inline __attribute__((always_inline)) type name(INPUTS)

// name, how exact: 0 to the last bit, otherwise the allowed relative difference
#define CASES(X) X(mix, 1e-5f) X(branches, 1e-5f) X(collatz, 0) X(fractal, 0) X(nested_loops, 0) X(scramble, 0) X(waves, 2e-3f) X(roots, 1e-4f) X(uniforms, 1e-5f) X(table, 0) X(sorting, 0) X(states, 0) X(rounding, 1e-5f) X(light, 1e-4f) X(continues, 0)

PROGRAM(float, mix) { return a * b + c * 3.0f - d / (1.0f + e * e) + (f > g ? h : -h); }
PROGRAM(float, branches) {
  float r;
  if (a > b) {
    r = __builtin_sqrtf(a - b) * c;
    if (d > 0) { r = r * d + e; r += 1.0f / (1.0f + f * f); if (g < h) r = r * g - 2.0f * h; }
    else { r = r - d * f; r = r * r + g; }
  } else {
    r = (b - a) * d;
    if (c > e || f > g) r = __builtin_floorf(r * 4) + h; else r = r * 0.25f - e * h + f * f * f;
  }
  return r;
}
PROGRAM(unsigned, collatz) { unsigned n = (unsigned)__builtin_fabsf(a * 100) + 1, steps = 0; while (n != 1 && steps < 300) { n = n & 1 ? 3 * n + 1 : n >> 1; steps++; } return steps << 16 | (n & 0xFFFF); }
PROGRAM(unsigned, fractal) {
  float x = 0, y = 0, cx = a * 0.25f, cy = b * 0.125f;
  int n = 0;
  for (; n < 60; n++) { float t = x * x - y * y + cx; y = 2 * x * y + cy; x = t; if (x * x + y * y > 4) break; }
  return n;
}
PROGRAM(unsigned, nested_loops) {
  unsigned sum = 0;
  int rows = (int)(__builtin_fabsf(a)) & 7, columns = (int)(__builtin_fabsf(b)) & 7;
  for (int y = 0; y <= rows; y++) { for (int x = 0; x <= columns; x++) { if (((x ^ y) & 3) == 3) break; sum = sum * 31 + x * y + 1; } sum ^= sum >> 7; }
  return sum;
}
PROGRAM(unsigned, scramble) {
  unsigned x = (unsigned)(int)(a * 1000) ^ 0x9E3779B9u, y = (unsigned)(int)(b * 77) + 12345u;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5; y = y * 1664525u + 1013904223u;
  const int s = (int)(x + y) >> 3;
  return ((unsigned)s | (y & 0xF0F0F0F0u)) - (~x & 0xFFFFu);
}
PROGRAM(float, waves) { return __builtin_sinf(a) * 2 + __builtin_cosf(b * 0.5f) + 4; }
PROGRAM(float, roots) { const float p = __builtin_fabsf(a) + 0.5f; return __builtin_exp2f(c * 0.25f) + __builtin_log2f(p) + 1.0f / p + __builtin_sqrtf(p * 3) + 10; }
PROGRAM(float, uniforms) { return a * u[0] + b * u[5] + c * u[74] + d * v[3] + v[141] * e + (a > 0 ? u[2] : v[9]); }
PROGRAM(unsigned, table) {  // only reads by index: LLVM 18 loses writes by index (it reads the same register in the same group). test_shader.cpp has its own test for those
  const unsigned t[8] = {(unsigned)__builtin_fabsf(c), (unsigned)__builtin_fabsf(d), 7, (unsigned)__builtin_fabsf(e), 99, (unsigned)__builtin_fabsf(f), (unsigned)__builtin_fabsf(g), 1};
  const int i = (int)__builtin_fabsf(a) & 7, j = (int)__builtin_fabsf(b) & 7;
  return t[i] | t[(i + 3) & 7] << 8 | t[j] << 16 | (t[7 - i] ^ t[j]) << 24;
}
PROGRAM(unsigned, sorting) {
  float x = a, y = b, z = c, q = d, t;
  if (x > y) { t = x; x = y; y = t; }
  if (z > q) { t = z; z = q; q = t; }
  if (x > z) { t = x; x = z; z = t; }
  if (y > q) { t = y; y = q; q = t; }
  if (y > z) { t = y; y = z; z = t; }
  return (x == a) | (y == b) << 1 | (z == c) << 2 | (q == d) << 3 | (x <= y && y <= z && z <= q) << 4;
}
PROGRAM(unsigned, states) {  // a little machine that changes its mind
  unsigned s = (unsigned)(int)a & 3, r = 1;
  for (int n = 0; n < 20; n++) {
    if (s == 0) { r += 3; s = r & 1 ? 2 : 1; }
    else if (s == 1) { r *= 5; s = 3; }
    else if (s == 2) { r ^= 0x1234; s = r & 4 ? 0 : 3; }
    else { r = r * 2 + 1; s = (unsigned)n & 1; if (r & 0x100) { r += (unsigned)n; break; } }
  }
  return r;
}
PROGRAM(float, rounding) { return __builtin_floorf(a) + __builtin_ceilf(b) * 16 + __builtin_truncf(c) * 256 + __builtin_rintf(d) * 4096 + (float)(int)e * 0.125f + (float)((unsigned)__builtin_fabsf(f) & 15) * 0.0625f; }
PROGRAM(float, light) {
  const float n = 1.0f / __builtin_sqrtf(a * a + b * b + c * c + 0.01f), x = a * n, y = b * n, z = c * n;
  float l = x * u[0] + y * u[1] + z * u[2];
  l = l < 0 ? 0 : l > 1 ? 1 : l;
  float s = l * l; s *= s; s *= s;
  return 0.25f + l * d * 0.5f + s;
}
PROGRAM(unsigned, continues) { unsigned r = 7; const unsigned m = (unsigned)__builtin_fabsf(a); for (unsigned k = 0; k < 40; k++) { if ((k + m) % 4 == 1) continue; if (r > 0x10000000u) { r >>= 9; continue; } r = r * 3 + k; if (k > 20 && (r & 63) == m) break; } return r; }
