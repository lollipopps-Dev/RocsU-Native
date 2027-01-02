#!/bin/sh
# Builds tests/homebrew into <out>: hello.rpx, hello.expected (the same program's output on QEMU), cancel.rpx, cancel-large.rpx, gaps.rpx, system.rpx, more.rpx, extra.rpx, counts.rpx, news.rpx, sound.rpx, late.rpx, stream.rpx, mix.rpx, triangle.rpx, cube.rpx, textured.rpx, states.rpx, pad.rpx, cores.rpx, tls.rpx, boot.rpx.
set -e
root=$(cd "$(dirname "$0")/.." && pwd); out=$1; hb=$root/tests/homebrew
mkdir -p "$out"; cd "$out"
flags="-O2 -mcpu=750 -mno-altivec -ffp-contract=off -fno-pic -fno-pie -fno-stack-protector -fno-builtin -fno-toplevel-reorder -fno-section-anchors -fno-asynchronous-unwind-tables -w"
powerpc-linux-gnu-gcc $flags -ffreestanding -mno-relocatable -G0 -c "$hb/hello.c" -o hello.o
powerpc-linux-gnu-gcc -c "$hb/imports.s" -o imports.o
powerpc-linux-gnu-ld -q -static --no-warn-rwx-segments -T "$hb/rpx.ld" hello.o imports.o -o hello.elf
"$root/build/wut-tools/elf2rpl" hello.elf hello.rpx
for size in "cancel 25000" "cancel-large 250000"; do
  set -- $size
  powerpc-linux-gnu-gcc -mcpu=750 -DCOUNT=$2 -c "$hb/cancel.S" -o $1.o
  powerpc-linux-gnu-ld -q -static --no-warn-rwx-segments -T "$hb/rpx.ld" $1.o imports.o -o $1.elf
  "$root/build/wut-tools/elf2rpl" $1.elf $1.rpx
done
for name in "gaps" "gaps-function -DNO_DATA"; do
  set -- $name
  powerpc-linux-gnu-gcc -mcpu=750 $2 -c "$hb/gaps.S" -o $1.o
  powerpc-linux-gnu-ld -q -static --no-warn-rwx-segments -T "$hb/rpx.ld" $1.o -o $1.elf
  "$root/build/wut-tools/elf2rpl" $1.elf $1.rpx
