#!/usr/bin/env python3
"""Makes tests/shaders/compiled.inc from cases.h and cube.inc from cube.h, textured.inc from textured.h: shaders made by LLVM's compiler for AMD's R700 chips (clang, opt, llc 18).
RocsU's translator is tested against somebody else's idea of these chips this way. The results are committed, so the tests do not need LLVM."""
import os, re, struct, subprocess, sys, tempfile
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
text = open(f"{root}/tests/shaders/cases.h").read()
cases = re.findall(r"X\((\w+), ", re.search(r"#define CASES\(X\) (.*)", text)[1])
kinds = dict((n, t) for t, n in re.findall(r"PROGRAM\((\w+), (\w+)\)", text))

def wrapper(name):  # reads the inputs, runs the program and paints the 32 bits of the answer as four times 8
    float_ = kinds[name] == "float"
    s = f"declare {'float' if float_ else 'i32'} @{name}_out(float,float,float,float,float,float,float,float,ptr addrspace(8),ptr addrspace(9)) alwaysinline\n"
    s += "declare void @llvm.r600.store.swizzle(<4 x float>, i32, i32)\ndefine amdgpu_ps void @main(<4 x float> inreg %r0, <4 x float> inreg %r1) {\n"
    for k in range(8): s += f"  %i{k} = extractelement <4 x float> %r{k // 4}, i32 {k % 4}\n"
    s += f"  %r = call {'float' if float_ else 'i32'} @{name}_out({', '.join(f'float %i{k}' for k in range(8))}, ptr addrspace(8) null, ptr addrspace(9) null)\n"
    s += "  %b = bitcast float %r to i32\n" if float_ else "  %b = add i32 %r, 0\n"
    for k in range(4):
        s += f"  %s{k} = lshr i32 %b, {8 * k}\n  %m{k} = and i32 %s{k}, 255\n  %f{k} = uitofp i32 %m{k} to float\n  %g{k} = fmul float %f{k}, 0x3F70101020000000\n"
        s += f"  %v{k} = insertelement <4 x float> {'poison' if k == 0 else f'%v{k-1}'}, float %g{k}, i32 {k}\n"
    return s + "  call void @llvm.r600.store.swizzle(<4 x float> %v3, i32 0, i32 0)\n  ret void\n}\n"

