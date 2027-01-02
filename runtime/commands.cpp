// The output goes into logs that people share: no game code or data here, only counts, names and addresses.
//   rocsu-cli info  game.rpx              what is inside
//   rocsu-cli build game.rpx out.rocsu    translate and save. With "progress" at the end: also says how far it is
//   rocsu-cli check game.rpx in.rocsu     does this saved build fit? (says nothing if so)
//   rocsu-cli play  game.rpx in.rocsu     run a saved build (ARM64 only)
//   rocsu-cli open  game.wua folder        take the program, its name and its pictures out of an archive
//   rocsu-cli ready in.rocsu              a quick look: is this build whole, and from this version?
//   rocsu-cli report game.rpx            "Check game": what does it need that we do not have yet?
//   rocsu-cli slow  game.rpx              run with the interpreter only
// play and slow take: files=<game folder or .wua>  save=<folder>  messages (show the program's own messages; not for logs)
//                      until=<library.function> (success is reaching that call)  limit=<seconds> (for until)  list (say which functions were called)
//                      type=<text> (for tests: what the user types when the program asks for a text)
//                      hands=<file> (for tests: what the user presses; ffffffff: pause the program, fffffffe: go on, fffffffd: touch at x y, and 1 or 0 for down or up, fffffffc: blow, 1 or 0, fffffffb to fffffff9: a sensor, see Pad::Sense)
//                      disturb=<number> (for tests: pause, change the window and how the picture fills it, again and again)
//                      shuffle=<number> (for tests: threads take turns in another order)
//                      skip (what we cannot draw yet is left out and listed, instead of ending the run. For games)
//                      graphics=vulkan | checked (Vulkan's own checker looks at every call; any complaint is an error) | record:<file> (only write down what is drawn) | none (to measure only the reading of the drawings)
//                      late=<milliseconds> (for tests: the graphics need this much longer for every list of commands)
//                      at-once (the three cores run at the same time, not in turns. Not with shuffle=)
//                      driver=<file> (only in the app: a graphics driver of the user's)
//                      first (with shaders=: prepares what the last runs needed before the program starts, not beside it)
//                      shaders=<file> (keeps the graphics driver's work for the next run)
//                      sound=<file> (for tests: save what the speaker would get; not for games)
//                      compare=<number>:<picture.ppm> (that finished picture must look like this one)  picture=<number>:<file.ppm> (save it; not for games)
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include "../core/loader/rpx.h"
#include "../core/loader/report.h"
#include "slow.h"
#include "../core/loader/wua.h"
#include "../core/os/gx2.h"
#include "../core/os/sound.h"
#include "../core/os/speaker.h"
#include "../core/os/system.h"
#include "../core/ppc/interpreter.h"
#include "../core/translator/run.h"
#include "../core/translator/sha256.h"
#include "commands.h"
#include "../core/timing.h"
#include "gfx/vulkan.h"

namespace rocsu {

static bool readFile(const char* path, std::vector<uint8_t>& out) {
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  uint8_t buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f))) out.insert(out.end(), buf, buf + n);
  bool ok = !ferror(f);
  fclose(f);
  return ok;
}
static bool writeFile(const std::string& path, const std::vector<uint8_t>& in) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(in.data(), 1, in.size(), f) == in.size();
  return !fclose(f) && ok;
}
static int fail(const std::string& why) { fprintf(stderr, "ERROR: %s\n", why.c_str()); return 1; }

// Is the TV's picture the one we expect? 2 of 255 steps are allowed: chips round colors in slightly different ways.
static std::string compare(const std::vector<uint8_t>& got, uint32_t w, uint32_t h, const std::string& path, uint32_t number) {
  std::vector<uint8_t> want;
  const std::string head = "P6\n" + std::to_string(w) + " " + std::to_string(h) + "\n255\n";
  if (!readFile(path.c_str(), want)) return "cannot read the picture to compare with";
  if (want.size() != head.size() + size_t(3) * w * h || memcmp(want.data(), head.data(), head.size())) return "the picture has the wrong size: " + std::to_string(w) + "x" + std::to_string(h);
  int most = 0;
  uint32_t wrong = 0, x = 0, y = 0;
  for (size_t k = 0; k < size_t(w) * h; k++) {
    int here = 0;
    for (int c = 0; c < 3; c++) here = std::max(here, abs(int(got[4 * k + c]) - int(want[head.size() + 3 * k + c])));
    if (here > 2 && !wrong++) x = uint32_t(k % w), y = uint32_t(k / w);
    most = std::max(most, here);
  }
  if (wrong) return "picture " + std::to_string(number) + " is wrong: " + std::to_string(wrong) + " of " + std::to_string(w * h) + " points, the first at " + std::to_string(x) + "," + std::to_string(y) + ", largest difference " + std::to_string(most) + " of 255";
  printf("picture %u is right: %ux%u points, largest difference %d of 255\n", number, w, h, most);
  return "";
}

