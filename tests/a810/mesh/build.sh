set -eu
cd "$(dirname "$0")/../../../turnip_workdir"
src=../tests/a810/mesh
mkdir -p meshbench
android-ndk-r29/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android28-clang -O2 -I mesa-upstream/include/android_stub "$src/bench.c" -ldl -o meshbench/bench
for pair in direct:mesh child:mesh task:task frag:frag; do
    flag=
    if [ "$pair" = child:mesh ]; then flag=-DTASK; fi
    glslangValidator -V --target-env vulkan1.2 $flag "$src/grid.${pair#*:}" -o "meshbench/${pair%:*}.spv"
    spirv-val --target-env vulkan1.2 "meshbench/${pair%:*}.spv"
done
unzip -p perfU-kit/Turnip-A81X-VperfU.zip libvulkan_freedreno.so > meshbench/old.so
unzip -p Turnip-A81X-VmeshU.zip libvulkan_freedreno.so > meshbench/new.so
