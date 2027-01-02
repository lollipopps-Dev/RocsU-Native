// The graphics library. Its functions write commands for the graphics chip into a list, as on the console; runtime/gfx carries them out.
// Our own code. What each function writes was learned from Cemu (MPL-2.0), the structures from the headers of wut.
#include "gx2.h"
#include "gx2_state.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include "../timing.h"
#include "../../runtime/gfx/registers.h"
#include "../../runtime/gfx/tiling.h"
#include "system.h"

namespace rocsu {
using namespace gfx;

// --- the thread for graphics -----------------------------------------------------------------------

void Graphics::work() {
  Timing::lane = 1;
  if (Timing::begins) Timing::begins();
  Timing::change(Work::Idle);
  std::unique_lock hold(lock_);
  for (;;) {
    more_.wait(hold, [this] { return stop_ || !lists_.empty(); });
    if (lists_.empty()) return;
    const std::vector<uint32_t> list = std::move(lists_.front());
    lists_.pop_front();
    hold.unlock();
    Timing::here();
    if (late) std::this_thread::sleep_for(std::chrono::milliseconds(late));
    std::string e;
    if (!failed_) e = gpu.run(list.data(), list.size());  // after an error the run is over, and nothing is drawn any more
    hold.lock();
    if (!e.empty()) error_ = e, failed_ = true;
    done_.fetch_add(1, std::memory_order_release);
    less_.notify_all();
  }
}
uint64_t Graphics::submit(std::vector<uint32_t>&& commands) {
  {
    std::lock_guard hold(lock_);
    lists_.push_back(std::move(commands));
    submitted_++;
  }
  more_.notify_one();
  return submitted_;
}
void Graphics::waitForAll() {
  const Doing doing(Work::Chip);
  std::unique_lock hold(lock_);
  less_.wait(hold, [this] { return done_ >= submitted_; });
}
std::string Graphics::error() { std::lock_guard hold(lock_); return error_; }
std::string Graphics::stop() {
  { std::lock_guard hold(lock_); stop_ = true; }
  more_.notify_one();
  if (worker_.joinable()) worker_.join();
  return error();
}

namespace {

// --- arguments and commands ------------------------------------------------------------------------

float real(const Thread& t, int n) { double d; memcpy(&d, &t.s.fpr[1 + n][0], 8); return float(d); }
uint32_t bits(float f) { uint32_t v; memcpy(&v, &f, 4); return v; }
uint32_t word(System& o, const Thread& t, int n) { return n < 8 ? arg(t, n) : o.r32(t.s.gpr[1] + 8 + 4 * (n - 8)); }  // from the ninth on they are on the stack
void nothing(System&, Thread&) {}
template <uint32_t V> void always(System&, Thread& t) { answer(t, V); }

void flush(System& o) {
  o.tellTouched();
  if (!o.gx2 || o.gx2->list.empty()) return;
  std::vector<uint32_t> list;
  list.swap(o.gx2->list);
  o.gx2->submit(std::move(list));
}
void finishAll(System& o) { flush(o); if (o.gx2) o.gx2->waitForAll(); }  // for things that the program can see at once
constexpr uint64_t SOON = TICKS_PER_SECOND / 10000;                      // how long to sleep before asking again if a list is done
// The same without stopping the core: only this thread waits, and the system calls its function again. True: everything is done.
bool finished(System& o, Thread& t) {
  Graphics& g = *o.gx2;
  const auto [mine, first] = g.waiting.try_emplace(t.addr, 0);
  if (first) { flush(o); mine->second = g.submitted(); }
  if (!g.done(mine->second)) { o.wait(t, 0, "the graphics chip", true, o.now() + SOON); return false; }
  g.waiting.erase(mine);
  return true;
}
void put(System& o, Thread& t, const uint32_t* words, size_t n) {
  if (!o.gx2) return o.fail("the program draws before GX2Init");
  Graphics::DisplayList& d = o.gx2->display[t.core];
  if (d.at) {
    if (d.used + 4 * n > d.size) return o.fail("a display list is full");
    for (size_t k = 0; k < n; k++, d.used += 4) o.w32(d.at + d.used, words[k]);
    return;
  }
  o.tellTouched();
  o.gx2->list.insert(o.gx2->list.end(), words, words + n);
  if (o.gx2->list.size() > 1 << 16) flush(o);
}
void put(System& o, Thread& t, std::initializer_list<uint32_t> words) { put(o, t, words.begin(), words.size()); }
void set(System& o, Thread& t, uint32_t first, std::initializer_list<uint32_t> values) {
  uint32_t w[16];
  const bool config = first < CONTEXT_BASE;
  w[0] = header(config ? SET_CONFIG_REG : SET_CONTEXT_REG, uint32_t(values.size()) + 1);
  w[1] = first - (config ? CONFIG_BASE : CONTEXT_BASE);
  std::copy(values.begin(), values.end(), w + 2);
  put(o, t, w, values.size() + 2);
}
// Copies registers from a structure of the program.
void setFrom(System& o, Thread& t, uint32_t first, uint32_t at, uint32_t count) {
  if (!count) return;
  std::vector<uint32_t> w{header(SET_CONTEXT_REG, count + 1), first - CONTEXT_BASE};
  for (uint32_t k = 0; k < count; k++) w.push_back(o.r32(at + 4 * k));
  put(o, t, w.data(), w.size());
}

// --- start, screens, time --------------------------------------------------------------------------

uint64_t vsync(uint64_t n) { return n * TICKS_PER_SECOND * 1001 / 60000; }  // 59.94 pictures in a second
// A console shows a picture that comes a little too late only at the next 60th of a second, so a game that needs 18 ms falls to 30 pictures. Our screen
// shows it at once. The beat moves by the time that was lost, but at most one picture stays owed: the next ones may come sooner until that is made up.
// So one slow picture does not make the program slower for good. In time, everything is as on a console.
uint64_t vsyncAfter(System& o, uint64_t time) {
  const uint64_t beat = o.gx2 ? o.gx2->beat : 0, past = time > beat ? time - beat : 0;
  uint64_t n = past * 60000 / 1001 / TICKS_PER_SECOND;
  while (vsync(n) <= past) n++;
  return beat + vsync(n);
}

void init(System& o, Thread&) {
  if (o.gx2) return;
  if (!o.renderer) return o.fail("this program draws, and this run has no graphics");
  o.gx2 = std::make_shared<Graphics>(o.mem, *o.renderer);
  o.gx2->gpu.skips = o.skipDraws;
  o.gx2->gpu.doubts = o.doubts;
  o.gx2->gpu.firstSkip = o.firstSkip;
  if (o.graphicsStarted) o.graphicsStarted(*o.gx2);
}
bool ready(System& o) { if (!o.gx2) o.fail("the program uses graphics before GX2Init"); return bool(o.gx2); }

void countFlips(System& o) {
  Graphics& g = *o.gx2;
  while (!g.pending.empty() && g.pending.front().at <= o.now() && g.done(g.pending.front().list)) {
    g.lastFlip = std::max(g.pending.front().at, g.lastFlip); g.pending.pop_front(); g.flips++;
  }
}
void swap(System& o, Thread& t) {
  if (!ready(o)) return;
  Graphics& g = *o.gx2;
  countFlips(o);
  if (g.pending.size() >= 2) return o.wait(t, 0, "a finished picture to be shown", true, std::max(g.pending.front().at, o.now() + SOON));  // not further ahead than the console can be
  put(o, t, {header(OUR_SWAP, 1), 0});
  if (!g.display[t.core].at) flush(o);
  g.swaps++;
  if (!g.swapInterval) return g.pending.push_back({o.now(), g.submitted()});
  const uint64_t now = o.now(), length = vsync(g.swapInterval), due = g.due + length;  // when it should be there
  uint64_t at;
  if (g.due && now > due) {
    at = now;
    g.due = g.beat = std::max(due, now - vsync(1));
    g.lateFlips++;
  } else {
    at = vsyncAfter(o, now);
    if (g.due) while (at < due - 2) at = vsyncAfter(o, at);
    g.due = at;
  }
  g.pending.push_back({at, g.submitted()});
}
void waitForVsync(System& o, Thread& t) {
  if (o.gx2) if (uint32_t& seen = o.gx2->lateSeen[t.addr]; seen != o.gx2->lateFlips) { seen = o.gx2->lateFlips; return; }  // the screen has just shown a late picture: that is what it waits for
  o.wait(t, 0, "the screen", false, vsyncAfter(o, o.now()));
}
void waitForFlip(System& o, Thread& t) {
  if (!ready(o)) return;
  Graphics& g = *o.gx2;
  countFlips(o);
  const uint32_t until = g.flipWaiting.try_emplace(t.addr, g.flips + 1).first->second;
  if (g.pending.empty() || int32_t(g.flips - until) >= 0) { g.flipWaiting.erase(t.addr); return; }
  o.wait(t, 0, "a finished picture to be shown", true, std::max(g.pending.front().at, o.now() + SOON));
}
void swapStatus(System& o, Thread& t) {
  if (!ready(o)) return;
  countFlips(o);
  if (arg(t, 0)) o.w32(arg(t, 0), o.gx2->swaps);
  if (arg(t, 1)) o.w32(arg(t, 1), o.gx2->flips);
  if (arg(t, 2)) wr64(o.mem, arg(t, 2), o.gx2->lastFlip);
  if (arg(t, 3)) { const uint64_t next = vsyncAfter(o, o.now()); wr64(o.mem, arg(t, 3), next - vsync(1)); }
}

struct Size { uint32_t width, height; };
constexpr Size TV[] = {{0, 0}, {640, 480}, {854, 480}, {1280, 720}, {1280, 720}, {1920, 1080}};
uint32_t bytesOf(uint32_t format) { switch (format & 0x3F) { case 0x1A: case 0x19: case 0x1B: case 0x0E: case 0x11: return 4; case 0x05: case 0x08: return 2; case 0x1C: case 0x1F: case 0x20: return 8; } return 0; }

void screenSize(System& o, Thread& t, Size s, uint32_t buffers, bool twice) {
  const uint32_t bytes = bytesOf(arg(t, 1));
  if (!bytes) return o.fail("a screen format that we do not know");
  const uint32_t image = s.width * s.height * bytes, padding = (256 - image % 256) % 256;
  if (arg(t, 3)) o.w32(arg(t, 3), (image + padding) * buffers * (twice ? 2 : 1) - padding);
  if (arg(t, 4)) o.w32(arg(t, 4), 0);
}
void tvSize(System& o, Thread& t) {
  const uint32_t mode = arg(t, 0);
  if (mode > 5) return o.fail("a TV mode that does not exist");
  screenSize(o, t, TV[mode], mode < 3 ? 4 : arg(t, 2), mode == 4);
}
void gamepadSize(System& o, Thread& t) { screenSize(o, t, arg(t, 0) ? Size{854, 480} : Size{0, 0}, arg(t, 2), false); }
void setTv(System& o, Thread& t) {
  if (!ready(o)) return;
  const uint32_t mode = arg(t, 2);
  if (mode > 5 || !mode) return o.fail("a TV mode that does not exist");
  finishAll(o);
  o.gx2->gpu.tvWidth = TV[mode].width;
  o.gx2->gpu.tvHeight = TV[mode].height;
  o.gx2->gpu.tvSrgb = arg(t, 3) & 0x400;
}
void setGamepad(System& o, Thread& t) {
  if (!ready(o)) return;
  finishAll(o);
  o.gx2->gpu.gamepadSrgb = arg(t, 3) & 0x400;
}
void invalidate(System& o, Thread& t) {
  const uint32_t what = arg(t, 0), at = arg(t, 1), size = arg(t, 2);
  if (what & 0x41) return o.touched(at, size);  // the processor's cache, or vertices
  // Only textures or shaders: programs also say that for what the chip has drawn. Then nothing in the memory has changed.
  if (!(what & 0xA) || !size || size >= 64u << 20 || !o.gx2) return;
  for (const auto& [place, bytes] : o.gx2->painted) if (place < uint64_t(at) + size && uint64_t(place) + bytes > at) return;
  o.touched(at, size);
}

// --- pictures to draw on ---------------------------------------------------------------------------

constexpr uint32_t WIDTH = 4, HEIGHT = 8, DEPTH = 0xC, MIPS = 0x10, FORMAT = 0x14, SAMPLES = 0x18, USE = 0x1C, IMAGE_SIZE = 0x20, IMAGE = 0x24, MIP_SIZE = 0x28, SMALLER = 0x2C, TILES = 0x30, SWIZZLE = 0x34, ALIGNMENT = 0x38, PITCH = 0x3C, OFFSETS = 0x40,
                   VIEW_MIP = 0x74, VIEW_FIRST = 0x78, VIEW_COUNT = 0x7C, DEPTH_CLEAR = 0x88, STENCIL_CLEAR = 0x8C, DEPTH_REGISTERS = 0x90, COLOR_REGISTERS = 0x88;

Surface surface(System& o, uint32_t s) {
  Surface x;
  const uint32_t use = o.r32(s + USE);
  x.shape = Shape(o.r32(s)); x.width = o.r32(s + WIDTH); x.height = o.r32(s + HEIGHT); x.depth = o.r32(s + DEPTH); x.levels = o.r32(s + MIPS);
  x.format = o.r32(s + FORMAT); x.smooth = o.r32(s + SAMPLES); x.mode = o.r32(s + TILES); x.swizzle = o.r32(s + SWIZZLE);
  x.forDepth = use & 4; x.forScreen = use & 8; x.forColor = use & 2;
  return x;
}
std::string aboutSurface(const Surface& x) {
  char b[96];
  snprintf(b, sizeof b, "%ux%ux%u, shape %u, format %X, layout %u", x.width, x.height, x.depth, uint32_t(x.shape), x.format, x.mode);
  return b;
}
// --- the "tiling aperture": a place where the points of a picture look as if they were in plain rows. Here they are copied there, and back at the end ---
constexpr uint32_t PLAIN = 0xE8000000, PLAIN_SIZE = 32u << 20;  // where Cemu has it, too
// As in Cemu: with points of 8 bits, pieces of 8 points and pairs of rows are exchanged.
uint32_t plainAt(const Graphics::Plain& p, uint32_t x, uint32_t y) { return p.l.bits == 8 ? (y ^ 2) * p.pitch + (x ^ 8) : (y * p.pitch + x) * (p.l.bits / 8); }
template <bool BACK> void plainCopy(System& o, Graphics::Plain& p) {
  const uint32_t block = isPacked(p.s.format) ? 4 : 1, unit = p.l.bits / 8;
  const uint32_t w = std::min((std::max(1u, p.s.width >> p.level) + block - 1) / block, std::min(p.pitch, p.l.pitch)), h = std::min((std::max(1u, p.s.height >> p.level) + block - 1) / block, p.l.height);
  for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) {
    uint8_t* const there = o.mem + p.image + elementAt(p.l, x, y, p.layer, p.swizzle, p.s.forDepth); uint8_t* const here = o.mem + p.at + plainAt(p, x, y);
    memcpy(BACK ? there : here, BACK ? here : there, unit);
  }
}
void plainBegin(System& o, Thread& t) {  // picture, size, layer, byte order, where to put the number and the address
  if (!ready(o)) return;
  auto& all = o.gx2->plain;
  const auto free = std::find_if(all.begin(), all.end(), [](auto& p) { return !p.used; });
  const uint32_t s = arg(t, 0), level = arg(t, 1), layer = arg(t, 2);
  if (free == all.end()) return o.fail("the program opens more than 32 pictures at once");
  Graphics::Plain p;
  p.used = true; p.s = surface(o, s);
  Level first;
  if (p.s.smooth || !levelOf(p.s, level, p.l) || !levelOf(p.s, 0, first) || layer >= std::max(1u, p.l.depth)) return o.fail("a part of a picture that cannot be opened: " + aboutSurface(p.s));
  p.swizzle = isMacro(p.l.mode) ? p.s.swizzle & 0x700 : 0;
  p.image = level ? o.r32(s + SMALLER) + offsetOfLevel(p.s, level, p.swizzle) : o.r32(s + IMAGE);
  if (isMacro(p.l.mode)) p.image &= ~0x700u;
  p.level = level; p.layer = layer;
  p.pitch = first.pitch; p.height = (p.l.height + 7) & ~7u;
  p.size = (std::max(p.pitch, 16u) * p.height * (p.l.bits / 8) + 0xFFF) & ~0xFFFu;
  // The first gap that is large enough
  p.at = PLAIN;
  for (bool again = true; again;) { again = false; for (auto& x : all) if (x.used && p.at < x.at + x.size && x.at < p.at + p.size) p.at = x.at + x.size, again = true; }
  if (p.at + uint64_t(p.size) > uint64_t(PLAIN) + PLAIN_SIZE) return o.fail("no room to open a picture: " + aboutSurface(p.s));
  if (!o.range(p.image, p.l.size)) return;
  // What the chip has drawn is in its own memory. We cannot get it back yet, so the program sees what was there before.
  if (o.firstSkip) for (const auto& [place, bytes] : o.gx2->painted) if (place < uint64_t(p.image) + p.l.size && uint64_t(place) + bytes > p.image) { o.firstSkip("the program opens a picture that was drawn: " + aboutSurface(p.s)); break; }
  o.w32(arg(t, 4), uint32_t(free - all.begin())); o.w32(arg(t, 5), p.at);
  *free = p;
  o.aside([&] { memset(o.mem + p.at, 0, p.size); plainCopy<false>(o, *free); free->was.assign(o.mem + p.at, o.mem + p.at + p.size); });
}
void plainEnd(System& o, Thread& t) {
  if (!ready(o)) return;
  const uint32_t n = arg(t, 0);
  if (n >= 32 || !o.gx2->plain[n].used) return o.fail("the program closes a picture that is not open");
  Graphics::Plain& p = o.gx2->plain[n];
  bool changed = false;
  o.aside([&] { changed = memcmp(o.mem + p.at, p.was.data(), p.size); if (changed) plainCopy<true>(o, p); });
  if (changed) o.touched(p.image, p.l.size);
  p = {};
}

void surfaceSize(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  Surface x = surface(o, s);
  Layout l;
  if (!layoutOf(x, l)) return o.fail("a picture that we cannot place in memory: " + aboutSurface(surface(o, s)));
  o.w32(s + MIPS, x.levels); o.w32(s + TILES, x.mode); o.w32(s + SWIZZLE, x.swizzle);
  o.w32(s + IMAGE_SIZE, l.size); o.w32(s + MIP_SIZE, l.smallerSize); o.w32(s + ALIGNMENT, l.align); o.w32(s + PITCH, l.pitch);
  o.w32(s + OFFSETS, l.offsets[0]);
  for (uint32_t n = 1; n + 1 < x.levels; n++) o.w32(s + OFFSETS + 4 * n, l.offsets[n]);
}
bool surfaceLevel(System& o, Thread& t, Level& l) {
  const Surface x = surface(o, arg(t, 0));
  if (levelOf(x, arg(t, 1), l)) return true;
  o.fail("a size of a picture that does not exist: " + std::to_string(arg(t, 1)) + " of " + aboutSurface(x));
  return false;
}
void levelPitch(System& o, Thread& t) { Level l; if (surfaceLevel(o, t, l)) answer(t, l.pitch); }
void levelLayerSize(System& o, Thread& t) { Level l; if (surfaceLevel(o, t, l)) answer(t, (l.bits / 8 * l.height * l.pitch) << o.r32(arg(t, 0) + SAMPLES)); }
void formatBits(System& o, Thread& t) {
  const uint32_t f = arg(t, 0), b = bitsOf(f);
  if (!b) return o.fail("a picture format that we do not know");
  answer(t, isPacked(f) ? b / 16 : b);
}
void formatPacked(System&, Thread& t) { answer(t, isPacked(arg(t, 0))); }
void getSwizzle(System& o, Thread& t) { answer(t, o.r32(arg(t, 0) + SWIZZLE) >> 8 & 0xFF); }
void getSwizzleOffset(System& o, Thread& t) { const uint32_t w = o.r32(arg(t, 0) + SWIZZLE); answer(t, isMacro(o.r32(arg(t, 0) + TILES)) && arg(t, 1) < (w >> 16 & 0xFF) ? w & 0xFFFF : 0); }
void setSwizzle(System& o, Thread& t) { const uint32_t at = arg(t, 0) + SWIZZLE; o.w32(at, (o.r32(at) & ~0xFF00u) | arg(t, 1) << 8); }
// What we cannot draw on has pixels None, and `kind` says why. The graphics chip refuses it when it is used.
Target target(System& o, uint32_t s, bool depth, uint32_t more = 0) {  // more: how many layers after the first one
  const uint32_t f = o.r32(s + FORMAT), level = o.r32(s + VIEW_MIP), layer = o.r32(s + VIEW_FIRST) + more, turns = o.r32(s + SWIZZLE);
  Target t{o.r32(s + IMAGE), o.r32(s + WIDTH), o.r32(s + HEIGHT), depth ? depthPixels(f) : colorPixels(f)};
  uint32_t why = o.r32(s + SAMPLES) ? SMOOTH : 0;
  if (level || layer) {  // one size and layer of a larger picture: for us a picture of its own
    const Surface x = surface(o, s);
    t.address = partOf(x, t.address, o.r32(s + SMALLER), level, layer, isMacro(x.mode) && (turns >> 16 & 0xFF) > 1 ? turns & 0x700 : 0);
    t.width = std::max(1u, t.width >> level); t.height = std::max(1u, t.height >> level);
    if (!t.address) { t.address = o.r32(s + IMAGE); why |= PART; }
  }
  if (why & PART) t.pixels = Pixels::None;
  t.kind = why << 16 | (t.pixels == Pixels::None ? f & 0xFFFF : 0);
  if (!t.width || !t.height || t.width > 8192 || t.height > 8192 || !t.address) o.fail("a picture without a size or place");
  if (o.gx2) o.gx2->painted[t.address] = std::max(o.r32(s + IMAGE_SIZE), 4 * t.width * t.height);
  return t;
}
uint32_t extent(const Target& t) { return (t.width - 1) | (t.height - 1) << 16 | (t.kind >> 16 & (PART | SMOOTH)); }
uint32_t chipSize(System& o, uint32_t s) { const uint32_t pitch = o.r32(s + PITCH); return ((pitch / 8 - 1) & 0x3FF) | ((pitch * o.r32(s + HEIGHT) / 64 - 1) & 0xFFFFF) << 10; }

void colorRegisters(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), format = o.r32(s + FORMAT);
  const uint32_t number = format & 0x800 ? 7 : format & 0x400 ? 6 : (format >> 8 & 3) == 3 ? 5 : format & 0x100 ? 4 : format & 0x200 ? 1 : 0;  // with a point, sRGB, whole with and without a sign, -1 to 1, 0 to 1
  o.w32(s + COLOR_REGISTERS, chipSize(o, s));
  o.w32(s + COLOR_REGISTERS + 4, (format & 0x3F) << 2 | o.r32(s + TILES) << 8 | number << 12 | 1 << 20 | 1 << 27);  // colors are kept between 0 and 1
  o.w32(s + COLOR_REGISTERS + 8, o.r32(s + VIEW_FIRST) | (o.r32(s + VIEW_FIRST) + o.r32(s + VIEW_COUNT) - 1) << 13);
  o.w32(s + COLOR_REGISTERS + 12, 0);
}
void depthRegisters(System& o, Thread& t) { o.w32(arg(t, 0) + DEPTH_REGISTERS, chipSize(o, arg(t, 0))); }

