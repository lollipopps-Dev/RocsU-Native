#!/bin/bash
# run_shaders.sh draw|damaged <test_shader command...>
# draw: needs a Vulkan 1.3 driver (here: Mesa's software one) and vulkan-validationlayers. damaged: uses spirv-val if it is there.
[ -n "$VK_DRIVER_FILES" ] || for f in /usr/share/vulkan/icd.d/lvp_icd*.json; do [ ! -e "$f" ] || export VK_DRIVER_FILES=$f; done
export ASAN_OPTIONS=detect_leaks=0  # the driver keeps some memory until the end
what=$1; shift
if [ $what = draw ]; then exec "$@" draw strict; fi
[ $# = 1 ] && checker=$(command -v spirv-val)  # on the PC only: under QEMU it would check the same shaders again
exec "$@" damaged $checker
