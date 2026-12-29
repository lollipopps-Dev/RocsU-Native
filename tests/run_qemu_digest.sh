#!/bin/bash
# run_qemu_digest.sh <ppc_runner> <cases per instruction> <test_qemu command...>
# The way the app checks the interpreter: fingerprints of QEMU's answers against fingerprints of ours.
set -e -o pipefail
runner=$1; n=$2; shift 2
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$@" emit "$n" | qemu-ppc -cpu 750cl_v2.0 "$runner" | "$@" expected "$n" > "$t/qemu" &
"$@" digest "$n" > "$t/ours"
wait $!
diff "$t/qemu" "$t/ours"
[ "$(wc -l < "$t/ours")" -gt 100 ]
