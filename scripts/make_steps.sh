#!/bin/bash
# Turns runtime/gfx/steps/*.comp (our own small programs for the graphics chip) into runtime/gfx/steps.inc. Needs glslang-tools. The result is committed.
set -e
cd "$(dirname "$0")/.."
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
{
  echo "// Made by scripts/make_steps.sh from runtime/gfx/steps. Do not change it by hand."
  for n in match between reorder; do
    glslangValidator -V --target-env vulkan1.1 -Os -g0 runtime/gfx/steps/$n.comp -o $t/$n.spv > /dev/null
    spirv-val --target-env vulkan1.1 $t/$n.spv
    echo "constexpr uint32_t ${n^^}[] = {"
    od -An -v -tx4 -w64 $t/$n.spv | sed 's/ *\([0-9a-f]\{8\}\)/0x\1,/g'
    echo "};"
  done
} > runtime/gfx/steps.inc
