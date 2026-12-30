#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=${A810_OUT:-turnip_workdir/a810-tests}
ndk=${ANDROID_NDK_HOME:-turnip_workdir/android-ndk-r29}
mesa=${1:-turnip_workdir/mesa-upstream}
mkdir -p "$out"
for shader in check.comp draw.vert draw.frag bandwidth.vert bandwidth.frag; do
    spv="$out/${shader%.comp}.spv"
    glslangValidator -V --target-env vulkan1.1 "tests/a810/$shader" -o "$spv"
    spirv-val --target-env vulkan1.1 "$spv"
done
"$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android28-clang" \
  -std=c11 -O2 -Wall -Werror -I"$mesa/include/android_stub" tests/a810/check.c -ldl -o "$out/check"
cp tests/a810/run.sh tests/a810/compare-bandwidth.sh tests/a810/summarize.py "$out/"
