#include "rpx.h"
#include <algorithm>
#include <cstring>
#include "../ppc/state.h"
extern "C" {
#include "../../third_party/puff/puff.h"
}

namespace rocsu {
namespace {

constexpr uint64_t MAX_TOTAL = 512ull << 20;  // more unpacked data than any Wii U program can have

struct View {
  const uint8_t* p; size_t n;
  bool has(uint64_t off, uint64_t len) const { return off <= n && len <= n - off; }
  uint32_t u32(size_t o) const { return has(o, 4) ? rd32(p + o, 0) : 0; }
  uint16_t u16(size_t o) const { return has(o, 2) ? rd16(p + o, 0) : 0; }
  // Text that must end inside the data.
  bool str(size_t o, std::string& out) const {
    if (o >= n) return false;
    const void* e = memchr(p + o, 0, n - o);
    if (!e) return false;
    out.assign(reinterpret_cast<const char*>(p + o), static_cast<const uint8_t*>(e) - (p + o));
    return true;
  }
};

uint32_t adler32(const uint8_t* p, size_t n) {
  uint32_t a = 1, b = 0;
  while (n) {
    size_t k = std::min<size_t>(n, 5552);
    n -= k;
    while (k--) { a += *p++; b += a; }
    a %= 65521; b %= 65521;
  }
  return b << 16 | a;
}

// zlib data: 2 bytes header, packed data, 4 bytes checksum.
bool unpack(View in, std::vector<uint8_t>& out, uint32_t size) {
  if (in.n < 6 || (in.p[0] & 15) != 8 || in.u16(0) % 31 || (in.p[1] & 0x20)) return false;
  out.resize(size);
  unsigned long outLen = size, inLen = in.n - 6;
  if (puff(out.data(), &outLen, in.p + 2, &inLen) != 0 || outLen != size) return false;
  return in.has(2 + inLen, 4) && in.u32(2 + inLen) == adler32(out.data(), size);
}

}  // namespace

std::string readRpx(const std::vector<uint8_t>& file, Rpx& out) {
  out = {};
  View f{file.data(), file.size()};
  if (f.n < 52 || memcmp(f.p, "\x7f" "ELF", 4)) return "not a Wii U program (it may still be encrypted)";
  if (f.p[4] != 1 || f.p[5] != 2 || f.u16(18) != 20) return "not a big-endian PowerPC program";
  if (f.u16(7) != 0xCAFE || f.u16(16) != 0xFE01) return "a PowerPC program, but not a Wii U one";
  out.entry = f.u32(24);
  const uint32_t shoff = f.u32(32), shent = f.u16(46), shnum = f.u16(48), shstr = f.u16(50);
  if (shent != 40 || !shnum || !f.has(shoff, uint64_t(shent) * shnum) || shstr >= shnum) return "damaged section list";

  uint64_t total = 0;
  std::vector<uint32_t> nameAt(shnum);
  for (uint32_t i = 0; i < shnum; i++) {
    size_t h = shoff + i * 40;
    Section s;
    nameAt[i] = f.u32(h);
    s.type = f.u32(h + 4); s.flags = f.u32(h + 8); s.addr = f.u32(h + 12);
    uint32_t off = f.u32(h + 16), size = f.u32(h + 20);
    s.link = f.u32(h + 24); s.info = f.u32(h + 28);
    s.size = size;
    std::string where = "section " + std::to_string(i) + ": ";
    if (s.type == 0) s.size = 0;
    else if (s.type != SHT_NOBITS && size) {
      if (!f.has(off, size)) return where + "data is outside the file";
      if (s.flags & SHF_DEFLATED) {
        if (size < 4) return where + "packed data too short";
        s.size = f.u32(off);
        // zlib cannot shrink more than about 1032 times, so a bigger claim is damage.
        if (s.size > uint64_t(size) * 1040 + 64) return where + "impossible unpacked size";
        if ((total += s.size) > MAX_TOTAL) return "the program is too big";
        if (!unpack({f.p + off + 4, size - 4}, s.data, s.size)) return where + "packed data is damaged";
      } else {
        if ((total += size) > MAX_TOTAL) return "the program is too big";
        s.data.assign(f.p + off, f.p + off + size);
      }
    }
    if ((s.flags & SHF_ALLOC) && s.size) {
      if (uint64_t(s.addr) + s.size > 0x100000000ull) return where + "does not fit in memory";
      if (s.type == SHT_NOBITS && s.size > MAX_TOTAL) return where + "too big";
    }
    out.sections.push_back(std::move(s));
  }
  auto view = [&](uint32_t i) { return View{out.sections[i].data.data(), out.sections[i].data.size()}; };
  for (uint32_t i = 0; i < shnum; i++)
    if (nameAt[i] && !view(shstr).str(nameAt[i], out.sections[i].name)) return "damaged section name";

  for (uint32_t i = 0; i < shnum; i++) {
    if (out.sections[i].type != SHT_RPL_FILEINFO) continue;
    View v = view(i);
    if (!v.has(0, 0x30)) return "damaged file information";
    out.smallData = v.u32(0x24);
    out.smallData2 = v.u32(0x28);
    out.stackSize = v.u32(0x2C);
    if (v.has(0x5A, 2)) {
      if (v.u16(0x5A) > 12) return "damaged file information";
      out.tlsAlign = std::max(32u, 1u << v.u16(0x5A));
    }
  }

  // Thread-local variables. The sections with them follow each other.
  uint64_t tlsEnd = 0;
  for (const Section& s : out.sections) {
    if (!(s.flags & SHF_TLS) || !(s.flags & SHF_ALLOC) || !s.size) continue;
    out.tlsStart = tlsEnd ? std::min(out.tlsStart, s.addr) : s.addr;
    tlsEnd = std::max(tlsEnd, uint64_t(s.addr) + s.size);
  }
  if (tlsEnd && tlsEnd - out.tlsStart > 0x100000) return "the thread-local variables are too big";
  out.tlsSize = uint32_t(tlsEnd - out.tlsStart);

  // Exports: count, checksum, then (address, name position) pairs. Names are inside the same section.
  for (uint32_t i = 0; i < shnum; i++) {
    const Section& s = out.sections[i];
    if (s.type != SHT_RPL_EXPORTS) continue;
    View v = view(i);
    uint32_t n = v.u32(0);
    if (!v.has(0, 8) || !v.has(8, uint64_t(n) * 8)) return "damaged export list";
    for (uint32_t k = 0; k < n; k++) {
      Export e;
      e.addr = v.u32(8 + k * 8);
      e.isData = !(s.flags & SHF_EXEC);
      if (!v.str(v.u32(12 + k * 8) & 0x7FFFFFFF, e.name)) return "damaged export name";
      out.exports.push_back(std::move(e));
    }
  }

  // Symbols and relocations. Import symbols get an address of their own.
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> importAddr;  // (symbol table, symbol) -> address
  auto symbol = [&](uint32_t table, uint32_t index, uint32_t& value) -> std::string {
    View v = view(table);
    if (!v.has(uint64_t(index) * 16, 16)) return "a relocation names a missing symbol";
    size_t o = size_t(index) * 16;
    value = v.u32(o + 4);
    uint32_t sec = v.u16(o + 14), kind = v.p[o + 12] & 15;
    if (sec >= shnum || out.sections[sec].type != SHT_RPL_IMPORTS || kind == 3) return "";
    auto [it, isNew] = importAddr.try_emplace({table, index});
    if (isNew) {
      Import im;
      if (out.sections[table].link >= shnum || !view(out.sections[table].link).str(v.u32(o), im.name)) return "damaged import name";
      if (!view(sec).str(8, im.module)) return "damaged import module name";
      if (im.module.size() > 4 && im.module.ends_with(".rpl")) im.module.resize(im.module.size() - 4);  // some games write the library's file name
      im.isData = !(out.sections[sec].flags & SHF_EXEC);
      const uint32_t datas = uint32_t(std::count_if(out.imports.begin(), out.imports.end(), [](const Import& x) { return x.isData; }));
      im.addr = im.isData ? IMPORT_DATA_BASE + datas * IMPORT_DATA_STEP : IMPORT_BASE + uint32_t(out.imports.size()) * IMPORT_STEP;
      if (im.addr >= (im.isData ? IMPORT_END : IMPORT_DATA_BASE)) return "too many imports";
      it->second = im.addr;
      out.imports.push_back(std::move(im));
    }
    value = it->second;
    return "";
  };
  for (uint32_t i = 0; i < shnum; i++) {
    const Section& s = out.sections[i];
    if (s.type == SHT_SYMTAB) {
      View v = view(i);
      for (size_t o = 0; v.has(o, 16); o += 16) {
        uint32_t sec = v.u16(o + 14);
        std::string name;
        if ((v.p[o + 12] & 15) == 2 && sec < shnum && out.sections[sec].type == SHT_PROGBITS && s.link < shnum && view(s.link).str(v.u32(o), name))
          out.functionNames[v.u32(o + 4)] = name;
      }
    }
    if (s.type != SHT_RELA) continue;
    if (s.link >= shnum || out.sections[s.link].type != SHT_SYMTAB || s.info >= shnum) return "damaged relocation section";
    View v = view(i);
    const Section& target = out.sections[s.info];
    for (size_t o = 0; v.has(o, 12); o += 12) {
      uint32_t at = v.u32(o), info = v.u32(o + 4), value = 0;
      if ((info & 255) == 0) continue;
      if (const uint32_t kind = info & 255; kind == R_DTPMOD32 || kind == R_DTPREL32) {
        // The value of these symbols is the distance from the beginning of the thread-local variables.
        const View symbols = view(s.link);
        const size_t of = size_t(info >> 8) * 16;
        if (!symbols.has(of, 16)) return "a relocation names a missing symbol";
        const uint32_t sec = symbols.u16(of + 14);
        if (sec < shnum && out.sections[sec].type == SHT_RPL_IMPORTS) return "a thread-local variable of another library is not supported yet";
        if ((symbols.p[of + 12] & 15) != 6 || !out.tlsSize) return "damaged thread-local variable";
        if (at < target.addr || uint64_t(at) + 4 > uint64_t(target.addr) + target.size) return "a relocation points outside its section";
        const uint32_t distance = symbols.u32(of + 4) + v.u32(o + 8);
        if (distance > out.tlsSize) return "damaged thread-local variable";
        out.relocs.push_back({kind, at, kind == R_DTPMOD32 ? TLS_MODULE : distance});
        continue;
      }
      if (std::string e = symbol(s.link, info >> 8, value); !e.empty()) return e;
      if (at < target.addr || uint64_t(at) + 2 > uint64_t(target.addr) + target.size) return "a relocation points outside its section";
      out.relocs.push_back({info & 255, at, value + v.u32(o + 8)});
    }
  }
  return "";
}

std::string Rpx::load(uint8_t* mem) const {
  for (const Section& s : sections) {
    if (!(s.flags & SHF_ALLOC) || s.addr >= 0xC0000000) continue;  // 0xC0000000 and up is only for the console's loader
    if (s.data.empty()) memset(mem + s.addr, 0, s.size);
    else memcpy(mem + s.addr, s.data.data(), s.data.size());
  }
  for (const Reloc& r : relocs) {
    if (r.offset >= 0xC0000000) continue;
    uint8_t* m = mem;
    const uint32_t at = r.offset, v = r.target;
    const int32_t rel = int32_t(v - at);
    switch (r.type) {
      case 1: wr32(m, at, v); break;                                   // whole address
      case 4: wr16(m, at, v); break;                                   // low half
      case 5: wr16(m, at, v >> 16); break;                             // high half
      case 6: wr16(m, at, (v + 0x8000) >> 16); break;                  // high half, adjusted for a signed low half
      case 10:                                                         // bl / b
        if (rel < -0x2000000 || rel >= 0x2000000) {
          // Too far for a distance. An absolute jump (the bit worth 2) reaches the lowest 32 MB from anywhere, and the
          // system functions are there. Programs with more than 16 MB of code need this.
          if (v >= 0x2000000) return "a call is too far away";
          wr32(m, at, (rd32(m, at) & 0xFC000001) | (v & 0x03FFFFFC) | 2);
          break;
        }
        wr32(m, at, (rd32(m, at) & 0xFC000003) | (uint32_t(rel) & 0x03FFFFFC));
        break;
      case 11:                                                         // conditional jump
        if (rel < -0x8000 || rel >= 0x8000) return "a jump is too far away";
        wr32(m, at, (rd32(m, at) & 0xFFFF0003) | (uint32_t(rel) & 0xFFFC));
        break;
      case R_DTPMOD32: case R_DTPREL32: wr32(m, at, v); break;         // where a thread-local variable is
      case 251: wr16(m, at, uint32_t(rel + 0x8000) >> 16); break;      // distance, in halves
      case 252: wr16(m, at, uint32_t(rel) >> 16); break;
      case 253: wr16(m, at, uint32_t(rel)); break;
      default: return "relocation type " + std::to_string(r.type) + " is not supported yet";
    }
  }
  return "";
}

}  // namespace rocsu
