#!/usr/bin/env bash
# Reproduce the historical release stack with just the bandwidth series.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
release=0d6ee0192df558b23df0dd3750a173e53b87f327
work="$(realpath -m "${1:-$root/turnip_workdir/v4}")"
if ! git -C "$root" cat-file -e "$release^{commit}" 2>/dev/null; then
    echo "Missing V4U history. Fetch tu_v4U before building." >&2
    exit 1
fi
mkdir -p "$work"
stage="$(mktemp -d "$work/v4u-source.XXXXXXXX")"
trap 'rm -rf "$stage"' EXIT
git -C "$root" archive "$release" upstream_patches.sh scripts/build-turnip.sh patches/base |
    tar -x -C "$stage"
cp "$root"/patches/base/{002[0-4]-*.patch,63-autotune-gmem-tile-overhead.py} "$stage/patches/base/"
# Use the release's own pin and builder, even if the caller has U overrides.
unset MESA_REF PATCH_SET
export BUILD_VERSION="${BUILD_VERSION:-4U-BW}"
echo "V4U comparison only. Includes historical power, sample shading, cache and wait policies."
bash "$stage/upstream_patches.sh" "$work"
