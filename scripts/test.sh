#!/bin/bash
# Builds everything for this PC and for ARM64, then runs every test on both.
# Needs: g++ cmake ninja-build zlib1g-dev libzstd-dev g++-aarch64-linux-gnu gcc-powerpc-linux-gnu qemu-user python3
#        libvulkan-dev mesa-vulkan-drivers vulkan-validationlayers spirv-tools
set -e
cd "$(dirname "$0")/.."
scripts/get_wut_tools.sh
scripts/get_zarchive.sh
half=$(( ($(nproc) + 1) / 2 ))
# PC tests also hunt for memory mistakes. The ARM64 build is the one that runs translated code.
one() { # name, extra cmake options
  local name=$1; shift
  cmake -S . -B "build/$name" -G Ninja "$@" && cmake --build "build/$name" -j "$half" && ctest --test-dir "build/$name" --output-on-failure -j "$half" -LE realtime
}
mkdir -p build
one pc -DROCSU_SANITIZE=ON > build/pc.log 2>&1 & pc=$!
one arm64 -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux.cmake > build/arm64.log 2>&1 & arm=$!
ok=0
wait $pc || ok=1
wait $arm || ok=1
# These need exact times, so nothing else may run next to them.
for n in pc arm64; do [ ! -d "build/$n/Testing" ] || ctest --test-dir "build/$n" --output-on-failure -L realtime >> "build/$n.log" 2>&1 || ok=1; done
for n in pc arm64; do echo "== $n"; if grep -q "tests passed" "build/$n.log"; then sed -n '/Test project/,$p' "build/$n.log"; else tail -40 "build/$n.log"; fi; done
[ $ok = 0 ] && echo "ALL PASSED" || { echo "SOMETHING FAILED"; exit 1; }
