// A small Zstandard decoder, written from the public format description (RFC 8878). Every read and write is checked,
// because the file can be damaged. Clear rather than fast: a program is only unpacked when a game is opened.
#include "zstd.h"
#include <bit>
#include <cstring>
#include <vector>

namespace rocsu {
namespace {
struct Bad {};
void need(bool ok) { if (!ok) throw Bad{}; }
int log2floor(uint32_t v) { return 31 - std::countl_zero(v); }

struct Bytes {
  const uint8_t* p; size_t left;
  uint8_t u8() { need(left >= 1); left--; return *p++; }
  uint64_t le(int n) { uint64_t v = 0; for (int i = 0; i < n; i++) v |= uint64_t(u8()) << (8 * i); return v; }
  Bytes take(size_t n) { need(left >= n); Bytes b{p, n}; p += n; left -= n; return b; }
};

// Bits from the end of a part to its start. The highest set bit of the last byte only marks the end.
struct Backwards {
  const uint8_t* p; size_t size; int64_t pos;
  explicit Backwards(Bytes b) : p(b.p), size(b.left) {
    need(size && p[size - 1]);
    pos = int64_t(size) * 8 - 8 + log2floor(p[size - 1]);
  }
  uint32_t at(int64_t from, int n) const {  // bits before the start read as 0
    if (!n) return 0;
    if (from < 0) { int out = int(-from); return out >= n ? 0 : at(0, n - out) << out; }
    uint64_t v = 0;
    size_t byte = size_t(from >> 3);
    for (int i = 0; i < 5 && byte + i < size; i++) v |= uint64_t(p[byte + i]) << (8 * i);
    return uint32_t(v >> (from & 7) & ((1ull << n) - 1));
  }
  uint32_t read(int n) { pos -= n; return at(pos, n); }
  uint32_t peek(int n) const { return at(pos - n, n); }
};

struct Fse {
  int log = -1;  // -1: not set yet
  struct Entry { uint16_t base; uint8_t symbol, bits; };
  std::vector<Entry> table;

  void single(uint8_t symbol) { log = 0; table = {{0, symbol, 0}}; }
  void build(const int16_t* share, int symbols, int accuracy) {
    log = accuracy;
    const uint32_t size = 1u << log;
    table.assign(size, {});
    uint32_t next[256], high = size, pos = 0;
    for (int s = 0; s < symbols; s++) if (share[s] == -1) { need(high > 0); table[--high].symbol = uint8_t(s); next[s] = 1; }
    for (int s = 0; s < symbols; s++) {
      if (share[s] <= 0) continue;
      next[s] = uint32_t(share[s]);
      for (int i = 0; i < share[s]; i++) {
        need(pos < high);
        table[pos].symbol = uint8_t(s);
        do pos = (pos + (size >> 1) + (size >> 3) + 3) & (size - 1); while (pos >= high && pos);
      }
    }
    need(pos == 0);
    for (Entry& e : table) {
      uint32_t n = next[e.symbol]++;
      e.bits = uint8_t(log - log2floor(n));
      e.base = uint16_t((n << e.bits) - size);
    }
  }
  void read(Bytes& in, int maxLog, int maxSymbols) {
    uint64_t bit = 0;
    auto peek = [&](int n) { uint32_t v = 0; for (int i = 0; i < n; i++) { uint64_t b = bit + i; if (b >> 3 < in.left) v |= uint32_t(in.p[b >> 3] >> (b & 7) & 1) << i; } return v; };
    int accuracy = int(peek(4)) + 5; bit += 4;
    need(accuracy <= maxLog);
    int16_t share[256] = {};
    int32_t left = 1 << accuracy;
    int s = 0;
    while (left > 0) {
      need(s < maxSymbols);
      int n = log2floor(uint32_t(left + 1)) + 1;
      uint32_t v = peek(n), low = (1u << (n - 1)) - 1, limit = (1u << n) - 1 - uint32_t(left + 1);
      if ((v & low) < limit) { bit += n - 1; v &= low; }
      else { bit += n; if (v > low) v -= limit; }
      int part = int(v) - 1;
      left -= part < 0 ? 1 : part;
      share[s++] = int16_t(part);
      if (part == 0) for (uint32_t r = 3; r == 3; ) { r = peek(2); bit += 2; need(s + int(r) <= maxSymbols); s += int(r); }
    }
    need(left == 0);
    in.take(size_t((bit + 7) / 8));
    build(share, s, accuracy);
  }
};

struct Huffman {
  int log = 0;  // 0: not set yet
  std::vector<uint16_t> table;  // symbol << 8 | bits

