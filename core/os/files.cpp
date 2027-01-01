#include "files.h"
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include "../loader/wua.h"

namespace rocsu {
namespace {

FileError fromErrno() {
  switch (errno) {
    case ENOENT: return FileError::NotFound;
    case ENOTDIR: return FileError::NotFolder;
    case EISDIR: return FileError::NotFile;
    case EEXIST: case ENOTEMPTY: return FileError::Exists;
    case EACCES: case EPERM: case EROFS: return FileError::Permission;
    case ENOSPC: case EDQUOT: return FileError::Full;
    case EMFILE: case ENFILE: return FileError::TooMany;
    default: return FileError::Media;
  }
}

class DeviceFile : public OpenFile {
 public:
  explicit DeviceFile(int f) : f_(f) {}
  ~DeviceFile() override { close(f_); }
  int64_t read(uint64_t at, uint8_t* to, size_t size) override {
    size_t got = 0;
    while (got < size) {
      const ssize_t n = pread(f_, to + got, size - got, off_t(at + got));
      if (n < 0 && errno == EINTR) continue;
      if (n < 0) return -1;
      if (!n) break;
      got += size_t(n);
    }
    return int64_t(got);
  }
  int64_t write(uint64_t at, const uint8_t* from, size_t size) override {
    size_t put = 0;
    while (put < size) {
      const ssize_t n = pwrite(f_, from + put, size - put, off_t(at + put));
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return -1;
      put += size_t(n);
    }
    return int64_t(put);
  }
  uint64_t size() override { struct stat s; return fstat(f_, &s) ? 0 : uint64_t(s.st_size); }
 private:
  int f_;
};

class DeviceFolder : public Place {
 public:
  DeviceFolder(std::string root, bool writable) : root_(std::move(root)), writable_(writable) {}
  FileError look(const std::vector<std::string>& path, FileInfo& out) override {
    std::string at;
    struct stat s;
    if (FileError e = find(path, at, s); e != FileError::None) return e;
    out.isFolder = S_ISDIR(s.st_mode);
    out.size = out.isFolder ? 0 : uint64_t(s.st_size);
    return FileError::None;
  }
  FileError list(const std::vector<std::string>& path, std::vector<FolderEntry>& out) override {
    std::string at;
    struct stat s;
    if (FileError e = find(path, at, s); e != FileError::None) return e;
    if (!S_ISDIR(s.st_mode)) return FileError::NotFolder;
    DIR* d = opendir(at.c_str());
    if (!d) return fromErrno();
    while (dirent* e = readdir(d)) {
      const std::string name = e->d_name;
      if (name == "." || name == ".." || lstat((at + "/" + name).c_str(), &s) || !(S_ISDIR(s.st_mode) || S_ISREG(s.st_mode))) continue;
      out.push_back({name, {bool(S_ISDIR(s.st_mode)), S_ISDIR(s.st_mode) ? 0 : uint64_t(s.st_size)}});
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const FolderEntry& a, const FolderEntry& b) { return a.name < b.name; });  // the same order every time
    return FileError::None;
  }
  FileError open(const std::vector<std::string>& path, bool write, bool create, bool empty, std::unique_ptr<OpenFile>& out) override {
    if (write && !writable_) return FileError::Permission;
    std::string at;
    struct stat s;
    FileError e = find(path, at, s);
    if (e == FileError::NotFound && create) {
      if (e = findAbove(path, at); e != FileError::None) return e;
    } else if (e != FileError::None) return e;
    else if (!S_ISREG(s.st_mode)) return FileError::NotFile;
    const int f = ::open(at.c_str(), (write ? O_RDWR : O_RDONLY) | (create ? O_CREAT : 0) | (empty ? O_TRUNC : 0) | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (f < 0) return fromErrno();
    out = std::make_unique<DeviceFile>(f);
    return FileError::None;
  }
  FileError makeFolder(const std::vector<std::string>& path) override {
    if (!writable_) return FileError::Permission;
    std::string at;
    struct stat s;
    if (find(path, at, s) == FileError::None) return FileError::Exists;
    if (FileError e = findAbove(path, at); e != FileError::None) return e;
    return mkdir(at.c_str(), 0700) ? fromErrno() : FileError::None;
  }
  FileError remove(const std::vector<std::string>& path) override {
    if (!writable_ || path.empty()) return FileError::Permission;
    std::string at;
    struct stat s;
    if (FileError e = find(path, at, s); e != FileError::None) return e;
    return (S_ISDIR(s.st_mode) ? rmdir(at.c_str()) : unlink(at.c_str())) ? fromErrno() : FileError::None;
  }
  FileError rename(const std::vector<std::string>& from, const std::vector<std::string>& to) override {
    if (!writable_ || from.empty() || to.empty()) return FileError::Permission;
    std::string a, b;
    struct stat s, there;
    if (FileError e = find(from, a, s); e != FileError::None) return e;
    if (find(to, b, there) == FileError::None) { if (a != b) return FileError::Exists; }  // only other capital letters: that is no other file
    if (FileError e = findAbove(to, b); e != FileError::None) return e;
    return ::rename(a.c_str(), b.c_str()) ? fromErrno() : FileError::None;
  }
  uint64_t room() override { struct statvfs s; return statvfs(root_.c_str(), &s) ? 0 : uint64_t(s.f_bavail) * s.f_frsize; }

 private:
  // Where something new with this path would be.
  FileError findAbove(const std::vector<std::string>& path, std::string& at) {
    if (path.empty()) return FileError::NotFile;
    struct stat s;
    if (FileError e = find({path.begin(), path.end() - 1}, at, s); e != FileError::None) return e;
    if (!S_ISDIR(s.st_mode)) return FileError::NotFolder;
    at += "/" + path.back();
    return FileError::None;
  }
  // The console does not care about capital letters, Android's folders may. Links are not followed: they could lead outside.
  FileError find(const std::vector<std::string>& path, std::string& at, struct stat& s) {
    at = root_;
    if (stat(at.c_str(), &s)) return fromErrno();
    for (const std::string& name : path) {
      if (!S_ISDIR(s.st_mode)) return FileError::NotFolder;
      std::string next = at + "/" + name;
      if (lstat(next.c_str(), &s)) {
        if (errno != ENOENT) return fromErrno();
        DIR* d = opendir(at.c_str());
        if (!d) return fromErrno();
        bool found = false;
        while (dirent* e = found ? nullptr : readdir(d)) if (!strcasecmp(e->d_name, name.c_str())) next = at + "/" + e->d_name, found = true;
        closedir(d);
        if (!found || lstat(next.c_str(), &s)) return FileError::NotFound;
      }
      if (!S_ISDIR(s.st_mode) && !S_ISREG(s.st_mode)) return FileError::NotFound;
      at = next;
    }
    return FileError::None;
  }
  const std::string root_;
  const bool writable_;
};

class ArchiveFile : public OpenFile {
 public:
  ArchiveFile(std::shared_ptr<Wua> w, Wua::Entry e) : w_(std::move(w)), e_(std::move(e)) {}
  int64_t read(uint64_t at, uint8_t* to, size_t size) override {
    if (at >= e_.size) return 0;
    size = size_t(std::min<uint64_t>(size, e_.size - at));
    return w_->read(e_, at, to, size) ? int64_t(size) : -1;
  }
  uint64_t size() override { return e_.size; }
 private:
  std::shared_ptr<Wua> w_;
  const Wua::Entry e_;
};

// The content folders of a game and its update. The update comes first.
class ArchiveFolders : public Place {
 public:
  ArchiveFolders(std::shared_ptr<Wua> w, std::vector<Wua::Entry> roots) : w_(std::move(w)), roots_(std::move(roots)) {}
  FileError look(const std::vector<std::string>& path, FileInfo& out) override {
    Wua::Entry e;
    if (!find(path, e)) return FileError::NotFound;
    out = {!e.isFile, e.isFile ? e.size : 0};
    return FileError::None;
  }
  FileError list(const std::vector<std::string>& path, std::vector<FolderEntry>& out) override {
    bool any = false, file = false;
    for (const Wua::Entry& root : roots_) {
      Wua::Entry folder = root;
      if (!walk(path, folder)) continue;
      if (folder.isFile) { file = true; continue; }
      any = true;
      for (const Wua::Entry& e : w_->list(folder))
        if (std::none_of(out.begin(), out.end(), [&](const FolderEntry& x) { return !strcasecmp(x.name.c_str(), e.name.c_str()); })) out.push_back({e.name, {!e.isFile, e.isFile ? e.size : 0}});
    }
    return any ? FileError::None : file ? FileError::NotFolder : FileError::NotFound;
  }
  FileError open(const std::vector<std::string>& path, bool write, bool, bool, std::unique_ptr<OpenFile>& out) override {
    if (write) return FileError::Permission;
    Wua::Entry e;
    if (!find(path, e)) return FileError::NotFound;
    if (!e.isFile) return FileError::NotFile;
    out = std::make_unique<ArchiveFile>(w_, e);
    return FileError::None;
  }

