#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../../../turnip_workdir/meshbench"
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