void setColor(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), n = arg(t, 1);
  if (n > 7) return o.fail("a color buffer number that does not exist");
  const Target c = target(o, s, false);
  set(o, t, CB_COLOR0_BASE + n, {c.address});
  set(o, t, CB_COLOR0_SIZE + n, {o.r32(s + COLOR_REGISTERS)});
  set(o, t, CB_COLOR0_VIEW + n, {o.r32(s + COLOR_REGISTERS + 8)});
  set(o, t, CB_COLOR0_INFO + n, {o.r32(s + COLOR_REGISTERS + 4)});
  set(o, t, OUR_COLOR0_EXTENT + n, {extent(c)});
}
void setDepth(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  const Target z = target(o, s, true);
  const Pixels pixels = depthPixels(o.r32(s + FORMAT));
  const uint32_t kind = pixels == Pixels::Depth16 ? 1 : pixels == Pixels::Depth24Stencil8 ? 3 : pixels == Pixels::Depth32 ? 6 : pixels == Pixels::Depth32Stencil8 ? 7 : 0;
  set(o, t, DB_DEPTH_SIZE, {o.r32(s + DEPTH_REGISTERS)});
  set(o, t, DB_DEPTH_BASE, {z.address, kind | (o.r32(s + TILES) & 15) << 15});
  set(o, t, DB_DEPTH_VIEW, {o.r32(s + VIEW_FIRST) | (o.r32(s + VIEW_FIRST) + o.r32(s + VIEW_COUNT) - 1) << 13});
  set(o, t, OUR_DEPTH_EXTENT, {extent(z)});
}

