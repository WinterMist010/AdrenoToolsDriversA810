#!/usr/bin/env bash
# Run on the host, from a built test kit. One process per driver.
set -euo pipefail
if (( $# > 1 )); then echo "Usage: bash run.sh [driver.zip]" >&2; exit 2; fi
kit="$(cd "$(dirname "$0")" && pwd)"
label=system
tmp="$(mktemp -d)"
remote=
cleanup() {
    if [[ "$remote" =~ ^/data/local/tmp/a810\.[a-zA-Z0-9]+$ ]]; then
        adb shell "rm -rf '$remote'" || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT
graphics=0
if [[ "${A810_GRAPHICS:-0}" == 1 ]]; then graphics=1; fi
args=
if (( $# )); then
    label="$(basename "$1" .zip)"
    unzip -p "$1" libvulkan_freedreno.so > "$tmp/driver.so"
    args=./driver.so
fi
log="$kit/$label-$(date +%Y%m%d-%H%M%S).txt"
remote="$(adb shell 'mktemp -d /data/local/tmp/a810.XXXXXXXX' | tr -d '\r')"
[[ "$remote" =~ ^/data/local/tmp/a810\.[a-zA-Z0-9]+$ ]]
adb push "$kit/check" "$kit/check.spv" "$remote/"
if [[ -n "$args" ]]; then adb push "$tmp/driver.so" "$remote/"; fi
echo "Writing $log"
{
    echo "$label"
    if [[ -n "$args" ]]; then sha256sum "$1"; fi
    adb shell 'getprop ro.product.model; getprop ro.build.version.release; getprop ro.soc.model
      for key in gpu_model gpu_available_frequencies gpuclk; do
        f=/sys/class/kgsl/kgsl-3d0/$key
        if [ -r "$f" ]; then echo "$key"; cat "$f" || true; fi
      done'
    status=0
    adb shell "cd '$remote' && chmod 700 check && A810_GRAPHICS=$graphics timeout 90 ./check $args" || status=$?
    adb logcat -d -t 200 | grep -Ei 'kgsl|freedreno|turnip|vulkan|gpu fault' || true
    exit "$status"
} 2>&1 | tee "$log"
