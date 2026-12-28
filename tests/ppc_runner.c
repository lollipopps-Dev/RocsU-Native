// Runs on QEMU's PowerPC. Reads test cases, runs each one for real, writes the registers back.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

struct Ctx { uint32_t gpr[32]; uint64_t fpr[32]; uint32_t cr, xer, lr, ctr, fpscr, taken, slot, hostSp; uint8_t mem[256]; };
_Static_assert(sizeof(struct Ctx) == 672, "layout");
void run_case(struct Ctx*);
extern char end_not_taken[], end_taken[];

#define S(x) #x
#define EACH_GPR(M) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13) M(14) M(15) M(16) M(17) M(18) M(19) M(20) M(21) M(22) M(23) M(24) M(25) M(26) M(27) M(28) M(29) M(30) M(31)
#define EACH_FPR(M) M(0) M(1) EACH_GPR(M)
#define LG(n) "lwz " S(n) "," S(n) "*4(1)\n"
#define SG(n) "stw " S(n) "," S(n) "*4(1)\n"
#define LF(n) "lfd " S(n) ",128+" S(n) "*8(1)\n"
#define SF(n) "stfd " S(n) ",128+" S(n) "*8(1)\n"
asm(".text\n.globl run_case,end_not_taken,end_taken\nrun_case:\n"
    "mflr 0\n stw 0,4(1)\n stwu 1,-272(1)\n mfcr 0\n stw 0,8(1)\n stw 2,12(1)\n stmw 13,16(1)\n"
    "stw 1,412(3)\n mr 1,3\n"
    "lfd 0,400-4(1)\n mtfsf 255,0\n" EACH_FPR(LF)
    "lwz 0,384(1)\n mtcr 0\n lwz 0,388(1)\n mtxer 0\n lwz 0,392(1)\n mtlr 0\n lwz 0,408(1)\n mtctr 0\n lwz 0,0(1)\n" EACH_GPR(LG)
    "bctr\n"
    "end_not_taken: stw 0,0(1)\n li 0,0\n b 1f\n"
    "end_taken: stw 0,0(1)\n li 0,1\n"
    "1: stw 0,404(1)\n" EACH_GPR(SG)
    "mfcr 0\n stw 0,384(1)\n mfxer 0\n stw 0,388(1)\n mflr 0\n stw 0,392(1)\n mfctr 0\n stw 0,396(1)\n" EACH_FPR(SF)
    "lwz 1,412(1)\n lwz 3,12(1)\n mr 2,3\n lmw 13,16(1)\n lwz 0,8(1)\n mtcr 0\n addi 1,1,272\n lwz 0,4(1)\n mtlr 0\n"
    "blr\n");

static void need(void* p, size_t n) { if (fread(p, 1, n, stdin) != n) { fprintf(stderr, "short input\n"); exit(1); } }

int main(void) {
  uint32_t head[4];  // text address, slots, data address, end address
  need(head, sizeof head);
  size_t size = head[1] * 32 + 4096;
  uint32_t* text = mmap((void*)head[0], size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
  uint8_t* data = mmap((void*)head[2], 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
  if (text == MAP_FAILED || data == MAP_FAILED) { perror("mmap"); return 1; }
  need(text, head[1] * 32);
  uint32_t* end = (uint32_t*)head[3];
  end[0] = 0x48000000 | (((uint32_t)end_not_taken - head[3]) & 0x03FFFFFC);
  end[1] = 0x48000000 | (((uint32_t)end_taken - head[3] - 4) & 0x03FFFFFC);
  for (uint32_t i = 0; i < head[1]; i++) {
    struct Ctx c;
    need(&c, sizeof c);
    memcpy(data, c.mem, 256);
    run_case(&c);
    double old; uint64_t v;
    asm volatile("mffs %0" : "=d"(old));
    memcpy(&v, &old, 8);
    c.fpscr = (uint32_t)v;
    memcpy(c.mem, data, 256);
    if (fwrite(&c, 1, sizeof c, stdout) != sizeof c) return 1;
  }
  return fflush(stdout);
}