void clear(System& o, Thread& t, uint32_t color, uint32_t depth, const float* rgba, float z, uint32_t stencil, uint32_t flags) {
  if (flags & 4 && flags & 8) set(o, t, DB_STENCIL_CLEAR, {stencil, bits(z)});  // the program may also only want to set the registers
  else if (flags & 4) set(o, t, DB_DEPTH_CLEAR, {bits(z)});
  else if (flags & 8) set(o, t, DB_STENCIL_CLEAR, {stencil});
  const uint32_t what = (color ? 1u : 0u) | (depth ? (flags & 3) << 1 : 0u);
  const uint32_t colors = color ? std::max(1u, o.r32(color + VIEW_COUNT)) : 0, depths = depth ? std::max(1u, o.r32(depth + VIEW_COUNT)) : 0;
  if (colors > 8192 || depths > 8192) return o.fail("a picture with too many layers");
  for (uint32_t n = 0; what && n < std::max(colors, depths); n++) {
    const Target c = n < colors ? target(o, color, false, n) : Target{}, d = n < depths ? target(o, depth, true, n) : Target{};
    const uint32_t now = what & ((n < colors ? 1u : 0u) | (n < depths ? 6u : 0u));
    put(o, t, {header(OUR_CLEAR, 17), now, c.address, c.width, c.height, uint32_t(c.pixels), d.address, d.width, d.height, uint32_t(d.pixels), bits(rgba[0]), bits(rgba[1]), bits(rgba[2]), bits(rgba[3]), bits(z), stencil, c.kind, d.kind});
  }
}
void clearColor(System& o, Thread& t) { const float c[4] = {real(t, 0), real(t, 1), real(t, 2), real(t, 3)}; clear(o, t, arg(t, 0), 0, c, 0, 0, 0); }
void clearDepth(System& o, Thread& t) { const float c[4] = {}; clear(o, t, 0, arg(t, 0), c, real(t, 0), arg(t, 1) & 0xFF, arg(t, 2)); }
void clearBoth(System& o, Thread& t) { const float c[4] = {real(t, 0), real(t, 1), real(t, 2), real(t, 3)}; clear(o, t, arg(t, 0), arg(t, 1), c, real(t, 4), arg(t, 2) & 0xFF, arg(t, 3)); }
void setClearDepthStencil(System& o, Thread& t) {
  const uint32_t z = bits(real(t, 0)), stencil = arg(t, 1) & 0xFF;
  o.w32(arg(t, 0) + DEPTH_CLEAR, z);
  o.w32(arg(t, 0) + STENCIL_CLEAR, stencil);
  set(o, t, DB_STENCIL_CLEAR, {stencil, z});
}
void showColor(System& o, Thread& t) {
  const Target c = target(o, arg(t, 0), false);
  put(o, t, {header(OUR_SHOW, 6), c.address, c.width, c.height, uint32_t(c.pixels), arg(t, 1), c.kind});
}

void copySurface(System& o, Thread& t, uint32_t from, uint32_t fromLevel, uint32_t fromLayer, uint32_t to, uint32_t toLevel, uint32_t toLayer, bool smooths = false, bool one = true) {  // one: nothing else is left to do in this call
  std::vector<uint32_t> w{header(OUR_COPY, 26)};
  bool now = false;
  for (int k = 0; k < 2; k++) {
    const uint32_t s = k ? to : from;
    const Surface x = surface(o, s);
    w.insert(w.end(), {o.r32(s + IMAGE), uint32_t(x.shape), x.width, x.height, x.depth, x.levels, x.format, x.mode, x.swizzle, uint32_t(x.forDepth), o.r32(s + SMALLER), k ? toLevel : fromLevel, k ? toLayer : fromLayer});
    now |= x.mode == 16;
    if (x.smooth && (k || !smooths)) return o.fail("this program cannot draw yet: copying a picture with smoothed edges (AA)");
  }
  Gpu::Places at;
  const bool known = Gpu::copyInMemory(o.mem, w.data() + 1, at, true).empty();
  if (known && !now && o.gx2) o.gx2->painted[at.to] = at.toSize;
  if (!now) return put(o, t, w.data(), w.size());
  // The console's processor copies these by itself. The program may use them as soon as this returns.
  if (!ready(o)) return;
  // If the chip has not drawn there, we do it as the console does: at once, by the core that asks, without waiting for the chip.
  Graphics& g = *o.gx2;
  const auto meets = [&](uint32_t from, uint32_t size) {
    for (const auto& [place, bytes] : g.painted) if (place < uint64_t(from) + size && uint64_t(place) + bytes > from) return true;
    return false;
  };
  const bool asked = g.waiting.count(t.addr);  // it has been given to the chip, and this call only looks again
  // It may have drawn where the copy goes to. That does not matter when it has nothing left to do: games use the memory of old drawings for the next part of their world.
  const auto idle = [&] { return g.list.empty() && g.done(g.submitted()); };
  if (!asked && known && !meets(at.from, at.fromSize) && (!meets(at.to, at.toSize) || idle())) {
    std::string e;
    o.aside([&] { e = Gpu::copyInMemory(o.mem, w.data() + 1, at, false); });
    if (!e.empty()) return o.fail(e);
    for (auto x = g.painted.lower_bound(at.to); x != g.painted.end() && uint64_t(x->first) + x->second <= uint64_t(at.to) + at.toSize;) x = g.painted.erase(x);  // nothing is left of those drawings
    return o.touched(at.to, at.toSize);
  }
  if (known) g.painted[at.to] = at.toSize;
  if (!asked) { flush(o); g.list.insert(g.list.end(), w.begin(), w.end()); }
  if (one) finished(o, t); else finishAll(o);
}
void copyCall(System& o, Thread& t) { copySurface(o, t, arg(t, 0), arg(t, 1), arg(t, 2), arg(t, 3), arg(t, 4), arg(t, 5)); }
// Smoothed edges: we draw them with one value for each point, so this is a plain copy. The chip has already said so when it was drawn.
void resolve(System& o, Thread& t) { const uint32_t c = arg(t, 0); copySurface(o, t, c, o.r32(c + VIEW_MIP), o.r32(c + VIEW_FIRST), arg(t, 1), arg(t, 2), arg(t, 3), true); }
void depthToTexture(System& o, Thread& t) {
  const uint32_t d = arg(t, 0), s = arg(t, 1);
  if (o.r32(d + IMAGE) == o.r32(s + IMAGE)) return;  // the console changes the order of the points. For us they are where they were
  for (uint32_t k = 0; k < std::max(1u, o.r32(d + VIEW_COUNT)); k++) copySurface(o, t, d, o.r32(d + VIEW_MIP), o.r32(d + VIEW_FIRST) + k, s, arg(t, 2), arg(t, 3) + k, false, o.r32(d + VIEW_COUNT) <= 1);
}

// --- how to draw -----------------------------------------------------------------------------------

void alphaTest(System& o, Thread& t) { set(o, t, SX_ALPHA_TEST_CONTROL, {(arg(t, 1) & 7) | (arg(t, 0) ? 8u : 0u)}); set(o, t, SX_ALPHA_REF, {bits(real(t, 0))}); }
void colorControl(System& o, Thread& t, uint32_t rop, uint32_t blend, uint32_t many, uint32_t on) { set(o, t, CB_COLOR_CONTROL, {(many ? 2u : 0u) | (on ? 0u : 1u << 4) | (blend & 0xFF) << 8 | (rop & 0xFF) << 16}); }
void blend(System& o, Thread& t) {
  if (arg(t, 0) > 7) return o.fail("a color buffer number that does not exist");
  set(o, t, CB_BLEND0_CONTROL + arg(t, 0), {(arg(t, 1) & 31) | (arg(t, 3) & 7) << 5 | (arg(t, 2) & 31) << 8 | (arg(t, 5) & 31) << 16 | (arg(t, 7) & 7) << 21 | (arg(t, 6) & 31) << 24 | (arg(t, 4) ? 1u << 29 : 0u)});
}
void blendColor(System& o, Thread& t) { set(o, t, CB_BLEND_RED, {bits(real(t, 0)), bits(real(t, 1)), bits(real(t, 2)), bits(real(t, 3))}); }
void polygon(System& o, Thread& t) {
  uint32_t v[9];
  for (int k = 0; k < 9; k++) v[k] = word(o, t, k);
  set(o, t, PA_SU_SC_MODE_CNTL, {(v[1] & 1) | (v[2] & 1) << 1 | (v[0] & 1) << 2 | (v[3] & 3) << 3 | (v[4] & 7) << 5 | (v[5] & 7) << 8 | (v[6] & 1) << 11 | (v[7] & 1) << 12 | (v[8] & 1) << 13});
}
void cull(System& o, Thread& t) { set(o, t, PA_SU_SC_MODE_CNTL, {(arg(t, 1) & 1) | (arg(t, 2) & 1) << 1 | (arg(t, 0) & 1) << 2}); }
void polygonOffset(System& o, Thread& t) {
  set(o, t, PA_SU_POLY_OFFSET_FRONT_SCALE, {bits(real(t, 1) * 16), bits(real(t, 0)), bits(real(t, 3) * 16), bits(real(t, 2))});
  set(o, t, PA_SU_POLY_OFFSET_CLAMP, {bits(real(t, 4))});
}
void clipControl(System& o, Thread& t, bool raster, bool z, bool half) { set(o, t, PA_CL_CLIP_CNTL, {(half ? 1u << 19 : 0) | (raster ? 0 : 1u << 22) | 1u << 24 | (z ? 0 : 3u << 26)}); }
void viewport(System& o, Thread& t) {
  const float x = real(t, 0), y = real(t, 1), w = real(t, 2), h = real(t, 3), n = real(t, 4), f = real(t, 5);
  set(o, t, PA_CL_VPORT_XSCALE, {bits(w * 0.5f), bits(x + w * 0.5f), bits(h * -0.5f), bits(y + h * 0.5f), bits((f - n) * 0.5f), bits((n + f) * 0.5f)});
}
void scissor(System& o, Thread& t) {
  auto most = [](uint32_t v) { return std::min(v, 8192u); };
  set(o, t, PA_SC_GENERIC_SCISSOR_TL, {most(arg(t, 0)) | most(arg(t, 1)) << 16 | 1u << 31, most(arg(t, 0) + arg(t, 2)) | most(arg(t, 1) + arg(t, 3)) << 16});
}
void depthOnly(System& o, Thread& t) { set(o, t, DB_DEPTH_CONTROL, {(arg(t, 0) ? 2u : 0u) | (arg(t, 1) ? 4u : 0u) | (arg(t, 2) & 7) << 4}); }
void depthStencil(System& o, Thread& t) {
  uint32_t v[13];
  for (int k = 0; k < 13; k++) v[k] = word(o, t, k);
  // test, write, compare, stencil, stencil for the back; then front and back: compare, both pass, depth fails, stencil fails
  set(o, t, DB_DEPTH_CONTROL, {(v[3] ? 1u : 0u) | (v[0] ? 2u : 0u) | (v[1] ? 4u : 0u) | (v[2] & 7) << 4 | (v[4] ? 0x80u : 0u) | (v[5] & 7) << 8 | (v[8] & 7) << 11 | (v[6] & 7) << 14 | (v[7] & 7) << 17 | (v[9] & 7) << 20 | (v[12] & 7) << 23
                                 | (v[10] & 7) << 26 | (v[11] & 7) << 29});
}
void stencilMask(System& o, Thread& t) {
  auto one = [&](int n) { return (arg(t, n + 2) & 0xFF) | (arg(t, n) & 0xFF) << 8 | (arg(t, n + 1) & 0xFF) << 16; };
  set(o, t, DB_STENCILREFMASK, {one(0), one(3)});
}
void channels(System& o, Thread& t) { uint32_t m = 0; for (int k = 0; k < 8; k++) m |= (arg(t, k) & 15) << 4 * k; set(o, t, CB_TARGET_MASK, {m}); }
uint32_t eighths(float f) { return uint32_t(std::clamp(f * 8.0f, 0.0f, 65535.0f)); }
void pointSize(System& o, Thread& t) { set(o, t, PA_SU_POINT_SIZE, {eighths(real(t, 1)) | eighths(real(t, 0)) << 16}); }
void pointLimits(System& o, Thread& t) { set(o, t, PA_SU_POINT_MINMAX, {eighths(real(t, 0)) | eighths(real(t, 1)) << 16}); }
template <uint32_t R, uint32_t N> void fromStructure(System& o, Thread& t) { setFrom(o, t, R, arg(t, 0), N); }
void shaderMode(System& o, Thread& t, uint32_t mode) {
  if (mode > 3) return o.fail("a way to use shaders that does not exist");
  set(o, t, SQ_CONFIG, {(mode == 0 ? 4u : 0u) | 8u | 3u << 24 | 2u << 26 | 1u << 28});
  if (mode != 2) set(o, t, VGT_GS_MODE, {mode == 3 ? 3u | 1 << 14 : 0});  // the geometry shader brings its own
}
void defaultState(System& o, Thread& t) {
  shaderMode(o, t, 0);
  set(o, t, PA_CL_VTE_CNTL, {0x43F});
  set(o, t, DB_DEPTH_CONTROL, {2 | 4 | 1 << 4});
  set(o, t, SX_ALPHA_TEST_CONTROL, {1}); set(o, t, SX_ALPHA_REF, {0});
  set(o, t, PA_SU_SC_MODE_CNTL, {2 << 5 | 2 << 8});
  set(o, t, PA_SU_POLY_OFFSET_FRONT_SCALE, {0, 0, 0, 0}); set(o, t, PA_SU_POLY_OFFSET_CLAMP, {0});
  set(o, t, VGT_MULTI_PRIM_IB_RESET_INDX, {~0u});
  set(o, t, CB_TARGET_MASK, {~0u});
  set(o, t, CB_BLEND_RED, {0, 0, 0, 0});
  set(o, t, PA_SU_POINT_SIZE, {0x00080008}); set(o, t, PA_SU_POINT_MINMAX, {0x00080008});
  colorControl(o, t, 0xCC, 0, 0, 1);
  clipControl(o, t, true, true, false);
  set(o, t, DB_DEPTH_CLEAR, {bits(1.0f)});
  set(o, t, DB_RENDER_CONTROL, {0});
}

