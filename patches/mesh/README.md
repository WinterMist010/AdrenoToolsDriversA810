# Mesh U experiment for A810/812

Build with the normal governor and import the ZIP in MojoLauncher.

```bash
PATCH_SET="base mesh" BUILD_VERSION=meshU bash upstream_patches.sh
```

This tests Minecraft's Vulkan renderer with [Meshelium](https://github.com/ajz811/Meshelium).
The earlier emulation rendered for one user at roughly half the ordinary Vulkan
frame rate. The exact mod version, shader paths, world and timings are unknown.
See the [A810 synthetic comparison](../../tests/a810/mesh/README.md) for measured results.

| Change | Work affected | Control |
|---|---|---|
| 76 | Exposes mesh and task shaders by default in this variant only | `TU_MESH_EMULATION=false` |
| 77 | The setup shader enables a contiguous prefix of chunks. Test the first chunk in each block of 16 before checking the rest. With one active chunk out of 256 the model executes 31 checks. Recording still emits all 256 conditions. | `TU_MESH_BLOCKS=false` |
| 78 | Replace one lane's 128-step prefix calculation with seven rounds across 128 lanes and a final total broadcast. The extra workgroup barriers and 512 bytes of shared storage may cost more on some workloads. | `TU_MESH_PARALLEL_SCAN=false` |
| 79 | The non-indexed path leaves live indices in place. The vertex shader bounds the fetch after testing the dead marker. Only unused or culled primitives need marker writes. | Use base U with `TU_MESH_EMULATION=true` for the original series. |

77 and 78 apply to indirect draws and task-generated mesh launches. Direct
mesh launches without task shaders bypass both. 79 applies to both direct
and indirect draws when using the default non-indexed path. The driver still
runs compute, writes intermediate records, processes the declared maximum
primitive slots, waits before reusing records and uses sysmem for mesh passes.

## Comparison

Use the same world save, camera route, loaded chunks, render distance, resolution,
mods, power setting and FPS cap. Restart after each switch. Warm up each shader
cache and compare three 60-second runs in rotating order.

1. Standard U with Minecraft's ordinary Vulkan terrain renderer.
2. Standard U with `TU_MESH_EMULATION=true` and Meshelium.
3. Mesh U with Meshelium and default settings.
4. Repeat 3 disabling one of 77 or 78 at a time. Disable both to isolate 79 against 2.

Check the active renderer and compare terrain silhouettes, translucent blocks,
section boundaries and missing geometry before comparing median and p95 frame
times. Stop on corruption, thermal warnings or a GPU reset. The existing
`A810_DRAW` probe exercises conventional indexed draws and cannot validate this path.

## Remaining limits

Both [Vulkan minimum total counts](https://docs.vulkan.org/spec/latest/chapters/limits.html)
are 4,194,304. This build keeps 65,536 mesh and 16,384 task workgroups.
The indirect table batches multiple commands and a task chunk can generate
many mesh launches. Their aggregate can still overflow a table even when
individual commands fit. A complete fix needs bounded batches that resume
from the remaining work on the GPU, retaining draw IDs, payload ownership
and order. Validate direct, indirect, indirect-count and amplified launches,
including empty entries and totals spanning multiple batches, before raising
limits. Meeting both numbers alone would not establish extension conformance.

Run `bash .github/scripts/check-mesh.sh turnip_workdir/mesa-upstream` against
a base U checkout. The host test exercises the patched conditional loop and
models scan and index arithmetic. It does not execute generated NIR on Adreno.
