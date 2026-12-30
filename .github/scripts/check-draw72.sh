#!/usr/bin/env bash
# Exercise the patched binding routine with host descriptor and allocation doubles.
set -euo pipefail
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
{
    echo 'template<int CHIP> static void'
    sed -n '/^tu_bind_descriptor_sets(/,/^}$/p' "$1/src/freedreno/vulkan/tu_cmd_buffer.cc"
} > "$tmp/bind.h"
grep -q TU_SKIP_STATIC_DYNAMIC_UPLOAD "$tmp/bind.h"
g++ -std=c++17 -Wall -Werror -I"$tmp" "$(dirname "$0")/check-draw72.cpp" -o "$tmp/check"
TU_SKIP_STATIC_DYNAMIC_UPLOAD=0 "$tmp/check"
TU_SKIP_STATIC_DYNAMIC_UPLOAD=1 "$tmp/check"
