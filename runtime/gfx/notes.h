// A file on the device that remembers work for the next run of the same game: pieces of data, one after the other. New ones are only added at the end.
// It is made from the game, so it stays on the device, next to the build. Everything in it can be made again: whenever something is wrong, it starts empty.
#pragma once
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <type_traits>
#include <vector>
#include "shader.h"

namespace rocsu::gfx {

class Notes {
 public:
  // The good pieces of the file. While they are being tried out, the file has another name: if one of them makes the driver crash, the next run starts
  // without them. trust() ends that. Before it, write() does nothing.
  std::vector<std::string> open(const std::string& path);
  void trust();
  void add(std::string piece);  // any thread
  void write();                 // any thread. Adds the new pieces to the file

 private:
  std::mutex lock_;
  std::string path_, news_;
  uint64_t good_ = 0;  // so many bytes of the file are right
  bool trusted_ = false;
};

// Packs values into such a piece, and gets them out again.
struct Pack {
  std::string out;
  template <class T> void operator()(const T& v) { static_assert(std::is_trivially_copyable_v<T>); out.append(reinterpret_cast<const char*>(&v), sizeof v); }
  template <class T> void operator()(const std::vector<T>& v) { static_assert(std::is_trivially_copyable_v<T>); (*this)(uint32_t(v.size())); out.append(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(T)); }
  void operator()(const std::string& v) { (*this)(uint32_t(v.size())); out += v; }
};
struct Unpack {
  const std::string& in;
  size_t at = 0;
  bool good = true;
  bool take(void* to, size_t n) { if (!good || in.size() - at < n) return good = false; if (n) memcpy(to, in.data() + at, n); at += n; return true; }
  template <class T> void operator()(T& v) { static_assert(std::is_trivially_copyable_v<T>); take(&v, sizeof v); }
  template <class T> void operator()(std::vector<T>& v) { uint32_t n = 0; (*this)(n); if (!good || (in.size() - at) / sizeof(T) < n) { good = false; return; } v.resize(n); take(v.data(), n * sizeof(T)); }
  void operator()(std::string& v) { uint32_t n = 0; (*this)(n); if (!good || in.size() - at < n) { good = false; return; } v.assign(in, at, n); at += n; }
  bool all() const { return good && at == in.size(); }
};
template <class Way, class S> void each(Way& way, S& s) { way(s.code); way(s.name); way(s.blocks); way(s.registers); way(s.readsVertices); way(s.samplings); way(s.outputs); }  // of a Shader

uint64_t fingerprint(const void* data, size_t size);

}  // namespace rocsu::gfx
