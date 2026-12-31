// The console's file functions. Layouts and numbers: wut's headers. Behaviour: learned from Cemu's coreinit_FS and iosu_fsa.
// A read is done at once instead of in the background, so a program cannot see it halfway.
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
void done(System& o, Thread& t, FileError e, uint32_t handled) {
  o.lastFileError = e;
  answer(t, uint32_t(e));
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
  w.path.erase(w.path.begin(), w.path.begin() + 2);
  return w;
}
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
  FileError e = x.top ? FileError::NotFile : !x.place ? FileError::NotFound : x.place->open(x.path, h.canWrite, !r, w, h.file);
  if (e == FileError::None && o.handles.size() >= 1000) e = FileError::TooMany;
  if (e == FileError::None) { o.w32(arg(t, 4), ++o.lastHandle); o.handles[o.lastHandle] = std::move(h); }
  done(o, t, e, arg(t, 5));
}
void close(System& o, Thread& t) { done(o, t, o.handles.erase(arg(t, 2)) ? FileError::None : FileError::NotFound, arg(t, 3)); }

void move(System& o, Thread& t, bool write) {  // client, command, memory, size of one, how many, handle, flags, errors handled
  const uint32_t buffer = arg(t, 2), one = arg(t, 3);
  const uint64_t size = uint64_t(one) * arg(t, 4);
  System::Handle* h = handle(o, arg(t, 5));
  if (!h || !h->file) return done(o, t, FileError::NotFound, arg(t, 7));
  if (!(write ? h->canWrite : h->canRead)) return done(o, t, FileError::Permission, arg(t, 7));
  if (!one || !size) return done(o, t, FileError::None, arg(t, 7));
  if (!o.range(buffer, size)) return;
  if (write && h->append) h->at = h->file->size();
  const Doing doing(Work::Files);
  const int64_t n = write ? h->file->write(h->at, o.mem + buffer, size_t(size)) : h->file->read(h->at, o.mem + buffer, size_t(size));
  if (n < 0) return done(o, t, FileError::Media, arg(t, 7));
  h->at += uint64_t(n);
  if (!write) o.touched(buffer, uint64_t(n));
  done(o, t, FileError::None, 0);
  answer(t, uint32_t(uint64_t(n) / one));  // how many whole ones
}

void stat(System& o, Thread& t) {  // client, command, path, where to, errors handled
  const Where x = where(o, arg(t, 2));
  FileInfo i;
  FileError e = FileError::NotFound;
  if (x.top) i.isFolder = true, e = FileError::None;
  else if (x.place) e = x.place->look(x.path, i);
  if (e == FileError::None) writeStat(o, arg(t, 3), i);
  done(o, t, e, arg(t, 4));
}

void nothingToDo(System&, Thread& t) { answer(t, 0); }

}  // namespace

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
  {"FSGetLastErrorCodeForViewer", nothingToDo, true},
  {"FSGetCwd", [](System& o, Thread& t) {  // client, command, text, size, errors handled
    if (!arg(t, 3) || !o.range(arg(t, 2), arg(t, 3))) return;
    const size_t n = std::min<size_t>(o.folder.size(), arg(t, 3) - 1);
    memcpy(o.mem + arg(t, 2), o.folder.data(), n);
    o.mem[arg(t, 2) + n] = 0;
    answer(t, 0);
  }},
  {"FSOpenFile", open},
  {"FSCloseFile", close},
  {"FSReadFile", [](System& o, Thread& t) { move(o, t, false); }},
  {"FSWriteFile", [](System& o, Thread& t) { move(o, t, true); }},
  {"FSSetPosFile", [](System& o, Thread& t) {  // client, command, handle, place, errors handled
    System::Handle* h = handle(o, arg(t, 2));
    if (h) h->at = arg(t, 3);
    done(o, t, h ? FileError::None : FileError::NotFound, arg(t, 4));
  }},
  {"FSGetStat", stat},
  {"FSGetStatFile", [](System& o, Thread& t) {
    System::Handle* h = handle(o, arg(t, 2));
    if (h && h->file) writeStat(o, arg(t, 3), {false, h->file->size()});
    done(o, t, h && h->file ? FileError::None : FileError::NotFound, arg(t, 4));
  }},
  {"FSOpenDir", [](System& o, Thread& t) {  // client, command, path, where to put the handle, errors handled
    const Where x = where(o, arg(t, 2));
    System::Handle h;
    FileError e = FileError::NotFound;
    if (x.place) e = x.place->list(x.path, h.entries);
    if (e == FileError::None) { o.w32(arg(t, 3), ++o.lastHandle); o.handles[o.lastHandle] = std::move(h); }
    done(o, t, e, arg(t, 4));
  }},
  {"FSReadDir", [](System& o, Thread& t) {  // client, command, handle, entry, errors handled
    System::Handle* h = handle(o, arg(t, 2));
    if (!h || h->file) return done(o, t, FileError::NotFound, arg(t, 4));
    if (h->at >= h->entries.size()) return done(o, t, FileError::End, arg(t, 4));
    const FolderEntry& e = h->entries[size_t(h->at++)];
    writeStat(o, arg(t, 3), e.info);
    char name[256] = {};
    memcpy(name, e.name.data(), std::min<size_t>(e.name.size(), 255));
    if (o.range(arg(t, 3), 0x164)) memcpy(o.mem + arg(t, 3) + 0x64, name, sizeof name);
    done(o, t, FileError::None, 0);
  }},
  {"FSCloseDir", close},
  {nullptr, nullptr}};

}  // namespace rocsu
