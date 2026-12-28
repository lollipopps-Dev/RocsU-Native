// The few things Cemu's PPCInterpreterPS.cpp needs, written for this test so the file compiles alone.
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
typedef uint32_t uint32; typedef int32_t sint32; typedef uint64_t uint64; typedef uint8_t uint8; typedef uint16_t uint16;
struct FPR_t { union { double fpr; double fp0; uint64 fp0int; uint64 guint; }; union { double fp1; uint64 fp1int; }; };
struct PPCInterpreter_t { FPR_t fpr[32]; uint32 cr; uint32 fpscr; };
enum { CR_BIT_LT, CR_BIT_GT, CR_BIT_EQ, CR_BIT_SO };
inline void ppc_setCRBit(PPCInterpreter_t* h, uint32 n, uint32 v) { h->cr = (h->cr & ~(0x80000000u >> n)) | (v ? 0x80000000u >> n : 0); }
inline bool IS_NAN(uint64 v) { return (v & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull; }
#define FPUCheckAvailable()
#define PPC_ASSERT(x)
inline void PPCInterpreter_nextInstruction(PPCInterpreter_t*) {}
inline uint64 shim_bits(double d) { uint64 v; memcpy(&v, &d, 8); return v; }
inline double roundTo25BitAccuracy(double d) { uint64 v = shim_bits(d); v = (v & 0xFFFFFFFFF8000000ULL) + (v & 0x8000000ULL); memcpy(&d, &v, 8); return d; }
inline float flushDenormalToZero(float f) { uint32 v; memcpy(&v, &f, 4); return (v & 0x7F800000) ? f : (memcpy(&f, &(v &= 0x80000000), 4), f); }
inline double fres_espresso(double) { return 0; }
inline double frsqrte_espresso(double) { return 0; }
inline void fcmpu_espresso(PPCInterpreter_t* h, int crf, double a, double b) {
  uint32 c = std::isnan(a) || std::isnan(b) ? 3 : a < b ? 0 : a > b ? 1 : 2;
  for (int k = 0; k < 4; k++) ppc_setCRBit(h, crf + k, k == int(c));
}
