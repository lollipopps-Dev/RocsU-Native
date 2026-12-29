#!/bin/sh
# Builds tests/homebrew into <out>: hello.rpx, hello.expected (the same program's output on QEMU), cancel.rpx, cancel-large.rpx, gaps.rpx.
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
powerpc-linux-gnu-gcc -mcpu=750 -c "$hb/gaps.S" -o gaps.o
powerpc-linux-gnu-ld -q -static --no-warn-rwx-segments -T "$hb/rpx.ld" gaps.o -o gaps.elf
"$root/build/wut-tools/elf2rpl" gaps.elf gaps.rpx
"$root/build/wut-tools/readrpl" -a hello.rpx > hello.readrpl
powerpc-linux-gnu-gcc $flags -DON_QEMU -static -no-pie "$hb/hello.c" -o hello.linux
qemu-ppc -cpu 750cl_v2.0 hello.linux > hello.expected
