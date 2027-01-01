#!/bin/bash
# run_counts.sh <homebrew folder> <rocsu-cli command...>
# How many points of a drawing can be seen? With Vulkan, and without one complaint of Vulkan's own checker.
set -e -o pipefail
hb=$1; shift
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
[ -n "$VK_DRIVER_FILES" ] || for f in /usr/share/vulkan/icd.d/lvp_icd*.json; do [ ! -e "$f" ] || export VK_DRIVER_FILES=$f; done
export ASAN_OPTIONS=detect_leaks=0  # the driver keeps some memory until the end
timeout 100 "$@" slow $hb/counts.rpx messages graphics=checked > $t/out 2> $t/err && grep -q "^every question has the right answer" $t/out && ! grep "^Vulkan: " $t/err || { cat $t/out $t/err; exit 1; }
grep "^every" $t/out
