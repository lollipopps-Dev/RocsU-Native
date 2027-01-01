// Heaps, and moving memory. Layouts: wut's headers. Behaviour: learned from Cemu's coreinit_MEM files.
#include <algorithm>
#include <cstring>
#include <utility>
#include "system.h"

namespace rocsu {

// A heap starts with a header that programs may read: kind, start and end of its room, and flags.
constexpr uint32_t EXPANDED = 0x45585048, FRAME = 0x46524D48, START = 0x18, END = 0x1C, FLAGS = 0x30, ZERO_IT = 1;
constexpr uint32_t FREE_LIST = 0x40, USED_LIST = 0x48, EXPANDED_HEAD = 0x54;  // expanded heap: blocks in two lists
constexpr uint32_t HEAD = 0x40, TAIL = 0x44, FRAME_HEAD = 0x4C;               // frame heap: grows from both ends
constexpr uint32_t BLOCK = 0x14, SIZE = 4, PREV = 8, NEXT = 12, KIND = 16;     // a block's own header
constexpr uint32_t FREE = 0x46520000, USED = 0x55440000;

static bool isHeap(System& o, uint32_t h, uint32_t kind) {
  if (h && o.r32(h) == kind) return true;
  o.fail("a memory function got an address that is not such a heap");
  return false;
}
static uint32_t createHeap(System& o, uint32_t at, uint32_t size, uint32_t flags, uint32_t kind, uint32_t head) {
  if (!at || !o.range(at, size)) return 0;
  const uint32_t start = (at + 3) & ~3u, end = uint32_t((uint64_t(at) + size) & ~3ull);
  if (start > end || end - start < head + BLOCK + 4) return 0;
  memset(o.mem + start, 0, head);
  o.w32(start, kind);
  o.w32(start + START, start + head);
  o.w32(start + END, end);
  o.w32(start + FLAGS, flags);
  return start;
}

static void unlink(System& o, uint32_t list, uint32_t b) {
  const uint32_t prev = o.r32(b + PREV), next = o.r32(b + NEXT);
  o.w32(prev ? prev + NEXT : list, next);
  o.w32(next ? next + PREV : list + 4, prev);
}
static void insertAfter(System& o, uint32_t list, uint32_t prev, uint32_t b) {
  const uint32_t next = prev ? o.r32(prev + NEXT) : o.r32(list);
  o.w32(b + PREV, prev);
  o.w32(b + NEXT, next);
  o.w32(prev ? prev + NEXT : list, b);
  o.w32(next ? next + PREV : list + 4, b);
}
// Makes [from, to) free. Free blocks are in order of address, and touching ones become one.
static void giveBack(System& o, uint32_t heap, uint32_t from, uint32_t to) {
  uint32_t prev = 0, next = o.r32(heap + FREE_LIST);
  while (next && next < from) prev = next, next = o.r32(next + NEXT);
  if (next && next == to) { to = next + BLOCK + o.r32(next + SIZE); unlink(o, heap + FREE_LIST, next); }
  if (prev && prev + BLOCK + o.r32(prev + SIZE) == from) { o.w32(prev + SIZE, to - prev - BLOCK); return; }
  o.w32(from, 0);
  o.w32(from + SIZE, to - from - BLOCK);
  o.w32(from + KIND, FREE);
  insertAfter(o, heap + FREE_LIST, prev, from);
}
static uint32_t createExpanded(System& o, uint32_t at, uint32_t size, uint32_t flags) {
  const uint32_t h = createHeap(o, at, size, flags, EXPANDED, EXPANDED_HEAD);
  if (h) giveBack(o, h, o.r32(h + START), o.r32(h + END));
  return h;
}

// Where a piece of this size could go in a free block, or 0.
static uint32_t place(System& o, uint32_t b, uint32_t size, uint32_t align, bool fromEnd) {
  const uint64_t start = b + BLOCK, end = start + o.r32(b + SIZE);
  uint64_t p = (start + align - 1) & ~uint64_t(align - 1);
  if (fromEnd) { if (end < start + size) return 0; p = (end - size) & ~uint64_t(align - 1); }
  return p >= start && p + size <= end ? uint32_t(p) : 0;
}
uint32_t expAlloc(System& o, uint32_t heap, uint32_t size, int32_t alignment) {
  if (!isHeap(o, heap, EXPANDED)) return 0;
  const bool fromEnd = alignment < 0;
  uint32_t align = fromEnd ? 0u - uint32_t(alignment) : uint32_t(alignment);
  if (!align || (align & (align - 1))) { o.fail("a memory function got an alignment that is not a power of two"); return 0; }
  align = std::max(align, 4u);
  if (size > 0xFFFFFFF0) return 0;
  size = std::max((size + 3) & ~3u, 4u);
  uint32_t best = 0, at = 0;
  const bool nearest = rd16(o.mem, heap + 0x52) & 1;
  for (uint32_t b = o.r32(heap + FREE_LIST + (fromEnd ? 4 : 0)); b; b = o.r32(b + (fromEnd ? PREV : NEXT))) {
    const uint32_t p = place(o, b, size, align, fromEnd);
    if (!p || (best && o.r32(b + SIZE) >= o.r32(best + SIZE))) continue;
    best = b, at = p;
    if (!nearest) break;
  }
  if (!best) return 0;
  uint32_t from = best, to = best + BLOCK + o.r32(best + SIZE), begin = at - BLOCK;
  unlink(o, heap + FREE_LIST, best);
  // What is left before and after becomes free again, unless it is too small to be a block.
  uint32_t end = at + size, padding = 0;
  if (begin - from >= BLOCK + 4) giveBack(o, heap, from, begin); else padding = begin - from;
  if (to - end >= BLOCK + 4) giveBack(o, heap, end, to); else end = to;
  o.w32(begin, uint32_t(fromEnd) << 31 | padding << 8 | (rd16(o.mem, heap + 0x50) & 255));
  o.w32(begin + SIZE, end - at);
  o.w32(begin + KIND, USED);
  insertAfter(o, heap + USED_LIST, o.r32(heap + USED_LIST + 4), begin);
  if (o.r32(heap + FLAGS) & ZERO_IT) memset(o.mem + at, 0, end - at);
  return at;
}
void expFree(System& o, uint32_t heap, uint32_t p) {
  if (!p || !isHeap(o, heap, EXPANDED)) return;
  const uint32_t b = p - BLOCK;
  if (p < o.r32(heap + START) + BLOCK || p >= o.r32(heap + END) || o.r32(b + KIND) != USED) return o.fail("memory was given back twice, or to the wrong heap");
  unlink(o, heap + USED_LIST, b);
  o.w32(b + KIND, 0);
  giveBack(o, heap, b - (o.r32(b) >> 8 & 0x7FFFFF), p + o.r32(b + SIZE));
}

void createBaseHeaps(System& o, uint32_t firstFree) {
  constexpr uint32_t MEM1 = 0xF4000000, MEM1_SIZE = 32u << 20, FOREGROUND = 0xE0000000, FOREGROUND_SIZE = 40u << 20, MEM2_END = 0x50000000;
  firstFree = (firstFree + 4095) & ~4095u;
  o.baseHeap[0] = createHeap(o, MEM1, MEM1_SIZE, 0, FRAME, FRAME_HEAD);
  o.baseHeap[2] = createHeap(o, FOREGROUND, FOREGROUND_SIZE, 0, FRAME, FRAME_HEAD);
  for (uint32_t h : {o.baseHeap[0], o.baseHeap[2]}) { o.w32(h + HEAD, o.r32(h + START)); o.w32(h + TAIL, o.r32(h + END)); }
  o.baseHeap[1] = createExpanded(o, firstFree, MEM2_END - firstFree, 4);
}
static int heapNumber(uint32_t kind) { return kind == 0 ? 0 : kind == 1 ? 1 : kind == 8 ? 2 : -1; }

static void copy(System& o, Thread& t) { if (o.range(arg(t, 0), arg(t, 2)) && o.range(arg(t, 1), arg(t, 2))) memmove(o.mem + arg(t, 0), o.mem + arg(t, 1), arg(t, 2)); }
static void fill(System& o, Thread& t) { if (o.range(arg(t, 0), arg(t, 2))) memset(o.mem + arg(t, 0), int(arg(t, 1)), arg(t, 2)); }
// The console must move data between its caches and memory by hand. Here every core sees the same memory at once.
static void nothingToDo(System&, Thread&) {}
static void written(System& o, Thread& t) { o.touched(arg(t, 0), arg(t, 1)); }  // but it tells us what the program has changed

constexpr uint32_t LOCKED_CACHE = 0xFFC00000;

const System::Function MEMORY_FUNCTIONS[] = {
  {"memcpy", copy, false, true}, {"memmove", copy, false, true}, {"memset", fill, false, true}, {"OSBlockMove", [](System& o, Thread& t) { if (arg(t, 3) && o.quickly()) return o.later(); copy(o, t); if (arg(t, 3)) o.touched(arg(t, 0), arg(t, 2)); }, false, true}, {"OSBlockSet", fill, false, true},
  {"DCZeroRange", [](System& o, Thread& t) {  // whole cache lines
    const uint32_t from = arg(t, 0) & ~31u;
    const uint64_t end = (uint64_t(arg(t, 0)) + arg(t, 1) + 31) & ~31ull;
    if (arg(t, 1) && o.range(from, end - from)) memset(o.mem + from, 0, size_t(end - from));
  }, false, true},
  {"DCFlushRange", written}, {"DCFlushRangeNoSync", written}, {"DCInvalidateRange", written}, {"DCStoreRange", written},
  {"OSMemoryBarrier", nothingToDo, false, true}, {"OSCoherencyBarrier", nothingToDo, false, true},
  {"OSIsAddressRangeDCValid", [](System&, Thread& t) { answer(t, 1); }},

  {"MEMGetBaseHeapHandle", [](System& o, Thread& t) { const int n = heapNumber(arg(t, 0)); answer(t, n < 0 ? 0 : o.baseHeap[n]); }},
  {"MEMSetBaseHeapHandle", [](System& o, Thread& t) {
    const int n = heapNumber(arg(t, 0));
    if (n < 0) return answer(t, 0);
    const uint32_t old = o.baseHeap[n];
    o.baseHeap[n] = arg(t, 1);
    answer(t, old);
  }},
  {"MEMCreateExpHeapEx", [](System& o, Thread& t) { answer(t, createExpanded(o, arg(t, 0), arg(t, 1), arg(t, 2) & 0xFFFF)); }},
  {"MEMDestroyExpHeap", [](System& o, Thread& t) { if (isHeap(o, arg(t, 0), EXPANDED)) o.w32(arg(t, 0), 0); }},
  {"MEMAllocFromExpHeapEx", [](System& o, Thread& t) { answer(t, expAlloc(o, arg(t, 0), arg(t, 1), int32_t(arg(t, 2)))); }},
  {"MEMFreeToExpHeap", [](System& o, Thread& t) { expFree(o, arg(t, 0), arg(t, 1)); }},
  {"MEMGetSizeForMBlockExpHeap", [](System& o, Thread& t) { answer(t, o.r32(arg(t, 0) - BLOCK + SIZE)); }},
  {"MEMGetAllocatableSizeForExpHeapEx", [](System& o, Thread& t) {
    if (!isHeap(o, arg(t, 0), EXPANDED)) return;
    const uint32_t align = std::max(4u, int32_t(arg(t, 1)) < 0 ? 0u - arg(t, 1) : arg(t, 1));
    uint64_t most = 0;
    for (uint32_t b = o.r32(arg(t, 0) + FREE_LIST); b; b = o.r32(b + NEXT)) {
      const uint64_t start = (uint64_t(b) + BLOCK + align - 1) & ~uint64_t(align - 1), end = uint64_t(b) + BLOCK + o.r32(b + SIZE);
      if (end > start) most = std::max(most, end - start);
    }
    answer(t, uint32_t(most));
  }},

  {"MEMGetTotalFreeSizeForExpHeap", [](System& o, Thread& t) {
    if (!isHeap(o, arg(t, 0), EXPANDED)) return;
    uint32_t all = 0;
    for (uint32_t b = o.r32(arg(t, 0) + FREE_LIST); b; b = o.r32(b + NEXT)) all += o.r32(b + SIZE);
    answer(t, all);
  }},

  // Each core can use 16 kB of its cache as very fast memory. Here it is memory like any other, at the console's address.
  {"LCAlloc", [](System& o, Thread& t) {
    auto& all = o.lockedCache[t.s.coreId % 3];
    const uint32_t need = (arg(t, 0) + 511) / 512;
    if (!need || need > all.size()) return answer(t, 0);
    for (uint32_t k = 0; k + need <= all.size(); k++) {
      if (!std::all_of(all.begin() + k, all.begin() + k + need, [](uint8_t b) { return !b; })) continue;
      std::fill_n(all.begin() + k, need, uint8_t(1));
      all[k + need - 1] = 2;
      return answer(t, LOCKED_CACHE + 0x40000 * (t.s.coreId % 3) + 512 * k);
    }
    answer(t, 0);
  }},
  {"LCDealloc", [](System& o, Thread& t) {
    auto& all = o.lockedCache[t.s.coreId % 3];
    const uint32_t at = arg(t, 0) - LOCKED_CACHE - 0x40000 * (t.s.coreId % 3);
    if (at >= 512 * all.size() || at % 512 || (at && all[at / 512 - 1] == 1)) return;  // not the beginning of a piece of this core
    for (uint32_t k = at / 512; k < all.size() && all[k]; k++) if (std::exchange(all[k], uint8_t(0)) == 2) break;
  }},
  {"LCGetAllocatableSize", [](System& o, Thread& t) {
    uint32_t most = 0, now = 0;
    for (uint8_t b : o.lockedCache[t.s.coreId % 3]) now = b ? 0 : now + 1, most = std::max(most, now);
    answer(t, 512 * most);
  }},

  {"MEMCreateFrmHeapEx", [](System& o, Thread& t) {
    const uint32_t h = createHeap(o, arg(t, 0), arg(t, 1), arg(t, 2), FRAME, FRAME_HEAD);
    if (h) { o.w32(h + HEAD, o.r32(h + START)); o.w32(h + TAIL, o.r32(h + END)); }
    answer(t, h);
  }},
  {"MEMDestroyFrmHeap", [](System& o, Thread& t) { if (isHeap(o, arg(t, 0), FRAME)) o.w32(arg(t, 0), 0); }},
  {"MEMAllocFromFrmHeapEx", [](System& o, Thread& t) {
    const uint32_t h = arg(t, 0);
    if (!isHeap(o, h, FRAME)) return;
    const bool fromEnd = int32_t(arg(t, 2)) < 0;
    const uint64_t align = fromEnd ? 0u - arg(t, 2) : arg(t, 2), size = std::max<uint64_t>((uint64_t(arg(t, 1)) + 3) & ~3ull, 4), head = o.r32(h + HEAD), tail = o.r32(h + TAIL);
    if (!align || (align & (align - 1))) return o.fail("a memory function got an alignment that is not a power of two");
    uint64_t at = (head + align - 1) & ~(align - 1);
    if (fromEnd) { if (tail < size) return answer(t, 0); at = (tail - size) & ~(align - 1); }
    if (at < head || at + size > tail) return answer(t, 0);
    const uint64_t from = fromEnd ? at : head, to = fromEnd ? tail : at + size;
    if (o.r32(h + FLAGS) & ZERO_IT) memset(o.mem + from, 0, size_t(to - from));
    o.w32(h + (fromEnd ? TAIL : HEAD), uint32_t(fromEnd ? at : to));
    answer(t, uint32_t(at));
  }},
  {"MEMFreeToFrmHeap", [](System& o, Thread& t) {  // everything from one end, or both
    const uint32_t h = arg(t, 0);
    if (!isHeap(o, h, FRAME)) return;
    if (arg(t, 1) & 3) o.w32(h + 0x48, 0);
    if (arg(t, 1) & 1) o.w32(h + HEAD, o.r32(h + START));
    if (arg(t, 1) & 2) o.w32(h + TAIL, o.r32(h + END));
  }},
  {"MEMGetAllocatableSizeForFrmHeapEx", [](System& o, Thread& t) {
    const uint32_t h = arg(t, 0);
    if (!isHeap(o, h, FRAME)) return;
    const uint64_t align = std::max(4u, int32_t(arg(t, 1)) < 0 ? 0u - arg(t, 1) : arg(t, 1)), at = (o.r32(h + HEAD) + align - 1) & ~(align - 1), tail = o.r32(h + TAIL);
    answer(t, at < tail ? uint32_t(tail - at) : 0);
  }},

  // What the variables MEMAllocFromDefaultHeap and so on point to, until the program puts its own functions there.
  {"rocsuDefaultAlloc", [](System& o, Thread& t) { answer(t, expAlloc(o, o.baseHeap[1], arg(t, 0), 0x40)); }},
  {"rocsuDefaultAllocEx", [](System& o, Thread& t) { answer(t, expAlloc(o, o.baseHeap[1], arg(t, 0), int32_t(arg(t, 1)))); }},
  {"rocsuDefaultFree", [](System& o, Thread& t) { expFree(o, o.baseHeap[1], arg(t, 0)); }},
  {nullptr, nullptr}};

}  // namespace rocsu
