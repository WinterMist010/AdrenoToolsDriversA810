#!/usr/bin/env bash
set -euo pipefail
repo=$(cd "$(dirname "$0")/../../.." && pwd)
src="$repo/tests/a810/mesh"
out=${MESH_OUT_DIR:-"$repo/turnip_workdir/meshbench"}
if [[ $out != /* ]]; then out="$repo/$out"; fi
mesa_src=${MESA_SRC:-"$repo/turnip_workdir/mesa-upstream"}
mkdir -p "$out"

case "${MESH_COMPILE_ONLY:-false}" in
    true|false) ;;
    *) echo "MESH_COMPILE_ONLY must be true or false" >&2; exit 2 ;;
esac
case "${MESH_ANDROID_PREFLIGHT_ONLY:-false}" in
    true|false) ;;
    *) echo "MESH_ANDROID_PREFLIGHT_ONLY must be true or false" >&2; exit 2 ;;
esac
if [[ ${MESH_COMPILE_ONLY:-false} == true && ${MESH_ANDROID_PREFLIGHT_ONLY:-false} == true ]]; then
    echo "MESH_COMPILE_ONLY and MESH_ANDROID_PREFLIGHT_ONLY are mutually exclusive" >&2
    exit 2
fi

build_preflight_shaders() {
    for pair in direct:preflight.mesh child:preflight.mesh task:preflight.task task-mixed:preflight-task-mixed.task task-branch:preflight-task-branch.task task-zero:preflight-zero.task frag:preflight.frag; do
        name=${pair%%:*}
        shader=${pair#*:}
        flag=()
        if [[ $name == child ]]; then flag=(-DTASK); fi
        glslangValidator -V --target-env vulkan1.2 "${flag[@]}" "$src/$shader" -o "$out/preflight-$name.spv"
        spirv-val --target-env vulkan1.2 "$out/preflight-$name.spv"
    done
}

if [[ ${MESH_COMPILE_ONLY:-false} == true ]]; then
    [[ -f $mesa_src/include/vulkan/vulkan.h ]] || { echo "MESA_SRC must contain include/vulkan/vulkan.h: $mesa_src" >&2; exit 1; }
    ${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -DPREFLIGHT \
        -I "$mesa_src/include" "$src/bench.c" -ldl -o "$out/preflight"
    build_preflight_shaders
    echo "Built host preflight artifacts in $out"
    exit 0
fi

work="$repo/turnip_workdir"
ndk="$work/android-ndk-r29/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android28-clang"
[[ -f $mesa_src/include/vulkan/vulkan.h ]] || { echo "MESA_SRC must contain include/vulkan/vulkan.h: $mesa_src" >&2; exit 1; }
if [[ ${MESH_ANDROID_PREFLIGHT_ONLY:-false} == true ]]; then
    "$ndk" -O2 -DPREFLIGHT -I "$mesa_src/include" -I "$mesa_src/include/android_stub" \
        "$src/bench.c" -ldl -o "$out/preflight"
    build_preflight_shaders
    echo "Built Android preflight artifacts in $out"
    exit 0
fi
"$ndk" -O2 -I "$mesa_src/include" -I "$mesa_src/include/android_stub" "$src/bench.c" -ldl -o "$out/bench"
"$ndk" -O2 -DPREFLIGHT -I "$mesa_src/include" -I "$mesa_src/include/android_stub" "$src/bench.c" -ldl -o "$out/preflight"
for pair in direct:mesh child:mesh task:task frag:frag; do
    name=${pair%%:*}
    shader=${pair#*:}
    flag=()
    if [[ $name == child ]]; then flag=(-DTASK); fi
    glslangValidator -V --target-env vulkan1.2 "${flag[@]}" "$src/grid.$shader" -o "$out/$name.spv"
    spirv-val --target-env vulkan1.2 "$out/$name.spv"
done
build_preflight_shaders
unzip -p "$work/perfU-kit/Turnip-A81X-VperfU.zip" libvulkan_freedreno.so > "$out/old.so"
unzip -p "$work/Turnip-A81X-VmeshU.zip" libvulkan_freedreno.so > "$out/new.so"