def run(*a):
    r = subprocess.run(a, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if r.returncode: sys.exit(" ".join(a) + "\n" + r.stderr.decode()[:3000])
    return r.stdout
def words(ll, d):
    run("llc", "-O2", "-mtriple=r600", "-mcpu=rv770", "-filetype=obj", ll, "-o", f"{d}/s.o")
    run("llvm-objcopy", "-O", "binary", "--only-section=.text", f"{d}/s.o", f"{d}/s.bin")
    b = open(f"{d}/s.bin", "rb").read()
    return r700(list(struct.unpack(f"<{len(b) // 4}I", b)))

def registers(w):
    """The Wii U can also keep uniform numbers in registers. Makes such a shader: block 0 becomes registers 0-7, block 1 becomes 8-15."""
    w = list(w)
    for cf, at, three in list(instructions(w)):
        for word, shift in [(at, 0), (at, 13)] + ([(at + 1, 0)] if three else []):
            n = w[word] >> shift & 511
            if 128 <= n < 192:
                k = n >= 160
                block, first = (w[cf] >> (26 if k else 22) & 15), 16 * (w[cf + 1] >> (10 if k else 2) & 255)
                w[word] = w[word] & ~(511 << shift) | 256 + 8 * block + first + (n & 31) << shift
    for cf in {i[0] for i in instructions(w)}: w[cf] &= 0x3FFFFF; w[cf + 1] &= ~0x3FFFF
    return w

def r700(w):
    """LLVM 18 gives MOVA_INT the number of the next chip family (0xCC), also when it is asked for an R700, where it is 0x18. Put the right one."""
    for cf, at, three in instructions(w):
        if not three and (w[at + 1] >> 7 & 0x7FF) == 0xCC: w[at + 1] = w[at + 1] & ~(0x7FF << 7) | 0x18 << 7
    return w

def instructions(w):
    """Every calculation: (the place of its clause in the main list, its own place, does it have three inputs). Goes group by group, to stay out of the literals."""
    for cf in range(0, len(w), 2):
        kind = w[cf + 1] >> 26 & 15
        if kind >= 8:
            at, end, literals = 2 * (w[cf] & 0x3FFFFF), 2 * (w[cf] & 0x3FFFFF) + 2 * ((w[cf + 1] >> 18 & 0x7F) + 1), 0
            while at < end:
                a, b = w[at], w[at + 1]
                three = (b >> 15 & 7) != 0
                for select, part in [(a & 511, a >> 10 & 3), (a >> 13 & 511, a >> 23 & 3)] + ([(b & 511, b >> 10 & 3)] if three else []):
                    if select == 253: literals = max(literals, part // 2 + 1)
                yield cf, at, three
                at += 2
                if a >> 31: at += 2 * literals; literals = 0
        elif w[cf + 1] >> 21 & 1: break  # the end of the program

CLANG = ["-target", "r600", "-mcpu=rv770", "-D__R600__", "-O1", "-fno-math-errno", "-ffp-contract=off", "-fno-unroll-loops", "-Wno-everything", "-S", "-emit-llvm", "-x", "c"]

def compiled(d):
    run("llvm-link", "-S", f"{d}/c.ll", f"{d}/w.ll", "-o", f"{d}/l.ll")
    run("opt", "-S", "-passes=always-inline,inline,internalize,globaldce,sroa,instcombine,simplifycfg", "-internalize-public-api-list=main", "-inline-threshold=100000", f"{d}/l.ll", "-o", f"{d}/o.ll")
    return words(f"{d}/o.ll", d)

def array(name, kind, w): return f"static const {kind} {name}[] = {{\n" + "".join("  " + ", ".join(f"0x{x:x}" for x in w[i:i+12]) + ",\n" for i in range(0, len(w), 12)) + "};\n"

out = "// Made by scripts/make_test_shaders.py from tests/shaders/cases.h. Do not change by hand.\n"
with tempfile.TemporaryDirectory() as d:
    for n in cases:
        with open(f"{d}/c.c", "w") as f:
            f.write(f'#include "{os.path.abspath(root)}/tests/shaders/cases.h"\n{kinds[n]} {n}_out(INPUTS) {{ return {n}(a, b, c, d, e, f, g, h, u, v); }}\n')
        run("clang", *CLANG, f"{d}/c.c", "-o", f"{d}/c.ll")
        open(f"{d}/w.ll", "w").write(wrapper(n))
        w = compiled(d)
        out += array(f"SHADER_{n}", "uint32_t", w)
        if "-v" in sys.argv: print(n, len(w)); print(run("llc", "-O2", "-mtriple=r600", "-mcpu=rv770", f"{d}/o.ll", "-o", "-").decode())
open(f"{root}/tests/shaders/compiled.inc", "w").write(out)

for program, stages in ("cube", (("vertex", 4), ("pixel", 2))), ("textured", (("vertex", 3), ("pixel", 1))):
    out = f"/* Made by scripts/make_test_shaders.py from tests/shaders/{program}.h. Do not change by hand. */\n"
    with tempfile.TemporaryDirectory() as d:
        run("clang", *CLANG, f"{root}/tests/shaders/{program}.h", "-o", f"{d}/c.ll")
        for name, inputs in stages:
            v = [f"<4 x float> inreg %r{k}" for k in range(inputs)]
            with open(f"{d}/w.ll", "w") as f:
                f.write(f"declare void @{program}_{name}({', '.join(['<4 x float>'] * inputs)}) alwaysinline\ndefine amdgpu_{name[0]}s void @main({', '.join(v)}) {{\n  call void @{program}_{name}({', '.join(x.replace(' inreg', '') for x in v)})\n  ret void\n}}\n")
            w = compiled(d)
            if program == "cube": out += array(f"{name}Blocks", "u32", w)
            out += array(f"{name}Registers", "u32", registers(w))
    open(f"{root}/tests/shaders/{program}.inc", "w").write(out)
