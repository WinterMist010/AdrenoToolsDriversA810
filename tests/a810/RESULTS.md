# Adreno 810 driver review and on-device results

**Recommendation — retain the 32 KiB compute limit on U and N. Keep maximum power optional. Hold the release decision until sustained graphics testing is complete.**

The published V4U driver and the original N build returned incorrect data on the same 48 KiB workload. Updated U and corrected N exposed 32 KiB and passed every supported probe. On the same U binary, requesting maximum power reduced median 32 KiB compute latency from **2.8660 to 1.5035 ms**, about 1.9% above V4U. Two workloads had worse p99 latency with that setting. These short tests give a reason to try Power U in games, but they cannot establish game FPS, sustained clocks or battery cost.

These December 24 measurements predate the 48/16/20 KiB VPC layout, zero SP
hysteresis and N topology changes. The [December 27 device audit](HAL-AUDIT.md)
covers the revised U and N builds and their previous versions.

## Test scope and hardware

| Item | Recorded value |
|---|---|
| Session | 24 December 2026, according to the device and host logs |
| Phone | 24115RA8EG, SM7635, Adreno 810, chip ID `0x44010000` |
| Software | Android 16, `OS3.0.303.0.WOPIDXM`, build `BP2A.250605.031.A3` |
| Reference | Android system Vulkan driver, 32 KiB shared memory, subgroup width 64 |
| Native test path | Windows ADB from WSL, arm64 executable in a temporary device directory |
| Thermal conditions | Android thermal status 0 before all nine comparison runs. Battery temperature 34.9–35.0 °C at their starts. GPU temperature and clocks were not sampled continuously. |
| Coverage | One A810. Memory type unverified. No A812 or A829 hardware test. |

The [probe](check.c) used the system loader for stock and opened each supplied Android Vulkan HAL directly for ZIP runs. Each run started a fresh process. The phone’s system driver stayed in place.

## Builds and correctness

