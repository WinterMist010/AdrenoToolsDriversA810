# Turnip for Adreno 810 and 812

Experimental builds of Mesa’s Turnip Vulkan driver for Android arm64 apps that use
[AdrenoTools](https://github.com/bylaws/libadrenotools). The packages specify Android API 28 or later.
Adreno 812 shares the 810 configuration and is untested.

## Install

1. Download a driver ZIP from [Releases](https://github.com/WinterMist010/AdrenoToolsDriversA810/releases).
2. Import the ZIP in the app’s driver manager, select it and restart the app.
   If the app requires loose files, extract `libvulkan_freedreno.so` and `meta.json` together.
3. If a game regresses, switch back to the previous driver and report the release tag,
   GPU, Android version, app, game and steps to reproduce.

Use a build with the **32 KiB compute shared-memory limit** on A810. Published V4U and the uncorrected N fork returned incorrect data at 48 KiB in the [device tests](tests/a810/RESULTS.md). Use **U** to try newer Mesa changes and the local
memory and draw-state patches. See the [A810 audit](patches/A810-AUDIT.md) and
[rootless comparison tests](tests/a810/README.md).

| Tag ending | Source | Local patches |
| --- | --- | --- |
| N (e.g. `tu_v4N`) | [new-a810](https://github.com/WinterMist010/mist-mesa-unified/tree/new-a810), Mesa 26.3.0-devel | [fork](patches/fork) |
| U (e.g. `tu_v4U`) | [Mesa](https://gitlab.freedesktop.org/mesa/mesa), 27.0.0-devel | [base](patches/base) |

Both builds include configurations for Adreno 810, 812, 825, 829, 830 and 840.
Adreno 6xx and 7xx support varies by source revision. N forces system-memory
rendering on 710, 720 and 722. See [patch sources and pinned commits](patches/SOURCES.md).
The M and separate sync builds are retired.

## Troubleshooting

Set environment variables in the app before starting the game. Change one setting at a time.

- For GMEM glitches or page faults on A830, try `TU_DEBUG=sysmem`.
- For black artifacts, disable `DXVK_HUD`. For swizzling issues in Eden, try a higher render scale.
- For games that reject Qualcomm GPUs, `TU_DEBUG=deck_emu` reports a Steam Deck GPU.
- N uses shorter waits between A8xx sysmem subpasses. Set
  `TU_SYSMEM_RELAX_WFI=false` to restore full waits. U keeps full waits by default.

### U bandwidth tests on LPDDR4X and LPDDR5X

The experimental [bandwidth U build](patches/bandwidth/README.md) targets
large A810 color passes, including disposable 4× MSAA targets and repeated
blending. Try it against standard U with the same settings. See the
[720p ADB results](tests/a810/BANDWIDTH.md) and
[Winlator and emulator guide](tests/a810/GAME-TESTS.md). LPDDR5X and game
performance are unverified. Standard U and N keep their previous defaults.

```bash
PATCH_SET="base bandwidth" BUILD_VERSION=dram2U bash upstream_patches.sh
```

Set `TU_A810_BANDWIDTH=false` in that build and restart for the control policy.
Explicit autotune algorithm and flag overrides bypass this experiment.

Use the same ZIP for both memory types. Turnip cannot infer DRAM bandwidth from the GPU ID.
In standard U, matching DXVK and vkd3d sessions normally prefer system memory. The tile cost only affects
the bandwidth algorithm. To compare per-pass GPU timings instead, enable
`TU_A81X_PROFILE_DX=true` and restart the game. Warm up the scene before recording times.
The profiler occasionally tries the slower mode and can increase stutter. See the
[comparison procedure](tests/a810/README.md#bandwidth-comparison) for controls and rollback.

### U build settings

U uses normal KGSL power management by default. V4U requested maximum GPU power
for every draw context. The `base power` build restores that request by default.
Both new builds accept the switch below. The kernel can reject or limit requests.
See the [DriverLab comparison](tests/a810/README.md#driverlab-and-v4u) for testing.

| Setting | Effect |
| --- | --- |
| `TU_KGSL_MAX_POWER=true` | Request maximum GPU power like V4U. May increase heat and battery use. Set `false` to disable even in `base power`. Restart the app after changing it. |
| `TU_MESH_EMULATION=true` | Enable experimental compute-based mesh shaders. Large dispatches can exceed the emulation limits. |
| `FD_DEV_FEATURES=extra_pvtmem=0` | Test one scratch stride on A810/812 (U and N). |
| `FD_DEV_FEATURES=sp_ps_hysteresis=12288:sp_vs_hysteresis=4096:sp_cs_hysteresis=4096:sp_hs_hysteresis=4096:sp_ds_hysteresis=4096:sp_gs_hysteresis=4096` | Compare the previous thresholds on U or N. All six now default to zero on A810/812. |
| `TU_DRAW_STATE_SKIP_IDENTICAL=false` | Re-record identical dynamic draw states. |
| `TU_PIPELINE_DRAW_STATE_SKIP_IDENTICAL=false` | Re-emit all pipeline groups on bind. |
| `TU_DESC_SETS_SKIP_IDENTICAL=false` | Re-emit graphics descriptor state. |
| `TU_SKIP_STATIC_DYNAMIC_UPLOAD=false` | Re-upload earlier dynamic descriptors when binding static sets. |
| `TU_SSBO_TEMPLATES=false` | Recompute both A8xx storage buffer views for every eligible write. |
| `TU_VB_SKIP_IDENTICAL=false` | Re-record unchanged vertex buffers. Dynamic strides update either way. |
| `TU_SYSMEM_SKIP_EMPTY_RESOLVES=false` | Restore the original cache operations and waits for empty resolve lists on A810/812. Real resolves keep their waits either way. |
| `TU_A81X_PROFILE_DX=true` | Opt into Mesa's GPU timing algorithm on A810/812 for DXVK or vkd3d with the default sysmem preference. Explicit `TU_AUTOTUNE_ALGO` takes priority. |
| `TU_LOG_UBWC=true` | Log per-plane layout decisions and UBWC fallback reasons. Disable during benchmarking. |
| `TU_AT_GMEM_TILE_OVERHEAD=0` | Remove the autotuner’s per-tile cost (8192 bytes on A810/812). |
| `TU_IR3_SCHED_LOWER_LIVE=false` | Restore the original ir3 scheduling tie-breaker. |
| `FD_DEV_FEATURES=has_fs_wave_pair_mode=0` | Disable paired fragment dispatch and its ir3 occupancy adjustment. Use fresh shader and pipeline caches for each comparison. |
| `TU_IR3_SHUFFLE_BROADCAST=1` | Opt in to broadcast lowering for uniform subgroup shuffle indices. |
| `TU_LRZ_PRESERVE_FS_SIDEEFFECTS=true` | Preserve LRZ across some depth-writing draws. This may cause rendering errors. |
| `FD_DEV_FEATURES=disable_concurrent_binning=0` | Re-enable concurrent binning on A8xx. This has caused hangs. |

`FD_DEV_FEATURES` accepts generated GPU properties such as `enable_lrz_fast_clear=0`.
An unknown property can stop the driver from loading. U and N model one SP and one CCU on A810/812
and keep two strides of scratch backing as a precaution. Both reserve 48/16/20 KiB
for VPC in each layout. The [audit](patches/A810-AUDIT.md#gmem-arithmetic) explains
the change in tile space. Both builds passed the [A810 device probes](tests/a810/HAL-AUDIT.md).
Sustained game performance remains unverified.

### Testing draw-heavy emulators on U

Patches 72–75 target CPU time spent updating descriptors, recording draws and
creating pipelines. They may help apps that frequently change textures or
storage buffers, including translated games and Java renderers using Zink.
The benefit depends on the Vulkan calls the renderer makes. No game FPS gain
has been measured. Compare against the previous U at the same power setting.

The [indexed draw test](tests/a810/README.md#indexed-draws-and-descriptor-updates)
checks 1,024 draws per pass and times descriptor updates, recording and submission
separately. See the [patch audit](patches/A810-AUDIT.md#descriptor-and-pipeline-work-in-u)
for eligibility and limits.

### Meshelium with MojoLauncher

The experimental [mesh U build](patches/mesh/README.md) exposes mesh shaders by
default and tests three optimizations for Minecraft's Vulkan renderer. It still
has reduced dispatch limits. Standard U keeps mesh emulation opt-in.

### Minecraft Java with Zink

The ZIP supplies Turnip. Zink comes from the launcher or its renderer package.
Base U includes the draw initiator experiment. To also test the vertex parameter shortcut, use

```bash
PATCH_SET="base multidraw" BUILD_VERSION=multidrawU bash upstream_patches.sh
```

Both changes default to off. Test `TU_MULTIDRAW_INITIATOR=true` and
`TU_MULTIDRAW_FIXED_VS=true` separately. They only affect
`vkCmdDrawMultiIndexedEXT`. See the [comparison procedure](patches/multidraw/README.md)
for MJLauncher/MojoLauncher with Sodium, vanilla and Iris. No on-device gains have been verified.

## Build locally

Use Linux x86-64 with Git, Python 3.10+ with venv, build-essential, Ninja, pkg-config,
Flex, Bison, glslangValidator, curl, zip and unzip. The scripts download Android NDK r29
and the selected Mesa revision. They use ccache if installed and create a local Python
environment if Meson 1.7+, Mako or PyYAML is missing.

```bash
BUILD_VERSION=localN bash turnip_builder_new.sh
BUILD_VERSION=localU bash upstream_patches.sh

# Check the upstream stack without the NDK or compilation.
PATCH_ONLY=1 PY_IDEMPOTENCY_CHECK=1 bash upstream_patches.sh
```

Each build writes `/tmp/Turnip-A81X-V<version>.zip`. Choose different versions to keep
both files. The first argument overrides the default `turnip_workdir/`. The builders
reset and clean their own `mesa-upstream/` and `mesa-fork/` checkouts on every run.
Keep local edits outside them.

- Set `JOBS=4` to limit Ninja parallelism. Override the source with `MESA_REF` (U)
  or `MESA_FORK_REF` and `MESA_FORK_REPO` (N). Use a separate workdir for a different remote.
- `PATCH_SET` selects directories under `patches/`, separated by spaces. Each runs
  `*.patch`, then `*.diff`, then `*.py` in bytewise filename order.
- Rejected hunks and skipped Python anchors fail the build. `ALLOW_FUZZY=1` permits
  partial application for local experiments. [Optional patches](patches/optional) are excluded by default.

## Releases

Run the corresponding build workflow with a version including N or U. It creates
`tu_v<version>` unless **Publish a GitHub release** is unchecked. The workflow’s
`changes` input overrides [.github/release-notes/changes.md](.github/release-notes/changes.md).
If both are empty, standard U uses [upstream highlights](.github/release-notes/upstream.md)
and experimental U builds summarize the selected patch sets.
The [generator](.github/scripts/generate-release-notes.sh) adds build metadata, ZIP size,
SHA-256, patch descriptions and commits since the previous release tag.

When adding a patch, add its filename and description to the generator’s `DESC` table.
Run `CHECK_CATALOGUE=1 bash .github/scripts/generate-release-notes.sh /dev/null`
to check every patch directory, including experiments. Only selected sets appear
as applied in the release notes.

Patch audit checks both pinned trees on pull requests and pushes to main. Run it
manually to compile both drivers and upload test ZIPs.

## Credits and support

Report build issues [here](https://github.com/WinterMist010/AdrenoToolsDriversA810/issues)
or to `voided.exe_` on Discord. This independent project is unaffiliated with Mesa,
Qualcomm, Google or the apps used for testing. Please keep build-specific reports here.

- Mesa and Freedreno contributors, including Karmjit Mahil (Igalia), maintain Turnip.
- whitebelyash, The412Banner ([Banners-Turnip](https://github.com/The412Banner/Banners-Turnip)),
  Vauzi-17 and Max’s Tech Review contributed A8xx support, workarounds, shader changes and tuning.
- WinterMist010 maintains the fork, A810/812 configurations, mesh emulation changes and builders.
- StevenMXZ contributed sync fixes, Hugo223 the sample-shading gate, ilhan-athn7 the original
  build scripts and bylaws libadrenotools.

Some code and documentation were written with AI assistance.