  void read(Bytes& in) {
    uint8_t weight[256] = {};
    int n = 0;
    const uint8_t head = in.u8();
    if (head >= 128) {
      n = head - 127;
      Bytes b = in.take(size_t(n + 1) / 2);
      for (int i = 0; i < n; i++) weight[i] = i & 1 ? b.p[i / 2] & 15 : b.p[i / 2] >> 4;
    } else {
      Bytes b = in.take(head);
      Fse f;
      f.read(b, 6, 256);
      Backwards bits(b);
      uint32_t state[2] = {bits.read(f.log), 0};
      state[1] = bits.read(f.log);
      need(bits.pos >= 0);
      for (int who = 0;; who ^= 1) {
        need(n < 254);
        const Fse::Entry& e = f.table[state[who]];
        weight[n++] = e.symbol;
        state[who] = e.base + bits.read(e.bits);
        if (bits.pos < 0) { weight[n++] = f.table[state[who ^ 1]].symbol; break; }
      }
    }
    uint32_t sum = 0;
    for (int i = 0; i < n; i++) { need(weight[i] <= 11); if (weight[i]) sum += 1u << (weight[i] - 1); }
    need(sum);
    log = log2floor(sum) + 1;
    need(log <= 11);
    const uint32_t rest = (1u << log) - sum;  // the last weight is not stored: it fills what is left
    need(std::has_single_bit(rest));
    weight[n++] = uint8_t(log2floor(rest) + 1);
    table.clear();
    for (int w = 1; w <= log; w++)
      for (int s = 0; s < n; s++) if (weight[s] == w) table.insert(table.end(), 1u << (w - 1), uint16_t(s << 8 | (log + 1 - w)));
    need(table.size() == 1u << log);
  }
  void decode(Bytes in, uint8_t* out, size_t count) const {
    Backwards bits(in);
    while (count--) { uint16_t e = table[bits.peek(log)]; *out++ = uint8_t(e >> 8); bits.pos -= e & 255; need(bits.pos >= 0); }
    need(bits.pos == 0);
  }
};

constexpr int16_t LENGTH_SHARE[] = {4,3,2,2,2,2,2,2,2,2,2,2,2,1,1,1,2,2,2,2,2,2,2,2,2,3,2,1,1,1,1,1,-1,-1,-1,-1};
constexpr int16_t OFFSET_SHARE[] = {1,1,1,1,1,1,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,-1,-1,-1,-1,-1};
constexpr int16_t MATCH_SHARE[] = {1,4,3,2,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,-1,-1,-1,-1,-1,-1,-1};
constexpr uint32_t LENGTH_BASE[] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,18,20,22,24,28,32,40,48,64,128,256,512,1024,2048,4096,8192,16384,32768,65536};
constexpr uint8_t LENGTH_BITS[] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,1,2,2,3,3,4,6,7,8,9,10,11,12,13,14,15,16};
constexpr uint32_t MATCH_BASE[] = {3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,37,39,41,43,47,51,59,67,83,99,131,259,515,1027,2051,4099,8195,16387,32771,65539};
constexpr uint8_t MATCH_BITS[] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,1,2,2,3,3,4,4,5,7,8,9,10,11,12,13,14,15,16};

struct Frame {
  uint8_t* out; size_t size, done = 0;
  Huffman huffman;
  Fse lengths, offsets, matches;
  uint32_t recent[3] = {1, 4, 8};
  std::vector<uint8_t> literals;

  void put(const uint8_t* p, size_t n) { need(size - done >= n); if (n) memcpy(out + done, p, n); done += n; }

  void readLiterals(Bytes& in) {
    need(in.left);
    const int kind = in.p[0] & 3, form = in.p[0] >> 2 & 3;
    if (kind < 2) {  // stored, or one byte repeated
      size_t n = form == 1 ? in.le(2) >> 4 : form == 3 ? in.le(3) >> 4 : in.le(1) >> 3;
      need(n <= 128 * 1024);
      if (kind == 1) literals.assign(n, in.u8());
      else { Bytes b = in.take(n); literals.assign(b.p, b.p + n); }
      return;
    }
    const int bytes = form < 2 ? 3 : form + 2, bits = form < 2 ? 10 : form == 2 ? 14 : 18;
    const uint64_t head = in.le(bytes) >> 4;
    const size_t n = head & ((1u << bits) - 1), packed = head >> bits & ((1u << bits) - 1);
    need(n <= 128 * 1024);
    Bytes b = in.take(packed);
    if (kind == 2) huffman.read(b);
    need(huffman.log);
    literals.resize(n);
    if (form == 0) { huffman.decode(b, literals.data(), n); return; }
    size_t part[4] = {b.le(2), b.le(2), b.le(2), 0}, each = (n + 3) / 4, at = 0;
    need(b.left >= part[0] + part[1] + part[2] && n >= 3 * each);
    part[3] = b.left - part[0] - part[1] - part[2];
    for (int i = 0; i < 4; i++) { size_t c = i < 3 ? each : n - 3 * each; huffman.decode(b.take(part[i]), literals.data() + at, c); at += c; }
  }

