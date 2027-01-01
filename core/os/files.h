// The files a program can see: /vol/content (the game's own files, only for reading) and /vol/save (one folder of ours).
// Nothing outside those two can be reached, whatever path a program asks for.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rocsu {

enum class FileError : int32_t {  // the console's numbers
  None = 0, End = -2, TooMany = -3, Exists = -5, NotFound = -6, NotFile = -7, NotFolder = -8, Access = -9, Permission = -10, Full = -12, Media = -17
};

struct FileInfo { bool isFolder = false; uint64_t size = 0; };
struct FolderEntry { std::string name; FileInfo info; };

class OpenFile {
 public:
  virtual ~OpenFile() = default;
  virtual int64_t read(uint64_t at, uint8_t* to, size_t size) = 0;        // bytes read, or -1
  virtual int64_t write(uint64_t, const uint8_t*, size_t) { return -1; }
  virtual uint64_t size() = 0;
};

// One place: a folder on this device, or a game inside a .wua archive. `path` is without the start, like "data/a.bin".
class Place {
 public:
  virtual ~Place() = default;
  virtual FileError look(const std::vector<std::string>& path, FileInfo& out) = 0;
  virtual FileError list(const std::vector<std::string>& path, std::vector<FolderEntry>& out) = 0;
  virtual FileError makeFolder(const std::vector<std::string>&) { return FileError::Permission; }
  virtual FileError remove(const std::vector<std::string>&) { return FileError::Permission; }  // a file, or an empty folder
  virtual FileError rename(const std::vector<std::string>&, const std::vector<std::string>&) { return FileError::Permission; }
  virtual uint64_t room() { return 0; }  // free bytes
  virtual FileError open(const std::vector<std::string>& path, bool write, bool create, bool empty, std::unique_ptr<OpenFile>& out) = 0;
};

struct Files {
  std::unique_ptr<Place> content, save, temporary;  // temporary: next to the saves. Its folders are deleted when the program closes them, or when it starts again
  uint32_t region = 0;  // from the game's meta.xml. 1 Japan, 2 America, 4 Europe; 0: not known
};

std::unique_ptr<Place> folderPlace(const std::string& folder, bool writable);
void removeAll(Place& place, const std::vector<std::string>& path);  // a folder and everything in it
// game: a folder with content and meta, or a .wua file. save: a folder, or "".
std::string openGameFiles(const std::string& game, const std::string& save, Files& out);

// "/vol/content/a/../b" -> {"vol", "content", "b"}. Going above the top stays at the top.
std::vector<std::string> splitPath(const std::string& folder, const std::string& path);

}  // namespace rocsu
