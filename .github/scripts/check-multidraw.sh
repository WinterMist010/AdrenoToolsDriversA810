#!/usr/bin/env bash
# Compare the real Turnip loops using a host model of the VS cache and CS writes.
# Work on a copy so this audit leaves the default U source untouched.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
mesa="$(realpath "$1")"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
src=src/freedreno/vulkan/tu_cmd_buffer.cc
mkdir -p "$(dirname "$src")"
cp "$mesa/$src" "$src"
sed -n '/^#define vk_foreach_multi_draw_indexed(/,/^$/p' "$mesa/src/vulkan/util/vk_util.h" > loops.h
extract_loop() {
    echo 'template<int CHIP> void'
    sed -n '/^tu_CmdDrawMultiIndexedEXT(/,/^}$/p' "$src"
}
# Compare both current configurations with the loop before patch 70.
extract_loop | sed 's/tu_CmdDrawMultiIndexedEXT/base_loop/' >> loops.h
git apply -R "$root"/patches/base/70-tu-multidraw-initiator.patch
extract_loop | sed 's/tu_CmdDrawMultiIndexedEXT/baseline/' >> loops.h
cp "$mesa/$src" "$src"
for patch in "$root"/patches/multidraw/*.patch; do
    git apply "$patch"
done
extract_loop >> loops.h
g++ -std=c++17 -I. "$root/.github/scripts/check-multidraw.cpp" -o check
for init in 0 1; do
    for vs in 0 1; do
        TU_MULTIDRAW_INITIATOR=$init TU_MULTIDRAW_FIXED_VS=$vs ./check
    done
done
