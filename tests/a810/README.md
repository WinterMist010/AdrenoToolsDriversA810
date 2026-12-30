# Rootless Adreno 810 comparison

Start with the system driver and the updated **U**. Published V4U returned incorrect shared data at 48 KiB on A810. Use comparison mode for V4U. No root, system driver replacement or APK installation is needed. Use an Android arm64 phone with Vulkan 1.3, a Bash host with adb, unzip and sha256sum, and an authorized USB debugging connection. Close other GPU-heavy apps and save your work before experimental runs. Stop if the screen freezes, the GPU resets or the phone gets hot.

## 720p bandwidth probe

Use [these build and run commands](BANDWIDTH.md#reproduce) for the current
A810 bandwidth comparison. The probe checks every pixel of six render passes
and reports GPU timestamps. The earlier [bandwidth comparison](#bandwidth-comparison)
below refers to the historical base patches. Use the separate
[game test guide](GAME-TESTS.md) for Winlator and emulators.

## Compute probe

In the unpacked kit directory run these commands. Leave each driver ZIP intact.

```bash
sha256sum -c SHA256SUMS
unset TU_KGSL_MAX_POWER
adb devices
bash run.sh
A810_COMPARE=1 bash run.sh Turnip-A81X-V4U.zip
bash run.sh Turnip-A81X-Vmerge-auditU.zip
```

The script uses a temporary directory under /data/local/tmp. It runs one shell process per driver and removes its files afterward. Each run writes a timestamped text log beside the script. Review filtered logcat lines before sharing because other apps may appear. The no-argument run uses the system Vulkan loader. The ZIP run opens the Android HAL directly and never silently falls back to stock. A missing library, blocked KGSL access or HAL initialization error means the probe could not test that driver. Use an AdrenoTools-enabled app for rendering tests in that case.

The probe checks all 4096 outputs after each of five separate queue submissions per case. It tests cross-lane shared data at 16, 32, 48 and 64 KiB, subgroup shuffles, required subgroup widths 32 and 64, and a dynamically indexed 256-word private array. Cases outside advertised limits are skipped. A 32 KiB driver should skip 48 and 64 KiB. Expected output is `81000000` in hex. Low error bits 1, 2, 4 and 8 indicate shared data, shuffle, subgroup width and private array errors respectively. Zero indicates a missing write. Times include host submit and wait. The compiler may optimize the private array. Passing does not establish physical SP count or maximum occupancy.

## Dynamic rendering probe

Use the same kit to test rendering before the compute cases. This requires a queue that
supports graphics and compute, plus the dynamic rendering feature.

```bash
unset TU_KGSL_MAX_POWER
A810_GRAPHICS=1 bash run.sh
A810_GRAPHICS=1 A810_COMPARE=1 bash run.sh Turnip-A81X-V4U.zip
A810_GRAPHICS=1 bash run.sh Turnip-A81X-Vmerge-auditU.zip
A810_GRAPHICS=1 TU_KGSL_MAX_POWER=true bash run.sh Turnip-A81X-Vmerge-auditU.zip
```

Six passes clear a 64×64 RGBA8 image to alternating colors. Slot zero is always unused.
Slot one alternates between no resolve and a real 4× MSAA resolve where supported.
Each pass copies the result back after a Vulkan barrier and checks every pixel.
These zero-draw cases exercise the normal small-pass sysmem path on Turnip. They
check correctness only. Use the game comparison below for performance.

## Indexed draws and descriptor updates

Rebuild the kit with `bash tests/a810/build.sh` and run from its output directory.
The optional `A810_DRAW=1` enables the graphics checks and adds 1,024 indexed
quad draws in one pass. The probe binds a dynamic uniform buffer in set 0 once,
then switches the storage buffer in set 1 for each draw. Each quad covers a
distinct 2×2 cell. Both the tint and checkerboard change between submissions.
Every submission must match all 4,096 expected pixels, including warm-ups.

Use a clean log directory. Replace `candidate.zip` with the U build under test.
Keep power settings and temperatures comparable and rotate the order over
several rounds. The script records explicit overrides in the log and filename.

```bash
unset TU_KGSL_MAX_POWER TU_DEBUG TU_SKIP_STATIC_DYNAMIC_UPLOAD TU_SSBO_TEMPLATES
export A810_DRAW=1 A810_COMPARE=1
bash run.sh
bash run.sh Turnip-A81X-Vmerge-auditU.zip
bash run.sh candidate.zip
TU_SKIP_STATIC_DYNAMIC_UPLOAD=false bash run.sh candidate.zip
TU_SSBO_TEMPLATES=false bash run.sh candidate.zip
python3 summarize.py *.txt > draws.csv
unset A810_DRAW A810_COMPARE
```

The three draw timings are separate wall-clock intervals per batch.

| CSV case | Included work |
|---|---|
| `draw=update1024` | 1,024 individual `vkUpdateDescriptorSets` calls with one SSBO each |
| `draw=record1024` | Begin through end of command recording, including binds, draws, barriers and copy commands |
| `draw=submit1024` | Queue submission through idle, including executing the readback copy |

Pipeline creation, descriptor allocation, command pool reset and pixel checks
are outside these timers. The short updates and recording phases can be noisy.
Use the same ZIP with one switch changed to assess each optimization. This
synthetic workload focuses on binding overhead and cannot predict game FPS.

## Short timing comparison

Use a fresh directory for each session. For the three configurations below, rotate
the order on subsequent rounds. Record battery temperature and thermal status
before each run. Stop if throttling starts or any output fails verification.

```bash
unset TU_KGSL_MAX_POWER TU_DEBUG
export A810_COMPARE=1 A810_GRAPHICS=1
bash run.sh Turnip-A81X-V4U.zip
bash run.sh Turnip-A81X-Vmerge-auditU.zip
TU_KGSL_MAX_POWER=true bash run.sh Turnip-A81X-Vmerge-auditU.zip
python3 summarize.py Turnip-*.txt > results.csv
unset A810_COMPARE A810_GRAPHICS
```

Comparison mode caps cases at 32 KiB even if a driver advertises more. It validates
ten warm-ups and 100 timed submissions per supported case. Each time covers host
submit through queue idle, including image copy for graphics. The CSV reports
median and nearest-rank p95 and p99 in milliseconds. Only pass comparison logs to
the script. Keep ordinary five-submit correctness logs in a separate directory.

## Merge comparison

Use the [published V4U ZIP](https://github.com/WinterMist010/AdrenoToolsDriversA810/releases/tag/tu_v4U)
from builder `0d6ee01` (Mesa `8d2f221`). Its SHA-256 is
`abb18e50eff537f370e8f789a9b1b4f4e260ca5722086915e8feb98144221ef4`.
The reviewed candidate is `b8eba37` (Mesa `cad5ef5`, 44 patches). The updated
`merge-auditU` build adds patch 70, off by default. Record the exact ZIP hash
for each build. Run the matrix for each candidate separately.

| Run | Driver | Power setting |
|---|---|---|
| 1 | Published V4U | Shipping default, requests maximum power |
| 2 | Candidate | Shipping default, normal governor |
| 3 | Same candidate ZIP | `TU_KGSL_MAX_POWER=true` |

Unset overrides before each row. The kit forwards the graphics and comparison flags, explicit power setting and optional `TU_DEBUG=startup` diagnostics. A logged request does not establish kernel acceptance.
For apps, set variables in the launcher and restart. Check `TU_DEBUG=startup`
separately for acceptance or fallback. Compare 2 and 3 to isolate the request.
Compare 1 and 3 for remaining differences, including GMEM capacity and waits.

Use a compute workload, native Vulkan with 4× MSAA or multiple subpasses and
a DXVK or vkd3d replay. Alternate order for at least three warmed 60-second
runs per row with matching firmware, settings and starting temperatures.
Record median, p95 and p99 frame times, compute times, feature skips, images
and GPU faults. Investigate repeatable slowdowns beyond run-to-run variation.
Block promotion for wrong pixels, resets, hangs or unexplained feature loss.
Report A812 separately and smoke-test A829 for cache layout regressions.
Return to the published ZIP to roll back.

## Historical builds

All use Mesa cad5ef5553b, Android arm64, NDK r29 and the builder’s API 35 compiler wrapper. The ZIP metadata follows the existing AdrenoTools schema.

| Label | Purpose | Rebuild with PATCH_SET |
|---|---|---|
| A | Pristine Turnip control | `pristine` |
| Upstream | Five independent Mesa patches without the local feature stack | `upstream` |
| B | Original 41-patch working tree at audit start, including power request and relaxed waits | Archived pre-audit stack |
| C | First audit control, 38 patches | `base` at `4c23dec` |
| U | Bandwidth candidate, 43 patches | `base` at `bedf359` |
| D-shared | C with 64 KiB advertised on A81x | `base shared` |
| D-waves | C with 32 resident waves and 16 waves per workgroup | `base waves` |
| D-tiles | C with 64×32 alignment | Base plus the optional tiling script only |

Build the historical D variants at `4c23dec` and compare each directly with C. Run B and D-shared last because they expose an unverified shared-memory limit. A passing D-shared run warrants further stress and conformance tests. Do not promote it on a single pass. B and C differ in several ways, so an FPS difference alone cannot identify the responsible patch.

## Graphics and stability

Use the same AdrenoTools-capable app, renderer, content, camera position, resolution and settings. Restart the app and clear only its shader and pipeline caches between drivers. Confirm the selected driver from its log. Record device model, firmware, exact ZIP hash, test case and settings.

1. With C, A and Upstream, compare an identical scene in auto, `TU_DEBUG=sysmem` and `TU_DEBUG=gmem` if the launcher supports environment variables. Some passes cannot use GMEM. Verify the chosen path from logs where available. Compare D-tiles for odd resolutions, thin geometry and tile seams.
2. Check depth clears, reversed depth, masked MRT writes, 4× MSAA resolves and multi-subpass postprocessing. Capture the same static frame with `adb exec-out screencap -p > frame.png`. Compare matching crops excluding system UI and changing overlays. Check compressed swapchains, rotation and resume for green or black frames.
3. Stress repeated descriptor changes, dynamic offsets, secondary command buffers, shader compilation, command pool recreation and scene transitions for ten minutes. For scratch differences compare C with `FD_DEV_FEATURES=extra_pvtmem=0` after baseline success. Use fresh caches and change only one variable per run.
4. Test `TU_MESH_EMULATION=true` separately for apps requiring mesh shaders. Check indirect counts and culled clusters. The emulation cannot cover Vulkan’s full dispatch range. Leave indexed mesh and multidraw off for the baseline.
5. Repeat stable workloads three times after warm-up with similar starting temperatures. Compare median and p95 frame times, image correctness and resets. Treat wrong pixels, timeouts, failed submits or GPU faults as failures even when average FPS improves. Revert to the previous working ZIP using the app’s driver manager.

## Bandwidth comparison

This historical C versus U comparison isolates the bandwidth series. Both use normal power management.

Start with a reproducible DXVK scene and a vkd3d-proton scene. Repeat on native Vulkan
and a Switch emulator as regression checks. Record phone model, verified memory type or
unknown, firmware, launcher, translation-layer version, graphics settings, resolution,
ZIP hash and the exact camera or replay. Compare drivers on the same phone. Use the
system driver as an additional reference where the launcher supports it.

| Run | Driver and settings | Question |
|---|---|---|
| 1 | C, defaults | How did the previous U perform? |
| 2 | U, defaults | Does the new default improve frame times? |
| 3 | U, `TU_SYSMEM_SKIP_EMPTY_RESOLVES=false` | How much of the difference comes from skipping empty work? |
| 4 | U, `TU_AUTOTUNE_ALGO=bandwidth` | How does the revised estimate compare with the engine preference? |
| 5 | Run 4 with `TU_AT_GMEM_TILE_OVERHEAD=0`, then 4096 and 16384 | Compare with the 8192-byte default from run 4. |
| 6 | U, `TU_A81X_PROFILE_DX=true` | Can GPU timing improve the DX engine preference? |
| 7 | U, `TU_AUTOTUNE_ALGO=profiled` | Test profiling explicitly on any engine. |
| 8 | U, `TU_DEBUG=sysmem`, then separately `TU_DEBUG=gmem` | Diagnose path sensitivity. Some passes cannot tile. |

Reset all overrides between rows and restart the app. In a separate diagnostic launch
use `TU_DEBUG=startup` to check the selected algorithm in the `TU_AUTOTUNE` line.
Use `TU_LOG_UBWC=true` to inspect compression on render targets, storage images,
mutable views and swapchains. Compare rotation and resume with linear and compressed
buffers. Disable logging before timing. Neither probe measures game performance.

Check empty dynamic resolves followed by texture reads, mixed unused and live MSAA
slots, depth-only and stencil-only D32S8 operations, D24S8, 4× resolves, MSRTSS
loads, layered rendering, multiple subpasses and suspend/resume. Compare static frames
against C. A stale image, new artifact, crash, timeout or reset fails the run.

Warm up until shader compilation settles, then capture three 60-second runs per
configuration, alternating control and candidate with comparable starting temperatures.
Record median, p95 and p99 frame times in milliseconds for each run. Keep profiling
experimental until an improvement exceeds run-to-run variation on LPDDR4X without
repeatable LPDDR5X or image regressions. Report A812 separately. Remove all variables
and select C to roll back the complete stack.

## Rebuild from this repository

Use a fresh clone with the review history. Keep historical builds in detached
worktrees so the ZIP labels match the source. The local V4U rebuild is a
reproduction check. Use the published ZIP for run 1.

```bash
set -e
unset MESA_REF PATCH_SET PATCH_ONLY ALLOW_FUZZY
git worktree add --detach ../a810-v4u 0d6ee01
git worktree add --detach ../a810-reviewed b8eba37
(cd ../a810-v4u && BUILD_VERSION=0d6ee01-rebuildU bash upstream_patches.sh)
(cd ../a810-reviewed && BUILD_VERSION=review-b8eba37U bash upstream_patches.sh)
BUILD_VERSION=merge-auditU bash upstream_patches.sh
bash tests/a810/build.sh
cd turnip_workdir/a810-tests
curl -fLO https://github.com/WinterMist010/AdrenoToolsDriversA810/releases/download/tu_v4U/Turnip-A81X-V4U.zip
echo 'abb18e50eff537f370e8f789a9b1b4f4e260ca5722086915e8feb98144221ef4  Turnip-A81X-V4U.zip' | sha256sum -c -
cp /tmp/Turnip-A81X-V{review-b8eba37,merge-audit}U.zip .
sha256sum check check.spv draw.vert.spv draw.frag.spv bandwidth.vert.spv bandwidth.frag.spv run.sh summarize.py Turnip-A81X-V*.zip > SHA256SUMS
```

For the historical bandwidth pair, run from the repository root with the same clean environment.

```bash
git worktree add --detach ../a810-control 4c23dec
git worktree add --detach ../a810-bandwidth bedf359
(cd ../a810-control && BUILD_VERSION=4c23dec-controlU bash upstream_patches.sh)
(cd ../a810-bandwidth && BUILD_VERSION=bedf359-bandwidthU bash upstream_patches.sh)
```

The build script uses glslangValidator, spirv-val, the Mesa Android stub headers and ANDROID_NDK_HOME or turnip_workdir/android-ndk-r29. For a host smoke test, compile check.c with a C11 compiler and -ldl, then run beside the compiled SPIR-V files using a Vulkan 1.3 software ICD. Host results validate the harness only.

## DriverLab and V4U

Use the merge matrix above. If the launcher cannot set environment variables, compare the same revision built as `base` and `base power` for rows 2 and 3. If only graphics lags, compare `TU_DEBUG=sysmem`
on both drivers. This control cannot diagnose compute-only slowdowns.
Leave DX profiling off.

**4U-BW** is a historical comparison with V4U's original Mesa and patches plus 0020–0024
and revised 63. It retains V4U's power request, relaxed waits, sample shading shortcuts
and unverified cache layout. Its power setting is fixed as in V4U. Use the modern build
for image-quality comparisons. No on-device recovery is established.

Rebuild from a checkout containing the V4U tag history with separate work directories.

```bash
PATCH_SET="base power" BUILD_VERSION=4U-clock-testU bash upstream_patches.sh
bash scripts/build-v4u-bandwidth.sh
```
