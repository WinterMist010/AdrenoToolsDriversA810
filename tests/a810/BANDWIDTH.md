# A810 LPDDR4X bandwidth comparison

## Test objective

Reduce GPU time on bandwidth-sensitive Adreno 810 passes without sacrificing
image quality or synchronization. Compare against current U at the same power
policy, isolate changes with a runtime rollback and preserve LPDDR5X defaults
until equivalent device and game comparisons pass. Keep direct ADB tests
separate from [user-run Winlator and emulator tests](GAME-TESTS.md).

## Setup

The phone was a 24115RA8EG, SM7635, Adreno 810 (`0x44010000`), Android 16,
`OS3.0.303.0.WOPIDXM`. The owner identified it as LPDDR4X. No readable
DRAM-type property independently confirmed that. GPU clocks were inaccessible.
The normal governor remained in use. Windows ADB from WSL ran each HAL in a
fresh shell process under a temporary directory, leaving the Android driver
and app installations alone. The control is the 49-patch U stack at
`89fcf1c`, Mesa `cad5ef5553b`. Both archives use Android NDK r29.

| Row | Build | SHA-256 or setting |
|---|---|---|
| C | Turnip-A81X-VdramControlU.zip | `27334b87e3172e4c8f72be0d4f956235209678e2dc2093c48fee2aeb39b76774` |
| T | Turnip-A81X-Vdram2U.zip, C plus [80 and 81](../../patches/bandwidth/README.md) | `c184b8bf416e71260d7183d3312698d9017580e08f52293c098740d90e6177b1` |
| R | Same ZIP as T | `TU_A810_BANDWIDTH=false` |
| Probe | Android arm64 executable | `f732ca04a55ffab2ac8b971cbed5d86612b21073d66f920a261ad75890c7a056` |

## Workload

