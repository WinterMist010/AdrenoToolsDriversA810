# Rootless Adreno 810 comparison

Start with the system driver and **C**. No root, system driver replacement or APK installation is needed. Use an Android arm64 phone with Vulkan 1.3, a Bash host with adb, unzip and sha256sum, and an authorized USB debugging connection. Close other GPU-heavy apps and save your work before experimental runs. Stop if the screen freezes, the GPU resets or the phone gets hot.

## Compute probe

In the unpacked kit directory run these commands. Leave each driver ZIP intact.

```bash
sha256sum -c SHA256SUMS
adb devices
bash run.sh
bash run.sh Turnip-A81X-Vcad5ef5-auditC.zip
bash run.sh Turnip-A81X-Vcad5ef5-auditA.zip
bash run.sh Turnip-A81X-Vcad5ef5-auditUpstream.zip
```

The script uses a temporary directory under /data/local/tmp. It runs one shell process per driver and removes its files afterward. Each run writes a timestamped text log beside the script. Review filtered logcat lines before sharing because other apps may appear. The no-argument run uses the system Vulkan loader. The ZIP run opens the Android HAL directly and never silently falls back to stock. A missing library, blocked KGSL access or HAL initialization error means the probe could not test that driver. Use an AdrenoTools-enabled app for rendering tests in that case.

The probe checks all 4096 outputs after each of five separate queue submissions per case. It tests cross-lane shared data at 16, 32, 48 and 64 KiB, subgroup shuffles, required subgroup widths 32 and 64, and a dynamically indexed 256-word private array. Cases outside advertised limits are skipped. A 32 KiB driver should skip 48 and 64 KiB. Expected output is `81000000` in hex. Low error bits 1, 2, 4 and 8 indicate shared data, shuffle, subgroup width and private array errors respectively. Zero indicates a missing write. Times include host submit and wait. The compiler may optimize the private array. Passing does not establish physical SP count or maximum occupancy.

## Builds

All use Mesa cad5ef5553b, Android arm64, NDK r29 and the builder’s API 35 compiler wrapper. The ZIP metadata follows the existing AdrenoTools schema.

| Label | Purpose | Rebuild with PATCH_SET |
|---|---|---|
| A | Pristine Turnip control | `pristine` |
| Upstream | Five independent Mesa patches without the local feature stack | `upstream` |
| B | Original 41-patch working tree at audit start, including power request and relaxed waits | Archived pre-audit stack |
| C | Revised default, 38 patches | `base` |
| D-shared | C with 64 KiB advertised on A81x | `base shared` |
| D-waves | C with 32 resident waves and 16 waves per workgroup | `base waves` |
| D-tiles | C with 64×32 alignment | Base plus the optional tiling script only |

Compare each D directly with C. Run B and D-shared last because they expose an unverified shared-memory limit. A passing D-shared run warrants further stress and conformance tests. Do not promote it on a single pass. B and C differ in several ways, so an FPS difference alone cannot identify the responsible patch.

## Graphics and stability

Use the same AdrenoTools-capable app, renderer, content, camera position, resolution and settings. Restart the app and clear only its shader and pipeline caches between drivers. Confirm the selected driver from its log. Record device model, firmware, exact ZIP hash, test case and settings.

1. With C, A and Upstream, compare an identical scene in auto, `TU_DEBUG=sysmem` and `TU_DEBUG=gmem` if the launcher supports environment variables. Some passes cannot use GMEM. Verify the chosen path from logs where available. Compare D-tiles for odd resolutions, thin geometry and tile seams.
2. Check depth clears, reversed depth, masked MRT writes, 4× MSAA resolves and multi-subpass postprocessing. Capture the same static frame with `adb exec-out screencap -p > frame.png`. Compare matching crops excluding system UI and changing overlays. Check compressed swapchains, rotation and resume for green or black frames.
3. Stress repeated descriptor changes, dynamic offsets, secondary command buffers, shader compilation, command pool recreation and scene transitions for ten minutes. For scratch differences compare C with `FD_DEV_FEATURES=extra_pvtmem=0` after baseline success. Use fresh caches and change only one variable per run.
4. Test `TU_MESH_EMULATION=true` separately for apps requiring mesh shaders. Check indirect counts and culled clusters. The emulation cannot cover Vulkan’s full dispatch range. Leave indexed mesh and multidraw off for the baseline.
5. Repeat stable workloads three times after warm-up with similar starting temperatures. Compare median and p95 frame times, image correctness and resets. Treat wrong pixels, timeouts, failed submits or GPU faults as failures even when average FPS improves. Revert to the previous working ZIP using the app’s driver manager.

## Rebuild from this repository

```bash
BUILD_VERSION=cad5ef5-auditC bash upstream_patches.sh
bash tests/a810/build.sh turnip_workdir/mesa-upstream
bash turnip_workdir/a810-tests/run.sh /tmp/Turnip-A81X-Vcad5ef5-auditC.zip
```

The build script uses glslangValidator, spirv-val, the Mesa Android stub headers and ANDROID_NDK_HOME or turnip_workdir/android-ndk-r29. For a host smoke test, compile check.c with a C11 compiler and -ldl, then run beside check.spv using a Vulkan 1.3 software ICD. Host results validate the harness only.
