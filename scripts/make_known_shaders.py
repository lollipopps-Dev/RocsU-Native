#!/usr/bin/env python3
"""Makes runtime/gfx/known_shaders.inc: our own test shaders as SPIR-V, found by the fingerprint of their Wii U code.
Needs glslangValidator. Only for shaders of our own programs, never for a game's."""
import hashlib, os, struct, subprocess, sys, tempfile
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "runtime", "gfx")
# The same words as in tests/homebrew/triangle.c. On the console, shader code is little-endian.
SHADERS = [("color.vert", [0x00000000, 0x89800000, 0x0000A03C, 0x94000688, 0x00014000, 0x94200688]),
           ("color.frag", [0x00000000, 0x94200688])]
out = "// Made by scripts/make_known_shaders.py from runtime/gfx/shaders. Do not change by hand.\n"
table = ""
for name, words in SHADERS:
    with tempfile.TemporaryDirectory() as t:
        f = os.path.join(t, "s.spv")
        subprocess.run(["glslangValidator", "-V", "--quiet", os.path.join(root, "shaders", name), "-o", f], check=True)
        d = open(f, "rb").read()
    code = struct.unpack(f"<{len(d)//4}I", d)
    c = name.replace(".", "_").upper()
    out += f"static const uint32_t {c}[] = {{\n" + "".join("  " + ", ".join(f"0x{w:x}" for w in code[i:i+12]) + ",\n" for i in range(0, len(code), 12)) + "};\n"
    table += f'  {{"{name}", "{hashlib.sha256(struct.pack(f"<{len(words)}I", *words)).hexdigest()}", {c}, sizeof {c} / 4}},\n'
out += "static const rocsu::gfx::KnownShader KNOWN_SHADERS[] = {\n" + table + "};\n"
file = os.path.join(root, "known_shaders.inc")
if sys.argv[1:] == ["check"]:  # everything but the numbers of the compiler's version, which differ from PC to PC
    def core(s): return [l for l in s.split("\n") if '", "' in l] + [str(len(l.split())) for l in s.split("\n")]
    sys.exit(0 if core(open(file).read()) == core(out) else "known_shaders.inc does not fit runtime/gfx/shaders. Run scripts/make_known_shaders.py")
open(file, "w").write(out)