done
# The other programs use many system functions. Everything they do not define themselves becomes an import, from the library that has it.
data=" MEMAllocFromDefaultHeap MEMAllocFromDefaultHeapEx MEMFreeToDefaultHeap _iob __gh_FOPEN_MAX __atexit_cleanup __cpp_exception_init_ptr __cpp_exception_cleanup_ptr __stdio_cleanup "
section() { # library, letter, flags, kind, names...
  local library=$1 letter=$2 fl=$3 kind=$4; shift 4
  [ $# != 0 ] || return 0
  printf '.section .%simport_%s, "%s", @0x80000002\n.align 4\n.long %d, 0\n.string "%s"\n.align 3\n' $letter $library $fl $# $library
  for n in "$@"; do printf '.global %s\n.type %s, @%s\n%s: .long 0, 0\n' $n $n $kind $n; done
}
library() { case $1 in ProcUI*) echo proc_ui ;; Swkbd*) echo swkbd ;; *Q2_2nn3act*) echo nn_act ;; *Q2_2nn2acF*) echo nn_ac ;; *nn3olv*) echo nn_olv ;; *nn2fp*) echo nn_fp ;; *nn4boss*) echo nn_boss ;; *nn3ndm*) echo nn_ndm ;; curl*) echo nlibcurl ;; socket*|sendto|select|inet*|hton*|recv*|bind) echo nsysnet ;; inflate*|compress|uncompress) echo zlib125 ;; _SYS*|SYS*) echo sysapp ;; TEMP*) echo nn_temp.rpl ;; SAVE*) echo nn_save ;; VPADBASE*) echo vpadbase ;; VPAD*) echo vpad ;; [KW]PAD*) echo padscore ;; MIC*) echo mic ;; GX2*) echo gx2 ;; AXFX*|MIX*) echo snd_user ;; AX*|DRCVS*) echo snd_core ;; WENC*) echo padscore ;; *) echo coreinit ;; esac; }
program() { # source, name, options...
  local source=$1 name=$2 n l; shift 2
  powerpc-linux-gnu-gcc $flags -ffreestanding -mno-relocatable -G0 "$@" -c "$hb/$source" -o $name.o
  local all; all=$(powerpc-linux-gnu-nm -u $name.o | awk '{print $2}')
  for l in coreinit proc_ui nn_act nn_save nn_ac nn_olv nn_fp nn_boss nn_ndm nlibcurl nsysnet zlib125 sysapp nn_temp.rpl vpad vpadbase padscore swkbd mic gx2 snd_core snd_user; do
    section $l f ax function $(for n in $all; do case "$data" in *" $n "*) ;; *) [ $(library $n) != $l ] || echo $n ;; esac; done)
  done > ${name}_imports.s
  case $source in system.c|more.c) section coreinit d a object $data >> ${name}_imports.s ;; esac
  powerpc-linux-gnu-gcc -c ${name}_imports.s -o ${name}_imports.o
  powerpc-linux-gnu-ld -q -static --no-warn-rwx-segments -T "$hb/rpx.ld" $name.o ${name}_imports.o -o $name.elf
  "$root/build/wut-tools/elf2rpl" $name.elf $name.rpx
}
program system.c system; program more.c more; program extra.c extra; program counts.c counts; program counts.c news -DNEWS
program triangle.c triangle; program triangle.c triangle-wrong -DWRONG; program triangle.c triangle-shader -DSHADER; program triangle.c triangle-srgb -DSRGB; program triangle.c triangle-again -DAGAIN; program triangle.c triangle-often -DOFTEN; program triangle.c triangle-late -DLATE
program cube.c cube; program cube.c cube-wrong -DWRONG; program cube.c cube-later -DLATER; program cube.c cube-half -DPACE=2
program textured.c textured; program textured.c textured-wrong -DWRONG; program textured.c heavy -DHEAVY; program textured.c crowd -DCROWD; program textured.c textured-tall -DTALL; program textured.c textured-floats -DFLOATS; program textured.c textured-bytes -DBYTES
program states.c states; program states.c states-wrong -DWRONG; program states.c states-leaveout -DLEAVEOUT
program cores.c cores; program tls.c tls; program sound.c sound; program late.c late; program stream.c stream; program mix.c mix; program pad.c pad
program boot.c boot; program boot.c boot-stuck -DSTUCK; program boot.c boot-early -DEARLY; program boot.c boot-busy -DBUSY
# elf2rpl drops the mark on the sections with thread-local variables, which the games' own tools set.
python3 -I - tls.rpx <<'END'
import struct, sys
f = open(sys.argv[1], "r+b"); d = bytearray(f.read())
at, = struct.unpack_from(">I", d, 32); size, count = struct.unpack_from(">HH", d, 46)
heads = [struct.unpack_from(">10I", d, at + n * size) for n in range(count)]
marked = 0
for n, h in enumerate(heads):
    if h[2] & 2 and h[8] == 64 and h[1] == 1 and 0x10000000 < h[3] < 0xC0000000 or h[1] == 8 and h[5] == 40:
        struct.pack_into(">I", d, at + n * size + 8, h[2] | 0x04000000); marked += 1
assert marked == 2, marked
f.seek(0); f.write(d)
END
"$root/build/wut-tools/readrpl" -a hello.rpx > hello.readrpl
powerpc-linux-gnu-gcc $flags -DON_QEMU -static -no-pie "$hb/hello.c" -o hello.linux
qemu-ppc -cpu 750cl_v2.0 hello.linux > hello.expected
