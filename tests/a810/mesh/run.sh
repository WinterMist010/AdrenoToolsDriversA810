#!/bin/bash
set -euo pipefail
repo=$(cd "$(dirname "$0")/../../.." && pwd)
out=${MESH_OUT_DIR:-"$repo/turnip_workdir/meshbench"}
if [[ $out != /* ]]; then out="$repo/$out"; fi
if [[ ${1:-} == preflight ]]; then
    [[ $# -eq 1 ]] || { echo "preflight must be the only mode" >&2; exit 2; }
    [[ -x $out/preflight ]] || { echo "missing executable: $out/preflight" >&2; exit 1; }
    for shader in direct child task task-mixed task-zero frag; do
        [[ -s $out/preflight-$shader.spv ]] || { echo "missing shader: $out/preflight-$shader.spv" >&2; exit 1; }
    done
    if [[ -n ${VK_DRIVER_FILES:-} ]]; then
        [[ ${VK_DRIVER_FILES##*/} == lvp_icd*.json ]] || { echo "VK_DRIVER_FILES must select one lavapipe lvp_icd*.json" >&2; exit 2; }
        [[ -r $VK_DRIVER_FILES ]] || { echo "missing lavapipe ICD: $VK_DRIVER_FILES" >&2; exit 1; }
    else
        drivers=()
        for icd_dir in /usr/share/vulkan/icd.d /usr/local/share/vulkan/icd.d /etc/vulkan/icd.d; do
            for driver in "$icd_dir"/lvp_icd*.json; do
                [[ -r $driver ]] && drivers+=("$driver")
            done
        done
        [[ ${#drivers[@]} -gt 0 ]] || { echo "no readable lvp_icd*.json found" >&2; exit 1; }
        VK_DRIVER_FILES=${drivers[0]}
    fi
    export VK_DRIVER_FILES
    export LP_NUM_THREADS=2
    export MESA_SHADER_CACHE_DISABLE=true
    cd "$out"
    exec ./preflight
fi
if [[ ${1:-} == preflight-driver ]]; then
    [[ $# -eq 3 && $2 == -U ]] || { echo "usage: run.sh preflight-driver -U mesh-driver.zip" >&2; exit 2; }
    zip=$3
    [[ -f $zip ]] || { echo "missing driver archive: $zip" >&2; exit 1; }
    [[ -x $out/preflight ]] || { echo "missing Android preflight executable: $out/preflight" >&2; exit 1; }
    for shader in direct child task task-mixed task-zero frag; do
        [[ -s $out/preflight-$shader.spv ]] || { echo "missing shader: $out/preflight-$shader.spv" >&2; exit 1; }
    done
    stage=$(mktemp -d "$out/.preflight-driver.XXXXXXXX")
    trap 'rm -rf -- "$stage"' EXIT
    unzip -p "$zip" libvulkan_freedreno.so > "$stage/mesh.so"
    [[ -s $stage/mesh.so ]] || { echo "archive has no libvulkan_freedreno.so: $zip" >&2; exit 1; }
    echo RUN preflight-driver
    dir=$(adb shell 'mktemp -d /data/local/tmp/mesh.XXXXXXXX' | tr -d '\r')
    [[ $dir =~ ^/data/local/tmp/mesh\.[a-zA-Z0-9]+$ ]] || { echo "invalid remote temp directory" >&2; exit 1; }
    trap 'adb shell "rm -rf $dir"; rm -rf -- "$stage"' EXIT
    state=$(adb shell 'dumpsys thermalservice | grep "Thermal Status"' | tr -d '\r')
    echo "$state"
    grep -q 'Thermal Status: 0$' <<< "$state"
    adb push "$out/preflight" "$out/preflight-direct.spv" "$out/preflight-child.spv" \
        "$out/preflight-task.spv" "$out/preflight-task-mixed.spv" \
        "$out/preflight-task-zero.spv" "$out/preflight-frag.spv" "$stage/mesh.so" "$dir/"
    adb shell "chmod 700 $dir/preflight"
    adb shell "cd $dir && TU_KGSL_MAX_POWER=false TU_MESH_EMULATION=true timeout 30 ./preflight ./mesh.so"
    exit 0
fi
cd "$out"
case "${POWER:-true}" in true|false) ;; *) exit 2 ;; esac
echo POWER "${POWER:-true}"
dir=$(adb shell 'mktemp -d /data/local/tmp/mesh.XXXXXXXX' | tr -d '\r')
[[ $dir =~ ^/data/local/tmp/mesh\.[a-zA-Z0-9]+$ ]]
trap 'adb shell "rm -rf $dir"' EXIT
adb push bench *.spv old.so new.so "$dir/"
adb shell "chmod 700 $dir/bench"
for mode in "$@"; do
    extra=
    case "$mode" in
        old|new) driver=$mode ;;
        serial) driver=new; extra=TU_MESH_PARALLEL_SCAN=false ;;
        flat) driver=new; extra=TU_MESH_BLOCKS=false ;;
        both) driver=new; extra='TU_MESH_BLOCKS=false TU_MESH_PARALLEL_SCAN=false' ;;
        *) exit 2 ;;
    esac
    echo RUN "$mode"
    state=$(adb shell 'dumpsys thermalservice | grep "Thermal Status"; dumpsys battery | grep temperature' | tr -d '\r')
    echo "$state"
    grep -q 'Thermal Status: 0$' <<< "$state"
    adb shell "cd $dir && TU_KGSL_MAX_POWER=${POWER:-true} TU_MESH_EMULATION=true $extra timeout 30 ./bench ./$driver.so"
done
