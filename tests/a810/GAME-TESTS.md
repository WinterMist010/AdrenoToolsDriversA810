# A810 bandwidth build in Winlator and emulators

Compare on **one phone at a time**. Use the same procedure on an LPDDR5X A810
before considering a change to standard U. Record the RAM type from the exact
phone variant or label it unknown. Chip ID alone cannot distinguish it.

## Prepare the two drivers

1. Use the intact ZIPs from the [device report](BANDWIDTH.md). **C** is
   `Turnip-A81X-VdramControlU.zip` and **T** is `Turnip-A81X-Vdram2U.zip`.
   Both use the normal governor. Neither requires root or system driver replacement.
2. Copy them to Downloads over USB, or run the commands below from the folder
   containing the ZIPs with a single authorized device. Compare both hashes
   with the report. Use Windows paths with Windows ADB.
   ```bash
   adb devices
   sha256sum Turnip-A81X-Vdram{ControlU,2U}.zip
   adb push Turnip-A81X-VdramControlU.zip Turnip-A81X-Vdram2U.zip /sdcard/Download/
   ```
3. Import both ZIPs through the app's custom Turnip or AdrenoTools driver manager.
   Check the selected name for **dramControlU** or **dram2U**. A launcher that only
   accepts its own driver format needs an AdrenoTools-compatible build for this test.
   Save the original driver name and back up the save or use a duplicate container.
4. Remove any `TU_DEBUG`, `TU_AUTOTUNE_ALGO`, `tu_autotune_algorithm`,
   `TU_AUTOTUNE_FLAGS`, `TU_A81X_PROFILE_DX`, `TU_KGSL_MAX_POWER`,
   `FD_DEV_FEATURES` and `TU_A810_BANDWIDTH` overrides from the launcher,
   container and shortcut. Keep the same power mode, charging state, fan, display
   refresh rate, brightness and background apps throughout. Disable recording and
   extra overlays during timing. Never disable thermal protection.

## Winlator or Bannerlator

Menu names vary across builds. Use the same app version and container for every row.

1. Stop the container. Edit its graphics settings, select Turnip and select C.
   Check for a per-game shortcut driver override. Keep Wine, Box64 preset, CPU
   affinity, video memory setting, audio, desktop backend and container resolution
   fixed. Start at **1280×720** with dynamic resolution and upscaling disabled.
2. For a D3D11 game select **DXVK**, record the exact version and force the game to
   D3D11 if it offers a choice. For a D3D12 game use **vkd3d-proton** and record
   its version separately. Do not compare different APIs as a driver A/B.
3. Verify each driver once outside timing. Start a fresh log, launch the game
   to a scene, then stop logging. Confirm Turnip on Adreno 810 and the intended
   wrapper from the new launcher or wrapper log. Both builds can report the
   same Mesa version, so also save the driver selection and ZIP hash. If supported,
   set `TU_DEBUG=startup` for this launch and inspect Android logs immediately.
   ```bash
   adb logcat -d -t 1000 | grep -Ei 'TU_A810_BANDWIDTH|TU_AUTOTUNE|Turnip|VK_ERROR_DEVICE_LOST'
   ```
   T should log `TU_A810_BANDWIDTH: active` when eligible. C lacks this message.
   An active policy does not prove the game used a qualifying pass. If logs are
   unavailable mark path selection unconfirmed. Avoid sharing unrelated log lines.
   [DXVK](https://github.com/doitsujin/dxvk#logs) can write fresh per-game logs
   with `DXVK_LOG_LEVEL=info` and `DXVK_LOG_PATH=.` in a writable working
   directory. For [vkd3d-proton](https://github.com/HansKristian-Work/vkd3d-proton#environment-variables)
   try `VKD3D_DEBUG=info` and `VKD3D_LOG_FILE=run-T.log`. Remove these
   diagnostic variables and restart before recording.
4. Use a built-in benchmark, replay or identical save and camera route. Start
   with a scene containing transparencies or particles, then a low-overdraw
   outdoor scene. If available run a separate comparison with **4× MSAA** and
   one without. TAA and FXAA exercise different paths. A game can store its
   multisample target, use depth, a different format or multiple targets and
   miss both new shortcuts. Check vegetation, particle edges, water, UI and
   dark transitions. Capture a static frame per driver outside timed runs.
5. Stop the entire container between driver changes. Select T, warm its own
   cache and repeat. For **R** keep T selected and add the environment variable
   `TU_A810_BANDWIDTH=false` before launch. Remove it when returning to T.
   If the launcher cannot pass variables use C and T alone. Never set
   `A810_ENGINE` in a game. It belongs only to the synthetic probe.

## Console and Java emulators

- In a Vulkan console emulator select Vulkan, import C and T through its GPU
  driver manager, then restart after each change. Fix the emulator version,
  game update, handheld/docked mode, internal scale, accuracy level, asynchronous
  shader compilation, frame limit and mods. Start at 1×. Load the same in-game
  save and follow the same route past translucent effects, menus, water and
  post-processing. Check for seams, stale frames and missing effects. Repeat at
  a higher scale separately if the game stays capped. Track emulation speed
  and audio skips alongside frame times. Avoid changing game speed to uncap FPS.
- In MojoLauncher or a similar Java launcher keep the same Java, Zink, Minecraft,
  loader, mods and renderer versions. Select each driver and restart Java.
  Confirm Zink over Turnip in the log. Use a pre-generated world with fixed time,
  weather, render distance, loaded chunks and camera route. Run with no shaders
  first, then repeat with a fixed shader pack. Leave experimental mesh and
  multi-draw switches off. Compare water, foliage, text, terrain and chunk borders.

## Record and decide

1. Warm each driver until compilation and loading settle. Use separate warmed
   caches where possible. Record cold startup separately. Note thermal status
   and battery temperature before and after each run. Start within about 1 °C
   of the other runs. Stop on throttling, a thermal warning, hang or device loss.
   ```bash
   adb shell dumpsys thermalservice | grep 'Thermal Status'
   adb shell dumpsys battery | grep 'temperature:'
   adb exec-out screencap -p > scene-T.png
   ```
   Battery readings are tenths of a degree Celsius. A screenshot can contain
   private notifications. Capture only outside the timed interval.
2. Record at least 60 seconds per row in three rounds **C T R**, **T R C**,
   **R C T**. Without R use **C T**, **T C**, **C T**, **T C**. Use the same
   route and frame cap. Repeat a promising result for ten sustained minutes
   per build, allowing the phone to cool between runs.
3. Export per-frame milliseconds from the benchmark or renderer if available.
   Keep one file per run. For a CSV with one frame per row, run the following
   from the repo root with the exact column heading. Exclude menus and loading
   consistently. If only the built-in aggregate FPS is available, record that
   and mark percentiles unavailable. A live FPS counter cannot supply tails.
   ```bash
   python3 tests/a810/frame-times.py 'FrameTimeMs' C1.csv T1.csv R1.csv
   ```
4. Compare run medians, p95 and p99 separately. Report actual ranges, repeated
   hitches and image differences even if average FPS rises. Treat changes within
   run-to-run spread as inconclusive. Do not promote if a repeatable LPDDR5X
   regression, wrong pixels, crash or GPU fault appears. Re-select C or the
   previously working driver, remove overrides and restart to roll back.

Record one row per run with the following fields.

```csv
phone,ram,firmware,app,wrapper,game,scene,resolution,msaa,driver_sha256,overrides,round,seconds,battery_start_C,battery_end_C,thermal_status,median_ms,p95_ms,p99_ms,avg_fps,visual_or_stability_notes
```
