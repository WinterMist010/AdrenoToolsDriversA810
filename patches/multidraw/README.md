# Minecraft Java on Zink and Turnip

Patch 70 in base U and patch 71 in the optional multidraw set affect direct indexed multi-draw calls in
Turnip. Mesa’s [Zink draw path](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/gallium/drivers/zink/zink_draw.cpp#L161)
can submit multiple draws together or loop over individual draws. A launcher
can bundle a different Zink revision. Check a Vulkan trace for
`vkCmdDrawMultiIndexedEXT` and batch sizes before attributing results to these
patches. Single draws and indirect draws are outside this experiment.

## Compare builds

Use the same Android device, launcher, Zink, Java, Minecraft and mod versions.
The [previous U builder](https://github.com/WinterMist010/AdrenoToolsDriversA810/tree/0d6ee01)
is the baseline. Build B and C from this revision.

```bash
BUILD_VERSION=cad5ef5-rebasedU bash upstream_patches.sh
PATCH_SET="base multidraw" BUILD_VERSION=cad5ef5-multidrawU bash upstream_patches.sh
```

| Run | Driver | Launcher environment | Comparison |
|---|---|---|---|
| A | Previous U at Mesa `8d2f221` | Both unset | Old baseline |
| B | Rebased U at Mesa `cad5ef5` | Both unset | Rebase and cleanup vs A |
| C0 | Multi-draw U | Both unset | Patch 71 overhead vs B |
| C1 | Multi-draw U | `TU_MULTIDRAW_INITIATOR=true` only | Compute the draw initiator once per batch vs C0 |
| C2 | Multi-draw U | `TU_MULTIDRAW_FIXED_VS=true` only | Skip repeated VS cache checks for a shared vertex offset with no driver parameters vs C0 |
| C3 | Multi-draw U | Both true | Combined effect vs C0 |

1. Select Zink and import the intended driver ZIP. Restart after each change.
   Confirm the loaded renderer and driver in the launcher log. Use separate
   warmed caches per build and exclude world loading and shader compilation.
2. Start with Sodium without shaders, then repeat with vanilla and a fixed
   Iris shader pack. Use the same pre-generated world, weather, view distance,
   resolution, frame cap and camera route. Check terrain, entities, foliage,
   transparency and the HUD against B.
3. Alternate run order, cool to the same starting temperature and record at
   least three matching runs per configuration. Keep GPU power settings fixed.
   Record average FPS, 1% low FPS, p95 and p99 frame times, CPU/GPU usage,
   temperature and performance over a sustained run. Collect traces separately
   from timed runs.
4. Reject changes that cause visual errors, hangs or device loss. Compare
   repeatability against run-to-run variation before enabling either switch
   by default. No device measurements are included yet.

## Follow-up investigations

- For separate indexed draws, measure descriptor changes and dynamic offsets.
  Rebinding a descriptor can require invalidation even when its address is
  unchanged. Leave patch 66's rebind handling intact until those cases are tested.
- For stutters during chunk updates, separate command-buffer allocation,
  uploads and synchronization from pipeline compilation and JVM pauses.
- For GPU-bound scenes, test patch 63 with `TU_AT_GMEM_TILE_OVERHEAD=0` and
  compare shader statistics with `TU_IR3_SCHED_LOWER_LIVE=false` in separate
  runs. Use fresh caches when changing compiler settings.

The host test `bash .github/scripts/check-multidraw.sh turnip_workdir/mesa-upstream`
expects a U checkout patched with `base` only. It compares both builds to the original loop
with simulated command writes and a simplified VS cache. It requires g++.