__attribute__((format(printf, 2, 3))) static void say(std::string& to, const char* format, ...) {
  va_list a, b;
  va_start(a, format); va_copy(b, a);
  std::string s(size_t(std::max(0, vsnprintf(nullptr, 0, format, a))) + 1, 0);
  vsnprintf(s.data(), s.size(), format, b);
  va_end(a); va_end(b);
  s.pop_back();
  to += s;
}
int command(int argc, char** argv, const Host& host) {
  if (argc < 3) return fail("usage: rocsu-cli open|ready|report|info|build|check|play|slow game.rpx [file]");
  const std::string what = argv[1];
  if (what == "open") {
    if (argc < 4) return fail("where should the program go?");
    WuaGame g;
    if (std::string e = readWuaGame(argv[2], g); !e.empty()) return fail(e);
    const std::string to = argv[3];
    mkdir(to.c_str(), 0700), mkdir((to + "/code").c_str(), 0700), mkdir((to + "/meta").c_str(), 0700);
    if (!writeFile(to + "/code/program.rpx", g.program) || !writeFile(to + "/meta/meta.xml", g.meta) || !writeFile(to + "/meta/iconTex.tga", g.icon) || !writeFile(to + "/meta/bootTvTex.tga", g.banner)) return fail("cannot write the program. Is the storage full?");
    printf("archive: %s, %s%s\n", g.folder.c_str(), g.programName.c_str(), g.isUpdate ? " (from the update)" : "");
    return 0;
  }
  if (what == "ready") {
    uint8_t head[SAVE_HEAD];
    FILE* f = fopen(argv[2], "rb");
    if (!f) return 1;
    const bool ok = fread(head, 1, sizeof head, f) == sizeof head && !fseeko(f, 0, SEEK_END) && looksReady(head, uint64_t(ftello(f)));
    fclose(f);
    return ok ? 0 : 1;
  }
  std::vector<uint8_t> file;
  if (!readFile(argv[2], file)) return fail("cannot read the program file");
  Rpx rpx;
  if (std::string e = readRpx(file, rpx); !e.empty()) return fail(e);

  if (what == "info") {
    printf("entry %08X\n", rpx.entry);
    for (size_t i = 0; i < rpx.sections.size(); i++) {
      const Section& s = rpx.sections[i];
      uint8_t h[32]; char hex[65];
      sha256(s.data.data(), s.data.size(), h);
      for (int k = 0; k < 32; k++) snprintf(hex + 2 * k, 3, "%02x", h[k]);
      printf("section %zu %s type %08X addr %08X size %X sha256 %s\n", i, s.name.empty() ? "-" : s.name.c_str(), s.type, s.addr, s.size, hex);
    }
    for (const Import& i : rpx.imports) printf("import %s %s %s\n", i.isData ? "data" : "function", i.module.c_str(), i.name.c_str());
    for (const Export& x : rpx.exports) printf("export %s %08X\n", x.name.c_str(), x.addr);
    for (const Reloc& r : rpx.relocs) printf("reloc %08X type %u\n", r.offset, r.type);
    return 0;
  }

  uint8_t hash[32];
  sha256(file.data(), file.size(), hash);
  if (what == "check") {
    std::vector<uint8_t> saved;
    if (argc < 4 || !readFile(argv[3], saved)) return fail("no build yet");
    Translation t;
    if (std::string e = restore(saved, hash, t); !e.empty()) return fail(e);
    return 0;
  }

  uint8_t* mem = static_cast<uint8_t*>(mmap(nullptr, (1ull << 32) + 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
  if (mem == MAP_FAILED) return fail("cannot reserve 4 GB of addresses");
  if (std::string e = rpx.load(mem); !e.empty()) return fail(e);
  if (what == "report") {
    char hex[65];
    for (int k = 0; k < 32; k++) snprintf(hex + 2 * k, 3, "%02x", hash[k]);
    printf("%sProgram SHA-256: %s\n", inspect(rpx, mem, systemHas).text().c_str(), hex);
    return 0;
  }
  uint32_t lo = ~0u, hi = 0;
  for (const Section& s : rpx.sections)
    if (s.type == SHT_PROGBITS && (s.flags & SHF_EXEC) && s.size) lo = std::min(lo, s.addr & ~3u), hi = std::max(hi, s.addr + s.size);
  if (lo >= hi) return fail("the program has no code");

  if (what == "build") {
    if (argc < 4) return fail("where should the build go?");
    auto t0 = std::chrono::steady_clock::now();
    std::vector<uint32_t> entries;  // what the program's tables and pointers point to
    for (const Reloc& r : rpx.relocs) if (r.target - lo < hi - lo) entries.push_back(r.target);
    Translation t = translate(mem, lo, hi - lo, argc > 4 && std::string(argv[4]) == "progress" ? [](int p) { printf("progress %d\n", p); fflush(stdout); } : std::function<void(int)>(), REACH, entries);
    if (!t.error.empty()) return fail(t.error);
    std::vector<uint8_t> out = save(t, hash);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    // Under another name first, so a cancelled or failed build never looks finished.
    const std::string part = std::string(argv[3]) + ".part";
    FILE* f = fopen(part.c_str(), "wb");
    if (!f) return fail("cannot write the build");
    bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    ok = !fclose(f) && ok;
    if (!ok || rename(part.c_str(), argv[3])) { remove(part.c_str()); return fail("cannot write the build. Is the storage full?"); }
    printf("instructions: %u, translated: %u\n", t.textSize / 4, t.native);
    for (auto& [n, c] : t.viaHelper) printf("  uses the interpreter: %s x%u\n", n.c_str(), c);
    uint64_t unknown = 0;
    for (auto& [w, c] : t.unknown) unknown += c;
    if (unknown) printf("  not instructions we know: %llu (often data between functions)\n", (unsigned long long)unknown);
    printf("PowerPC %u bytes -> ARM64 %zu bytes in %.1f ms\n", t.textSize, t.code.size(), ms);
    return 0;
  }

  Program program;
  const bool fast = what == "play";
  std::string game, saves, until;
  bool messages = false, list = false, skip = false, background = false, first = false, atOnce = false, smooth = false, second = false;
  uint32_t slowly = 0;
  bool fewMixes = false;
  uint32_t limit = 60;
  uint32_t shuffle = 0, disturb = 0, late = 0, compareAt = 0, pictureAt = 0;
  std::string shaders, graphics, compareWith, pictureTo, hands, soundTo, driver, typed;
  auto numbered = [](const std::string& a, uint32_t& n, std::string& path) { char* end; n = uint32_t(strtoul(a.c_str(), &end, 10)); if (!n || *end != ':') return false; path = end + 1; return true; };
  for (int k = fast ? 4 : 3; k < argc; k++) {
    const std::string a = argv[k];
    if (a.rfind("files=", 0) == 0) game = a.substr(6);
    else if (a.rfind("save=", 0) == 0) saves = a.substr(5);
    else if (a.rfind("hands=", 0) == 0) hands = a.substr(6);
    else if (a.rfind("type=", 0) == 0) typed = a.substr(5);
    else if (a.rfind("shaders=", 0) == 0) shaders = a.substr(8);
    else if (a.rfind("sound=", 0) == 0) soundTo = a.substr(6);
    else if (a.rfind("disturb=", 0) == 0) disturb = uint32_t(strtoul(a.c_str() + 8, nullptr, 10));
    else if (a.rfind("late=", 0) == 0) late = uint32_t(strtoul(a.c_str() + 5, nullptr, 10));
    else if (a == "messages") messages = true;
    else if (a == "list") list = true;
    else if (a == "skip") skip = true;
    else if (a == "first") first = true;
    else if (a == "at-once") atOnce = true;
    else if (a.rfind("driver=", 0) == 0 && host.openDriver) driver = a.substr(7);
    else if (a == "background") background = true;
    else if (a == "smooth") smooth = true;
    else if (a == "second") second = true;
    else if (a == "few-mixes") fewMixes = true;
    else if (a.rfind("slowly=", 0) == 0) slowly = uint32_t(strtoul(a.c_str() + 7, nullptr, 10));
    else if (a.rfind("until=", 0) == 0) until = a.substr(6);
    else if (a.rfind("limit=", 0) == 0) limit = uint32_t(strtoul(a.c_str() + 6, nullptr, 10));
    else if (a.rfind("shuffle=", 0) == 0) shuffle = uint32_t(strtoul(a.c_str() + 8, nullptr, 10));
    else if (a.rfind("graphics=", 0) == 0) graphics = a.substr(9);
    else if (a.rfind("compare=", 0) == 0 && numbered(a.substr(8), compareAt, compareWith)) continue;
    else if (a.rfind("picture=", 0) == 0 && numbered(a.substr(8), pictureAt, pictureTo)) continue;
    else return fail("unknown option");
  }
  std::atomic<uint64_t> missed{0};
  static std::atomic<uint64_t> slow; slow = 0;  // instructions that the interpreter did for translated code. Also read for the log
  if (fast) {
    std::vector<uint8_t> saved;
    if (argc < 4 || !readFile(argv[3], saved)) return fail("cannot read the build");
    Translation t;
    if (std::string e = restore(saved, hash, t); !e.empty()) return fail(e);
    if (std::string e = program.load(std::move(t)); !e.empty()) return fail(e);
  } else if (what != "slow") return fail("unknown command");
  Files files;
  if (!game.empty()) if (std::string e = openGameFiles(game, saves, files); !e.empty()) return fail(e);

  static std::atomic<Graphics*> drawing{nullptr};  // it lives until the end of the run
  static SlowPictures slowPictures;
  static std::function<std::string(bool)> whySlow;  // set before the program starts, and no picture is made before that
  drawing = nullptr;
  std::string notes;  // the file for translated shaders
  std::unique_ptr<gfx::Renderer> renderer;
  gfx::VulkanRenderer* vulkan = nullptr;
  uint32_t compared = 0;
  if (graphics == "vulkan" || graphics == "checked") {
    gfx::VulkanOptions o;
    o.validate = graphics == "checked";
    o.windowExtension = host.windowExtension;
    o.makeWindow = host.makeWindow;
    o.later = background || (host.windowExtension && host.started);
    o.slowly = slowly;
    o.fewMixes = fewMixes;
    o.keep = shaders.empty() && host.windowExtension && fast ? std::string(argv[3]) + ".gpu" : shaders;  // next to the build
    if (o.later && !o.keep.empty()) notes = o.keep + ".shaders";
    std::string e;
    if (!driver.empty() && !(o.library = host.openDriver(driver, e))) fprintf(stderr, "NOTE: your graphics driver cannot be used, so this is the device's own: %s\n", e.c_str());
    auto v = gfx::makeVulkan(o, e);
    if (!v && o.library) {
      fprintf(stderr, "NOTE: your graphics driver does not work here, so this is the device's own: %s\n", e.c_str());
      o.library = nullptr;
      v = gfx::makeVulkan(o, e);
    }
    if (!v) return fail(e);
    printf("graphics: %s\n", v->about().c_str());
    if (o.library) {  // Android goes back to the device's own driver without a word
      bool there = false;
      if (std::unique_ptr<FILE, int (*)(FILE*)> f(fopen("/proc/self/maps", "r"), fclose); f) for (char line[1024]; fgets(line, sizeof line, f.get());) there |= strstr(line, driver.c_str() + driver.rfind('/') + 1) != nullptr;
      if (there) printf("this is the graphics driver that you chose\n"); else fprintf(stderr, "NOTE: Android could not load your graphics driver, so this is the device's own\n");
    }
    fflush(stdout);
    v->afterSwap = [&](gfx::VulkanRenderer& r, uint32_t number) -> std::string {
      if (number != compareAt && number != pictureAt) return "";
      std::vector<uint8_t> rgba;
      uint32_t w, h;
      if (std::string e = r.read(rgba, w, h); !e.empty()) return e;
      if (number == pictureAt) {
        std::vector<uint8_t> out;
        const std::string head = "P6\n" + std::to_string(w) + " " + std::to_string(h) + "\n255\n";
        out.assign(head.begin(), head.end());
        for (size_t k = 0; k < rgba.size(); k += 4) out.insert(out.end(), &rgba[k], &rgba[k] + 3);
        if (!writeFile(pictureTo, out)) return "cannot save the picture";
      }
      if (number == compareAt) { compared++; return compare(rgba, w, h, compareWith, number); }
      return "";
    };
    vulkan = v.get();
    renderer = gfx::makeRelay(std::move(v));
    renderer->pictureDone = [vulkan, &host] {
      const Graphics* g = drawing;
      const auto& m = vulkan->made;
      slowPictures.done({g ? g->gpu.shadersMade.load() : 0, m.ways, m.textures, m.memory, m.missed}, whySlow);
      if (host.pictureDone) host.pictureDone();
    };
    if (smooth) vulkan->smooth(true);
    if (second && host.makeWindow) vulkan->newWindow(host.makeWindow, true);
    if (host.started) host.started(vulkan);
    if (first) {  // get everything ready that the last runs needed. A driver that hangs must not keep the user out for ever
      const auto began = std::chrono::steady_clock::now();
      const auto took = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count(); };
      while (vulkan->made.early < vulkan->made.remembered && took() < 120) std::this_thread::sleep_for(std::chrono::milliseconds(20));
      if (vulkan->made.remembered) fprintf(stderr, "prepared %u of %u ways of drawing before the start, in %.1f seconds\n", vulkan->made.early.load(), vulkan->made.remembered.load(), took());
      vulkan->started = true;
    }
  } else if (graphics.rfind("record:", 0) == 0) {
    std::shared_ptr<FILE> f(fopen(graphics.c_str() + 7, "w"), [](FILE* f) { if (f) fclose(f); });
    if (!f) return fail("cannot write down what is drawn");
    renderer = gfx::makeRelay(gfx::makeRecorder([f](const std::string& s) { fprintf(f.get(), "%s\n", s.c_str()); }));
  } else if (graphics == "none") renderer = gfx::makeRelay(gfx::makeNothing());
  else if (!graphics.empty()) return fail("unknown option");
  if ((compareAt || pictureAt) && !vulkan) return fail("comparing needs graphics=vulkan");

  auto system = [](uint32_t pc) { return pc >= IMPORT_BASE && pc < IMPORT_END; };
  // A loop that waits for another thread never calls the system, so a turn also ends after this many jumps back. A few hundredths of a
  // millisecond: long next to the work of changing turns, and short for the thread that something waits for.
  constexpr uint32_t TURN = 10000;
  System console(rpx, mem, {});
  whySlow = [&console](bool slow) { return console.longestIn(slow); };
  console.setRunner([&](State& s) {
    if (!fast) {
      HostRounding hr(s);
      uint32_t left = shuffle ? 1 + console.chance(200) : 10 * TURN;  // shuffled: the others may run after any instruction
      while (!system(s.pc)) if (!left--) return Stop::Limit; else if (Stop r = step(s, rd32(mem, s.pc)); r != Stop::None) return r;
      return Stop::None;
    }
    s.turnLength = shuffle ? 2 + console.chance(100) : TURN;  // going in counts as the first jump, so 1 would never get anywhere
    program.attach(s);
    const uint32_t before = s.pc;
    const uint64_t count = s.slowCount;
    Stop r = program.run(s);
    slow += s.slowCount - count;
    if (r == Stop::Jump && s.pc == before) {  // no translated code there: interpreter, and say so
      missed++;
      r = interpret(s, 0xFFFFFFF0, 1);
      if (r == Stop::Limit) r = Stop::None;
    }
    return r;
  });
  Keyboard typist;
  console.keyboard = host.keyboard;
  if (!typed.empty()) {  // for tests: a user who always types the same
    console.keyboard = &typist;
    std::thread([&typist, typed] { for (uint64_t seen = 0;;) { const Keyboard::Ask a = typist.next(seen); typist.answer(a.number, std::u16string(typed.begin(), typed.end()), true); } }).detach();
  }
  Pad scripted;
  console.pad = host.pad;
  if (!hands.empty()) {  // for tests: each line says after how many more milliseconds, which buttons, and where the sticks are
    std::shared_ptr<FILE> f(fopen(hands.c_str(), "r"), [](FILE* f) { if (f) fclose(f); });
    if (!f) return fail("cannot read what the hands do");
    console.pad = &scripted;
    std::thread([f, &scripted, &console] {
      unsigned after, buttons; float x, y, z, w;
      while (fscanf(f.get(), "%u %x %f %f %f %f", &after, &buttons, &x, &y, &z, &w) == 6) { std::this_thread::sleep_for(std::chrono::milliseconds(after)); scripted.move({x, y}, {z, w}); if (buttons >= 0xFFFFFFFE) console.pause(buttons & 1); else if (buttons == 0xFFFFFFFD) scripted.touch(x, y, z > 0); else if (buttons == 0xFFFFFFFC) scripted.blow(x > 0); else if (buttons >= 0xFFFFFFF9) { const float v[] = {x, y, z, w}; scripted.feel(Pad::Sense(0xFFFFFFFB - buttons), v, buttons == 0xFFFFFFF9 ? 0 : int(w), console.now()); } else scripted.press(buttons); }
    }).detach();
  }
  struct Shakes { Pad& pad; std::thread thread; ~Shakes() { pad.noMoreShaking(); if (thread.joinable()) thread.join(); } } shakes{scripted, {}};
  if (!hands.empty()) shakes.thread = std::thread([&scripted] {
    for (;;) { const Pad::Shake s = scripted.nextShake(); if (s.milliseconds < 0) break; fprintf(stderr, "shakes for %d ms, strength %d\n", s.milliseconds, s.strength); }
  });
  if (!soundTo.empty()) {  // for tests: left and right, 16 bits each, 48000 times in a second
    std::shared_ptr<FILE> f(fopen(soundTo.c_str(), "wb"), [](FILE* f) { if (f) fclose(f); });
    if (!f) return fail("cannot save the sound");
    console.speaker = [f](const int16_t* two, uint32_t count) { fwrite(two, 4, count, f.get()); fflush(f.get()); };
  } else if (host.speaker) console.speaker = [&host](const int16_t* two, uint32_t count) { host.speaker->put(two, count); };
  console.files = &files;
  console.renderer = renderer.get();
  console.shuffle(shuffle);
  console.atOnce = atOnce;
  console.showMessages(messages);
  if (!until.empty()) console.until(until, limit);
  console.skipDraws = skip;
  console.doubts = graphics == "checked";
  console.firstSkip = [](const std::string& what) { fprintf(stderr, what.rfind(gfx::ROUGHER, 0) == 0 || what.rfind(gfx::REMARK, 0) == 0 ? "NOTE: %s\n" : "LEFT OUT: %s\n", what.c_str()); };
  static std::mutex reporting;
  if (host.speaker) console.firstStub = [](const char* name) { fprintf(stderr, "NOTE: does less than on a console: %s\n", name); };  // in the app, nobody sees the end of the run
  console.graphicsStarted = [late, notes](Graphics& g) { g.late = late; if (!notes.empty()) g.gpu.remember(notes); drawing = &g; };
  const auto report = [&console, vulkan, &host](bool all) {
    std::lock_guard hold(reporting);
    // In the app, the user shares this text, and long ones get cut off on the way. So there it is one line now and then, and at the end everything about the slowest part.
    std::string text;
    double took = 0;
    uint32_t counted = 0;
    std::string line;
    Graphics* g = drawing;
    say(text, "after %.0f seconds: %llu calls to the system", console.seconds(), (unsigned long long)console.calls());
    if (g) say(text, ", %u pictures, %llu draws, %llu left out", vulkan ? vulkan->swaps() : 0, (unsigned long long)g->gpu.draws, (unsigned long long)g->gpu.leftOut);
    say(text, "\n");
    // Where the time went since the last report.
    static uint64_t spentBefore[Timing::LANES][int(Work::Count)], lookedBefore, againBefore, drawnBefore, everyBefore; static uint32_t picturesBefore, setsBefore, passesBefore; static uint64_t chipBefore; static uint64_t slowBefore;
    const uint32_t pictures = vulkan ? vulkan->swaps() : 0;
    if (g && pictures > picturesBefore) {
      const uint32_t n = pictures - picturesBefore;
      double sum[Timing::LANES] = {};
      std::string each[Timing::LANES];
      for (int lane = 0; lane < Timing::LANES; lane++) for (int k = 0; k < int(Work::Count); k++) {
        const uint64_t spent = Timing::spent[lane][k];
        const double ms = Timing::milliseconds(spent - spentBefore[lane][k]) / n;
        spentBefore[lane][k] = spent; sum[lane] += ms;
        if (ms < 0.05) continue;
        char b[96];
        snprintf(b, sizeof b, "%s%s %.1f", each[lane].empty() ? "" : ", ", WORK_NAMES[k], ms);
        each[lane] += b;
      }
      const uint64_t looked = g->gpu.looked, again = g->gpu.meshesUsedAgain, drawn = g->gpu.draws, every = g->gpu.everything;
      static uint64_t sentBefore, screenBefore;
      const uint64_t sent = vulkan->made.sent, screen = vulkan->made.screen;
      say(text, "  since then, one picture took %.1f ms. The game%s: %s. At the same time, reading its drawings: %s. At the same time, telling the graphics chip: %s. Memory looked at: %.1f MB. Meshes used again: %.0f of %.0f, all memory new %.1f times. The picture for the TV is %s, the TV gets %s colors\n", sum[0], console.atOnce ? " on core 1" : "", (each[0] + (console.atOnce ? ". On core 0: " + each[3] + ". On core 2: " + each[4] : "")).c_str(), each[1].c_str(), each[2].c_str(), double(looked - lookedBefore) / n / 1e6, double(again - againBefore) / n, double(drawn - drawnBefore) / n, double(every - everyBefore) / n, gfx::name(gfx::Pixels(g->gpu.shown.load())), g->gpu.tvSrgb ? "sRGB" : "plain");
      took = sum[0]; counted = n;
      { char b[200]; snprintf(b, sizeof b, ": %.0f pictures a second, %.1f ms each; %.0f draws, %u late pictures so far, new lists %.1f, passes %.1f, chip %.1f ms", 1000 / std::max(sum[0], 0.001), sum[0], double(drawn - drawnBefore) / n, console.gx2 ? console.gx2->lateFlips : 0, double(vulkan->made.sets - setsBefore) / n, double(vulkan->made.passes - passesBefore) / n, double(vulkan->made.chip - chipBefore) / 1000 / n); line = b; }
      say(text, "  for one picture: the graphics chip itself worked %.1f ms. %.1f lists of what shaders read made new, %.1f times other pictures to draw on. Pictures so far that came too late and were shown at once: %u. The interpreter helped with %.0f instructions. An idle chip got a part of the picture early %.1f times, waiting for the screen %.1f ms\n", double(vulkan->made.chip - chipBefore) / 1000 / n, double(vulkan->made.sets - setsBefore) / n, double(vulkan->made.passes - passesBefore) / n, console.gx2 ? console.gx2->lateFlips : 0, double(slow - slowBefore) / n, double(sent - sentBefore) / n, double(screen - screenBefore) / 1000 / n);
      sentBefore = sent; screenBefore = screen;
      slowBefore = slow;
      setsBefore = vulkan->made.sets; chipBefore = vulkan->made.chip; passesBefore = vulkan->made.passes;
      std::string threads;
      std::vector<std::pair<uint64_t, int>> busy;
      for (int k = 0; k < int(std::size(console.busy)); k++) if (const uint64_t t = console.busy[k].ticks.exchange(0)) busy.push_back({t, k});
      std::sort(busy.rbegin(), busy.rend());
      for (size_t k = 0; k < std::min<size_t>(6, busy.size()); k++) {
        char b[96];
        const System::Busy& t = console.busy[busy[k].second];
        snprintf(b, sizeof b, "%s%08X (core %d, priority %d) %.1f", k ? ", " : "", t.thread.load(), int(t.core.load()), t.priority.load(), Timing::milliseconds(busy[k].first) / n);
        threads += b;
      }
      say(text, "  the game's threads, ms for one picture: %s. Calls for one picture, a waiting one counts again and again: %s\n", threads.c_str(), console.mostCalled(n).c_str());
      std::string cores;
      for (int k = 0; k < 16; k++) if (std::unique_ptr<FILE, int (*)(FILE*)> f(fopen(("/sys/devices/system/cpu/cpu" + std::to_string(k) + "/cpufreq/scaling_cur_freq").c_str(), "r"), fclose); f) if (unsigned kHz; fscanf(f.get(), "%u", &kHz) == 1) cores += " " + std::to_string(kHz / 1000);
      // Android or the device's own settings may allow less than the cores can do: to save energy, or because it is hot.
      std::string most;
      for (int k = 0; k < 16; k++) if (std::unique_ptr<FILE, int (*)(FILE*)> f(fopen(("/sys/devices/system/cpu/cpu" + std::to_string(k) + "/cpufreq/scaling_max_freq").c_str(), "r"), fclose); f) if (unsigned kHz; fscanf(f.get(), "%u", &kHz) == 1) most += " " + std::to_string(kHz / 1000);
      if (!most.empty()) cores += ", allowed at the moment:" + most;
      say(text, "  this device: the game is on core %d%s, reading its drawings on %d, telling the chip on %d. Speed of the cores in MHz:%s\n", Timing::core[0].load(), console.atOnce ? (", " + std::to_string(Timing::core[3]) + " and " + std::to_string(Timing::core[4])).c_str() : "", Timing::core[1].load(), Timing::core[2].load(), cores.empty() ? " unknown" : cores.c_str());
      lookedBefore = looked; againBefore = again; drawnBefore = drawn; everyBefore = every; picturesBefore = pictures;
    }
    if (vulkan) {
      auto& m = vulkan->made;
      static uint32_t waysBefore, timeBefore;
      if (vulkan->shownSecond()) say(text, "  the GamePad's picture was on the other screen %u times, since the start\n", vulkan->shownSecond());
      if (m.between) say(text, "  smooth motion made %u pictures between the program's own, since the start\n", m.between.load());
      const uint32_t ways = m.ways, time = m.wayTime;
      say(text, "  %s\n  new ways of drawing since then: %u, prepared in %.0f ms, the slowest since the start in %.0f ms. Since the start: %u drawings missing for a moment, a picture waited %u times, asked for graphics memory %u times. Remembered from the last runs: %u shaders, %u ways of drawing, %u of them ready\n",
              slowPictures.report().c_str(), ways > waysBefore ? ways - waysBefore : 0, (time > timeBefore ? time - timeBefore : 0) / 1000.0, m.slowestWay / 1000.0, m.missed.load(), m.waited.load(), m.memory.load(), g ? g->gpu.shadersRemembered.load() : 0, m.remembered.load(), m.early.load());
      waysBefore = ways; timeBefore = time;
    }
    if (console.sound) {
      const auto percent = [&](int device) { return double(console.loudest[device].exchange(0)) / 327.68; };
      const double tv = percent(0), gamepad = percent(1);
      say(text, "  sound since then: the loudest for the TV was %.0f%%, for the GamePad %.0f%%", tv, gamepad);
      if (host.speaker) say(text, ". Holes so far, because sound came too late: %u, because Android came too late: %u", host.speaker->gaps.load(), host.speaker->missed.load());
      say(text, ". Pieces: %u late, %u left out, %u slides too far", console.latePieces.exchange(0), console.lostPieces.exchange(0), console.slidTooFar.exchange(0));
      System::SoundCounts& n = console.soundCounts;
      const auto of = [](std::atomic<uint32_t>& v) { return double(v.exchange(0)) / 327.68; };
      say(text, ". %u sounds started, at most %u at a time, %u waited, busy %u times. Loudest: sound data %.0f%%, with volume %.0f%%, mixed %.0f%%\n",
              n.started.exchange(0), n.playing.exchange(0), n.waiting.exchange(0), n.busy.exchange(0), of(n.data), of(n.voices), of(n.mixed));
      const uint32_t every = std::max(1u, n.voicePieces.exchange(0));
      const auto part = [&](std::atomic<uint32_t>& v) { return 100.0 * v.exchange(0) / every; };
      say(text, "  silent although something played: %.2f s, the longest %.2f s. Of what the voices played, %.0f%% was in a loop or stream, %.0f%% empty data, %.0f%% without volume, %.0f%% counted from a later block. Turned down because it was too loud: %.2f s. The game's volume for the TV: %.0f%%, for the GamePad: %.0f%%\n",
              n.silent.exchange(0) * 0.003, n.silentInARow.exchange(0) * 0.003, part(n.repeating), part(n.zeros), part(n.noVolume), part(n.below), n.limited.exchange(0) * 0.003, console.sound->deviceLevel[0] / 327.68, console.sound->deviceLevel[1] / 327.68);
    }
    if (!host.speaker) fputs(text.c_str(), stderr);
    else {
      static std::string worst; static double worstTook = 0;
      if (counted >= 60 && console.seconds() > 25 && took > worstTook) worstTook = took, worst = text;
      static uint32_t reports = 0;
      if (all || took > 18 || ++reports % 4 == 1) fprintf(stderr, "%s%s\n", text.substr(0, text.find(':')).c_str(), line.c_str());
      if (all) fprintf(stderr, "THE SLOWEST PART:\n%sTHE LAST PART:\n%s", worst.empty() ? "  (too short a run)\n" : worst.c_str(), text.c_str());
    }
    if (all && host.speaker) {
      fprintf(stderr, "The slowest system functions since the start: %s. %s\n", console.slowCalls().c_str(), console.errands().c_str());
      if (g) fprintf(stderr, "Textures that one of the last pictures read:%s\n", g->gpu.lastTextures().c_str());
    }
    if (all && g && g->gpu.leftOut) fprintf(stderr, "Not drawn, because RocsU cannot do it yet:%s\n", g->gpu.skipped().c_str());
  };
  if (host.controls) host.controls({[report] { report(true); }, [&console](bool on) {
    console.pause(on);
    static bool rests = false; static int times = 0;  // a picture that the user stops at: to find out which drawing some icon is
    if (Graphics* g = drawing; on && !rests && g && times++ < 20) fprintf(stderr, "stopped after %.0f seconds. Flat on the last picture (size/points/fingerprint of the texture):%s\n", console.seconds(), g->gpu.lastFlat().c_str());
    rests = on;
  }, [&console, vulkan]() -> Host::Numbers {
    Graphics* g = drawing;
    return {console.seconds(), vulkan ? vulkan->swaps() : 0, g ? uint64_t(g->gpu.draws) : 0, g ? uint64_t(g->gpu.leftOut) : 0, vulkan ? vulkan->made.between.load() : 0};
  }});
  if (vulkan) console.whileResting = [vulkan, &renderer] { std::string e = renderer->settle(); return e.empty() ? vulkan->again() : e; };
  static std::mutex windowing; static bool closed; closed = false;  // like in the app: nobody touches the window after the end
  if (disturb) std::thread([&console, vulkan, &host, second, seed = disturb]() mutable {  // for tests: a user who cannot sit still
    auto some = [&](uint32_t n) { seed = seed * 1103515245 + 12345; return (seed >> 16) % n; };
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(some(120)));
      const bool rest = some(3);
      if (rest) console.pause(true);
      const auto window = [&](const auto& change) { std::lock_guard hold(windowing); if (vulkan && !closed) change(); };
      if (some(2)) { window([&] { vulkan->loseWindow(); if (second) vulkan->loseWindow(true); }); std::this_thread::sleep_for(std::chrono::milliseconds(some(60))); window([&] { if (second) vulkan->newWindow(host.makeWindow, true); vulkan->newWindow(host.makeWindow); }); }
      window([&] { vulkan->look(gfx::VulkanRenderer::Shape(some(3)), some(2)); });
      std::this_thread::sleep_for(std::chrono::milliseconds(some(200)));
      if (rest) console.pause(false);
    }
  }).detach();
  std::thread([&console, &until, limit, &host, vulkan, skip, report] {  // a freeze must say something
    if (!until.empty()) {  // the console itself stops when the time is up, but not while the program never calls it
      std::this_thread::sleep_for(std::chrono::seconds(limit + 3));
      fflush(stdout);
      fprintf(stderr, "ERROR: %s was not reached in %u seconds. The program works, or waits, without calling the system.\n%s\n", until.c_str(), limit, console.trail().c_str());
      host.leave(1);
    }
    uint32_t pictures = 0, still = 0, told = 0;
    for (uint64_t last = 0, quiet = 0, time = 1;; time++) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
      if (console.paused()) { quiet = still = 0; continue; }
      uint32_t now = 0;
      {
        std::lock_guard hold(windowing);
        if (closed) return;
        if (vulkan && time % 3 == 0) { vulkan->save(); if (Graphics* g = drawing) g->gpu.save(); }
        if (vulkan) now = vulkan->swaps();
      }
      const uint64_t calls = console.calls();
      quiet = calls == last ? quiet + 1 : 0;
      last = calls;
      if (quiet == 10) { fprintf(stderr, "NOTE: 10 seconds without a call to the system. It is busy, or it waits for something that does not happen.\n"); console.tellThreads(); }
      if (!skip) continue;
      // A game that stands still, but whose threads still do something.
      still = now == pictures ? still + 1 : 0;
      pictures = now;
      if (still == 20 && told++ < 3) { fprintf(stderr, "NOTE: no new picture for 20 seconds.\n"); console.tellThreads(); }
      if (host.speaker ? time % 15 == 0 : time == 5 || time == 15 || time % 30 == 0) report(!host.speaker && time % 60 == 0);
    }
  }).detach();
  std::string error = console.play();
  if (console.gx2) if (std::string e = console.gx2->stop(); error.empty()) error = e;  // what it has not drawn yet
  if (host.controls) host.controls({});
  if (renderer && error.empty()) error = renderer->finish();
  if (renderer) if (std::string e = renderer->settle(); error.empty()) error = e;
  if (skip) report(true);  // now the last picture is finished, too
  if (graphics == "none" && console.gx2) {
    printf("reading %llu drawings took for 1000 of them, in ms:", (unsigned long long)console.gx2->gpu.draws.load());
    for (int k = 0; k < int(Work::Count); k++) if (const double ms = Timing::milliseconds(Timing::spent[1][k]) * 1000 / std::max<double>(1, double(console.gx2->gpu.draws)); ms >= 0.01 && Work(k) != Work::Idle) printf(" %s %.2f,", WORK_NAMES[k], ms);
    printf("\n");
  }
  if (vulkan) printf(host.windowExtension ? "pictures: %u, shown in the window: %u\n" : "pictures: %u\n", vulkan->swaps(), vulkan->shown());
  if (vulkan && (second || vulkan->shownSecond())) printf("shown in the GamePad's window: %u\n", vulkan->shownSecond());
  if (error.empty() && compareAt && !compared) error = "the program ended before picture " + std::to_string(compareAt);
  { std::lock_guard hold(windowing); closed = true; }
  if (vulkan) { vulkan->save(true); if (Graphics* g = drawing) g->gpu.save(); }
  if (vulkan && host.started) host.started(nullptr);
  renderer.reset();
  fflush(stdout);
  if (!messages && console.messageCount()) printf("messages from the program (hidden): %u\n", console.messageCount());
  if (!console.stubs().empty()) {
    fprintf(stderr, "stubs used, they do less than on a console:");
    for (const std::string& n : console.stubs()) fprintf(stderr, " %s", n.c_str());
    fprintf(stderr, "\n");
  }
  if (!console.lookedUp.empty()) {
    fprintf(stderr, "looked up while running, and missing:");
    for (const std::string& n : console.lookedUp) fprintf(stderr, " %s", n.c_str());
    fprintf(stderr, "\n");
  }
  if (list) {
    std::string missing;
    int n = 0;
    for (const Import& i : rpx.imports) if (!systemHas(i)) missing += " " + i.module + "." + i.name, n++;
    if (n) fprintf(stderr, "system functions and variables that this game uses and we do not have (%d):%s\n", n, missing.c_str());
    fprintf(stderr, "%s\n", console.used().c_str());
  }
  if (!error.empty()) { fail(error); fprintf(stderr, "%s\n", console.trail().c_str()); host.leave(1); }
  if (console.reached()) {
    fprintf(stderr, "REACHED %s after %.2f seconds and %llu calls to the system; rare cases sent to the interpreter: %llu; instructions outside the build: %llu\n", until.c_str(), console.seconds(),
            (unsigned long long)console.calls(), (unsigned long long)slow, (unsigned long long)missed.load());
    host.leave(0);
  }
  fprintf(stderr, "finished with %d; rare cases sent to the interpreter: %llu; instructions outside the build: %llu\n", console.exitCode(), (unsigned long long)slow, (unsigned long long)missed.load());
  host.leave(missed ? 3 : 0);  // at once: the watching thread still looks at our variables
  return 1;
}

}  // namespace rocsu
