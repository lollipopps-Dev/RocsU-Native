// printf for the program's own messages: the text and its values are in the program's registers and memory.
#include <algorithm>
#include <cstring>
#include <functional>
#include "system.h"

namespace rocsu {
namespace {

struct Values { std::function<uint32_t()> word; std::function<uint64_t()> two; std::function<double()> real; };

std::string print(System& o, const std::string& f, Values& v) {
  std::string out;
  char b[640];
  for (size_t i = 0; i < f.size() && out.size() < 65536; i++) {
    if (f[i] != '%') { out += f[i]; continue; }
    if (++i >= f.size()) break;
    if (f[i] == '%') { out += '%'; continue; }
    std::string signs;
    bool left = false;
    while (i < f.size() && f[i] && strchr("-+ #0", f[i])) { if (f[i] == '-') left = true; else signs += f[i]; i++; }
    auto number = [&] {
      if (i < f.size() && f[i] == '*') { i++; return int(v.word()); }
      int n = 0;
      while (i < f.size() && f[i] >= '0' && f[i] <= '9') n = std::min(n * 10 + f[i++] - '0', 9999);
      return n;
    };
    int width = number(), precision = -1;
    if (width < 0) left = true, width = width == INT32_MIN ? 0 : -width;
    if (i < f.size() && f[i] == '.') { i++; precision = number(); }
    width = std::min(width, 200);  // so no text can ask for all our memory
    int longs = 0;
    while (i < f.size() && f[i] && strchr("hlLqjzt", f[i])) longs += f[i] == 'l' ? 1 : f[i] == 'q' || f[i] == 'j' ? 2 : 0, i++;
    if (i >= f.size()) break;
    const char c = f[i];
    std::string spec = (left ? "%-" : "%") + signs + (width ? std::to_string(width) : "") + (precision >= 0 ? "." + std::to_string(std::min(precision, 200)) : "");
    b[0] = 0;
    if (strchr("di", c)) snprintf(b, sizeof b, (spec + "lld").c_str(), longs > 1 ? (long long)v.two() : (long long)int32_t(v.word()));
    else if (strchr("uxXo", c)) snprintf(b, sizeof b, (spec + "ll" + c).c_str(), longs > 1 ? (unsigned long long)v.two() : (unsigned long long)v.word());
    else if (strchr("fFeEgGaA", c)) snprintf(b, sizeof b, (spec + c).c_str(), v.real());
    else if (c == 'c') snprintf(b, sizeof b, left ? "%-*c" : "%*c", width, int(v.word() & 255));
    else if (c == 'p') snprintf(b, sizeof b, "%08x", v.word());
    else if (c == 's') {
      const uint32_t a = v.word();
      const std::string s = a ? o.text(a, precision >= 0 ? size_t(precision) : 4096) : "(null)";
      const size_t pad = s.size() < size_t(width) ? size_t(width) - s.size() : 0;
      out += (left ? "" : std::string(pad, ' ')) + s + (left ? std::string(pad, ' ') : "");
      continue;
    } else { out += "%"; out += c; continue; }
    out += b;
  }
  return out;
}
double real(uint64_t bits) { double d; memcpy(&d, &bits, 8); return d; }

}  // namespace

// Values come in registers 3 to 10 and floating point registers 1 to 8, then on the stack. 8-byte values start at an odd register.
std::string format(System& o, const Thread& t, uint32_t text, int firstArg) {
  int g = 3 + firstArg, f = 1;
  uint32_t stack = t.s.gpr[1] + 8;
  auto more = [&](uint32_t size) { stack = (stack + size - 1) & ~(size - 1); const uint32_t a = stack; stack += size; return a; };
  Values v;
  v.word = [&] { return g <= 10 ? t.s.gpr[g++] : o.r32(more(4)); };
  v.two = [&] {
    if (!(g & 1)) g++;
    if (g > 9) { g = 11; return rd64(o.mem, more(8)); }
    g += 2;
    return uint64_t(t.s.gpr[g - 2]) << 32 | t.s.gpr[g - 1];
  };
  v.real = [&] { return real(f <= 8 ? t.s.fpr[f++][0] : rd64(o.mem, more(8))); };
  return print(o, o.text(text), v);
}

// The same from a va_list: how many registers are used, where the rest is, and where the registers were stored.
std::string formatList(System& o, uint32_t text, uint32_t list) {
  uint32_t g = rd8(o.mem, list), f = rd8(o.mem, list + 1), stack = o.r32(list + 4);
  const uint32_t saved = o.r32(list + 8);
  auto more = [&](uint32_t size) { stack = (stack + size - 1) & ~(size - 1); const uint32_t a = stack; stack += size; return a; };
  Values v;
  v.word = [&] { return o.r32(g < 8 ? saved + 4 * g++ : more(4)); };
  v.two = [&] {
    if (g & 1) g++;
    if (g > 6) { g = 8; return rd64(o.mem, more(8)); }
    g += 2;
    return rd64(o.mem, saved + 4 * (g - 2));
  };
  v.real = [&] { return real(rd64(o.mem, f < 8 ? saved + 32 + 8 * f++ : more(8))); };
  return print(o, o.text(text), v);
}

}  // namespace rocsu
