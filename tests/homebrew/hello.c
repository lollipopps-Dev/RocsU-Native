/* RocsU Native's own test program. No Nintendo code.
   Built twice: as a Wii U RPX, and as a PowerPC Linux program whose output on QEMU is the right answer. */
typedef unsigned int u32; typedef int s32; typedef unsigned char u8; typedef unsigned long long u64; typedef long long s64;

#ifdef ON_QEMU
extern int write(int, const void*, unsigned long);
static void OSConsoleWrite(const char* s, u32 n) { write(1, s, n); }
#else
extern void OSConsoleWrite(const char* s, u32 n);   /* a coreinit function */
#endif

static u32 sum = 2166136261u;
static void mix(u32 v) { for (int i = 0; i < 4; i++) { sum = (sum ^ (v >> (8 * i) & 255)) * 16777619u; } }
static u32 length(const char* s) { u32 n = 0; while (s[n]) n++; return n; }
static void print(const char* s) { OSConsoleWrite(s, length(s)); }
static void printNumber(const char* label, u32 v) {
  char b[12]; for (int i = 0; i < 8; i++) b[i] = "0123456789abcdef"[v >> (28 - 4 * i) & 15];
  b[8] = '\n'; b[9] = 0; print(label); print(b); mix(v);
}

/* recursion */
static u32 __attribute__((noinline)) fib(u32 n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

/* sorting with a function pointer: jumps to addresses known only while running */
static int up(u32 a, u32 b) { return a < b; }
static int down(u32 a, u32 b) { return a > b; }
static int (*const orders[2])(u32, u32) = {up, down};
static u32 list[200];
static void __attribute__((noinline)) sort(u32* v, int n, int (*before)(u32, u32)) {
  for (int i = 1; i < n; i++) { u32 x = v[i]; int j = i; while (j > 0 && before(x, v[j - 1])) { v[j] = v[j - 1]; j--; } v[j] = x; }
}

/* a switch big enough to become a jump table */
static u32 __attribute__((noinline)) choose(u32 k, u32 x) {
  switch (k) {
    case 0: return x + 1; case 1: return x * 3; case 2: return x ^ 0x5A5A5A5A; case 3: return x >> 3; case 4: return x << 5;
    case 5: return x / 7; case 6: return x % 13; case 7: return ~x; case 8: return (x >> 9) | (x << 23); case 9: return x - 77; default: return 0;
  }
}

/* 64-bit maths: carries */
static u64 __attribute__((noinline)) step64(u64 s) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s + 0x9E3779B97F4A7C15ull; }

/* floats: spin a point around */
static float px = 1.0f, py = 0.0f; static double area;
static void __attribute__((noinline)) spin(int n) {
  const float c = 0.99995f, s = 0.0099998f;
  for (int i = 0; i < n; i++) { float x = px * c - py * s, y = px * s + py * c; area += (double)(px * y - py * x) * 0.5; px = x; py = y; }
}

struct Small { u8 a; signed char b; unsigned short c; short d; } __attribute__((packed));
static struct Small small[16];
static u32 bits(float f) { u32 v; __builtin_memcpy(&v, &f, 4); return v; }

/* big enough that addresses inside need the "high half + 1" rule when the program is linked */
static u32 big[9000] = {7};
static volatile u32 afterBig = 1234567;
static void __attribute__((noinline)) fillBig(void) { big[8999] = afterBig; afterBig += big[0]; }

int program(void) {
  print("Hello from a Wii U program!\n");
  printNumber("fib(20)     ", fib(20));
  u32 r = 12345;
  for (int k = 0; k < 2; k++) {
    for (int i = 0; i < 200; i++) list[i] = r = r * 1103515245u + 12345u;
    sort(list, 200, orders[k]);
    u32 h = 0; for (int i = 0; i < 200; i++) h = h * 31 + list[i];
    printNumber(k ? "sorted down " : "sorted up   ", h);
  }
  for (u32 i = 0; i < 1000; i++) r = choose(i % 11, r + i);
  printNumber("jump table  ", r);
  u64 s = 88172645463325252ull; for (int i = 0; i < 500; i++) s = step64(s);
  printNumber("64-bit high ", (u32)(s >> 32)); printNumber("64-bit low  ", (u32)s);
  spin(2000);
  printNumber("float x     ", bits(px)); printNumber("float y     ", bits(py)); printNumber("area*1e6    ", (u32)(s32)(area * 1e6));
  for (int i = 0; i < 16; i++) { small[i].a = i * 40; small[i].b = -i * 9; small[i].c = i * 7777; small[i].d = -i * 3333; }
  s32 t = 0; for (int i = 0; i < 16; i++) t = t * 5 + small[i].a - small[i].b + small[i].c - small[i].d;
  printNumber("small types ", t);
  fillBig(); u32 bigSum = 0; for (int i = 0; i < 9000; i++) bigSum += big[i] * i;
  bigSum += afterBig;
  printNumber("big array   ", bigSum);
  printNumber("CHECKSUM    ", sum);
  return (int)sum;
}

#ifdef ON_QEMU
int main(void) { program(); return 0; }
#else
int start(void) { return program(); }
#endif
