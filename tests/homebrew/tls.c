/* RocsU Native's own test of thread-local variables: every thread has its own copy, and a new thread starts with the values from the program. No Nintendo code. */
typedef unsigned int u32;
typedef struct { u32 w[0x6A0 / 4]; } __attribute__((aligned(8))) Thread;
extern void OSReport(const char*, ...); extern void exit(int); extern void OSYieldThread(void);
extern int OSCreateThread(Thread*, int (*)(int, void*), int, void*, void*, u32, int, u32), OSResumeThread(Thread*), OSJoinThread(Thread*, int*);
extern void* __tls_get_addr(const u32*);
/* The compiler of the console's games writes two numbers for every such variable: which program it is in, and how far from the beginning. */
__asm__(".section .tdata,\"awT\",@progbits\n.align 6\nfirst: .long 0x12345678\nsecond: .long 7, 8, 9\n"
        ".section .tbss,\"awT\",@nobits\n.align 2\nempty: .space 40\n"
        ".section .data\n.align 2\n.global index\nindex: .long first@dtpmod, first@dtprel, second@dtpmod, second@dtprel + 8, empty@dtpmod, empty@dtprel + 36\n.previous\n");
extern const u32 index[6];
#define FIRST (*(volatile u32*)__tls_get_addr(index))
#define THIRD (*(volatile u32*)__tls_get_addr(index + 2))
#define LAST (*(volatile u32*)__tls_get_addr(index + 4))
static volatile u32 failures;
#define CHECK(x) do { if (!(x)) { failures++; OSReport("FAILED: line %d: %s\n", __LINE__, #x); } } while (0)

static Thread threads[6]; static unsigned char stacks[6][8192] __attribute__((aligned(16)));
static volatile u32 alive[7], together;  /* the first threads wait for each other: the memory of one that ended could be used again, and that is right */
static int body(int n, void* unused) {
  alive[n] = 1;
  for (u32 k = 1; k <= together; k++) while (!alive[k]) OSYieldThread();
  CHECK(FIRST == 0x12345678 && THIRD == 9 && LAST == 0); CHECK(((u32)&FIRST & 63) == 0);
  for (u32 i = 0; i < 300; i++) {
    FIRST = n * 1000 + i; THIRD = n; LAST += n;
    OSYieldThread();
    CHECK(FIRST == n * 1000 + i && THIRD == n && LAST == n * (i + 1));
  }
  return (int)&FIRST;   /* the compiler makes this a jump: __tls_get_addr then returns straight to the system */
}
void start(void) {
  CHECK(FIRST == 0x12345678 && THIRD == 9 && LAST == 0);
  FIRST = 1; LAST = 2;
  for (int round = 0; round < 200; round++) {   /* often: the memory of threads that ended is used again */
    int at[6];
    const int count = round ? 2 : 6;
    together = round ? 0 : 6;
    for (int n = 0; n < count; n++) { CHECK(OSCreateThread(&threads[n], body, n + 1, 0, stacks[n + 1], 8192, 16, 1 << n % 3)); OSResumeThread(&threads[n]); }
    for (int n = 0; n < count; n++) CHECK(OSJoinThread(&threads[n], &at[n]));
    for (int n = 0; n < count && !round; n++) for (int m = 0; m < n; m++) CHECK(at[n] != at[m] && at[n] != (int)&FIRST);
  }
  CHECK(FIRST == 1 && THIRD == 9 && LAST == 2);
  OSReport(failures ? "FAILED\n" : "every thread has its own variables\n");
  exit(failures != 0);
}