  static void table(Fse& f, int mode, Bytes& in, const int16_t* share, int symbols, int log, int maxLog, int maxSymbols) {
    if (mode == 0) f.build(share, symbols, log);
    else if (mode == 1) { uint8_t s = in.u8(); need(s < maxSymbols); f.single(s); }
    else if (mode == 2) f.read(in, maxLog, maxSymbols);
    else need(f.log >= 0);
  }

  void block(Bytes in) {
    readLiterals(in);
    uint32_t count = in.u8();
    if (count >= 128) count = count == 255 ? uint32_t(in.le(2)) + 0x7F00 : (count - 128) << 8 | in.u8();
    size_t used = 0;
    if (count) {
      const uint8_t modes = in.u8();
      need(!(modes & 3));
      table(lengths, modes >> 6, in, LENGTH_SHARE, 36, 6, 9, 36);
      table(offsets, modes >> 4 & 3, in, OFFSET_SHARE, 29, 5, 8, 32);
      table(matches, modes >> 2 & 3, in, MATCH_SHARE, 53, 6, 9, 53);
      Backwards bits(in);
      uint32_t l = bits.read(lengths.log), o = bits.read(offsets.log), m = bits.read(matches.log);
      while (count--) {
        const Fse::Entry &le = lengths.table[l], &oe = offsets.table[o], &me = matches.table[m];
        const uint64_t value = (1ull << oe.symbol) + bits.read(oe.symbol);
        const size_t match = MATCH_BASE[me.symbol] + bits.read(MATCH_BITS[me.symbol]);
        const size_t length = LENGTH_BASE[le.symbol] + bits.read(LENGTH_BITS[le.symbol]);
        need(bits.pos >= 0);
        uint32_t offset;
        if (value > 3) { need(value - 3 <= 0xFFFFFFFFu); offset = uint32_t(value - 3); recent[2] = recent[1]; recent[1] = recent[0]; recent[0] = offset; }
        else {
          const int which = int(value) - 1 + (length == 0);
          offset = which < 3 ? recent[which] : recent[0] - 1;
          if (which > 1) recent[2] = recent[1];
          if (which > 0) { recent[1] = recent[0]; recent[0] = offset; }
        }
        need(literals.size() - used >= length);
        put(literals.data() + used, length);
        used += length;
        need(offset && offset <= done && size - done >= match);
        for (size_t i = 0; i < match; i++, done++) out[done] = out[done - offset];  // may overlap itself
        if (count) {
          l = le.base + bits.read(le.bits);
          m = me.base + bits.read(me.bits);
          o = oe.base + bits.read(oe.bits);
          need(bits.pos >= 0);
        }
      }
      need(bits.pos == 0);
    }
    put(literals.data() + used, literals.size() - used);
  }

  void run(Bytes in) {
    need(in.le(4) == 0xFD2FB528);
    const uint8_t head = in.u8();
    const bool whole = head & 32;
    need(!(head & 11));  // no dictionary, no reserved bit
    if (!whole) in.u8();  // window size: we always keep everything
    const int sizeBytes = head >> 6 ? 1 << (head >> 6) : whole;
    in.take(size_t(sizeBytes));  // the archive already says how much comes out
    for (bool last = false; !last; ) {
      const uint32_t h = uint32_t(in.le(3)), n = h >> 3;
      last = h & 1;
      switch (h >> 1 & 3) {
        case 0: { Bytes b = in.take(n); put(b.p, n); break; }
        case 1: { uint8_t v = in.u8(); need(size - done >= n); memset(out + done, v, n); done += n; break; }
        case 2: block(in.take(n)); break;
        default: need(false);
      }
    }
    need(done == size);
  }
};
}  // namespace

bool unzstd(const uint8_t* in, size_t size, uint8_t* out, size_t outSize) {
  try {
    Frame f;
    f.out = out;
    f.size = outSize;
    f.run({in, size});
    return true;
  } catch (const Bad&) { return false; }
}
}  // namespace rocsu