// --- shaders and vertices --------------------------------------------------------------------------

// The fetch shader reads the vertices. We write the same little program as the console: one step for each input.
uint32_t fetchHead(uint32_t inputs) { return (((inputs + 15) / 16 + 1) * 8 + 15) & ~15u; }
bool plainFetch(System& o, uint32_t inputs, uint32_t type, uint32_t tessellation) {
  if (type || tessellation) { o.fail("this program cannot draw yet: tessellation"); return false; }
  if (inputs > 32) { o.fail("too many vertex inputs"); return false; }
  return true;
}
void fetchSize(System& o, Thread& t) { if (plainFetch(o, arg(t, 0), arg(t, 1), arg(t, 2))) answer(t, fetchHead(arg(t, 0)) + 16 * arg(t, 0)); }
void makeFetch(System& o, Thread& t) {
  const uint32_t to = arg(t, 0), code = arg(t, 1), inputs = arg(t, 2), from = arg(t, 3);
  if (!plainFetch(o, inputs, arg(t, 4), arg(t, 5))) return;
  static constexpr uint8_t FORMATS[] = {1, 2, 5, 6, 7, 0xD, 0xE, 0xF, 0x10, 0x16, 0x1A, 0x19, 0x1D, 0x1E, 0x1F, 0x20, 0x2F, 0x30, 0x22, 0x23}, SWAPS[] = {0, 0, 1, 1, 0, 2, 2, 1, 1, 2, 0, 2, 2, 2, 1, 1, 2, 2, 2, 2};
  auto little = [&](uint32_t at, uint32_t v) { memcpy(o.mem + code + at, &v, 4); };
  const uint32_t head = fetchHead(inputs);
  memset(o.mem + code, 0, head + 16 * inputs);
  uint32_t cf = 0, divisors[2] = {}, used = 0;
  for (uint32_t k = 0; k < inputs; k += 16, cf += 8) {
    const uint32_t n = std::min(16u, inputs - k) - 1;
    little(cf, (head + 16 * k) / 8);
    little(cf + 4, 3 << 23 | (n & 7) << 10 | (n >> 3) << 19);
  }
  little(cf + 4, 0x14 << 23 | 1u << 31);  // back to the vertex shader
  for (uint32_t k = 0; k < inputs; k++) {
    uint32_t a[8];  // location, buffer, offset, format, per instance, divisor, order of the parts, byte order
    for (int i = 0; i < 8; i++) a[i] = o.r32(from + 32 * k + 4 * i);
    const uint32_t kind = a[3] & 0x3F, at = head + 16 * k;
    if (kind >= sizeof FORMATS || a[4] > 1 || a[1] > 15) return o.fail("a vertex input that does not exist");
    uint32_t step = 0;
    if (a[4] && a[5] == 1) step = 3;
    else if (a[4]) {
      uint32_t d = 0;
      while (d < used && divisors[d] != a[5]) d++;
      if (d == 2) return o.fail("too many different steps between instances");
      if (d == used) divisors[used++] = a[5];
      step = d + 1;
    }
    little(at, 1 | a[4] << 5 | (a[1] + 0xA0) << 8 | step << 24);
    little(at + 4, (a[0] & 0xFF) | (a[6] >> 24 & 7) << 9 | (a[6] >> 16 & 7) << 12 | (a[6] >> 8 & 7) << 15 | (a[6] & 7) << 18 | uint32_t(FORMATS[kind]) << 22 | (a[3] & 0x800 ? 2u : a[3] & 0x100 ? 1u : 0u) << 28 | (a[3] & 0x200 ? 1u << 30 : 0u));
    little(at + 8, (a[2] & 0xFFFF) | (a[7] == 3 ? SWAPS[kind] : a[7] & 3) << 16);
  }
  const uint32_t result[8] = {0, 2, head + 16 * inputs, code, inputs, used, divisors[0], divisors[1]};
  for (int i = 0; i < 8; i++) o.w32(to + 4 * i, result[i]);
}
bool codePlace(System& o, uint32_t code) { if (!code || code & 0xFF) { o.fail(code ? "a shader that does not start at a multiple of 256" : "this program cannot draw yet: a shader without a place in memory"); return false; } return true; }
// Where a shader's code is, and how long. Without a place, it is in a buffer that the library made ("GX2R"), which the shader describes at its end.
struct Code { uint32_t at, size; };
Code codeOf(System& o, uint32_t size, uint32_t buffer) { const uint32_t at = o.r32(size + 4); return at ? Code{at, o.r32(size)} : Code{o.r32(buffer + 12), o.r32(buffer + 4) * o.r32(buffer + 8)}; }
void setFetch(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), code = o.r32(s + 12);
  if (!codePlace(o, code)) return;
  set(o, t, SQ_PGM_START_FS, {code >> 8, o.r32(s + 8) >> 3, 0x10000, 0x10000, o.r32(s + 4)});
  set(o, t, VGT_INSTANCE_STEP_RATE_0, {o.r32(s + 0x18), o.r32(s + 0x1C)});
}
void strides(System& o, Thread& t, uint32_t from) { for (uint32_t k = 0; k < 4; k++) set(o, t, VGT_STRMOUT_VTX_STRIDE_0 + 4 * k, {o.r32(from + 4 * k) >> 2}); }
void setVertex(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  const auto [code, size] = codeOf(o, s + 0xD0, s + 0x124);
  if (!codePlace(o, code)) return;
  if (o.r32(s + 0xD8) == 2) set(o, t, SQ_PGM_START_ES, {code >> 8, size >> 3, 0x100000, 0x100000, o.r32(s)});  // works for a geometry shader, which sets everything else
  else {
    set(o, t, SQ_PGM_START_VS, {code >> 8, size >> 3, 0x100000, 0x100000, o.r32(s)});
    set(o, t, VGT_PRIMITIVEID_EN, {o.r32(s + 4)});
    set(o, t, SPI_VS_OUT_CONFIG, {o.r32(s + 8)});
    set(o, t, PA_CL_VS_OUT_CNTL, {o.r32(s + 0x38)});
    setFrom(o, t, SPI_VS_OUT_ID_0, s + 0x10, std::min(10u, o.r32(s + 0xC)));
    if (o.r32(s + 0x110)) strides(o, t, s + 0x114);
  }
  if (const uint32_t n = std::min(32u, o.r32(s + 0x40))) {
    set(o, t, SQ_VTX_SEMANTIC_CLEAR, {~0u});
    std::vector<uint32_t> w{header(SET_CONTEXT_REG, 33), SQ_VTX_SEMANTIC_0 - CONTEXT_BASE};
    for (uint32_t k = 0; k < 32; k++) w.push_back(k < n ? o.r32(s + 0x44 + 4 * k) : 0xFF);  // the clear above does this on the console
    put(o, t, w.data(), w.size());
  }
}
// Geometry shaders make new triangles out of each triangle. We keep their settings, and refuse the draws that use them.
void setGeometry(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  const auto [code, size] = codeOf(o, s + 0x4C, s + 0xA0);
  const auto [copy, copySize] = codeOf(o, s + 0x54, s + 0xB0);
  if (!codePlace(o, code) || !codePlace(o, copy)) return;
  auto r = [&](uint32_t n) { return o.r32(s + 4 * n); };
  set(o, t, SQ_PGM_START_GS, {code >> 8, size >> 3, 0x100000, 0x100000, r(0)});
  set(o, t, VGT_GS_OUT_PRIM_TYPE, {r(1)});
  set(o, t, VGT_GS_MODE, {r(2)});
  set(o, t, SQ_GS_VERT_ITEMSIZE, {r(5)});
  if (o.r32(s + 0x8C)) strides(o, t, s + 0x90);
  set(o, t, VGT_STRMOUT_BUFFER_EN, {r(18)});
  set(o, t, SQ_PGM_START_VS, {copy >> 8, copySize >> 3, 0x100000, 0x100000, r(4)});
  set(o, t, PA_CL_VS_OUT_CNTL, {r(3)});
  setFrom(o, t, SPI_VS_OUT_ID_0, s + 0x20, std::min(10u, r(7)));
  set(o, t, SPI_VS_OUT_CONFIG, {r(6)});
  set(o, t, SQ_GSVS_RING_ITEMSIZE, {o.r32(s + 0x88) & 0x7FFF});
}
void setCompute(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), code = o.r32(s + 0x34);
  if (codePlace(o, code)) set(o, t, SQ_PGM_START_ES, {code >> 8, o.r32(s + 0x30) >> 3, 0x100000, 0x100000, o.r32(s)});
}
template <uint32_t R> void ring(System& o, Thread& t) { set(o, t, R, {arg(t, 0) >> 8, arg(t, 1) >> 8}); }
void ringSize(System&, Thread& t) { answer(t, arg(t, 0) * 4 * 0x1000); }
template <int SHIFT> void shaderNeeds(System& o, Thread& t) { answer(t, o.r32(arg(t, 0)) >> SHIFT & 0xFF); }  // registers, or places on its stack
// Stream out: a shader writes its results into memory. The same: only the settings.
void streamBuffer(System& o, Thread& t) {
  const uint32_t n = arg(t, 0), s = arg(t, 1);
  if (n > 3) return o.fail("a stream out buffer that does not exist");
  const bool own = o.r32(s + 4);  // or a buffer that the library made
  set(o, t, VGT_STRMOUT_BUFFER_SIZE_0 + 4 * n, {(own ? o.r32(s) : o.r32(s + 0x10) * o.r32(s + 0x14)) >> 2});
  set(o, t, VGT_STRMOUT_BUFFER_BASE_0 + 4 * n, {o.r32(s + (own ? 4 : 0x18)) >> 8});
}
// How much is in the buffer already: starts again at 0, or goes on where it was. The program keeps that number. As in Cemu's GX2_Streamout.cpp.
void streamFrom(System& o, Thread& t) {
  const uint32_t n = arg(t, 0), s = arg(t, 1), how = arg(t, 2);
  if (n > 3 || how > 1) return o.fail("a stream out buffer or a way of using it that does not exist");
  put(o, t, {header(STRMOUT_BUFFER_UPDATE, 5), (how ? 0u : 2u) << 1 | n << 8, 0, 0, o.r32(s + 0x1C), 0});
}
void streamSave(System& o, Thread& t) {
  const uint32_t n = arg(t, 0), s = arg(t, 1);
  if (n > 3) return o.fail("a stream out buffer that does not exist");
  put(o, t, {header(STRMOUT_BUFFER_UPDATE, 5), 1u | 3u << 1 | n << 8, o.r32(s + 0x1C), 0, 0, 0});
}

