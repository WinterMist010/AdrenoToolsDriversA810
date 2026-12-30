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
override_env=
override_label=
for option in TU_SKIP_STATIC_DYNAMIC_UPLOAD TU_SSBO_TEMPLATES TU_A810_BANDWIDTH TU_A810_BLEND_RECOVERY TU_DEBUG TU_AUTOTUNE_ALGO; do
    value="${!option-}"
    [[ -n "$value" ]] || continue
    case "$option=$value" in
        TU_DEBUG=startup|TU_DEBUG=gmem|TU_DEBUG=sysmem) ;;
        TU_AUTOTUNE_ALGO=bandwidth|TU_AUTOTUNE_ALGO=prefer_sysmem|TU_AUTOTUNE_ALGO=prefer_gmem|TU_AUTOTUNE_ALGO=profiled) ;;
        TU_DEBUG=*|TU_AUTOTUNE_ALGO=*) echo "$option has an unsupported value" >&2; exit 2 ;;
        *) if [[ "$value" != true && "$value" != false ]]; then
               echo "$option must be true, false or unset" >&2; exit 2
           fi ;;
    esac
    override_env+=" $option=$value"
    override_label+="-$option-$value"
done
case "${A810_ENGINE:-}" in
    DXVK|vkd3d-proton)
        [[ "${A810_BANDWIDTH:-0}" == 1 ]] || { echo "A810_ENGINE requires A810_BANDWIDTH=1" >&2; exit 2; }
        override_env+=" A810_ENGINE=$A810_ENGINE"
        override_label+="-$A810_ENGINE" ;;
    "") ;;
    *) echo "A810_ENGINE must be DXVK, vkd3d-proton or unset" >&2; exit 2 ;;
esac
tmp="$(mktemp -d)"
remote=
cleanup() {
    if [[ "$remote" =~ ^/data/local/tmp/a810\.[a-zA-Z0-9]+$ ]]; then
        adb shell "rm -rf '$remote'" || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT
compare=0
if [[ "${A810_COMPARE:-0}" == 1 ]]; then compare=1; fi
graphics=0
if [[ "${A810_GRAPHICS:-0}" == 1 ]]; then graphics=1; fi
draw=0
if [[ "${A810_DRAW:-0}" == 1 ]]; then draw=1; graphics=1; fi
bandwidth=0
if [[ "${A810_BANDWIDTH:-0}" == 1 ]]; then bandwidth=1; graphics=1; fi
if (( bandwidth && draw )); then echo "A810_BANDWIDTH=1 cannot be combined with A810_DRAW=1" >&2; exit 2; fi
args=
if (( $# )); then
    label="$(basename "$1" .zip)"
    unzip -p "$1" libvulkan_freedreno.so > "$tmp/driver.so"
    args=./driver.so
fi
log="$(mktemp "$kit/$label$override_label-bandwidth-$bandwidth-power-${TU_KGSL_MAX_POWER:-default}-$(date +%Y%m%d-%H%M%S).XXXXXX.txt")"
remote="$(adb shell 'mktemp -d /data/local/tmp/a810.XXXXXXXX' | tr -d '\r')"
[[ "$remote" =~ ^/data/local/tmp/a810\.[a-zA-Z0-9]+$ ]]
adb push "$kit/check" "$kit/check.spv" "$remote/"
if (( draw )); then adb push "$kit/draw.vert.spv" "$kit/draw.frag.spv" "$remote/"; fi
if (( bandwidth )); then adb push "$kit/bandwidth.vert.spv" "$kit/bandwidth.frag.spv" "$remote/"; fi
if [[ -n "$args" ]]; then adb push "$tmp/driver.so" "$remote/"; fi
echo "Writing $log"
{
    echo "$label graphics=$graphics compare=$compare draw=$draw bandwidth=$bandwidth$override_env power=${TU_KGSL_MAX_POWER:-default}"
    if [[ -n "$args" ]]; then sha256sum "$1"; fi
    adb shell 'getprop ro.product.model; getprop ro.build.fingerprint; getprop ro.build.version.release; getprop ro.soc.model
      for key in gpu_model gpu_available_frequencies gpuclk; do
        f=/sys/class/kgsl/kgsl-3d0/$key
        if [ -r "$f" ]; then echo "$key"; cat "$f" || true; echo; fi
      done'
    adb shell 'dumpsys battery | grep "temperature:"; dumpsys thermalservice | grep "Thermal Status:"' || true
    status=0
    adb shell "cd '$remote' && chmod 700 check &&$override_env A810_BANDWIDTH=$bandwidth A810_DRAW=$draw A810_COMPARE=$compare A810_GRAPHICS=$graphics $power_env timeout 90 ./check $args" || status=$?
    adb logcat -d -t 200 | grep -Ei 'kgsl|freedreno|turnip|vulkan|gpu fault|TU_A810_BANDWIDTH:|TU_AUTOTUNE' || true
    exit "$status"
} 2>&1 | tee "$log"
