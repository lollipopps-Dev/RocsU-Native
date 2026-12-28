"""Compares our RPX reader with readrpl (a separate program), and unpacked bytes with the linker's own file."""
import hashlib, re, struct, sys
ours, theirs, elf = open(sys.argv[1]).read(), open(sys.argv[2]).read(), open(sys.argv[3], "rb").read()
TYPES = dict(SHT_NULL=0, SHT_PROGBITS=1, SHT_SYMTAB=2, SHT_STRTAB=3, SHT_RELA=4, SHT_NOBITS=8, SHT_RPL_EXPORTS=0x80000001,
             SHT_RPL_IMPORTS=0x80000002, SHT_RPL_CRCS=0x80000003, SHT_RPL_FILEINFO=0x80000004)
RELOCS = dict(NONE=0, ADDR32=1, ADDR16_LO=4, ADDR16_HI=5, ADDR16_HA=6, REL24=10, REL14=11, GHS_REL16_HA=251, GHS_REL16_HI=252, GHS_REL16_LO=253)
bad = []
def same(what, a, b):
    if a != b: bad.append(what); print("DIFFERENT", what, "\n ours  ", a, "\n theirs", b)

same("entry", re.search(r"entry (\w+)", ours)[1], re.search(r"entry\s+= 0x(\w+)", theirs)[1])
a = [(int(n), name, int(t, 16), ad) for n, name, t, ad in re.findall(r"^section (\d+) (\S+) type (\w+) addr (\w+)", ours, re.M)]
b = [(int(n), name.strip() or "-", TYPES[t], ad) for n, name, t, ad in re.findall(r"^\s+\[\s*(\d+)\] (.{20}) (SHT_\w+)\s+(\w{8})", theirs, re.M)]
same("sections", a, b)
rel = [(ad, int(t)) for ad, t in re.findall(r"^reloc (\w+) type (\d+)", ours, re.M)]
their = [(ad, RELOCS[t]) for ad, t in re.findall(r"^\s+(\w{8}) \w{8} (\w+)\s+\w{8} ", theirs, re.M) if t in RELOCS and t != "NONE"]
same("relocations", rel, their)
imports = re.findall(r"^import \w+ (\S+) (\S+)", ours, re.M)
same("imports", imports, [("coreinit", "OSConsoleWrite")])
if "OSConsoleWrite" not in theirs or "coreinit" not in theirs: bad.append("readrpl imports")
shoff, = struct.unpack(">I", elf[32:36])
packed = 0
for i, name in ((1, ".text"), (3, ".rodata"), (5, ".data")):
    off, size = struct.unpack(">II", elf[shoff + i * 40 + 16: shoff + i * 40 + 24])
    m = re.search(rf"^section {i} {re.escape(name)} .* size (\w+) sha256 (\w+)", ours, re.M)
    same(name + " bytes", (int(m[1], 16), m[2]), (size, hashlib.sha256(elf[off:off + size]).hexdigest()))
if not a or not rel: bad.append("nothing compared")
print(f"{len(a)} sections, {len(rel)} relocations, {len(imports)} imports compared")
sys.exit(1 if bad else 0)
