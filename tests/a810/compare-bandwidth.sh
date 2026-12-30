#!/usr/bin/env bash
# Default mode compares the existing engine matrix. --recovery compares C/T/R
# on native Vulkan only, with R reusing T's 80+81+82 archive.
set -euo pipefail
recovery=0
if [[ "${1:-}" == --recovery ]]; then
    recovery=1
    shift
fi
kit="$(cd "$(dirname "$0")" && pwd)"
if (( recovery )); then
    if (( $# != 2 )); then
        echo "Usage: bash compare-bandwidth.sh --recovery C-80-81.zip T-80-81-82.zip" >&2
        exit 2
    fi
    control="$(realpath "$1")"
    candidate="$(realpath "$2")"
    for zip in "$control" "$candidate"; do unzip -tq "$zip" >/dev/null; done

    # Native-only measurements must not inherit driver or probe overrides.
    # R uses the exact T zip and disables only the blend recovery policy.
    unset TU_DEBUG TU_AUTOTUNE_ALGO TU_A810_BANDWIDTH TU_A810_BLEND_RECOVERY TU_KGSL_MAX_POWER
    unset TU_SKIP_STATIC_DYNAMIC_UPLOAD TU_SSBO_TEMPLATES A810_DRAW A810_ENGINE
    unset A810_GRAPHICS A810_BANDWIDTH A810_COMPARE
    export A810_BANDWIDTH=1 A810_COMPARE=1

    tmp="$(mktemp -d)"
    ln -s "$control" "$tmp/C.zip"
    ln -s "$candidate" "$tmp/T.zip"
    ln -s "$candidate" "$tmp/R.zip"
    trap 'rm -rf "$tmp"' EXIT
    trace="$(mktemp "$kit/recovery-trace.XXXXXX")"
    printf 'A810_RECOVERY_TRACE 1 profile=native rounds=3 C=80+81 T=80+81+82 R=T+TU_A810_BLEND_RECOVERY=false\n' > "$trace"

    for round in 0 1 2; do
        shift_order=$round
        for position in 0 1 2; do
            status=$(adb shell 'dumpsys thermalservice | grep "Thermal Status:"' | tr -d '\r')
            if [[ "$status" != 'Thermal Status: 0' ]]; then
                echo "Stopped before next run. Check thermal status ($status)." >&2
                exit 1
            fi
            unset TU_A810_BLEND_RECOVERY
            case $(((position + shift_order) % 3)) in
                0) row=C; driver="$tmp/C.zip" ;;
                1) row=T; driver="$tmp/T.zip" ;;
                2) row=R; driver="$tmp/R.zip"; export TU_A810_BLEND_RECOVERY=false ;;
            esac
            echo "Round $((round+1)) profile=native driver=$row"
            output="$tmp/run-$round-$position.txt"
            bash "$kit/run.sh" "$driver" | tee "$output"
            log="$(sed -n 's/^Writing //p' "$output" | tail -n 1)"
            [[ -n "$log" && -f "$log" ]] || { echo "Run completed without a log path" >&2; exit 1; }
            printf 'round=%d row=%s profile=native log=%s\n' "$((round+1))" "$row" "$log" >> "$trace"
        done
    done
    echo "Recovery trace: $trace"
    exit 0
fi
if (( $# != 2 )); then
    echo "Usage: bash compare-bandwidth.sh control.zip candidate.zip" >&2
    exit 2
fi
for zip in "$@"; do unzip -tq "$zip" >/dev/null; done
unset TU_DEBUG TU_AUTOTUNE_ALGO TU_A810_BANDWIDTH TU_A810_BLEND_RECOVERY TU_KGSL_MAX_POWER
unset TU_SKIP_STATIC_DYNAMIC_UPLOAD TU_SSBO_TEMPLATES A810_DRAW A810_ENGINE
export A810_BANDWIDTH=1 A810_COMPARE=1
for round in 0 1 2; do
    for engine in native DXVK vkd3d-proton; do
        unset A810_ENGINE
        shift_order=$round
        if [[ "$engine" != native ]]; then export A810_ENGINE=$engine; fi
        if [[ "$engine" == vkd3d-proton ]]; then shift_order=$((round + 1)); fi
        for position in 0 1 2; do
            status=$(adb shell 'dumpsys thermalservice | grep "Thermal Status:"' | tr -d '\r')
            if [[ "$status" != 'Thermal Status: 0' ]]; then
                echo "Stopped before next run. Check thermal status ($status)." >&2
                exit 1
            fi
            unset TU_A810_BANDWIDTH
            case $(((position + shift_order) % 3)) in
                0) row=C; driver=$1 ;;
                1) row=T; driver=$2 ;;
                2) row=R; driver=$2; export TU_A810_BANDWIDTH=false ;;
            esac
            echo "Round $((round+1)) engine=$engine driver=$row"
            bash "$kit/run.sh" "$driver"
        done
    done
done
