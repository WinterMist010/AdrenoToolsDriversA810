# Rootless Adreno 810 comparison

Start with the system driver and **C**. No root, system driver replacement or APK installation is needed. Use an Android arm64 phone with Vulkan 1.3, a Bash host with adb, unzip and sha256sum, and an authorized USB debugging connection. Close other GPU-heavy apps and save your work before experimental runs. Stop if the screen freezes, the GPU resets or the phone gets hot.

## Compute probe

In the unpacked kit directory run these commands. Leave each driver ZIP intact.

```bash
sha256sum -c SHA256SUMS
adb devices
bash run.sh
bash run.sh Turnip-A81X-V4c23dec-controlU.zip
bash run.sh Turnip-A81X-V4c23dec-bandwidthU.zip
```

The script uses a temporary directory under /data/local/tmp. It runs one shell process per driver and removes its files afterward. Each run writes a timestamped text log beside the script. Review filtered logcat lines before sharing because other apps may appear. The no-argument run uses the system Vulkan loader. The ZIP run opens the Android HAL directly and never silently falls back to stock. A missing library, blocked KGSL access or HAL initialization error means the probe could not test that driver. Use an AdrenoTools-enabled app for rendering tests in that case.

The probe checks all 4096 outputs after each of five separate queue submissions per case. It tests cross-lane shared data at 16, 32, 48 and 64 KiB, subgroup shuffles, required subgroup widths 32 and 64, and a dynamically indexed 256-word private array. Cases outside advertised limits are skipped. A 32 KiB driver should skip 48 and 64 KiB. Expected output is `81000000` in hex. Low error bits 1, 2, 4 and 8 indicate shared data, shuffle, subgroup width and private array errors respectively. Zero indicates a missing write. Times include host submit and wait. The compiler may optimize the private array. Passing does not establish physical SP count or maximum occupancy.

## Dynamic rendering probe

Use the same kit to test rendering before the compute cases. This requires a queue that
supports graphics and compute, plus the dynamic rendering feature.

```bash
A810_GRAPHICS=1 bash run.sh
A810_GRAPHICS=1 bash run.sh Turnip-A81X-V4c23dec-controlU.zip
A810_GRAPHICS=1 bash run.sh Turnip-A81X-V4c23dec-bandwidthU.zip
```

Six passes clear a 64×64 RGBA8 image to alternating colors. Slot zero is always unused.
Slot one alternates between no resolve and a real 4× MSAA resolve where supported.
Each pass copies the result back after a Vulkan barrier and checks every pixel.
These zero-draw cases exercise the normal small-pass sysmem path on Turnip. They
check correctness only. Use the game comparison below for performance.

## Builds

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

```bash
# Run in a fresh clone with the control revision available.
git worktree add --detach ../a810-control 4c23dec
(cd ../a810-control && BUILD_VERSION=4c23dec-controlU bash upstream_patches.sh)
BUILD_VERSION=4c23dec-bandwidthU bash upstream_patches.sh
bash tests/a810/build.sh turnip_workdir/mesa-upstream
A810_GRAPHICS=1 bash turnip_workdir/a810-tests/run.sh /tmp/Turnip-A81X-V4c23dec-controlU.zip
A810_GRAPHICS=1 bash turnip_workdir/a810-tests/run.sh /tmp/Turnip-A81X-V4c23dec-bandwidthU.zip
```

The build script uses glslangValidator, spirv-val, the Mesa Android stub headers and ANDROID_NDK_HOME or turnip_workdir/android-ndk-r29. For a host smoke test, compile check.c with a C11 compiler and -ldl, then run beside check.spv using a Vulkan 1.3 software ICD. Host results validate the harness only.

## DriverLab and V4U

Import the **clock-testU** ZIP. Use it for both sides with identical settings except
`TU_KGSL_MAX_POWER=false` on A and `TU_KGSL_MAX_POWER=true` on B. If the app requires
separate drivers, use the previous bandwidthU ZIP on A and clock-testU on B.
Restart the test process between settings. Keep the same resolution, duration, power mode
and starting temperature. Reverse A/B order and repeat at least three times. Stop if hot.

Record scene names, median wall time, GPU time where available, and image differences.
Compare B to the published V4U separately. If B recovers the gap consistently, the
power request is implicated. Check `TU_DEBUG=startup` for kernel acceptance or fallback
in a separate run. If only graphics lags, compare `TU_DEBUG=sysmem` on both drivers.
This control cannot diagnose compute-only slowdowns. Leave DX profiling off.

**4U-BW** is a historical comparison with V4U's original Mesa and patches plus 0020–0024
and revised 63. It retains V4U's power request, relaxed waits, sample shading shortcuts
and unverified cache layout. Its power setting is fixed as in V4U. Use the modern build
for image-quality comparisons. No on-device recovery is established.

Rebuild from a checkout containing the V4U tag history with separate work directories.

```bash
PATCH_SET="base power" BUILD_VERSION=4U-clock-testU bash upstream_patches.sh
bash scripts/build-v4u-bandwidth.sh
```
