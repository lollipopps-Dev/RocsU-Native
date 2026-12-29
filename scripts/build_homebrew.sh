#!/bin/sh
# Builds tests/homebrew into <out>: hello.rpx, hello.expected (the same program's output on QEMU), cancel.rpx, cancel-large.rpx, gaps.rpx, system.rpx.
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
# system.c uses many system functions. Everything it does not define itself becomes an import.
powerpc-linux-gnu-gcc $flags -ffreestanding -mno-relocatable -G0 -c "$hb/system.c" -o system.o
data=" MEMAllocFromDefaultHeap MEMAllocFromDefaultHeapEx MEMFreeToDefaultHeap _iob __gh_FOPEN_MAX __atexit_cleanup __cpp_exception_init_ptr __cpp_exception_cleanup_ptr "
section() { # letter, flags, kind, names...
  letter=$1 fl=$2 kind=$3; shift 3
  printf '.section .%simport_coreinit, "%s", @0x80000002\n.align 4\n.long %d, 0\n.string "coreinit"\n.align 3\n' $letter $fl $#
  for n in "$@"; do printf '.global %s\n.type %s, @%s\n%s: .long 0, 0\n' $n $n $kind $n; done
}
functions=$(powerpc-linux-gnu-nm -u system.o | awk '{print $2}' | while read -r n; do case "$data" in *" $n "*) ;; *) echo $n ;; esac; done)
{ section f ax function $functions; section d a object $data; } > system_imports.s
powerpc-linux-gnu-gcc -c system_imports.s -o system_imports.o
powerpc-linux-gnu-ld -q -static --no-warn-rwx-segments -T "$hb/rpx.ld" system.o system_imports.o -o system.elf
"$root/build/wut-tools/elf2rpl" system.elf system.rpx
"$root/build/wut-tools/readrpl" -a hello.rpx > hello.readrpl
powerpc-linux-gnu-gcc $flags -DON_QEMU -static -no-pie "$hb/hello.c" -o hello.linux
qemu-ppc -cpu 750cl_v2.0 hello.linux > hello.expected
