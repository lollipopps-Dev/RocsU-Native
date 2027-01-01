// The rest: messages, the end of a program, what the game's C library needs, and settings of the console.
// Layouts: wut's headers. Behaviour: learned from Cemu's coreinit_GHS, coreinit_MCP, coreinit_DynLoad and coreinit.
#include <algorithm>
#include <cstring>
#include <strings.h>
#include "files.h"
#include "system.h"

namespace rocsu {
namespace {

void leave(System& o, Thread& t) { o.exit(int(arg(t, 0))); }
void cleanUp(System& o, Thread& t) {  // the program's own functions for its end, each of them once
  for (const char* name : {"__atexit_cleanup", "__stdio_cleanup"}) {
    const uint32_t v = o.data(name), f = v ? o.r32(v) : 0;
    if (!f) continue;
    o.w32(v, 0);
    return o.call(t, f, 0, 0, "rocsuExit");
  }
  o.exit(int(t.result));
}
void nothingToDo(System&, Thread&) {}
uint32_t ghsMutex(System& o, uint32_t index) {
  if (index < 100) return o.streamMutexes + 0x2C * index;
  o.fail("a lock for a stream that is not there");
  return o.streamMutexes;
}
uint32_t globalLock(System& o) { return o.streamMutexes + 0x2C * 100; }

struct Setting { const char* name; uint32_t value; };
const Setting SETTINGS[] = {
  {"cafe.language", 1},         // English
  {"cafe.cntry_reg", 49},       // America
  {"cafe.initial_launch", 2},   // set up, with a user
  {"cafe.eula_version", 0}, {"cafe.eula_agree", 0}, {"cafe.version", 0}, {"cafe.eco", 0}, {"cafe.fast_boot", 0},
  {"parent.enable", 0},         // no parental controls
};
void readSettings(System& o, Thread& t) {  // handle, how many, list
  uint32_t result = 0;
  for (uint32_t k = 0; k < arg(t, 1) && k < 1000; k++) {
    const uint32_t at = arg(t, 2) + 0x54 * k, size = o.r32(at + 0x4C), to = o.r32(at + 0x50);
    const std::string name = o.text(at, 64);
    const Setting* s = nullptr;
    for (const Setting& x : SETTINGS) if (!strcasecmp(name.c_str(), x.name)) s = &x;
    if (!s) { o.w32(at + 0x48, result = uint32_t(-0x200009)); continue; }  // not found
    o.w32(at + 0x48, 0);
    if (!to) continue;
    if (size == 1) wr8(o.mem, to, s->value);
    else if (size == 2) wr16(o.mem, to, s->value);
    else if (size >= 4) o.w32(to, s->value);
  }
  answer(t, result);
}

// The console has fonts of its own, which belong to Nintendo. Programs get our font instead (design/font): it has the letters of Western Europe.
const uint8_t FONT[] = {
#include "font.inc"
};
void sharedData(System& o, Thread& t) {  // which one (four fonts), flags, where to put the address, and the size
  if (arg(t, 0) > 3) { answer(t, 0); return; }
  if (!o.font) { o.font = o.reserve(sizeof FONT, 64); memcpy(o.mem + o.font, FONT, sizeof FONT); }
  if (arg(t, 2)) o.w32(arg(t, 2), o.font);
  if (arg(t, 3)) o.w32(arg(t, 3), sizeof FONT);
  answer(t, 1);
}

}  // namespace

const System::Function RUNTIME_FUNCTIONS[] = {
  {"OSConsoleWrite", [](System& o, Thread& t) { if (o.range(arg(t, 0), arg(t, 1))) o.message(std::string(reinterpret_cast<char*>(o.mem) + arg(t, 0), arg(t, 1))); }},
  {"OSReport", [](System& o, Thread& t) { o.message(format(o, t, arg(t, 0), 1)); }},
  {"OSVReport", [](System& o, Thread& t) { o.message(formatList(o, arg(t, 0), arg(t, 1))); }},
  {"COSWarn", [](System& o, Thread& t) { o.message(format(o, t, arg(t, 1), 2)); }},
  {"__os_snprintf", [](System& o, Thread& t) {  // text, room, format, ...
    const std::string s = format(o, t, arg(t, 2), 3);
    const uint32_t room = arg(t, 1);
    if (room && o.range(arg(t, 0), room)) {
      const size_t n = std::min<size_t>(s.size(), room - 1);
      memcpy(o.mem + arg(t, 0), s.data(), n);
      o.mem[arg(t, 0) + n] = 0;
    }
    answer(t, uint32_t(s.size()));
  }},
  {"OSPanic", [](System& o, Thread& t) {  // file, line, format, ...
    o.message(format(o, t, arg(t, 2), 3));
    char b[96];
    snprintf(b, sizeof b, "the game stopped itself (OSPanic, line %u, called from %08X)", arg(t, 1), t.s.lr);
    o.fail(b);
  }},
  {"exit", [](System& o, Thread& t) { t.result = arg(t, 0); cleanUp(o, t); }},
  {"rocsuExit", cleanUp},
  {"_Exit", leave},

  {"OSGetSystemInfo", [](System& o, Thread& t) { answer(t, o.systemInfo); }, false, true},
  {"OSIsDebuggerPresent", [](System&, Thread& t) { answer(t, 0); }},
  {"OSIsDebuggerInitialized", [](System&, Thread& t) { answer(t, 0); }},
  {"OSEnableHomeButtonMenu", [](System&, Thread& t) { answer(t, 1); }, true},
  {"OSBlockThreadsOnExit", nothingToDo, true},
  {"OSSavesDone_ReadyToRelease", nothingToDo, true},
  {"OSGetSharedData", sharedData, true},
  {"IMEnableDim", [](System& o, Thread& t) { o.dims = true; answer(t, 0); }}, {"IMDisableDim", [](System& o, Thread& t) { o.dims = false; answer(t, 0); }},  // making the screen darker after a while. Android decides that
  {"IMIsDimEnabled", [](System& o, Thread& t) { o.w32(arg(t, 0), o.dims); answer(t, 0); }},
  {"OSSetExceptionCallback", [](System& o, Thread& t) { const uint32_t kind = arg(t, 0); if (kind >= std::size(o.onErrors)) return answer(t, 0); const uint32_t before = o.onErrors[kind]; o.onErrors[kind] = arg(t, 1); answer(t, before); }, true},  // remembered, never called: an error stops the run with a report
  {"IMIsAPDEnabledBySysSettings", [](System& o, Thread& t) { o.w32(arg(t, 0), 0); answer(t, 0); }},  // the console does not switch itself off
  // Cemu does not know these three and answers 0, and games are content with it.
  {"OSSetScreenCapturePermission", [](System&, Thread& t) { answer(t, 0); }, true}, {"OSEnableForegroundExit", nothingToDo, true}, {"OSEnforceInorderIO", nothingToDo, true},
  // Parts of the console itself, which are not here: a driver is never asked for anything, and there is nothing at the places of the chips.
  {"OSDriver_Register", [](System&, Thread& t) { answer(t, 0); }, true}, {"bspGetHardwareVersion", [](System& o, Thread& t) { o.w32(arg(t, 0), 0x11000000); answer(t, 0); }},
  {"__OSReadRegister32Ex", [](System&, Thread& t) { answer(t, 0); }, true}, {"__OSWriteRegister32Ex", nothingToDo, true}, {"OSReadRegister16", [](System&, Thread& t) { answer(t, 0); }, true}, {"OSWriteRegister16", nothingToDo, true},
  {"ENVGetEnvironmentVariable", [](System& o, Thread& t) { if (arg(t, 2)) wr8(o.mem, arg(t, 1), 0); answer(t, 1); }},  // there are none

  // Libraries loaded while running. A function we do not have gets an address too, and stops the run with its name when used.
  {"OSDynLoad_SetAllocator", [](System&, Thread& t) { answer(t, 0); }},
  {"OSDynLoad_SetTLSAllocator", [](System&, Thread& t) { answer(t, 0); }, true},  // the copies are in the system's own memory
  {"__tls_get_addr", [](System& o, Thread& t) {  // which program, how far from the beginning
    if (!t.tls || o.r32(arg(t, 0)) != TLS_MODULE) return o.fail("a thread-local variable was looked up that this program does not have");
    answer(t, t.tls + o.r32(arg(t, 0) + 4));
  }, false, true},
  {"OSDynLoad_Acquire", [](System& o, Thread& t) {
    std::string name = o.text(arg(t, 0), 256);
    if (const size_t slash = name.rfind('/'); slash != std::string::npos) name.erase(0, slash + 1);
    if (const size_t dot = name.rfind('.'); dot != std::string::npos) name.erase(dot);
    o.libraries.push_back(name);
    o.w32(arg(t, 1), uint32_t(o.libraries.size()));
    answer(t, 0);
  }},
  {"OSDynLoad_FindExport", [](System& o, Thread& t) {  // library, is it a variable, name, where to
    const uint32_t n = arg(t, 0) - 1;
    if (n >= o.libraries.size()) return o.fail("a function was looked up in a library that is not open");
    const std::string name = o.text(arg(t, 2), 256);
    if (arg(t, 1)) return o.fail("this game cannot run yet: the system variable " + o.libraries[n] + "." + name + " is looked up while running");
    o.w32(arg(t, 3), o.functionAddress(o.libraries[n], name));
    Import i;
    i.module = o.libraries[n]; i.name = name;
    if (!systemHas(i)) o.lookedUp.insert(o.libraries[n] + "." + name);
    answer(t, 0);
  }},

  {"OSDynLoad_Release", [](System&, Thread& t) { answer(t, 0); }},  // ours are never taken away
  {"OSGetShutdownReason", [](System&, Thread& t) { answer(t, 0); }},  // nobody has switched the console off

  // The game's C library asks the system for locks and for a place for error numbers.
  {"__gh_set_errno", [](System& o, Thread& t) { o.w32(t.addr + 0x300, arg(t, 0)); }},
  {"__gh_get_errno", [](System& o, Thread& t) { answer(t, o.r32(t.addr + 0x300)); }},
  {"__gh_errno_ptr", [](System&, Thread& t) { answer(t, t.addr + 0x300); }, false, true},
  {"__ghsLock", [](System& o, Thread& t) { lockMutex(o, t, globalLock(o)); }},
  {"__ghsUnlock", [](System& o, Thread& t) { unlockMutex(o, t, globalLock(o)); }},
  {"__ghs_flock_ptr", [](System& o, Thread& t) {
    const uint32_t n = (arg(t, 0) - o.data("_iob")) / 16;
    if (n >= 100) return o.fail("a lock for a stream that is not there");
    answer(t, o.streamLocks + 4 * n);
  }},
  {"__ghs_flock_file", [](System& o, Thread& t) { lockMutex(o, t, ghsMutex(o, arg(t, 0))); }},
  {"__ghs_funlock_file", [](System& o, Thread& t) { unlockMutex(o, t, ghsMutex(o, arg(t, 0))); }},
  {"__ghs_ftrylock_file", [](System& o, Thread& t) { tryMutex(o, t, ghsMutex(o, arg(t, 0))); answer(t, arg(t, 0) ? 0 : uint32_t(-1)); }},
  {"__ghs_flock_create", [](System& o, Thread& t) {  // takes a free lock, and writes its number
    const auto free = std::find(o.streamUsed.begin(), o.streamUsed.end(), false);
    if (free == o.streamUsed.end()) return o.fail("no lock left for a stream");
    *free = true;
    const uint32_t n = uint32_t(free - o.streamUsed.begin());
    initMutex(o, ghsMutex(o, n), 0);
    o.w32(arg(t, 0), n);
  }},
  {"__ghs_flock_destroy", [](System& o, Thread& t) { ghsMutex(o, arg(t, 0)); if (arg(t, 0) < 100) o.streamUsed[arg(t, 0)] = false; }},
  {"__ghs_mtx_init", [](System& o, Thread& t) {
    const uint32_t m = expAlloc(o, o.baseHeap[1], 0x2C, 8);
    if (!m) return o.fail("no memory left for a lock");
    initMutex(o, m, 0);
    o.w32(arg(t, 0), m);
  }},
  {"__ghs_mtx_dst", [](System& o, Thread& t) { expFree(o, o.baseHeap[1], o.r32(arg(t, 0))); o.w32(arg(t, 0), 0); }},
  {"__ghs_mtx_lock", [](System& o, Thread& t) { lockMutex(o, t, o.r32(arg(t, 0))); }},
  {"__ghs_mtx_unlock", [](System& o, Thread& t) { unlockMutex(o, t, o.r32(arg(t, 0))); }},

  // The console's settings
  {"UCOpen", [](System&, Thread& t) { answer(t, 1); }},
  {"UCClose", [](System&, Thread& t) { answer(t, 0); }},
  {"UCReadSysConfig", readSettings},
  {"UCWriteSysConfig", [](System&, Thread& t) { answer(t, 0); }, true}, {"UCDeleteSysConfig", [](System&, Thread& t) { answer(t, 0); }, true},  // nothing is kept
  {"MCP_Open", [](System&, Thread& t) { answer(t, 1); }},
  {"MCP_Close", [](System&, Thread& t) { answer(t, 0); }},
  {"MCP_GetSysProdSettings", [](System& o, Thread& t) {  // only the regions, no serial number
    const uint32_t to = arg(t, 1), region = o.files && o.files->region ? o.files->region : 2;
    if (!o.range(to, 0x46)) return;
    memset(o.mem + to, 0, 0x46);
    wr8(o.mem, to + 3, region);
    wr8(o.mem, to + 11, region);
    answer(t, 0);
  }, true},
  {nullptr, nullptr}};

}  // namespace rocsu