The [published V4U archive](https://github.com/WinterMist010/AdrenoToolsDriversA810/releases/tag/tu_v4U) matched the release SHA-256. Its library differed from the fresh local rebuild, so all V4U device measurements used the published archive. U uses Mesa `cad5ef5553b` after the rebase. N uses fork `65ea0568d4c`. Exact tested archive hashes appear below.

| Build | Source or distinguishing change | Advertised shared memory | Required subgroup widths tested | Result |
|---|---|---:|---|---|
| Stock | Android system | 32 KiB | 64 | Six graphics and four compute cases passed |
| Published V4U | Builder `0d6ee01`, Mesa `8d2f221` | 64 KiB | 32, 64 in capped runs | Failed 48 KiB. All seven capped timing cases passed |
| Reviewed U | Builder `b8eba37`, 44 base patches | 32 KiB | 32, 64 | Six graphics and five compute cases passed at both power settings |
| Updated U | `merge-auditU`, 45 base patches including patch 70, switch off | 32 KiB | 32, 64 | Passed at both power settings. Used for repeated timing |
| Power U | `merge-powerU`, `base power` | 32 KiB | 32, 64 | Passed. KGSL accepted the request without an override |
| Original N | `merge-auditN`, before fork patch 0001 | 64 KiB | 64 in capped run | Failed 48 KiB. Supported capped cases passed |
| Corrected N | `merge-fixN`, six fork patches | 32 KiB | 64 | Six graphics and four compute cases passed |

### Shared-memory failure and correction

The [compute shader](check.comp) writes shared data and reads it from other lanes after a barrier. It also checks subgroup shuffles, requested subgroup size and a dynamically indexed private array. Each submission verifies all 4,096 results. The standard path attempts five submissions per case and stops at the first wrong value.

Both failing builds passed 16 and 32 KiB, then produced the same first mismatch at 48 KiB.

```text
Expected   0x81000000
V4U        sharedKiB=48 privateWords=1 requested=0 1.711ms FAIL lane=0 value=81000001
Original N sharedKiB=48 privateWords=1 requested=0 2.639ms FAIL lane=0 value=81000001
```

Bit zero identifies a cross-lane shared-data mismatch. Neither build ran the 64 KiB case. This result establishes a correctness problem within the advertised range. It cannot distinguish a compiler issue from allocation, configuration or physical hardware limits.

The [N correction](../../patches/fork/0001-a81x-shared-memory.patch) lowers only the shared A810/812 record to 32 KiB, matching stock A810 and rebased U. A [device-table check](../../.github/scripts/check-devices.py) enforces this on both branches. The rebuilt N reported `shared=32768` and skipped 48 and 64 KiB. It also skipped required width 32 because it supports only width 64. The correction prevents applications from selecting the failing range. It does not repair execution above 32 KiB.

### Graphics checks

The [dynamic rendering probe](render.h) alternated three clears with an empty resolve and three with a real 4× MSAA resolve. Slot zero stayed unused. Each pass copied a 64×64 RGBA8 image to host-visible memory after a barrier and checked every pixel. All six passed on each tested driver. These zero-draw tests cover small passes and readback visibility. They leave geometry, sample shading, multi-subpass transitions, large GMEM passes, tiled seams and swapchain presentation open.

## Repeated native Vulkan measurements

| Label | Configuration | Why it matters |
|---|---|---|
| V | Published V4U, shipping defaults | Historical baseline with maximum-power request |
| D | Updated U, shipping defaults | Normal KGSL governor |
| P | Same updated U ZIP, `TU_KGSL_MAX_POWER=true` | Isolates the power request while holding the driver binary fixed |

The three rounds ran **V–D–P**, **D–P–V**, then **P–V–D**. Each run used ten validated warm-ups and 100 measured submissions per case. Across nine runs this produced **6,300 timed submissions** plus 630 warm-ups. All passed verification. Comparison mode explicitly capped shared memory at 32 KiB on all drivers.

Times cover host queue submission through queue idle and include the image copy for graphics. Output verification runs outside the timer. The private-array case may be affected by compiler optimization. The figures are milliseconds per submission. Lower is faster.

Each table cell reports the median of three per-run statistics. Per-run p95 and p99 use the 95th and 99th ordered samples out of 100. The last columns show the percentage change in latency when comparing P with D and V. Negative values mean lower latency. All percentages use unrounded inputs.

### Median

| Workload | V4U | U default | U + power | P vs D | P vs V |
|---|---:|---:|---:|---:|---:|
| Empty resolve | 0.5600 | 0.6655 | 0.5850 | -12.1% | +4.5% |
| 4× MSAA resolve | 0.5835 | 0.6545 | 0.5910 | -9.7% | +1.3% |
| 16 KiB shared | 0.7870 | 1.2415 | 0.7430 | -40.2% | -5.6% |
| 32 KiB shared | 1.4750 | 2.8660 | 1.5035 | -47.5% | +1.9% |
| 256 private words | 10.7800 | 12.3245 | 10.7940 | -12.4% | +0.1% |
| Required subgroup 32 | 0.7770 | 1.0390 | 0.7800 | -24.9% | +0.4% |
| Required subgroup 64 | 0.7455 | 1.2635 | 0.7750 | -38.7% | +4.0% |

### 95th percentile

| Workload | V4U | U default | U + power | P vs D | P vs V |
|---|---:|---:|---:|---:|---:|
| Empty resolve | 0.8170 | 0.8820 | 0.7410 | -16.0% | -9.3% |
| 4× MSAA resolve | 0.8330 | 0.9140 | 0.8520 | -6.8% | +2.3% |
| 16 KiB shared | 1.0280 | 1.8690 | 0.8980 | -52.0% | -12.6% |
| 32 KiB shared | 1.6700 | 3.1950 | 1.7720 | -44.5% | +6.1% |
| 256 private words | 12.4080 | 13.7510 | 12.5580 | -8.7% | +1.2% |
| Required subgroup 32 | 1.0480 | 1.4810 | 0.9620 | -35.0% | -8.2% |
| Required subgroup 64 | 0.9970 | 1.5330 | 1.2320 | -19.6% | +23.6% |

### 99th percentile

| Workload | V4U | U default | U + power | P vs D | P vs V |
|---|---:|---:|---:|---:|---:|
| Empty resolve | 0.9420 | 1.2650 | 0.8760 | -30.8% | -7.0% |
| 4× MSAA resolve | 0.9860 | 1.1370 | 1.6520 | +45.3% | +67.5% |
| 16 KiB shared | 1.2540 | 2.5680 | 1.0910 | -57.5% | -13.0% |
| 32 KiB shared | 1.8050 | 3.4050 | 1.8150 | -46.7% | +0.6% |
| 256 private words | 12.8800 | 14.2330 | 13.0160 | -8.6% | +1.1% |
| Required subgroup 32 | 1.6200 | 2.0310 | 1.1030 | -45.7% | -31.9% |
| Required subgroup 64 | 1.0720 | 1.6310 | 1.8320 | +12.3% | +70.9% |

### Interpretation

- **Power policy explains most of the median difference in these probes.** The 32 KiB case took 94.3% longer on D than V. The three D run medians were 2.9090, 2.8215 and 2.8660 ms. The P medians were 1.4625, 1.5035 and 1.5085 ms. These ranges did not overlap.
- **Tail latency needs a separate check.** With the request enabled, 4× resolve p99 rose from 1.137 to 1.652 ms and required-width-64 p99 rose from 1.631 to 1.832 ms. Each p99 is sensitive to a few slow submissions. Repeat with longer traces before attributing stutter to the driver.
- **Kernel acceptance was verified separately.** Startup logging reported `Turnip: KGSL accepted PWR_MAX request` for updated U with the override and for the standalone Power U ZIP at defaults. The repeated P column uses updated U with the override. The separate ZIP received a correctness check only. Kernel acceptance does not guarantee a sustained frequency.
- **Remaining differences have multiple possible causes.** V and P use different Mesa revisions and patch stacks. These comparisons cannot isolate GMEM layout, shader scheduling, synchronization or autotuning.

## Patch and release decisions

| Area | Decision and evidence |
|---|---|
| Compute shared memory | Keep 32 KiB on both branches. Leave the 64 KiB override outside base after the observed data errors. |
| KGSL | Keep the normal governor in base. Offer `base power` for launchers without per-app variables. Set `TU_KGSL_MAX_POWER=false` to disable its request. |
| GMEM and waves | The tested U modeled 256 KiB of tile space. The HAL review reduces that to 220 KiB while retaining 32×16 alignment and 16 modeled resident waves. The 220 KiB layout passed the subsequent rootless probes. |
| Synchronization and MSAA | Keep full waits for real resolves and affected subpasses, and honor requested sample shading. Retain the empty-resolve optimization. The probe did not isolate its speedup. |
| Multi-draw | Patch 70 moved into U base with `TU_MULTIDRAW_INITIATOR` off. Host command-stream comparisons passed. Patch 71 stays optional because the shortcut depends on vertex-state cache validity. Neither path received a device draw test. |
| Other experiments | Keep IB storage reuse, alternate tiling, relaxed waits, sample gating and extra waves optional. Leave mesh emulation and DX profiling opt-in. |

Strict patch application and Python idempotency passed. Host checks covered the generated tables, private-memory retries, bandwidth and resolve accounting, KGSL fallback, and multi-draw command streams. The Android arm64 builds used NDK r29. The comparison runner now forwards the power override, and release notes identify experimental patch settings. See the [source audit](../../patches/A810-AUDIT.md) for layout arithmetic and the [test guide](README.md) for rebuild commands.

## Bannerlator handoff and remaining merge gates

Bannerlator 3.3.1 imported V4U, updated U and Power U. The dedicated Container-9 used Wine 11.0-2, X11 and 1280×720. Its launch screen showed updated U. The standalone AIO Graphics Test 1.6.0 D3D11 spinning cube rendered. The earlier DXVK log predated the session. No fresh per-driver frame-time dataset or completed three-way game comparison was verified before handoff. The live FPS display is excluded.

1. Repeat a fixed DXVK or vkd3d scene with V, D and P. Confirm the active driver in a fresh log. Keep the same launcher, translation layer, camera, graphics settings and cache warm-up. Alternate the order over three 60-second runs each.
2. Compare median, p95 and p99 frame times, matching static images, sustained temperature and battery use. Stop on rendering corruption, a hang, reset or thermal warning.
3. Exercise larger MSAA passes, multiple subpasses, depth and stencil, rotation and resume. Check both GMEM and sysmem paths where supported. Test indexed multi-draw separately before enabling it.
4. Validate the shared record on A812 and smoke-test A829. Reassess the merge after any repeatable latency regression or missing feature is explained.

## Reproduction and evidence

Run from the unpacked test kit with one authorized device and a clean log directory. Keep the historical driver in capped mode. The following commands run the first round. Repeat in the other two orders shown above.

```bash
sha256sum -c SHA256SUMS
unset TU_KGSL_MAX_POWER TU_DEBUG
export A810_COMPARE=1 A810_GRAPHICS=1
bash run.sh Turnip-A81X-V4U.zip
bash run.sh Turnip-A81X-Vmerge-auditU.zip
TU_KGSL_MAX_POWER=true bash run.sh Turnip-A81X-Vmerge-auditU.zip
python3 summarize.py Turnip-*.txt > results.csv
```

The device kit’s `native-results.csv` contains 63 per-run case summaries. Regenerating it from the original nine logs produced an identical file. The probe was later updated to handle devices without 4× MSAA, so the packaged executable differs from the one used during timing. The A810 supported 4× MSAA.

### SHA-256 identifiers

```text
abb18e50eff537f370e8f789a9b1b4f4e260ca5722086915e8feb98144221ef4  a810-tests/Turnip-A81X-V4U.zip
8c2e74d6b7e2abc2c693cf560b254a3ada343d69222cb35a41955abd74405ed5  a810-tests/Turnip-A81X-Vmerge-auditU.zip
5329f2cbd9ad709795d47fa6e8584459a524e76be190fe3b0d98a90a14d8e165  a810-tests/Turnip-A81X-Vmerge-fixN.zip
1f19dd1f92119f9b57efdfcd90f3359787f622b78975214ff68459a1b040a85f  a810-tests/Turnip-A81X-Vmerge-powerU.zip
0dcbac8ee508ee9fd94c2f13f781761eb0ee38dc0ce2729daefb7c48d7e3c841  a810-tests/Turnip-A81X-Vreview-b8eba37U.zip
253b7587bda14573f1a39f83d1000cac6081292c542489e290613eb188c726bd  Turnip-A81X-Vmerge-auditN.zip
497314c861653b596af3810d0540b4adfddbb833819e41fd5f93b6462d83f7ee  comparison/check
4ae411001db3453fff1ac7bdb97c45eec6c93cdf53d0ed19523aa37eb7a67afb  comparison/check.spv
09c37354e6a9cbb65fe0bc2baac2f0db9d5bf4305efdb8e413a61423210de429  comparison/results.csv
```

The original N archive is identified for traceability and excluded from the test kit. The historical V4U ZIP is included only for capped comparisons.
