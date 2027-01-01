// The console's file functions. Layouts and numbers: wut's headers. Behaviour: learned from Cemu's coreinit_FS and iosu_fsa.
// Small work is done at once by the thread that asks, and the other cores go on in the meantime. Large pieces can take longer than a picture: helpers read and
// write them, so that the program's other threads on the same core go on as well.
#include <algorithm>
#include <cstring>
#include "../timing.h"
#include "files.h"
#include "system.h"

namespace rocsu {
namespace {

// What went wrong, as a bit. A program says which errors it can handle.
uint32_t flagOf(FileError e) {
  switch (e) {
    case FileError::TooMany: return 1;
    case FileError::Exists: return 4;
    case FileError::NotFound: return 8;
    case FileError::NotFile: return 0x10;
    case FileError::NotFolder: return 0x20;
    case FileError::Access: return 0x40;
    case FileError::Permission: return 0x80;
    case FileError::Full: return 0x200;
    default: return 0;
  }
}
// Where the answer goes: to the thread that called; or, if it does not want to wait, to a function of the program.
struct Reply {
  Thread* waits = nullptr;
  uint32_t function = 0, client = 0, command = 0, value = 0;
  void operator()(System& o, uint32_t v) const { if (waits) answer(*waits, v); else o.callLater(function, {client, command, v, value}); }
};
void done(System& o, const Reply& r, FileError e, uint32_t handled, uint32_t value = 0) {  // value: the answer if all went well
  o.lastFileError = e;
  r(o, e == FileError::None ? value : uint32_t(e));
  if (e == FileError::None || e == FileError::End || (flagOf(e) & handled)) return;
  // On the console the program is stopped here for good, with an error message on the screen.
  o.fail("the game met a file error that it cannot handle: " + std::to_string(int32_t(e)) + ". Is the dump complete?");
}

struct Where { Place* place = nullptr; std::vector<std::string> path; bool top = false; };
Where where(System& o, uint32_t text) {
  Where w;
  w.path = splitPath(o.folder, o.text(text, 640));
  if (w.path.size() < 2) { w.top = true; return w; }
  if (strcasecmp(w.path[0].c_str(), "vol")) return w;
  if (o.files && !strcasecmp(w.path[1].c_str(), "content")) w.place = o.files->content.get();
  if (o.files && !strcasecmp(w.path[1].c_str(), "save")) w.place = o.files->save.get();
  if (o.files && !strcasecmp(w.path[1].c_str(), "storage_temp")) w.place = o.files->temporary.get();
  w.path.erase(w.path.begin(), w.path.begin() + 2);
  return w;
}
// Work with files that needs nothing of the system.
template <class F> void aside(System& o, F f) { const Doing doing(Work::Files); o.aside(f); }
System::Handle* handle(System& o, uint32_t n) { auto h = o.handles.find(n); return h == o.handles.end() ? nullptr : &h->second; }

void writeStat(System& o, uint32_t to, const FileInfo& i) {
  if (!o.range(to, 0x64)) return;
  memset(o.mem + to, 0, 0x64);
  o.w32(to, i.isFolder ? 0x80000000 : 0x01000000);
  o.w32(to + 4, 0x777);
  o.w32(to + 0x10, uint32_t(i.size));  // must be 0 for folders: some games read whatever has a size
  o.w32(to + 0x14, uint32_t(i.size));
}

void open(System& o, Thread& t) {  // client, command, path, mode, where to put the handle, errors handled
  const std::string mode = o.text(arg(t, 3), 8);
  const bool plus = mode.find('+') != std::string::npos, r = mode[0] == 'r', w = mode[0] == 'w', a = mode[0] == 'a';
  if (!r && !w && !a) return o.fail("a file was opened in a way we do not know");
  System::Handle h;
  h.append = a;
  h.canRead = r || plus;
  h.canWrite = !r || plus;
  const Where x = where(o, arg(t, 2));
  FileError e = x.top ? FileError::NotFile : FileError::NotFound;
  if (x.place) aside(o, [&] { std::unique_ptr<OpenFile> f; e = x.place->open(x.path, h.canWrite, !r, w, f); h.file = std::move(f); });
  if (e == FileError::None && o.handles.size() >= 1000) e = FileError::TooMany;
  if (e == FileError::None) { o.w32(arg(t, 4), ++o.lastHandle); o.handles[o.lastHandle] = std::move(h); }
  done(o, {&t}, e, arg(t, 5));
}
void close(System& o, Thread& t) { done(o, {&t}, o.handles.erase(arg(t, 2)) ? FileError::None : FileError::NotFound, arg(t, 3)); }

// client, command, memory, size of one, how many, [place in the file,] handle, flags, errors handled
constexpr uint64_t LARGE = 32 << 10;  // from this size on, a helper does it
void move(System& o, Thread& t, const Reply& r, bool write, bool withPlace = false) {
  const uint32_t buffer = arg(t, 2), one = arg(t, 3), number = arg(t, 5 + withPlace), handled = withPlace ? onStack(o, t, 0) : arg(t, 7);
  const uint64_t size = uint64_t(one) * arg(t, 4);
  System::Handle* h = handle(o, number);
  if (!h || !h->file) return done(o, r, FileError::NotFound, handled);
  if (!(write ? h->canWrite : h->canRead)) return done(o, r, FileError::Permission, handled);
  if (withPlace) h->at = arg(t, 5);
  if (!one || !size) return done(o, r, FileError::None, handled);
  if (!o.range(buffer, size)) return;
  const std::shared_ptr<OpenFile> file = h->file;
  const auto after = [&o, r, buffer, one, handled, write](int64_t n) {
    if (n < 0) return done(o, r, FileError::Media, handled);
    if (!write) o.touched(buffer, uint64_t(n));
    done(o, r, FileError::None, 0, uint32_t(uint64_t(n) / one));  // how many whole ones
  };
  if (write && h->append) {  // its end must not move while we look for it
    const Doing doing(Work::Files);
    const int64_t n = file->write(h->at = file->size(), o.mem + buffer, size_t(size));
    if (n > 0) h->at += uint64_t(n);
    return after(n);
  }
  const uint64_t from = h->at;
  h->at += size;  // now, so that another thread's read goes on after this one
  const auto n = std::make_shared<int64_t>(0);
  const auto work = [=, mem = o.mem] { *n = write ? file->write(from, mem + buffer, size_t(size)) : file->read(from, mem + buffer, size_t(size)); };
  const auto then = [=, &o] {
    System::Handle* h;
    if (uint64_t(std::max<int64_t>(*n, 0)) != size && (h = handle(o, number)) && h->file == file && h->at == from + size) h->at = from + uint64_t(std::max<int64_t>(*n, 0));
    after(*n);
  };
  if (size >= LARGE) return o.besides(r.waits, number, work, then);
  aside(o, work);
  then();
}

void stat(System& o, Thread& t) {  // client, command, path, where to, errors handled
  const Where x = where(o, arg(t, 2));
  FileInfo i;
  FileError e = FileError::NotFound;
  if (x.top) i.isFolder = true, e = FileError::None;
  else if (x.place) aside(o, [&] { e = x.place->look(x.path, i); });
  if (e == FileError::None) writeStat(o, arg(t, 3), i);
  done(o, {&t}, e, arg(t, 4));
}

void nothingToDo(System&, Thread& t) { answer(t, 0); }

// A game that does not want to wait gives a function, or a queue for messages. The work is done at once, and the news of it comes in the usual way.
template <void WORK(System&, Thread&, const Reply&)> void later(System& o, Thread& t, uint32_t how) {  // how: {function, its value, queue}
  const uint32_t client = arg(t, 0), command = arg(t, 1), function = o.r32(how), value = o.r32(how + 4), queue = o.r32(how + 8);
  if (!function == !queue) return o.fail("a file function without a way to tell that it is done");
  if (queue) return o.fail("this game cannot run yet: a file function that answers with a message");
  WORK(o, t, {nullptr, function, client, command, value});
  answer(t, 0);
}

void change(System& o, Thread& t, FileError (*work)(Place&, const std::vector<std::string>&)) {  // client, command, path, errors handled
  const Where x = where(o, arg(t, 2));
  done(o, {&t}, x.place ? work(*x.place, x.path) : x.top ? FileError::Permission : FileError::NotFound, arg(t, 3));
}

}  // namespace

void renameFile(System& o, Thread& t, uint32_t from, uint32_t to, uint32_t handled) {
  const Where a = where(o, from), b = where(o, to);
  done(o, {&t}, !a.place || !b.place ? FileError::NotFound : a.place != b.place ? FileError::Permission : a.place->rename(a.path, b.path), handled);
}

const System::Function FILE_FUNCTIONS[] = {
  {"FSInit", nothingToDo}, {"FSShutdown", nothingToDo}, {"FSAddClient", nothingToDo}, {"FSDelClient", nothingToDo},
  {"FSInitCmdBlock", [](System& o, Thread& t) { if (arg(t, 0) && o.range(arg(t, 0), 0xA80)) memset(o.mem + arg(t, 0), 0, 0xA80); }},
  {"FSSetCmdPriority", nothingToDo},  // our reads never wait for each other
  {"FSSetStateChangeNotification", [](System&, Thread&) {}},  // tells when a disc is taken out. That cannot happen here
  {"FSGetVolumeState", [](System&, Thread& t) { answer(t, 1); }},  // ready
  {"FSGetLastError", [](System& o, Thread& t) {
    static const std::pair<FileError, int32_t> numbers[] = {{FileError::End, -0x30004}, {FileError::TooMany, -0x30013}, {FileError::Exists, -0x30016}, {FileError::NotFound, -0x30017},
      {FileError::NotFile, -0x30028}, {FileError::NotFolder, -0x30029}, {FileError::Access, -0x30019}, {FileError::Permission, -0x3001A}, {FileError::Full, -0x3001C}, {FileError::Media, -0x30041}};
    answer(t, 0);
    for (auto& [e, n] : numbers) if (e == o.lastFileError) answer(t, uint32_t(n));
  }},
  {"FSGetLastErrorCodeForViewer", nothingToDo, true}, {"FSGetErrorCodeForViewer", nothingToDo, true},
  {"FSFlushQuota", nothingToDo},
  {"FSChangeDir", [](System& o, Thread& t) {  // client, command, folder, errors handled
    const Where w = where(o, arg(t, 2));
    FileInfo i;
    FileError e = w.top ? FileError::None : w.place ? w.path.empty() ? FileError::None : w.place->look(w.path, i) : FileError::NotFound;
    if (e == FileError::None && !w.top && !w.path.empty() && !i.isFolder) e = FileError::NotFolder;
    if (e == FileError::None) {
      const std::vector<std::string> all = splitPath(o.folder, o.text(arg(t, 2), 640));
      o.folder.clear();
      for (const std::string& part : all) o.folder += "/" + part;
      if (all.empty()) o.folder = "/";
    }
    done(o, {&t}, e, arg(t, 3));
  }},
  {"FSGetCwd", [](System& o, Thread& t) {  // client, command, text, size, errors handled
    if (!arg(t, 3) || !o.range(arg(t, 2), arg(t, 3))) return;
    const size_t n = std::min<size_t>(o.folder.size(), arg(t, 3) - 1);
    memcpy(o.mem + arg(t, 2), o.folder.data(), n);
    o.mem[arg(t, 2) + n] = 0;
    answer(t, 0);
  }},
  {"FSOpenFile", open},
  {"FSCloseFile", close},
  {"FSReadFile", [](System& o, Thread& t) { move(o, t, {&t}, false); }},
  {"FSWriteFile", [](System& o, Thread& t) { move(o, t, {&t}, true); }},
  {"FSSetPosFile", [](System& o, Thread& t) {  // client, command, handle, place, errors handled
    System::Handle* h = handle(o, arg(t, 2));
    if (h) h->at = arg(t, 3);
    done(o, {&t}, h ? FileError::None : FileError::NotFound, arg(t, 4));
  }},
  {"FSReadFileWithPos", [](System& o, Thread& t) { move(o, t, {&t}, false, true); }},
  {"FSReadFileWithPosAsync", [](System& o, Thread& t) { later<[](System& o, Thread& t, const Reply& r) { move(o, t, r, false, true); }>(o, t, onStack(o, t, 1)); }},
  {"FSWriteFileWithPos", [](System& o, Thread& t) { move(o, t, {&t}, true, true); }},
  {"FSFlushFile", [](System& o, Thread& t) { done(o, {&t}, handle(o, arg(t, 2)) ? FileError::None : FileError::NotFound, arg(t, 3)); }},  // a write is never kept waiting
  {"FSMakeDir", [](System& o, Thread& t) { change(o, t, [](Place& p, const std::vector<std::string>& path) { return path.empty() ? FileError::Exists : p.makeFolder(path); }); }},
  {"FSRemove", [](System& o, Thread& t) { change(o, t, [](Place& p, const std::vector<std::string>& path) { return p.remove(path); }); }},
  {"FSRename", [](System& o, Thread& t) { renameFile(o, t, arg(t, 2), arg(t, 3), arg(t, 4)); }},  // client, command, from, to, errors handled
  {"FSGetStat", stat},
  {"FSGetStatFile", [](System& o, Thread& t) {
    System::Handle* h = handle(o, arg(t, 2));
    if (h && h->file) writeStat(o, arg(t, 3), {false, h->file->size()});
    done(o, {&t}, h && h->file ? FileError::None : FileError::NotFound, arg(t, 4));
  }},
  {"FSOpenDir", [](System& o, Thread& t) {  // client, command, path, where to put the handle, errors handled
    const Where x = where(o, arg(t, 2));
    System::Handle h;
    FileError e = FileError::NotFound;
    if (x.place) aside(o, [&] { e = x.place->list(x.path, h.entries); });
    if (e == FileError::None) { o.w32(arg(t, 3), ++o.lastHandle); o.handles[o.lastHandle] = std::move(h); }
    done(o, {&t}, e, arg(t, 4));
  }},
  {"FSReadDir", [](System& o, Thread& t) {  // client, command, handle, entry, errors handled
    System::Handle* h = handle(o, arg(t, 2));
    if (!h || h->file) return done(o, {&t}, FileError::NotFound, arg(t, 4));
    if (h->at >= h->entries.size()) return done(o, {&t}, FileError::End, arg(t, 4));
    const FolderEntry& e = h->entries[size_t(h->at++)];
    writeStat(o, arg(t, 3), e.info);
    char name[256] = {};
    memcpy(name, e.name.data(), std::min<size_t>(e.name.size(), 255));
    if (o.range(arg(t, 3), 0x164)) memcpy(o.mem + arg(t, 3) + 0x64, name, sizeof name);
    done(o, {&t}, FileError::None, 0);
  }},
  {"FSCloseDir", close},
  {nullptr, nullptr}};

}  // namespace rocsu
