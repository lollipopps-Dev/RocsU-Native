// Reads Wii U programs (RPX) and libraries (RPL).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace rocsu {

struct Section {
  std::string name;
  uint32_t type = 0, flags = 0, addr = 0, size = 0;  // size: once unpacked
  uint32_t link = 0, info = 0;
  std::vector<uint8_t> data;                         // empty for "all zeros" sections
};

struct Import {
  std::string module, name;
  bool isData = false;
  uint32_t addr = 0;  // the made-up address calls to it go to
};
struct Export { std::string name; uint32_t addr = 0; bool isData = false; };
struct Reloc { uint32_t type, offset, target; };  // target: final address (symbol + addend)

struct Rpx {
  uint32_t entry = 0;
  uint32_t tlsStart = 0, tlsSize = 0, tlsAlign = 32;       // variables of which every thread gets a copy ("thread-local"): how they begin
  uint32_t smallData = 0, smallData2 = 0, stackSize = 0;  // what registers 13 and 2 point to; the first thread's stack
  std::vector<Section> sections;
  std::vector<Import> imports;
  std::vector<Export> exports;
  std::vector<Reloc> relocs;
  std::map<uint32_t, std::string> functionNames;  // only for programs that kept their symbols

  // Puts all sections into 4 GB guest memory and links imports.
  // Returns an error text, or "" when all went well.
  std::string load(uint8_t* mem) const;
};

constexpr uint32_t R_DTPMOD32 = 68, R_DTPREL32 = 78;  // for thread-local variables: which program, and how far from its beginning
constexpr uint32_t TLS_MODULE = 1;                    // our program's number. 0 is reserved

// Imported functions get addresses here, just below where programs live.
constexpr uint32_t IMPORT_BASE = 0x01000000, IMPORT_STEP = 16, IMPORT_END = 0x01800000;
// System variables get more room, because some are lists.
constexpr uint32_t IMPORT_DATA_BASE = 0x01600000, IMPORT_DATA_STEP = 0x1000;

// Returns an error text, or "" when all went well. Never trusts the file.
std::string readRpx(const std::vector<uint8_t>& file, Rpx& out);

constexpr uint32_t SHT_PROGBITS = 1, SHT_SYMTAB = 2, SHT_STRTAB = 3, SHT_RELA = 4, SHT_NOBITS = 8;
constexpr uint32_t SHT_RPL_EXPORTS = 0x80000001, SHT_RPL_IMPORTS = 0x80000002, SHT_RPL_CRCS = 0x80000003, SHT_RPL_FILEINFO = 0x80000004;
constexpr uint32_t SHF_WRITE = 1, SHF_ALLOC = 2, SHF_EXEC = 4, SHF_TLS = 0x04000000, SHF_DEFLATED = 0x08000000;

}  // namespace rocsu
