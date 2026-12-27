#!/usr/bin/env bash
# Apply the optional stack on a copy of the pinned, patched U sources.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
src=src/freedreno/vulkan
mkdir -p "$tmp/$src"
cp "$1/$src"/tu_{common.h,device.cc,cmd_buffer.cc,mesh.cc,mesh.h} "$tmp/$src/"
cd "$tmp"
for p in "$root"/patches/mesh/*.patch; do git apply "$p"; done
grep -q '"TU_MESH_EMULATION", true' "$src/tu_device.cc"
{
    echo 'template<int CHIP> static void'
    sed -n '/^tu_mesh_emit_ms_chunks(/,/^}$/p' "$src/tu_cmd_buffer.cc"
} > chunks.h
grep -q TU_MESH_BLOCKS chunks.h
g++ -std=c++17 -O2 -Wall -Werror -I. "$root/.github/scripts/check-mesh.cpp" -o check
./check
./check serial
