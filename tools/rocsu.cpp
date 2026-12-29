// The command line. The Android app starts it too, in its own process, so a crash cannot close the app.
// Its output goes into logs that people share: no game code or data here, only counts, names and addresses.
//   rocsu-cli info  game.rpx              what is inside
//   rocsu-cli build game.rpx out.rocsu    translate and save. With "progress" at the end: also says how far it is
//   rocsu-cli check game.rpx in.rocsu     does this saved build fit? (says nothing if so)
//   rocsu-cli play  game.rpx in.rocsu     run a saved build (ARM64 only)
//   rocsu-cli open  game.wua folder        take the program, its name and its pictures out of an archive
//   rocsu-cli ready in.rocsu              a quick look: is this build whole, and from this version?
//   rocsu-cli slow  game.rpx              run with the interpreter only
#include <sys/mman.h>
#include <sys/stat.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include "../core/loader/rpx.h"
#include "../core/loader/wua.h"
#include "../core/ppc/interpreter.h"
#include "../core/translator/run.h"
#include "../core/translator/sha256.h"
using namespace rocsu;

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

constexpr uint32_t STACK_TOP = 0x30000000, FINISHED = 0xFFFFFFF0;  // where our test program "returns" to

// The system functions so far. Just enough for our own test program.
static std::string callSystem(const Import& im, State& s) {
  if (im.module == "coreinit" && im.name == "OSConsoleWrite") {
    fwrite(s.mem + s.gpr[3], 1, s.gpr[4], stdout);
    fflush(stdout);  // the app shows it live
    return "";
  }
  return "the program needs " + im.module + "." + im.name + ", which does not exist yet";
}

int main(int argc, char** argv) {
  if (argc < 3) return fail("usage: rocsu-cli open|ready|info|build|check|play|slow game.rpx [file]");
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
  uint32_t lo = ~0u, hi = 0;
  for (const Section& s : rpx.sections)
    if (s.type == SHT_PROGBITS && (s.flags & SHF_EXEC) && s.size) lo = std::min(lo, s.addr & ~3u), hi = std::max(hi, s.addr + s.size);
  if (lo >= hi) return fail("the program has no code");

  if (what == "build") {
    if (argc < 4) return fail("where should the build go?");
    auto t0 = std::chrono::steady_clock::now();
    Translation t = translate(mem, lo, hi - lo, argc > 4 && std::string(argv[4]) == "progress" ? [](int p) { printf("progress %d\n", p); fflush(stdout); } : std::function<void(int)>());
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

  State s{};
  s.mem = mem;
  s.pc = rpx.entry;
  s.gpr[1] = STACK_TOP - 64;
  s.lr = FINISHED;
  s.coreId = 1;
  Program program;
  const bool fast = what == "play";
  uint64_t missed = 0;
  if (fast) {
    std::vector<uint8_t> saved;
    if (argc < 4 || !readFile(argv[3], saved)) return fail("cannot read the build");
    Translation t;
    if (std::string e = restore(saved, hash, t); !e.empty()) return fail(e);
    if (std::string e = program.load(std::move(t)); !e.empty()) return fail(e);
    program.attach(s);
  } else if (what != "slow") return fail("unknown command");

  while (s.pc != FINISHED) {
    if (s.pc >= IMPORT_BASE && s.pc < IMPORT_END) {
      size_t n = (s.pc - IMPORT_BASE) / IMPORT_STEP;
      if (n >= rpx.imports.size()) return fail("jump to a system function that is not there");
      if (std::string e = callSystem(rpx.imports[n], s); !e.empty()) return fail(e);
      s.pc = s.lr;
      continue;
    }
    uint32_t before = s.pc;
    Stop r;
    if (fast) {
      r = program.run(s);
      if (r == Stop::Jump && s.pc == before) {  // no translated code there: interpreter, and say so
        missed++;
        r = interpret(s, FINISHED, 1);
        if (r == Stop::Limit) r = Stop::None;
      }
    } else {
      HostRounding hr(s);
      r = step(s, rd32(mem, s.pc));
    }
    if (r != Stop::None && r != Stop::Jump) {
      char b[128];
      const uint32_t w = rd32(mem, s.pc);  // only its kind goes in the log, not the whole word
      snprintf(b, sizeof b, "stopped (reason %u) at %08X, instruction kind %u/%u", uint32_t(r), s.pc, w >> 26, w >> 1 & 1023);
      return fail(b);
    }
  }
  fflush(stdout);
  fprintf(stderr, "finished; rare cases sent to the interpreter: %llu; instructions outside the build: %llu\n", (unsigned long long)s.slowCount, (unsigned long long)missed);
  return missed ? 3 : 0;
}
