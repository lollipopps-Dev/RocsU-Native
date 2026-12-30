#include "report.h"
#include <algorithm>
#include <cstdio>
#include "../ppc/decode.h"
#include "../ppc/state.h"

namespace rocsu {

Report inspect(const Rpx& program, const uint8_t* mem, const std::function<bool(const Import&)>& ready) {
  Report r;
  // Each word of code once. We follow the program from every known start, so data between functions is not mistaken for code.
  uint32_t lo = ~0u, hi = 0;
  for (const Section& s : program.sections)
    if (s.type == SHT_PROGBITS && (s.flags & SHF_EXEC) && s.size >= 4) lo = std::min(lo, s.addr & ~3u), hi = std::max(hi, (s.addr + s.size) & ~3u), r.codeBytes += s.size;
  if (lo >= hi) return r;
  std::vector<bool> isCode((hi - lo) / 4), seen(isCode.size()), isFunction(isCode.size());
  for (const Section& s : program.sections)
    if (s.type == SHT_PROGBITS && (s.flags & SHF_EXEC)) for (uint32_t a = (s.addr + 3) & ~3u; a + 4 <= s.addr + s.size; a += 4) isCode[(a - lo) / 4] = true;
  std::vector<uint32_t> todo;
  auto inside = [&](uint32_t a) { return a >= lo && a < hi && !(a & 3) && isCode[(a - lo) / 4]; };
  auto go = [&](uint32_t a, bool function) {
    if (!inside(a)) return;
    if (function) isFunction[(a - lo) / 4] = true;
    if (!seen[(a - lo) / 4]) todo.push_back(a);
  };
  go(program.entry, true);
  for (const Export& e : program.exports) if (!e.isData) go(e.addr, true);
  std::vector<uint32_t> uses(program.imports.size());
  std::map<uint32_t, size_t> places;
  for (size_t n = 0; n < uses.size(); n++) places[program.imports[n].addr] = n;
  auto number = [&](uint32_t a) {  // a variable may also be used from its middle
    auto at = places.find(a >= IMPORT_DATA_BASE ? a - (a - IMPORT_DATA_BASE) % IMPORT_DATA_STEP : a);
    return at == places.end() ? uses.size() : at->second;
  };
  for (const Reloc& l : program.relocs) {
    if (l.target >= IMPORT_BASE && l.target < IMPORT_END) {
      const size_t n = number(l.target);
      if (n < uses.size() && l.type != 4) uses[n]++;  // 4 is the second half of a pair with 5 or 6
    } else if (l.type == 1 || l.type == 4) go(l.target, false);     // an address of code kept in a table or a register
  }
  while (!todo.empty()) {
    uint32_t a = todo.back();
    todo.pop_back();
    for (; inside(a) && !seen[(a - lo) / 4]; a += 4) {
      seen[(a - lo) / 4] = true;
      r.instructions++;
      const Insn i{rd32(mem, a)};
      const Op op = decode(i.w);
      if (op == Op::Unknown) { r.unknown.push_back({a, i.w >> 26, i.w >> 1 & 1023}); break; }
      const bool link = i.w & 1, always = (i.d() & 20) == 20;
      const uint32_t from = i.w & 2 ? 0 : a;
      if (op == Op::B) { const uint32_t to = from + i.li(); go(to, link && to != a + 4); if (!link) break; }
      else if (op == Op::BC) { const uint32_t to = from + i.bd(); go(to, link && to != a + 4); if (!link && always) break; }
      else if ((op == Op::BCLR || op == Op::BCCTR) && !link && always) break;
    }
  }
  r.functions = uint32_t(std::count(isFunction.begin(), isFunction.end(), true));
  std::sort(r.unknown.begin(), r.unknown.end(), [](auto& a, auto& b) { return a.addr < b.addr; });
  for (size_t n = 0; n < uses.size(); n++)
    if (uses[n]) { r.needs.push_back({&program.imports[n], uses[n], ready(program.imports[n])}); r.missing += !r.needs.back().ready; }
  std::stable_sort(r.needs.begin(), r.needs.end(), [](auto& a, auto& b) { return a.uses != b.uses ? a.uses > b.uses : a.import->name < b.import->name; });
  return r;
}

std::string Report::text() const {
  std::string out;
  auto say = [&](const char* f, auto... v) { char b[1200]; snprintf(b, sizeof b, f, v...); out += b; };
  // The app reads the first line.
  say("needs %zu missing %u unknown %zu\n", needs.size(), missing, unknown.size());
  say("Code: %u bytes, %u functions and %u instructions found\n", codeBytes, functions, instructions);
  say("Unknown instructions: %zu\n", unknown.size());
  std::map<std::pair<uint32_t, uint32_t>, std::pair<uint32_t, uint32_t>> kinds;  // how many, and the first
  for (const Unknown& u : unknown) { auto& k = kinds[{u.kind, u.extra}]; if (!k.first++) k.second = u.addr; }
  size_t shown = 0;
  for (auto& [k, v] : kinds) {
    if (shown++ == 200) { say("  and %zu more kinds\n", kinds.size() - 200); break; }
    say("  kind %u/%u x%u, first at %08X\n", k.first, k.second, v.first, v.second);
  }
  say("System functions used: %zu, ready: %zu, missing: %u\n", needs.size(), needs.size() - missing, missing);
  if (std::any_of(needs.begin(), needs.end(), [](const Need& n) { return n.import->module.starts_with("gx2"); })) out += "It draws, with the Wii U's graphics library (gx2)\n";  // the app looks for this
  std::map<std::string, std::vector<const Need*>> libraries;
  for (const Need& n : needs) if (!n.ready) libraries[n.import->module].push_back(&n);
  std::vector<std::pair<std::string, std::vector<const Need*>>> order(libraries.begin(), libraries.end());
  std::stable_sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.second.size() > b.second.size(); });
  for (auto& [library, all] : order) {
    say("\nMissing from %.200s: %zu\n", library.c_str(), all.size());
    for (const Need* n : all) say("  %.900s x%u%s\n", n->import->name.c_str(), n->uses, n->import->isData ? " (data)" : "");
  }
  return out;
}

}  // namespace rocsu