void setPixel(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  const auto [code, size] = codeOf(o, s + 0xA4, s + 0xD8);
  if (!codePlace(o, code)) return;
  set(o, t, SQ_PGM_START_PS, {code >> 8, size >> 3, 0x100000, 0x100000, o.r32(s), o.r32(s + 4)});
  set(o, t, SPI_PS_IN_CONTROL_0, {o.r32(s + 8), o.r32(s + 0xC)});
  setFrom(o, t, SPI_PS_INPUT_CNTL_0, s + 0x14, std::min(32u, o.r32(s + 0x10)));
  set(o, t, CB_SHADER_MASK, {o.r32(s + 0x94)});
  set(o, t, CB_SHADER_CONTROL, {o.r32(s + 0x98)});
  set(o, t, DB_SHADER_CONTROL, {o.r32(s + 0x9C)});
  set(o, t, SPI_INPUT_Z, {o.r32(s + 0xA0)});
}
// Uniform numbers: they stay the same for a whole draw, like the place of the camera. Two ways: 256 registers with 4 parts, or blocks in memory.
template <uint32_t FIRST> void uniformRegisters(System& o, Thread& t) {
  const uint32_t first = arg(t, 0), count = arg(t, 1), from = arg(t, 2);
  if (first > 1024 || count > 1024 - first) return o.fail("uniform registers that do not exist: " + std::to_string(count) + " from " + std::to_string(first));
  if (!count) return;
  std::vector<uint32_t> w{header(SET_ALU_CONST, count + 1), FIRST - ALU_BASE + first};
  for (uint32_t k = 0; k < count; k++) w.push_back(o.r32(from + 4 * k));
  put(o, t, w.data(), w.size());
}
template <uint32_t FIRST> void uniformBlock(System& o, Thread& t) {
  if (arg(t, 0) > 15 || !arg(t, 1)) return o.fail("a uniform block that does not exist");
  put(o, t, {header(SET_RESOURCE, 8), FIRST - RESOURCE_BASE + 7 * arg(t, 0), arg(t, 2), arg(t, 1) - 1, 0, 1, 0, 0, 0xC0000000});
}

// --- textures ---------------------------------------------------------------------------------------

constexpr uint32_t TEXTURE_VIEW = 0x74, TEXTURE_PARTS = 0x84, TEXTURE_REGISTERS = 0x88;  // the first and number of sizes, the first and number of layers; which part goes where; words 0, 1, 4, 5, 6

void textureRegisters(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), v = s + TEXTURE_VIEW;
  for (uint32_t at : {v + 4, v + 12, s + HEIGHT, s + DEPTH, s + MIPS}) if (!o.r32(at)) o.w32(at, 1);
  const Surface x = surface(o, s);
  const uint32_t shape = uint32_t(x.shape), pitch = o.r32(s + PITCH) * (isPacked(x.format) ? 4 : 1), parts = o.r32(s + TEXTURE_PARTS), cubes = x.depth / 6;
  if (shape > 7 || (x.shape == Shape::Cube && !cubes)) return o.fail("a texture that does not exist: " + aboutSurface(x));
  const uint32_t deep = x.shape == Shape::Cube ? cubes - 1 : x.shape == Shape::Solid || x.shape == Shape::Lines || x.shape == Shape::Flats || x.shape == Shape::FlatsSmooth ? x.depth - 1 : 0;
  const uint32_t number = x.format & 0x800 ? 2 : x.format & 0x100 ? 1 : 0;  // with a point, whole, or between 0 and 1
  const uint32_t r = s + TEXTURE_REGISTERS;
  o.w32(r, shape | (x.mode & 15) << 3 | uint32_t(x.forDepth) << 7 | (pitch ? (pitch / 8 - 1) & 0x7FF : 0x7FF) << 8 | ((x.width - 1) & 0x1FFF) << 19);
  o.w32(r + 4, ((x.height - 1) & 0x1FFF) | (deep & 0x1FFF) << 13 | (x.format & 0x3F) << 26);
  o.w32(r + 8, (x.format & 0x200 ? 0x55 : 0) | number << 8 | (x.format & 0x400 ? 1 << 11 : 0) | 2 << 14 | (parts >> 24 & 7) << 16 | (parts >> 16 & 7) << 19 | (parts >> 8 & 7) << 22 | (parts & 7) << 25 | (o.r32(v) & 15) << 28);
  o.w32(r + 12, (x.smooth ? x.smooth : o.r32(v) + o.r32(v + 4) - 1) % 16 | (o.r32(v + 8) & 0x1FFF) << 4 | ((o.r32(v + 8) + o.r32(v + 12) - 1) & 0x1FFF) << 17 | (x.shape == Shape::Cube && cubes > 1 ? 1u << 30 : 0));
  o.w32(r + 16, 4 << 2 | 7 << 5 | 2u << 30);
}
template <uint32_t FIRST> void setTexture(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), r = s + TEXTURE_REGISTERS, swizzle = o.r32(s + SWIZZLE), until = swizzle >> 16 & 0xFF;
  if (arg(t, 1) >= 18) return o.fail("a texture number that does not exist");
  uint32_t image = o.r32(s + IMAGE), smaller = o.r32(s + SMALLER);
  if (!smaller) smaller = image;
  if (isMacro(o.r32(s + TILES))) { if (until > 0) image ^= swizzle & 0xFFFF; if (until > 1) smaller ^= swizzle & 0xFFFF; }
  put(o, t, {header(SET_RESOURCE, 8), FIRST - RESOURCE_BASE + 7 * arg(t, 1), o.r32(r), o.r32(r + 4), image >> 8, smaller >> 8, o.r32(r + 8), o.r32(r + 12), o.r32(r + 16)});
}

// How a texture is read: three words that go to the chip as they are.
void change(System& o, uint32_t at, uint32_t low, uint32_t bits, uint32_t v) { const uint32_t mask = ((1u << bits) - 1) << low; o.w32(at, (o.r32(at) & ~mask) | (v << low & mask)); }
void samplerStart(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), outside = arg(t, 1) & 7, mix = arg(t, 2) & 7;
  o.w32(s, outside | outside << 3 | outside << 6 | mix << 9 | mix << 12 | 1 << 15 | 1 << 17 | 1 << 25);
  o.w32(s + 4, 0x3FF << 10);
  o.w32(s + 8, 1u << 31);
}
void samplerMix(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), slanted = arg(t, 3);
  if (slanted && (arg(t, 1) > 1 || arg(t, 2) > 1)) return o.fail("a way of reading textures that does not exist");
  change(o, s, 9, 3, arg(t, 1) + (slanted ? 4 : 0)); change(o, s, 12, 3, arg(t, 2) + (slanted ? 4 : 0)); change(o, s, 19, 3, slanted);
}
void samplerDepthMix(System& o, Thread& t) { change(o, arg(t, 0), 15, 2, arg(t, 1)); change(o, arg(t, 0), 17, 2, arg(t, 2)); }
void samplerSizes(System& o, Thread& t) {
  auto fixed = [](float f, float low, float high) { return uint32_t(int32_t(std::floor(std::fmin(std::fmax(f, low), high) * 64))); };
  const uint32_t s = arg(t, 0) + 4;
  change(o, s, 0, 10, fixed(real(t, 0), 0, 1023 / 64.0f)); change(o, s, 10, 10, fixed(real(t, 1), 0, 1023 / 64.0f)); change(o, s, 20, 12, fixed(real(t, 2), -32, 2047 / 64.0f));
}
void samplerOutside(System& o, Thread& t) { for (int k = 0; k < 3; k++) change(o, arg(t, 0), 3 * k, 3, arg(t, 1 + k)); }
void samplerBorder(System& o, Thread& t) { change(o, arg(t, 0), 22, 2, arg(t, 1)); }
void samplerCompare(System& o, Thread& t) { change(o, arg(t, 0), 26, 3, arg(t, 1)); }
template <uint32_t FIRST> void setSampler(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  if (arg(t, 1) >= 18) return o.fail("a sampler number that does not exist");
  put(o, t, {header(SET_SAMPLER, 4), FIRST - SAMPLER_BASE + 3 * arg(t, 1), o.r32(s), o.r32(s + 4), o.r32(s + 8)});
}
template <uint32_t FIRST> void setBorder(System& o, Thread& t) {
  if (arg(t, 0) >= 18) return o.fail("a sampler number that does not exist");
  set(o, t, FIRST + 4 * arg(t, 0), {bits(real(t, 0)), bits(real(t, 1)), bits(real(t, 2)), bits(real(t, 3))});
}

void vertexBuffer(System& o, Thread& t) {
  if (arg(t, 0) > 15) return o.fail("a vertex buffer number that does not exist");
  put(o, t, {header(SET_RESOURCE, 8), VERTEX_BUFFERS - RESOURCE_BASE + 7 * arg(t, 0), arg(t, 3), arg(t, 1) - 1, (arg(t, 2) & 0xFFFF) << 11, 0, 0, 0, 0xC0000000});
}
void drawStart(System& o, Thread& t, uint32_t first, uint32_t type, uint32_t instances) {
  put(o, t, {header(SET_CTL_CONST, 2), 0, first, header(SET_CONFIG_REG, 2), VGT_PRIMITIVE_TYPE - CONFIG_BASE, arg(t, 0), header(INDEX_TYPE, 1), type, header(NUM_INSTANCES, 1), instances});
}
void drawPlain(System& o, Thread& t) { drawStart(o, t, arg(t, 2), 9, arg(t, 3)); put(o, t, {header(DRAW_INDEX_AUTO, 2) | 1, arg(t, 1), 0}); }
void drawIndexed(System& o, Thread& t) { drawStart(o, t, arg(t, 4), arg(t, 2), arg(t, 5)); put(o, t, {header(DRAW_INDEX_2, 5) | 1, ~0u, arg(t, 3), 0, arg(t, 1), 0}); }

