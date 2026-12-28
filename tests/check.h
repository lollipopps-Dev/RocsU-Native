#pragma once
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>
inline int g_checks = 0, g_failed = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { ++g_failed; if (g_failed < 40) printf("%s:%d: FAILED: %s\n", __FILE__, __LINE__, #x); } } while (0)
#define CHECK_EQ(a, b) do { ++g_checks; auto a_ = (a); auto b_ = (b); if (a_ != b_) { ++g_failed; if (g_failed < 40) printf("%s:%d: FAILED: %s is %llx, expected %llx\n", __FILE__, __LINE__, #a, (unsigned long long)a_, (unsigned long long)b_); } } while (0)
inline int done(const char* name) { printf("%s: %d checks, %d failed\n", name, g_checks, g_failed); return g_failed || !g_checks ? 1 : 0; }
inline unsigned char* guestMemory() {
  void* p = mmap(nullptr, (1ull << 32) + 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) { perror("mmap"); exit(1); }
  return (unsigned char*)p;
}