 private:
  bool walk(const std::vector<std::string>& path, Wua::Entry& at) const {
    for (const std::string& name : path) {
      std::vector<Wua::Entry> in = w_->list(at);
      const Wua::Entry* e = w_->find(in, name);
      if (!e) return false;
      at = Wua::Entry(*e);
    }
    return true;
  }
  bool find(const std::vector<std::string>& path, Wua::Entry& out) const {
    for (const Wua::Entry& root : roots_) if (Wua::Entry e = root; walk(path, e)) { out = e; return true; }
    return false;
  }
  std::shared_ptr<Wua> w_;
  std::vector<Wua::Entry> roots_;
};

uint32_t regionOf(const std::string& xml) {  // <region type="hexBinary" length="4">00000002</region>
  size_t at = xml.find("<region");
  if (at == std::string::npos || (at = xml.find('>', at)) == std::string::npos) return 0;
  const uint32_t r = uint32_t(strtoul(xml.c_str() + at + 1, nullptr, 16));
  return r & 2 ? 2 : r & 4 ? 4 : r & 1;  // a game for all regions says "all": then America
}

}  // namespace

std::unique_ptr<Place> folderPlace(const std::string& folder, bool writable) { return std::make_unique<DeviceFolder>(folder, writable); }

void removeAll(Place& place, const std::vector<std::string>& path) {
  std::vector<FolderEntry> in;
  if (place.list(path, in) == FileError::None) for (const FolderEntry& e : in) {
    std::vector<std::string> next = path;
    next.push_back(e.name);
    removeAll(place, next);
  }
  if (!path.empty()) place.remove(path);
}

std::string openGameFiles(const std::string& game, const std::string& save, Files& out) {
  struct stat s;
  if (stat(game.c_str(), &s)) return "cannot open the game's files";
  std::string xml;
  if (S_ISDIR(s.st_mode)) {
    out.content = folderPlace(game + "/content", false);
    std::unique_ptr<OpenFile> f;
    if (folderPlace(game, false)->open({"meta", "meta.xml"}, false, false, false, f) == FileError::None && f->size() < 1000000) {
      xml.resize(size_t(f->size()));
      f->read(0, reinterpret_cast<uint8_t*>(xml.data()), xml.size());
    }
  } else {
    auto w = std::make_shared<Wua>();
    if (std::string e = w->open(game.c_str()); !e.empty()) return e;
    std::vector<Wua::Entry> contents;
    for (const Wua::Entry& title : w->gameFolders()) {
      std::vector<Wua::Entry> parts = w->list(title);
      if (const Wua::Entry* c = w->find(parts, "content"); c && !c->isFile) contents.push_back(*c);
      if (const Wua::Entry* m = w->find(parts, "meta"); m && xml.empty()) {
        std::vector<Wua::Entry> in = w->list(*m);
        std::vector<uint8_t> bytes;
        if (const Wua::Entry* x = w->find(in, "meta.xml"); x && x->size < 1000000 && w->read(*x, bytes).empty()) xml.assign(bytes.begin(), bytes.end());
      }
    }
    out.content = std::make_unique<ArchiveFolders>(w, contents);
  }
  out.region = regionOf(xml);
  if (!save.empty()) {
    mkdir(save.c_str(), 0700);
    if (stat(save.c_str(), &s) || !S_ISDIR(s.st_mode)) return "cannot make the folder for saves";
    out.save = folderPlace(save, true);
    const std::string temporary = save + ".temp";
    mkdir(temporary.c_str(), 0700);
    if (!lstat(temporary.c_str(), &s) && S_ISDIR(s.st_mode)) { out.temporary = folderPlace(temporary, true); removeAll(*out.temporary, {}); }  // left from a run that was stopped
  }
  return "";
}

std::vector<std::string> splitPath(const std::string& folder, const std::string& path) {
  std::vector<std::string> out;
  auto add = [&](const std::string& p) {
    size_t at = 0;
    while (at < p.size()) {
      const size_t end = std::min(p.find('/', at), p.size());
      const std::string part = p.substr(at, end - at);
      at = end + 1;
      if (part.empty() || part == ".") continue;
      if (part != "..") out.push_back(part);
      else if (!out.empty()) out.pop_back();
    }
  };
  if (path.empty() || path[0] != '/') add(folder);
  add(path);
  return out;
}

}  // namespace rocsu
