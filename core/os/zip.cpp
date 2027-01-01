// zlib125: packs and unpacks data, with zlib itself (third_party/zlib). The program sees only the numbers of its z_stream: what zlib remembers is ours,
// so the program's own memory functions are not called. The layout of a stream: zlib's zlib.h, with 32 bits for everything, as in Cemu's zlib125.
#include <map>
#include <memory>
#include "system.h"
#include "../../third_party/zlib/zlib.h"

namespace rocsu {

struct Zip {
  struct Stream { z_stream z{}; ~Stream() { inflateEnd(&z); } };
  std::map<uint32_t, std::shared_ptr<Stream>> streams;  // by the number in the program's stream
  uint32_t last = 0;
};

namespace {

constexpr uint32_t IN = 0, IN_LEFT = 4, IN_ALL = 8, OUT = 0xC, OUT_LEFT = 0x10, OUT_ALL = 0x14, TEXT = 0x18, NUMBER = 0x1C, CHECK = 0x30, SIZE = 0x38;

std::shared_ptr<Zip::Stream> stream(System& o, uint32_t at) {
  if (!at || !o.zip || !o.range(at, SIZE)) return nullptr;
  const auto s = o.zip->streams.find(o.r32(at + NUMBER));
  return s == o.zip->streams.end() ? nullptr : s->second;
}
void begin(System& o, Thread& t, int bits) {
  const uint32_t at = arg(t, 0);
  if (!at) return answer(t, uint32_t(Z_STREAM_ERROR));
  if (!o.range(at, SIZE)) return;
  auto s = std::make_shared<Zip::Stream>();
  const int e = inflateInit2(&s->z, bits);
  o.w32(at + TEXT, 0);
  if (e == Z_OK) {
    if (!o.zip) o.zip = std::make_shared<Zip>();
    o.w32(at + IN_ALL, 0); o.w32(at + OUT_ALL, 0); o.w32(at + CHECK, uint32_t(s->z.adler));
    o.w32(at + NUMBER, ++o.zip->last);
    o.zip->streams[o.zip->last] = s;
  }
  answer(t, uint32_t(e));
}
void unpack(System& o, Thread& t) {  // stream, how
  const uint32_t at = arg(t, 0), in = at ? o.r32(at + IN) : 0, out = at ? o.r32(at + OUT) : 0;
  const int how = int(arg(t, 1));
  const auto s = stream(o, at);
  if (!s) return answer(t, uint32_t(Z_STREAM_ERROR));
  z_stream& z = s->z;
  z.avail_in = o.r32(at + IN_LEFT); z.avail_out = o.r32(at + OUT_LEFT);
  if (!o.range(in, z.avail_in) || !o.range(out, z.avail_out)) return;
  z.next_in = in ? o.mem + in : nullptr; z.next_out = out ? o.mem + out : nullptr;
  const uint32_t had = z.avail_in, room = z.avail_out;
  int e = 0;
  o.aside([&] { e = inflate(&z, how); });
  const uint32_t read = had - z.avail_in, written = room - z.avail_out;
  o.w32(at + IN, in + read); o.w32(at + IN_LEFT, z.avail_in); o.w32(at + IN_ALL, uint32_t(z.total_in));
  o.w32(at + OUT, out + written); o.w32(at + OUT_LEFT, z.avail_out); o.w32(at + OUT_ALL, uint32_t(z.total_out));
  o.w32(at + CHECK, uint32_t(z.adler));
  answer(t, uint32_t(e));
}
void end(System& o, Thread& t) {
  if (!stream(o, arg(t, 0))) return answer(t, uint32_t(Z_STREAM_ERROR));
  o.zip->streams.erase(o.r32(arg(t, 0) + NUMBER));
  o.w32(arg(t, 0) + NUMBER, 0);
  answer(t, Z_OK);
}
void again(System& o, Thread& t) {
  const auto s = stream(o, arg(t, 0));
  if (!s) return answer(t, uint32_t(Z_STREAM_ERROR));
  o.w32(arg(t, 0) + IN_ALL, 0); o.w32(arg(t, 0) + OUT_ALL, 0);
  answer(t, uint32_t(inflateReset(&s->z)));
}
// All at once: where to, {room there, then the size}, from, size.
template <int (*F)(Bytef*, uLongf*, const Bytef*, uLong)> void whole(System& o, Thread& t) {
  const uint32_t to = arg(t, 0), size = arg(t, 1), from = arg(t, 2), length = arg(t, 3);
  if (!o.range(size, 4) || !o.range(from, length)) return;
  uLongf room = o.r32(size);
  if (!o.range(to, room)) return;
  int e = 0;
  o.aside([&] { e = F(o.mem + to, &room, o.mem + from, length); });
  o.w32(size, uint32_t(room));
  answer(t, uint32_t(e));
}

}  // namespace

const System::Function ZIP_FUNCTIONS[] = {
  {"inflateInit_", [](System& o, Thread& t) { begin(o, t, MAX_WBITS); }}, {"inflateInit2_", [](System& o, Thread& t) { begin(o, t, int(arg(t, 1))); }},
  {"inflate", unpack}, {"inflateEnd", end}, {"inflateReset", again},
  {"compress", whole<compress>}, {"uncompress", whole<uncompress>},
  {"compressBound", [](System&, Thread& t) { answer(t, uint32_t(compressBound(arg(t, 0)))); }},
  {"adler32", [](System& o, Thread& t) { if (o.range(arg(t, 1), arg(t, 2))) answer(t, uint32_t(adler32(arg(t, 0), arg(t, 1) ? o.mem + arg(t, 1) : nullptr, arg(t, 2)))); }},
  {"crc32", [](System& o, Thread& t) { if (o.range(arg(t, 1), arg(t, 2))) answer(t, uint32_t(crc32(arg(t, 0), arg(t, 1) ? o.mem + arg(t, 1) : nullptr, arg(t, 2)))); }},
  {nullptr, nullptr}};

}  // namespace rocsu