[The probe](bandwidth.h) renders changing RGBA8 patterns to a 1280×720
single-layer offscreen target. Each case clears the target and records fresh
commands on every submission. It checks **all 921,600 pixels** against CPU
arithmetic after a transfer barrier, readback, wait and host cache invalidation.
Only rendering is bracketed by [Vulkan timestamp queries](https://docs.vulkan.org/samples/latest/samples/api/timestamp_queries/README.html).
Times exclude recording, the subsequent readback and CPU checks. The gaps
between submissions can affect clocks. There is no swapchain or presentation.

| Case | Work |
|---|---|
| single-1 | One opaque fullscreen triangle |
| single-8 | Eight opaque draws scissored into adjacent strips |
| blend-8 | Eight overlapping fullscreen additive draws |
| blend-strips | Eight additive draws covering disjoint strips after the high-overdraw case |
| resolve-1 | One fullscreen draw with 4× MSAA, discarded source and stored resolve |
| resolve-8 | Same MSAA setup with eight disjoint strips |

The native Vulkan process either leaves `pEngineName` unset or supplies
`DXVK` or `vkd3d-proton` to exercise Mesa's configuration matching.
**No Wine, translation layer or game runs inside the probe.** The two names
test policy selection with identical shader inputs. This is neither a DRAM
throughput test nor an FPS benchmark. The integer scissors do not test
partially covered geometry edges.

## Measurements

Each row uses the median of three run medians in GPU milliseconds. Each run
discards ten validated warm-ups per case and records 100 timed samples.
The p95 and p99 columns show the medians of each run's 95th and 99th ordered
samples for C and T. Negative changes mean lower time. Runs rotate each build
through every position within each engine group. See [individual runs](bandwidth-runs.csv).

| Engine name | Case | C | T | R | T vs C | p95 C / T | p99 C / T |
|---|---|---:|---:|---:|---:|---:|---:|
| unset | blend-8 | 3.9475 | 3.9459 | 3.9460 | 0.0% | 3.996 / 3.990 | 4.020 / 4.004 |
| unset | blend-strips | 0.8132 | 0.4600 | 0.8098 | -43.4% | 0.831 / 0.824 | 0.839 / 0.834 |
| unset | resolve-1 | 2.7387 | 1.1751 | 2.7765 | -57.1% | 2.958 / 1.185 | 3.152 / 1.193 |
| unset | resolve-8 | 1.2614 | 1.2215 | 1.2625 | -3.2% | 1.276 / 1.240 | 1.309 / 1.263 |
| unset | single-1 | 0.4571 | 0.4571 | 0.4571 | 0.0% | 0.470 / 0.465 | 0.487 / 0.475 |
| unset | single-8 | 0.8959 | 0.4596 | 0.8910 | -48.7% | 0.937 / 0.460 | 0.987 / 0.483 |
| DXVK | blend-8 | 4.5979 | 3.9416 | 4.6420 | -14.3% | 4.846 / 3.990 | 4.997 / 4.035 |
| DXVK | blend-strips | 0.4580 | 0.4597 | 0.4580 | +0.4% | 0.461 / 0.462 | 0.509 / 0.469 |
| DXVK | resolve-1 | 2.7243 | 1.1731 | 2.7790 | -56.9% | 3.734 / 1.186 | 4.483 / 1.195 |
| DXVK | resolve-8 | 2.7493 | 1.2193 | 2.8008 | -55.7% | 3.695 / 1.227 | 4.468 / 1.234 |
| DXVK | single-1 | 0.4571 | 0.4571 | 0.4571 | 0.0% | 0.469 / 0.458 | 0.486 / 0.469 |
| DXVK | single-8 | 0.4578 | 0.4578 | 0.4578 | 0.0% | 0.463 / 0.466 | 0.468 / 0.477 |
| vkd3d-proton | blend-8 | 4.6660 | 3.9360 | 4.6266 | -15.6% | 5.635 / 4.286 | 6.224 / 4.394 |
| vkd3d-proton | blend-strips | 0.4581 | 0.4597 | 0.4580 | +0.3% | 0.564 / 0.469 | 0.631 / 0.549 |
| vkd3d-proton | resolve-1 | 2.7798 | 1.1727 | 2.7692 | -57.8% | 3.439 / 1.187 | 3.586 / 1.314 |
| vkd3d-proton | resolve-8 | 2.7292 | 1.2185 | 2.7828 | -55.4% | 3.462 / 1.355 | 3.703 / 1.389 |
| vkd3d-proton | single-1 | 0.4572 | 0.4572 | 0.4572 | 0.0% | 0.480 / 0.470 | 0.609 / 0.508 |
| vkd3d-proton | single-8 | 0.4579 | 0.4579 | 0.4579 | 0.0% | 0.670 / 0.586 | 0.744 / 0.595 |

## Interpretation and limits

All **17,820 submissions** in the final 27 processes passed, including
16,200 timed submissions and 1,620 warm-ups. Battery temperature at process
start was 34.8–35.0 °C and Android thermal status was zero at every check.
Separate DXVK-name diagnostic launches showed the same `prefer_sysmem`
preference and confirmed that `TU_A810_BANDWIDTH` switched between active and
inactive. No hardware packet trace or bandwidth counters were collected.

- **The one-draw 4× resolve was the largest consistent win.** With no engine
  name C ranged from 2.6734 to 3.2852 ms and T from 1.1737 to 1.1790 ms.
  The eight-draw case was already fast in native U. With a DX engine name
  both resolve cases improved. The rollback returned to slower medians.
- **Low overlap matters.** Native opaque strips fell from 0.8959 to 0.4596 ms.
  Blended strips fell from 0.8132 to 0.4600 ms. After the heavy blend case,
  30–33 of 100 timed native strip samples on T still exceeded 0.60 ms.
  History takes time to settle, so the tail improved much less than the median.
- **Heavy blends** were essentially unchanged on native U. Median time
  fell by 14.3% and 15.6% with the respective DX engine names. Tracking
  incurred a small cost for non-overlapping DX strips, about 0.002 ms
  (+0.3–0.4%). Some small-pass tails varied across runs. An engine name
  alone says nothing about how often a real renderer issues these passes.
- **Earlier pilots** used forced modes, stock and intermediate builds to
  choose the rules. The first readback mapping was uncached and left long
  gaps between submissions. The final probe prefers cached memory and
  invalidates the mapping after completion. Pilot times are excluded.
  These synthetic cases informed tuning and are not independent game validation.
- **[Regression checks](bandwidth-regression.csv)** ran the 64×64 indexed draw, resolve and compute
  comparisons four times per ZIP in C T T C C T T C order. Every supported
  check passed, including both required subgroup widths and the 32 KiB case.
  The 1,024-draw submit median was 1.8213 vs 1.8192 ms. Recording was 3.3%
  slower and the private-array median 2.0% slower on T, with overlapping
  run ranges for both. Neither establishes a repeatable change. No power or
  compute settings changed.

Keep these patches optional. The final comparison covers one phone and one
resolution. Real translated games, presentation, depth-heavy scenes, other
formats, sustained thermals and LPDDR5X performance still need testing.

## Reproduce

Start in the repository root with the Linux build dependencies described in
the [main guide](../../README.md#build-locally), spirv-val and one authorized
ADB phone. The builders reset their Mesa checkouts. Use a dedicated build
directory free of local edits. Choose a fresh kit directory for each session.

```bash
set -e
unset MESA_REF ALLOW_FUZZY PATCH_ONLY
BUILD_VERSION=dramControlU PATCH_SET=base bash upstream_patches.sh
BUILD_VERSION=dram2U PATCH_SET="base bandwidth" PY_IDEMPOTENCY_CHECK=1 bash upstream_patches.sh
export A810_OUT="$(mktemp -d "$PWD/turnip_workdir/bw-test.XXXXXX")"
bash tests/a810/build.sh
cd "$A810_OUT"
cp /tmp/Turnip-A81X-Vdram{ControlU,2U}.zip .
sha256sum check *.zip
adb devices
bash compare-bandwidth.sh Turnip-A81X-VdramControlU.zip Turnip-A81X-Vdram2U.zip
python3 summarize.py *.txt > runs.csv
```

The matrix runs 27 processes. It checks thermal status before each one and
stops on a nonzero or missing reading. Watch the phone and stop on overheating,
a frozen display or any output mismatch. Keep logs from incomplete sessions
separate. ZIP timestamps and local Mesa patch commits can change rebuild hashes.

For a single reference run or to diagnose a mode, use the following in the
kit directory. Set one override at a time. Forced GMEM can still fall back
for ineligible passes. Startup logging is for a separate diagnostic launch.

```bash
unset A810_DRAW TU_DEBUG TU_KGSL_MAX_POWER TU_AUTOTUNE_ALGO TU_A810_BANDWIDTH A810_ENGINE
A810_BANDWIDTH=1 bash run.sh
A810_BANDWIDTH=1 TU_DEBUG=startup A810_ENGINE=DXVK bash run.sh Turnip-A81X-Vdram2U.zip
A810_BANDWIDTH=1 A810_COMPARE=1 TU_DEBUG=sysmem bash run.sh Turnip-A81X-VdramControlU.zip
A810_BANDWIDTH=1 A810_COMPARE=1 TU_DEBUG=gmem bash run.sh Turnip-A81X-VdramControlU.zip
A810_DRAW=1 A810_COMPARE=1 bash run.sh Turnip-A81X-Vdram2U.zip
```

Keep the ordinary correctness and diagnostic logs out of `summarize.py`.
The draw probe measures host time, including copy and wait during submission.
Its timings cannot be compared directly with the GPU-only rows above.