// --- display lists ---------------------------------------------------------------------------------

void beginList(System& o, Thread& t) {
  if (!ready(o)) return;
  Graphics::DisplayList& d = o.gx2->display[t.core];
  if (d.at) return o.fail("a display list inside of a display list");
  if (arg(t, 0) & 31 || !arg(t, 0)) return o.fail("a display list that does not start at a multiple of 32");
  d = {arg(t, 0), arg(t, 1) & ~31u, 0};
}
void endList(System& o, Thread& t) {
  if (!ready(o)) return;
  Graphics::DisplayList& d = o.gx2->display[t.core];
  for (; d.used & 31; d.used += 4) o.w32(d.at + d.used, FILLER);
  answer(t, d.used);
  d = {};
}
void callList(System& o, Thread& t) { if (arg(t, 1)) put(o, t, {header(INDIRECT_BUFFER, 3), arg(t, 0), 0, arg(t, 1) / 4}); }
void directList(System& o, Thread& t) {
  if (!ready(o)) return;
  flush(o);  // what was drawn before comes first
  callList(o, t);
  flush(o);
}
void currentList(System& o, Thread& t) {
  if (!ready(o)) return;
  const Graphics::DisplayList& d = o.gx2->display[t.core];
  if (d.at && arg(t, 0)) o.w32(arg(t, 0), d.at);
  if (d.at && arg(t, 1)) o.w32(arg(t, 1), d.size);
  answer(t, d.at ? 1 : 0);
}
void flushCall(System& o, Thread& t) { if (ready(o) && !o.gx2->display[t.core].at) flush(o); }
void drawDone(System& o, Thread& t) {
  if (!ready(o)) return;
  Graphics& g = *o.gx2;
  auto [mine, first] = g.waiting.try_emplace(t.addr, 0);
  if (first) {
    o.tellTouched();
    g.list.insert(g.list.end(), {header(OUR_FINISH, 1), g.strict ? 1u : 0u});
    flush(o);
    mine->second = g.submitted();
    g.strict = false;
    if (g.promised != g.question) g.promised = g.question, g.promises = true;
  }
  if (!g.done(mine->second)) return o.wait(t, 0, "the graphics chip", true, o.now() + SOON);
  g.waiting.erase(mine);
  answer(t, 1);
}

// --- news for the program ---------------------------------------------------------------------------

void onEvent(System& o, Thread& t) {
  if (!ready(o)) return;
  if (arg(t, 0) > 4) return o.fail("graphics news that do not exist");
  Graphics& g = *o.gx2;
  countFlips(o);
  if (arg(t, 0) == 2) g.nextBeat = vsyncAfter(o, o.now());
  if (arg(t, 0) == 3) g.toldFlips = g.flips;
  g.events[arg(t, 0)] = {arg(t, 1), arg(t, 2)};
}
void userTime(System& o, Thread& t) {  // writes a number when the chip has come this far
  if (arg(t, 4) > 2) return o.fail("a place in the graphics chip that does not exist");
  put(o, t, {header(OUR_TIME, 4), arg(t, 0), arg(t, 2), arg(t, 3), !arg(t, 5) ? 0 : arg(t, 4) ? 2u : 1u});
  if (o.gx2 && arg(t, 5)) o.gx2->expects = true;
}

// How many points of some drawings can be seen? Games use it to leave out what is hidden behind a wall, and for the glow of the sun.
// The answer is in memory: 8 numbers with 64 bits, little end first. Behind them is a mark while the processor waits for it.
constexpr uint32_t WAITS = 0x4F435055;  // "OCPU"
void countPoints(System& o, Thread& t, bool start) {
  const uint32_t kind = arg(t, 0), to = arg(t, 1);
  if (kind != 0 && kind != 2) return o.fail("counting something that is not points that can be seen: " + std::to_string(kind));  // 0: for the processor, 2: for the chip
  if (!o.range(to, 0x40)) return;
  if (!o.gx2) return o.fail("the program draws before GX2Init");
  const bool seen = !kind && !o.gx2->display[t.core].at;  // it must ask us for the answer, and we know when the question ends
  if (start || !seen) o.gx2->questions.erase(to);
  if (!start) {
    if (seen) o.gx2->questions[to] = ++o.gx2->question; else o.gx2->strict = true;
    return put(o, t, {header(OUR_COUNTED, 1), to});
  }
  if (!kind) { memset(o.mem + to, 0, 16); o.w32(to + 32, 0); o.w32(to + 36, WAITS); }
  put(o, t, {header(OUR_COUNT, 2), to, kind ? 1u : 0u});
}
void countedPoints(System& o, Thread& t) {
  const uint32_t from = arg(t, 0);
  auto number = [&](uint32_t at) { uint64_t v; memcpy(&v, o.mem + from + at, 8); return v; };
  if ((o.r32(from + 36) == WAITS && !o.r32(from + 32)) || number(0) >> 63 || number(8) >> 63) {
    if (o.quickly() && o.gx2 && (o.gx2->promises || o.gx2->done(o.gx2->asked))) return o.later();  // programs ask again and again until it is there
    if (!o.gx2 || o.quickly()) return answer(t, 0);
    Graphics& g = *o.gx2;
    if (g.done(g.asked)) { o.tellTouched(); g.list.insert(g.list.end(), {header(OUR_COUNTS, 1), 0}); flush(o); g.asked = g.submitted(); }  // it may stand still until it has the answer
    if (const auto q = g.questions.find(from); q != g.questions.end() && q->second <= g.promised) return o.wait(t, 0, "the graphics chip", true, o.now() + SOON);  // it asks again, with the same question
    return answer(t, 0);
  }
  std::atomic_thread_fence(std::memory_order_acquire);
  const uint32_t to = arg(t, 1);
  wr64(o.mem, to, number(8) - number(0));
  answer(t, 1);
}

// --- pictures and buffers that find their own memory -----------------------------------------------

// "GX2R": the library asks a function of the program for memory, or the usual heap. Their flags also say who owns the memory, and if it is in use ("locked").
constexpr uint32_t OPTIONS = 31u << 19, READ_ONLY = 1u << 22, KEEP_IT = 1u << 23, OURS = 1u << 29, LOCKED = 1u << 30;
constexpr uint32_t BUFFER_PART = 4, BUFFER_PARTS = 8, BUFFER_AT = 12;
uint32_t bufferSize(System& o, uint32_t b) { return o.r32(b + BUFFER_PART) * o.r32(b + BUFFER_PARTS); }
// Calls the program's function. What must be done afterwards is on the thread's stack, as in every program.
void askForMemory(System& o, Thread& t, uint32_t flags, uint32_t size, uint32_t align, const char* then) {
  const uint32_t stack = t.s.gpr[1] - 32;
  o.w32(stack, t.s.gpr[1]); o.w32(stack + 8, t.s.lr); o.w32(stack + 12, arg(t, 0));
  t.s.gpr[1] = stack;
  const bool own = o.graphicsMemory[0];
  t.s.gpr[5] = align;
  if (own) o.call(t, o.graphicsMemory[0], flags, size, then); else o.call(t, o.functionAddress("coreinit", "rocsuDefaultAllocEx"), size, align, then);
}
uint32_t backFromMemory(System& o, Thread& t) {  // returns what it was for. The answer, the memory, is still in its place
  const uint32_t stack = t.s.gpr[1], what = o.r32(stack + 12);
  t.s.lr = o.r32(stack + 8);
  t.s.gpr[1] = stack + 32;
  return what;
}
void giveBack(System& o, Thread& t, uint32_t flags, uint32_t memory) {  // it goes on at the program's function, which then returns to the caller
  const uint32_t own = o.graphicsMemory[1];
  t.s.gpr[3] = own ? flags : memory; t.s.gpr[4] = memory;
  t.s.pc = own ? own : o.functionAddress("coreinit", "rocsuDefaultFree");
}
void makeSurface(System& o, Thread& t) {
  const uint32_t s = arg(t, 0), flags = (arg(t, 1) & ~LOCKED) | OURS;
  o.w32(s + USE, flags);
  surfaceSize(o, t);
  askForMemory(o, t, flags, o.r32(s + IMAGE_SIZE) + o.r32(s + MIP_SIZE), o.r32(s + ALIGNMENT), "rocsuSurfaceMemory");
}
void surfaceMemory(System& o, Thread& t) {
  const uint32_t memory = arg(t, 0), s = backFromMemory(o, t);
  o.w32(s + IMAGE, memory);
  o.w32(s + SMALLER, memory && o.r32(s + MIP_SIZE) ? memory + o.r32(s + IMAGE_SIZE) : 0);
  answer(t, memory ? 1 : 0);
}
void makeSurfaceHere(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  o.w32(s + USE, arg(t, 3) & ~(LOCKED | OURS));
  surfaceSize(o, t);
  o.w32(s + IMAGE, arg(t, 1)); o.w32(s + SMALLER, arg(t, 2));
  answer(t, 1);
}
template <uint32_t FLAGS, uint32_t MEMORY> void dropMemory(System& o, Thread& t) {
  const uint32_t x = arg(t, 0), memory = x ? o.r32(x + MEMORY) : 0;
  if (!memory) return;
  const uint32_t flags = o.r32(x + FLAGS) | (arg(t, 1) & OPTIONS);
  o.w32(x + MEMORY, 0);
  if (flags & OURS && !(flags & KEEP_IT)) giveBack(o, t, flags, memory);
}
void surfaceChanged(System& o, Thread& t) {  // one size of it. -1: all the smaller ones
  const uint32_t s = arg(t, 0);
  const int32_t level = int32_t(arg(t, 1));
  if (level == 0) o.touched(o.r32(s + IMAGE), o.r32(s + IMAGE_SIZE)); else if (o.r32(s + SMALLER)) o.touched(o.r32(s + SMALLER), o.r32(s + MIP_SIZE));
}
void lockSurface(System& o, Thread& t) { const uint32_t s = arg(t, 0); o.w32(s + USE, o.r32(s + USE) | LOCKED | (arg(t, 2) & READ_ONLY)); answer(t, o.r32(s + IMAGE)); }
void unlockSurface(System& o, Thread& t) { surfaceChanged(o, t); const uint32_t s = arg(t, 0); o.w32(s + USE, o.r32(s + USE) & ~(LOCKED | READ_ONLY)); }
uint32_t bufferAlign(uint32_t flags) { return flags & 0x5C0 || !(flags & 0x230) ? 0x100 : 0x40; }
void makeBuffer(System& o, Thread& t) {
  const uint32_t b = arg(t, 0), flags = (o.r32(b) & ~LOCKED) | OURS;
  o.w32(b, flags);
  askForMemory(o, t, flags, (bufferSize(o, b) + 0x3F) & ~0x3Fu, bufferAlign(flags), "rocsuBufferMemory");
}
void bufferMemory(System& o, Thread& t) {
  const uint32_t memory = arg(t, 0);
  o.w32(backFromMemory(o, t) + BUFFER_AT, memory);
  answer(t, memory ? 1 : 0);
}
void makeBufferHere(System& o, Thread& t) { const uint32_t b = arg(t, 0); o.w32(b, o.r32(b) & ~(LOCKED | OURS)); o.w32(b + BUFFER_AT, arg(t, 1)); answer(t, 1); }
void lockBuffer(System& o, Thread& t) { const uint32_t b = arg(t, 0); o.w32(b, o.r32(b) | LOCKED | (arg(t, 1) & READ_ONLY)); answer(t, o.r32(b + BUFFER_AT)); }
void bufferChanged(System& o, Thread& t) { const uint32_t b = arg(t, 0); o.touched(o.r32(b + BUFFER_AT), bufferSize(o, b)); }
void unlockBuffer(System& o, Thread& t) { bufferChanged(o, t); const uint32_t b = arg(t, 0); o.w32(b, o.r32(b) & ~(LOCKED | READ_ONLY)); }
void attributeBuffer(System& o, Thread& t) {
  const uint32_t b = arg(t, 0), index = arg(t, 1), stride = arg(t, 2), offset = arg(t, 3), size = bufferSize(o, b);
  if (offset > size) return o.fail("vertices that start behind the end of their buffer");
  t.s.gpr[3] = index; t.s.gpr[4] = size - offset; t.s.gpr[5] = stride; t.s.gpr[6] = o.r32(b + BUFFER_AT) + offset;
  vertexBuffer(o, t);
}
template <uint32_t FIRST> void bufferAsBlock(System& o, Thread& t) {
  const uint32_t b = arg(t, 0), offset = arg(t, 2), size = bufferSize(o, b);
  if (offset >= size) return o.fail("a uniform block that starts behind the end of its buffer");
  t.s.gpr[3] = arg(t, 1); t.s.gpr[4] = size - offset; t.s.gpr[5] = o.r32(b + BUFFER_AT) + offset;
  uniformBlock<FIRST>(o, t);
}
void drawFromBuffer(System& o, Thread& t) {
  const uint32_t b = arg(t, 1), type = arg(t, 2), count = arg(t, 3), first = arg(t, 4), base = arg(t, 5), instances = arg(t, 6);
  t.s.gpr[4] = count; t.s.gpr[5] = type; t.s.gpr[6] = o.r32(b + BUFFER_AT) + first * o.r32(b + BUFFER_PART); t.s.gpr[7] = base; t.s.gpr[8] = instances;
  drawIndexed(o, t);
}

