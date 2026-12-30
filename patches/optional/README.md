# patches/optional

Both builders exclude this directory by default. Selecting `base optional`
applies both patches, including experimental IB caching.

To enable one, copy it into the relevant applied directory (usually
`patches/base/` for `-U` or `patches/fork/` for `-N`) before building:

```bash
cp patches/optional/a810-alt-tiling.py patches/base/
```

The Python scripts are anchored and fail their builder's strict check on drift
(the builder treats a skipped anchor as an error by default).

| Script / patch | What it does | Why it is opt-in |
|---|---|---|
| `0012-tu-kgsl-Cache-retired-A8XX-IB-storage.patch` | Reuse retired A8XX command-stream (IB) storage instead of unbinding/freeing it. | Other A8XX trees dropped this after it broke the Linux driver on some A840 devices. Do not enable without device testing. |
| `a810-alt-tiling.py` | Set the A810/812 tile alignment to 64×32. The base uses 32×16. | Changing tile size on a 576 KiB-GMEM part needs on-device measurement. |

## Additional U comparisons

Append **one** set after base, for example
`PATCH_SET="base waves" BUILD_VERSION=test-waves bash upstream_patches.sh`.

| Set | Comparison |
|---|---|
| `bandwidth` | [A810 color pass selection](../bandwidth/README.md) for large 1× and 4× RGBA8 targets. Set `TU_A810_BANDWIDTH=false` to disable. |
| `bandwidth recovery` | [82](../recovery/README.md) adds native blend recovery after 80–81. Set `TU_A810_BLEND_RECOVERY=false` to isolate the change. |
| `shared` | 64 KiB compute shared memory on A810/812 only. Earlier builds with this limit [failed at 48 KiB on A810](../../tests/a810/RESULTS.md). |
| `waves` | 32 resident waves and 16 waves per workgroup on A810/812. |
| `relaxed` | 57 and 65 relax subpass and resolve waits. TU_SYSMEM_RELAX_WFI=false restores full waits in this build. |
| `power` | Request KGSL PWR_MAX for draw contexts. Monitor heat. |
| `sample-gate` | 0006 ignores some pipeline sample shading requests. This may produce incorrect MSAA results. |
| `mesh` | [Mesh emulation](../mesh/README.md) enabled by default with patches 76–79. Dispatch limits remain below Vulkan requirements. |
| `multidraw` | [Indexed multi-draw experiments](../multidraw/README.md), adds patch 71 to base’s patch 70. Both switches default to off. |

The shared and waves diffs use overlapping context. Run them separately.
For tiling, copy only the tiling script as above in a temporary builder copy.
Selecting the entire optional directory would also enable IB caching.
