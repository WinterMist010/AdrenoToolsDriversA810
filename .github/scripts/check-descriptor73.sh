#!/usr/bin/env bash
# Compare the patched and original SSBO writers against the pinned A8xx FDL
# packing code with stand-ins for format/swizzle lookups and generated fields.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
mesa="$(realpath "$1")"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
src=src/freedreno/vulkan/tu_descriptor_set.cc
mkdir -p "$(dirname "$src")"
cp "$mesa/$src" "$src"
sed -n '/^struct tu_a8xx_ssbo_views {/,/^write_buffer_descriptor_addr(/{ /^write_buffer_descriptor_addr(/!p; }
        /^write_buffer_descriptor_addr(/,/^}$/p' "$src" > patched.h
git apply -R "$root"/patches/base/73-tu-a8xx-ssbo-templates.patch
{
    echo 'template <chip CHIP> static void'
    sed -n '/^write_buffer_descriptor_addr(/,/^}$/p' "$src" | sed s/write_buffer_descriptor_addr/original/
} > original.h
sed -n '/^fdl6_buffer_view_init(/,/^FD_GENX(fdl6_buffer_view_init)/ {
    /} else if (CHIP >= A8XX) {/,/^   }$/ { /} else if/d; /^   }$/d; p; }
}' "$mesa/src/freedreno/fdl/fd6_view.cc" > pack.h
grep -q 'NUM_ELEMENTS' pack.h
g++ -std=gnu++17 -O2 -I. "$root/.github/scripts/check-descriptor73.cpp" -o check
./check
./check disable