void samplerWork(System& o, Thread& t) { const uint32_t at = arg(t, 0) + 8; change(o, at, 14, 1, arg(t, 1) ? 1 : 0); change(o, at, 15, 3, arg(t, 2)); change(o, at, 18, 2, arg(t, 3)); }
void specialState(System& o, Thread& t) {  // the console clears pictures with a drawing of its own, and programs may do the same
  if (arg(t, 0) > 8) return o.fail("a special state of the graphics chip: " + std::to_string(arg(t, 0)));
  if (arg(t, 0) == 1) return;  // only makes it faster
  if (arg(t, 0)) return set(o, t, DB_RENDER_CONTROL, {arg(t, 1) ? arg(t, 0) << 24 : 0});  // the drawings in that state are something else: see Gpu::draw
  if (arg(t, 1)) { set(o, t, PA_CL_VTE_CNTL, {0x300}); set(o, t, PA_CL_CLIP_CNTL, {0x490000}); }
  else { set(o, t, PA_CL_VTE_CNTL, {0x43F}); clipControl(o, t, true, true, false); }
}

// --- states ----------------------------------------------------------------------------------------

// A state is a place in memory where the chip keeps all settings. A program has several, and changes from one to the other. While one is in use,
// the chip writes every change into it. It has room for each group of registers, and a display list that loads them all.
constexpr uint32_t STATE_FLAG = 0x9800, STATE_LIST_SIZE = 0x9804, STATE_LIST = 0x9E00, STATE_SIZE = 0xA100;
std::vector<uint32_t> loadState(uint32_t state) {
  std::vector<uint32_t> w{header(CONTEXT_CONTROL, 2), KEEPING_ON, KEEPING_ON};
  auto group = [&](uint32_t command, uint32_t registers, const Range* r, size_t n) {
    w.insert(w.end(), {header(command, uint32_t(2 * n) + 2), state, 0});
    for (size_t k = 0; k < n; k++) w.insert(w.end(), {r[k].first, r[k].count});
    state += (4 * registers + 255) & ~255u;
  };
  group(LOAD_CONFIG_REG, 0xB00, CONFIG, std::size(CONFIG));
  group(LOAD_CONTEXT_REG, 0x400, CONTEXT, std::size(CONTEXT));
  group(LOAD_ALU_CONST, 0x800, ALU, std::size(ALU));
  group(LOAD_LOOP_CONST, 0x60, LOOP, std::size(LOOP));
  group(LOAD_RESOURCE, 0xD9E, RESOURCE, std::size(RESOURCE));
  group(LOAD_SAMPLER, 0xA2, SAMPLER, std::size(SAMPLER));
  return w;
}
void setupState(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  if (!ready(o) || !o.range(s, STATE_SIZE)) return;
  if (s & 255) return o.fail("a graphics state that does not start at a multiple of 256");
  finishAll(o);  // commands from before could still write into it
  memset(o.mem + s, 0, STATE_SIZE);
  o.w32(s + STATE_FLAG, arg(t, 1) & 1);
  std::vector<uint32_t> w = loadState(s);
  put(o, t, w.data(), w.size());
  defaultState(o, t);
  while (w.size() & 7) w.push_back(FILLER);
  for (size_t k = 0; k < w.size(); k++) o.w32(s + STATE_LIST + 4 * uint32_t(k), w[k]);
  o.w32(s + STATE_LIST_SIZE, 4 * uint32_t(w.size()));
}
void setState(System& o, Thread& t) {
  const uint32_t s = arg(t, 0);
  if (!s) return put(o, t, {header(CONTEXT_CONTROL, 2), KEEPING_OFF, KEEPING_OFF});
  const std::vector<uint32_t> w = loadState(s);
  put(o, t, w.data(), w.size());
}
void stateList(System& o, Thread& t) { o.w32(arg(t, 1), arg(t, 0) + STATE_LIST); o.w32(arg(t, 2), o.r32(arg(t, 0) + STATE_LIST_SIZE)); }

void helperSize(System& o, Thread& t) { if (arg(t, 1)) o.w32(arg(t, 1), 0x1000); if (arg(t, 2)) o.w32(arg(t, 2), 0x100); }  // memory that lets the console draw faster. We do not use it
void writeTime(System& o, Thread& t) { wr64(o.mem, arg(t, 0), o.now()); }
void writeNoTime(System& o, Thread& t) { wr64(o.mem, arg(t, 0), ~0ull); }  // "not finished yet": games then do not change how much they draw

}  // namespace

