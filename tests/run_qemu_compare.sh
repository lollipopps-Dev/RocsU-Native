#!/bin/bash
# run_qemu_compare.sh <ppc_runner> <cases per instruction> <test_qemu command...>
set -e -o pipefail
runner=$1; n=$2; shift 2
"$@" emit "$n" | qemu-ppc -cpu 750cl_v2.0 "$runner" | "$@" check "$n"
