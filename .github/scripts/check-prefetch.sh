#!/usr/bin/env bash
# Exercise the actual CS allocation and incremental draw packet code on the host.
set -euo pipefail
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
src="$1/src/freedreno/vulkan"
{
    echo 'template <chip CHIP> static VkResult'
    sed -n '/^tu_pipeline_allocate_cs(/,/^}$/p' "$src/tu_pipeline.cc"
} > "$tmp/allocate.h"
sed -n '/^      const bool emit_desc_load =/,/^   }$/ { /^   }$/!p; }' \
    "$src/tu_cmd_buffer.cc" > "$tmp/emit.h"
grep -q 'tu_cs_emit_pkt7' "$tmp/emit.h"
g++ -std=c++17 -Wall -Werror -I"$tmp" "$(dirname "$0")/check-prefetch.cpp" -o "$tmp/check"
"$tmp/check"