const System::Function GX2_FUNCTIONS[] = {
  {"GX2Init", init}, {"GX2Shutdown", [](System& o, Thread& t) { if (o.gx2) drawDone(o, t); }},
  {"GX2CalcTVSize", tvSize}, {"GX2CalcDRCSize", gamepadSize}, {"GX2SetTVBuffer", setTv}, {"GX2SetDRCBuffer", setGamepad},
  {"GX2SetTVEnable", nothing, true}, {"GX2SetDRCEnable", nothing, true}, {"GX2SetTVScale", nothing, true}, {"GX2SetDRCScale", nothing, true},
  {"GX2GetSystemTVScanMode", always<7>}, {"GX2GetSystemTVAspectRatio", always<1>}, {"GX2GetSystemDRCMode", always<1>},
  {"GX2SetSwapInterval", [](System& o, Thread& t) { if (ready(o)) o.gx2->swapInterval = std::min(arg(t, 0), 20u); }}, {"GX2GetSwapInterval", [](System& o, Thread& t) { if (ready(o)) answer(t, o.gx2->swapInterval); }},
  {"GX2GetSwapStatus", swapStatus}, {"GX2SwapScanBuffers", swap}, {"GX2WaitForVsync", waitForVsync}, {"GX2WaitForFlip", waitForFlip},
  {"GX2CopyColorBufferToScanBuffer", showColor}, {"GX2Flush", flushCall}, {"GX2DrawDone", drawDone}, {"GX2Invalidate", invalidate},
  {"GX2CalcSurfaceSizeAndAlignment", surfaceSize}, {"GX2InitColorBufferRegs", colorRegisters}, {"GX2InitDepthBufferRegs", depthRegisters}, {"GX2SetColorBuffer", setColor}, {"GX2SetDepthBuffer", setDepth},
  {"GX2ClearColor", clearColor}, {"GX2ClearDepthStencilEx", clearDepth}, {"GX2ClearBuffersEx", clearBoth}, {"GX2SetClearDepthStencil", setClearDepthStencil},
  {"GX2SetDefaultState", defaultState}, {"GX2SetShaderModeEx", [](System& o, Thread& t) { shaderMode(o, t, arg(t, 0)); }},
  {"GX2SetAlphaTest", alphaTest}, {"GX2SetColorControl", [](System& o, Thread& t) { colorControl(o, t, arg(t, 0), arg(t, 1), arg(t, 2), arg(t, 3)); }},
  {"GX2SetBlendControl", blend}, {"GX2SetBlendConstantColor", blendColor}, {"GX2SetPolygonControl", polygon}, {"GX2SetCullOnlyControl", cull}, {"GX2SetPolygonOffset", polygonOffset},
  {"GX2SetRasterizerClipControl", [](System& o, Thread& t) { clipControl(o, t, arg(t, 0), arg(t, 1), false); }}, {"GX2SetRasterizerClipControlHalfZ", [](System& o, Thread& t) { clipControl(o, t, arg(t, 0), arg(t, 1), arg(t, 2)); }},
  {"GX2SetViewport", viewport}, {"GX2SetScissor", scissor}, {"GX2SetDepthOnlyControl", depthOnly}, {"GX2SetDepthStencilControl", depthStencil}, {"GX2SetStencilMask", stencilMask},
  {"GX2SetTargetChannelMasks", channels}, {"GX2SetPrimitiveRestartIndex", [](System& o, Thread& t) { set(o, t, VGT_MULTI_PRIM_IB_RESET_INDX, {arg(t, 0)}); }}, {"GX2SetPointSize", pointSize}, {"GX2SetPointLimits", pointLimits},
  {"GX2SetAlphaTestReg", [](System& o, Thread& t) { setFrom(o, t, SX_ALPHA_TEST_CONTROL, arg(t, 0), 1); setFrom(o, t, SX_ALPHA_REF, arg(t, 0) + 4, 1); }},
  {"GX2SetColorControlReg", fromStructure<CB_COLOR_CONTROL, 1>}, {"GX2SetPolygonControlReg", fromStructure<PA_SU_SC_MODE_CNTL, 1>},
  {"GX2SetPolygonOffsetReg", [](System& o, Thread& t) { setFrom(o, t, PA_SU_POLY_OFFSET_FRONT_SCALE, arg(t, 0), 4); setFrom(o, t, PA_SU_POLY_OFFSET_CLAMP, arg(t, 0) + 16, 1); }}, {"GX2SetDepthStencilControlReg", fromStructure<DB_DEPTH_CONTROL, 1>},
  {"GX2SetBlendConstantColorReg", fromStructure<CB_BLEND_RED, 4>}, {"GX2SetBlendControlReg", [](System& o, Thread& t) { setFrom(o, t, CB_BLEND0_CONTROL + (o.r32(arg(t, 0)) & 7), arg(t, 0) + 4, 1); }},
  {"GX2CalcFetchShaderSizeEx", fetchSize}, {"GX2InitFetchShaderEx", makeFetch}, {"GX2SetFetchShader", setFetch}, {"GX2SetVertexShader", setVertex}, {"GX2SetPixelShader", setPixel},
  {"GX2SetVertexUniformReg", uniformRegisters<VERTEX_CONSTANTS_START>}, {"GX2SetPixelUniformReg", uniformRegisters<PIXEL_CONSTANTS_START>},
  {"GX2GetSurfaceMipPitch", levelPitch}, {"GX2GetSurfaceMipSliceSize", levelLayerSize}, {"GX2GetSurfaceFormatBits", formatBits}, {"GX2SurfaceIsCompressed", formatPacked},
  {"GX2GetSurfaceSwizzle", getSwizzle}, {"GX2GetSurfaceSwizzleOffset", getSwizzleOffset}, {"GX2SetSurfaceSwizzle", setSwizzle},
  {"GX2InitTextureRegs", textureRegisters}, {"GX2SetPixelTexture", setTexture<PIXEL_TEXTURES>}, {"GX2SetVertexTexture", setTexture<VERTEX_TEXTURES>},
  {"GX2InitSampler", samplerStart}, {"GX2InitSamplerXYFilter", samplerMix}, {"GX2InitSamplerZMFilter", samplerDepthMix}, {"GX2InitSamplerLOD", samplerSizes}, {"GX2InitSamplerClamping", samplerOutside},
  {"GX2InitSamplerBorderType", samplerBorder}, {"GX2InitSamplerDepthCompare", samplerCompare}, {"GX2SetPixelSampler", setSampler<PIXEL_SAMPLERS>}, {"GX2SetVertexSampler", setSampler<VERTEX_SAMPLERS>},
  {"GX2SetPixelSamplerBorderColor", setBorder<PIXEL_BORDER_COLORS>}, {"GX2SetVertexSamplerBorderColor", setBorder<VERTEX_BORDER_COLORS>},
  {"GX2SetVertexUniformBlock", uniformBlock<VERTEX_BLOCKS>}, {"GX2SetPixelUniformBlock", uniformBlock<PIXEL_BLOCKS>},
  {"GX2SetAttribBuffer", vertexBuffer}, {"GX2DrawEx", drawPlain}, {"GX2DrawIndexedEx", drawIndexed},
  {"GX2BeginDisplayListEx", beginList}, {"GX2EndDisplayList", endList}, {"GX2CallDisplayList", callList}, {"GX2DirectCallDisplayList", directList}, {"GX2GetCurrentDisplayList", currentList},
  {"GX2SetupContextStateEx", setupState}, {"GX2SetContextState", setState}, {"GX2GetContextStateDisplayList", stateList},
  {"GX2CopySurface", copyCall}, {"GX2ConvertDepthBufferToTextureSurface", depthToTexture}, {"GX2ResolveAAColorBuffer", resolve, true}, {"GX2ExpandDepthBuffer", nothing}, {"GX2ExpandAAColorBuffer", nothing}, {"GX2InitDepthBufferHiZEnable", nothing}, {"GX2CalcDepthBufferHiZInfo", helperSize}, {"GX2CalcColorBufferAuxInfo", helperSize},
  {"GX2SampleTopGPUCycle", writeTime}, {"GX2SampleBottomGPUCycle", writeNoTime, true}, {"GX2GPUTimeToCPUTime", [](System&, Thread& t) { answer64(t, 0); }, true}, {"GX2TempGetGPUVersion", always<2>},
  {"GX2SetLineWidth", [](System& o, Thread& t) { set(o, t, PA_SU_LINE_CNTL, {eighths(real(t, 0))}); }}, {"GX2SetAlphaToMask", [](System& o, Thread& t) { set(o, t, DB_ALPHA_TO_MASK, {arg(t, 0) & 1}); }},  // the second only matters for smoothed edges
  {"GX2SetGeometryShader", setGeometry}, {"GX2SetGeometryTexture", setTexture<GEOMETRY_TEXTURES>}, {"GX2SetGeometrySampler", setSampler<GEOMETRY_SAMPLERS>}, {"GX2SetGeometrySamplerBorderColor", setBorder<GEOMETRY_BORDER_COLORS>}, {"GX2SetGeometryUniformBlock", uniformBlock<GEOMETRY_BLOCKS>},
  {"GX2CalcGeometryShaderInputRingBufferSize", ringSize}, {"GX2CalcGeometryShaderOutputRingBufferSize", ringSize}, {"GX2SetGeometryShaderInputRingBuffer", ring<SQ_ESGS_RING_BASE>}, {"GX2SetGeometryShaderOutputRingBuffer", ring<SQ_GSVS_RING_BASE>},
  {"GX2GetGeometryShaderGPRs", shaderNeeds<0>}, {"GX2GetGeometryShaderStackEntries", shaderNeeds<8>}, {"GX2GetPixelShaderGPRs", shaderNeeds<0>}, {"GX2GetPixelShaderStackEntries", shaderNeeds<8>}, {"GX2GetVertexShaderGPRs", shaderNeeds<0>}, {"GX2GetVertexShaderStackEntries", shaderNeeds<8>},
  {"GX2SetComputeShader", setCompute}, {"GX2SetStreamOutEnable", [](System& o, Thread& t) { set(o, t, VGT_STRMOUT_EN, {arg(t, 0) & 1}); }}, {"GX2SetStreamOutBuffer", streamBuffer}, {"GX2SetStreamOutContext", streamFrom}, {"GX2SaveStreamOutContext", streamSave},
  // Tessellation cuts triangles into smaller ones. Draws that use it have their own primitive types, and those are refused.
  {"GX2SetTessellation", [](System& o, Thread& t) { set(o, t, VGT_HOS_CNTL, {arg(t, 0) & 3}); }}, {"GX2SetMaxTessellationLevel", [](System& o, Thread& t) { set(o, t, VGT_HOS_MAX_TESS_LEVEL, {bits(real(t, 0))}); }}, {"GX2SetMinTessellationLevel", [](System& o, Thread& t) { set(o, t, VGT_HOS_MIN_TESS_LEVEL, {bits(real(t, 0))}); }},
  {"GX2SetEventCallback", onEvent}, {"GX2SubmitUserTimeStamp", userTime},
  {"GX2QueryBegin", [](System& o, Thread& t) { countPoints(o, t, true); }}, {"GX2QueryEnd", [](System& o, Thread& t) { countPoints(o, t, false); }}, {"GX2QueryGetOcclusionResult", countedPoints, false, true},
  {"GX2RSetAllocator", [](System& o, Thread& t) { o.graphicsMemory = {arg(t, 0), arg(t, 1)}; }}, {"GX2RGetDebugOptions", always<0>},
  {"GX2RCreateSurface", makeSurface}, {"GX2RCreateSurfaceUserMemory", makeSurfaceHere}, {"GX2RDestroySurfaceEx", dropMemory<USE, IMAGE>}, {"GX2RSurfaceExists", [](System& o, Thread& t) { const uint32_t s = arg(t, 0); answer(t, s && o.r32(s + IMAGE) && o.r32(s + USE) & 0x7800 ? 1 : 0); }},
  {"GX2RLockSurfaceEx", lockSurface}, {"GX2RUnlockSurfaceEx", unlockSurface}, {"GX2RInvalidateSurface", surfaceChanged},
  {"GX2RGetBufferAllocationSize", [](System& o, Thread& t) { answer(t, (bufferSize(o, arg(t, 0)) + 0x3F) & ~0x3Fu); }}, {"GX2RGetBufferAlignment", [](System&, Thread& t) { answer(t, bufferAlign(arg(t, 0))); }},
  {"GX2RCreateBuffer", makeBuffer}, {"GX2RCreateBufferUserMemory", makeBufferHere}, {"GX2RDestroyBufferEx", dropMemory<0, BUFFER_AT>}, {"GX2RBufferExists", [](System& o, Thread& t) { answer(t, arg(t, 0) && o.r32(arg(t, 0) + BUFFER_AT) ? 1 : 0); }},
  {"GX2RLockBufferEx", lockBuffer}, {"GX2RUnlockBufferEx", unlockBuffer}, {"GX2RInvalidateBuffer", bufferChanged}, {"GX2RSetBufferName", nothing},
  {"GX2RSetAttributeBuffer", attributeBuffer}, {"GX2RSetVertexUniformBlock", bufferAsBlock<VERTEX_BLOCKS>}, {"GX2RSetPixelUniformBlock", bufferAsBlock<PIXEL_BLOCKS>}, {"GX2RDrawIndexed", drawFromBuffer},
  {"GX2InitSamplerFilterAdjust", samplerWork}, {"GX2SetSpecialState", specialState}, {"GX2GetGPUTimeout", always<1000>},
  {"GX2SetClearDepth", [](System& o, Thread& t) { o.w32(arg(t, 0) + DEPTH_CLEAR, bits(real(t, 0))); set(o, t, DB_STENCIL_CLEAR + 1, {bits(real(t, 0))}); }},
  {"GX2SetClearStencil", [](System& o, Thread& t) { o.w32(arg(t, 0) + STENCIL_CLEAR, arg(t, 1) & 0xFF); set(o, t, DB_STENCIL_CLEAR, {arg(t, 1) & 0xFF}); }},
  {"GX2AllocateTilingApertureEx", plainBegin}, {"GX2FreeTilingAperture", plainEnd},
  {"GX2SetTVGamma", nothing, true}, {"GX2SetDRCGamma", nothing, true}, {"GX2SetAAMode", nothing, true}, {"GX2SetMiscParam", always<0>, true}, {"GX2SetHiStencilInfo", nothing},
  {"GX2DebugTagUserString", nothing}, {"GX2DebugTagUserStringVA", nothing}, {"GX2DebugCaptureStart", nothing}, {"GX2DebugCaptureEnd", nothing}, {"GX2TempDumpResources", nothing}, {"GX2TempGetResourceCount", always<0>},
  {"GX2GetDisplayListWriteStatus", [](System& o, Thread& t) { if (ready(o)) answer(t, o.gx2->display[t.core].at ? 1 : 0); }},
  {nullptr, nullptr}};

// Games say this thousands of times for one picture, so it works without the lock of the system functions. tellTouched, which has that lock, passes everything on
// before the next command for the graphics chip. So it takes its turn between the drawings, also if another core draws.
void System::touched(uint32_t address, uint64_t bytes) {
  if (!gx2 || !bytes) return;
  const uint32_t size = uint32_t(std::min<uint64_t>(bytes, 0xFFFFFFFF));
  std::lock_guard hold(touchLock_);
  if (!touches_.empty()) if (auto& [at, had] = touches_.back(); address >= at && address - at <= had && uint64_t(address - at) + size <= 0xFFFFFFFF) { had = std::max(had, address - at + size); return; }  // goes on where the last one ended
  touches_.push_back({address, size});
  touchCount_.store(touches_.size(), std::memory_order_release);
}
void System::tellTouched() {
  if (!gx2 || !touchCount_.load(std::memory_order_acquire)) return;
  std::lock_guard hold(touchLock_);
  for (const auto& [address, size] : touches_) gx2->list.insert(gx2->list.end(), {header(OUR_TOUCH, 2), address, size});
  touches_.clear();
  touchCount_.store(0, std::memory_order_relaxed);
}
const System::Function GRAPHICS_HELPERS[] = {{"rocsuSurfaceMemory", surfaceMemory}, {"rocsuBufferMemory", bufferMemory}, {nullptr, nullptr}};

uint64_t System::graphicsTime() const {
  if (!gx2) return 0;
  const Graphics& g = *gx2;
  uint64_t next = 0;
  auto sooner = [&](uint64_t at) { if (!next || at < next) next = at; };
  if (g.events[2].function) sooner(g.nextBeat);
  if (g.events[3].function && !g.pending.empty()) sooner(std::max(g.pending.front().at, now() + SOON));
  if (g.expects) sooner(now() + SOON);
  return next;
}
void System::graphicsNews(bool all) {
  if (!gx2) return;
  Graphics& g = *gx2;
  if (touchCount_.load(std::memory_order_relaxed) > 1 << 14) flush(*this);  // a program that loads for a long time without drawing
  auto tell = [&](uint32_t what) { if (g.events[what].function) callLater(g.events[what].function, {what, g.events[what].with, 0, 0}); };
  if (g.expects || g.events[0].function || g.events[1].function) {  // a display list may ask, too
    const bool done = g.done(g.submitted()) && g.list.empty();  // before we look
    for (uint32_t k = 0; k < 2; k++) for (const uint32_t n = k ? g.gpu.bottoms : g.gpu.tops; g.told[k] != n; g.told[k]++) tell(k);
    if (done) g.expects = false;
  }
  if (g.events[2].function && now() >= g.nextBeat) { g.nextBeat = vsyncAfter(*this, now()); tell(2); }
  if (g.events[3].function) { countFlips(*this); for (; g.toldFlips != g.flips; g.toldFlips++) tell(3); }
  if (all) gx2->waitForAll();
  if (gx2->failed()) fail(gx2->error());
}

}  // namespace rocsu
