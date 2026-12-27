#!/usr/bin/env bash
# Run on the host, from a built test kit. One process per driver.
set -euo pipefail
if (( $# > 1 )); then echo "Usage: bash run.sh [driver.zip]" >&2; exit 2; fi
kit="$(cd "$(dirname "$0")" && pwd)"
label=system
power_env=
case "${TU_KGSL_MAX_POWER-}" in
    true|false) power_env="TU_KGSL_MAX_POWER=$TU_KGSL_MAX_POWER" ;;
    "") ;;
    *) echo "TU_KGSL_MAX_POWER must be true, false or unset" >&2; exit 2 ;;
esac
draw_env=
draw_label=
for option in TU_SKIP_STATIC_DYNAMIC_UPLOAD TU_SSBO_TEMPLATES; do
    case "${!option-}" in
        true|false)
            draw_env+=" $option=${!option}"
            draw_label+="-$option-${!option}"
            ;;
        "") ;;
        *) echo "$option must be true, false or unset" >&2; exit 2 ;;
    esac
done
tmp="$(mktemp -d)"
remote=
cleanup() {
    if [[ "$remote" =~ ^/data/local/tmp/a810\.[a-zA-Z0-9]+$ ]]; then
        adb shell "rm -rf '$remote'" || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT
startup_env=
if [[ "${TU_DEBUG:-}" == startup ]]; then startup_env=TU_DEBUG=startup; fi
compare=0
if [[ "${A810_COMPARE:-0}" == 1 ]]; then compare=1; fi
graphics=0
if [[ "${A810_GRAPHICS:-0}" == 1 ]]; then graphics=1; fi
draw=0
if [[ "${A810_DRAW:-0}" == 1 ]]; then draw=1; graphics=1; fi
args=
if (( $# )); then
    label="$(basename "$1" .zip)"
    unzip -p "$1" libvulkan_freedreno.so > "$tmp/driver.so"
    args=./driver.so
fi
log="$(mktemp "$kit/$label$draw_label-power-${TU_KGSL_MAX_POWER:-default}-$(date +%Y%m%d-%H%M%S).XXXXXX.txt")"
remote="$(adb shell 'mktemp -d /data/local/tmp/a810.XXXXXXXX' | tr -d '\r')"
[[ "$remote" =~ ^/data/local/tmp/a810\.[a-zA-Z0-9]+$ ]]
adb push "$kit/check" "$kit/check.spv" "$remote/"
if (( draw )); then adb push "$kit/draw.vert.spv" "$kit/draw.frag.spv" "$remote/"; fi
if [[ -n "$args" ]]; then adb push "$tmp/driver.so" "$remote/"; fi
echo "Writing $log"
{
    echo "$label graphics=$graphics compare=$compare draw=$draw$draw_env power=${TU_KGSL_MAX_POWER:-default}"
    if [[ -n "$args" ]]; then sha256sum "$1"; fi
    adb shell 'getprop ro.product.model; getprop ro.build.fingerprint; getprop ro.build.version.release; getprop ro.soc.model
      for key in gpu_model gpu_available_frequencies gpuclk; do
        f=/sys/class/kgsl/kgsl-3d0/$key
        if [ -r "$f" ]; then echo "$key"; cat "$f" || true; echo; fi
      done'
    status=0
    adb shell "cd '$remote' && chmod 700 check && $startup_env$draw_env A810_DRAW=$draw A810_COMPARE=$compare A810_GRAPHICS=$graphics $power_env timeout 90 ./check $args" || status=$?
    adb logcat -d -t 200 | grep -Ei 'kgsl|freedreno|turnip|vulkan|gpu fault' || true
    exit "$status"
} 2>&1 | tee "$log"
