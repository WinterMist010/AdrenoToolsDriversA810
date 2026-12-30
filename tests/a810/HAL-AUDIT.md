# A810 device audit of the stock-driver changes

## Scope

On 27 December 2026 the rootless probe ran on a 24115RA8EG with SM7635,
Adreno 810 (`0x44010000`), Android 16 and OS3.0.303.0.WOPIDXM. The phone’s
`/vendor/lib64/hw/vulkan.adreno.so` SHA-256 matched the inspected ELF
(`6b6ebdc210842c552d673c7913411589c45f48b042c5c80cd9dd19fa86ac216b`).
Stock used Android's Vulkan loader. Each Turnip run opened a specific library
in a fresh process under /data/local/tmp. No system driver or app was replaced.

| ZIP version | Role | SHA-256 |
|---|---|---|
| perfU | Prior U with draw patches 72–75 | `367ade44a01d18f288a94105ec2ba5e7d98e8fb3e258ee6fe149e583b8d2105b` |
| halAuditU | Revised U | `7983dad4412c35d93e16485e78b029418588d9a7e5226c9921dc52c442bd67dc` |
| merge-fixN | Prior N with 32 KiB shared memory | `5329f2cbd9ad709795d47fa6e8584459a524e76be190fe3b0d98a90a14d8e165` |
| halAuditN | Revised N | `04fa3cb80418b7ba9ee476b16fa60c90d4af4cd77b3439499b7615ba612560f3` |

## Direct kernel and profile checks

A read-only KGSL query returned chip ID `0x44010000`, 589,824 GMEM bytes
(**576 KiB**), highest bank bit **14** and UBWC mode 4 (KGSL_UBWC_4_0).
Both versions of `tu_knl_kgsl.cc` populate the UBWC configuration from KGSL.
Both versions of `tu_device.cc` use the device-table bank bit only if that
property is zero. The U and N fallback values of 15 and 16 therefore do not
control this phone. Avoid hardcoding 14 across different memory configurations.

The phone also supplied `/vendor/lib64/libadreno_app_profiles.so` (SHA-256
`436549d7680051f60d17f8395cdc1b1802727cc57ec5876162af01c626b89a54`).
It exports `ApplyApplicationProfile` and contains code for additional profile
data from the vendor service. A literal search for setting ID `0x28f1b242`
found no matching little-endian word or unsigned protobuf varint. Settings
can also be supplied by name or externally. This leaves the effective
RB_RESOLVE_CR_CNTL bit unknown. The tests exercise Turnip with its existing
setting and do not compare bit 0 directly.

## Standard probe

One stock reference and four runs of each Turnip ZIP passed. Each Turnip ZIP
occupied each position in a round once. The [indexed draw probe](README.md#indexed-draws-and-descriptor-updates)
ran with `A810_DRAW=1 A810_COMPARE=1` and default power options. Each case
used ten warm-ups followed by 100 timed samples per run. All builds reported
32 KiB shared memory and subgroup width 64. Both U builds additionally supported
required width 32. The probe skipped unsupported widths and capped shared
allocations at 32 KiB. It checked every output word and every RGBA8 pixel.

Median of run medians in milliseconds, lower is faster. Stock has one run only.
The submit measurement includes a copy to host-visible memory and queue idle.
Updating and recording are host operations.

| 64×64 graphics or compute case | Stock | Prior U | Revised U | Prior N | Revised N |
|---|---:|---:|---:|---:|---:|
| No resolve | 0.458 | 0.708 | 0.689 | 0.698 | 0.668 |
| 4× MSAA resolve | 0.465 | 0.719 | 0.701 | 0.692 | 0.672 |
| 1,024 descriptor updates | 1.508 | 0.035 | 0.034 | 0.152 | 0.150 |
| Record 1,024 draws | 3.248 | 0.256 | 0.253 | 0.246 | 0.250 |
| Submit 1,024 draws and wait | 2.466 | 1.099 | 1.112 | 1.105 | 1.102 |
| Shared 16 KiB | 1.237 | 0.799 | 0.828 | 0.815 | 0.789 |
| Shared 32 KiB | 2.576 | 1.321 | 1.206 | 1.273 | 1.246 |
| Private array, 256 words | 10.696 | 10.339 | 10.586 | 10.451 | 10.374 |
| Required subgroup 32 | — | 0.721 | 0.757 | — | — |
| Required subgroup 64 | 0.692 | 0.830 | 0.819 | 0.665 | 0.733 |

Small draw submission changed by about +1.2% on U and −0.3% on N. The N
required-width-64 median rose about 10%, with overlapping run ranges
(0.627–0.821 and 0.648–0.829 ms). Revised U’s 32 KiB median fell about 9%.
Power and scheduling vary. These timings alone cannot identify the cause.
The private-array case checks results without proving actual scratch traffic.

## Larger graphics passes

The audit copy enlarged the RGBA8 render area and readback to 544×544.
The same 32×32 grid of indexed quads now covers 17×17 pixels per quad.
A single color image alone spans 1,156 KiB, exceeding the modeled tile space
of all four configurations. The probe compared every pixel, including those
near tile boundaries. It kept the original 4,096 compute outputs. The larger
probe also passed a host software Vulkan smoke test.

Each build ran twice per requested mode, reversing order for the repeat.
The table shows both run medians for submit, copy and wait in milliseconds.
Turnip can fall back from `TU_DEBUG=gmem` on an ineligible pass. There was
no independent packet trace to count tiles or confirm every render path.

| Build | GMEM requested | Sysmem requested |
|---|---:|---:|
| Prior U | 2.127 / 2.258 | 1.434 / 1.336 |
| Revised U | 5.361 / 2.161 | 1.336 / 1.251 |
| Prior N | 2.132 / 2.252 | 1.244 / 1.286 |
| Revised N | 2.299 / 2.143 | 1.282 / 1.297 |

All 16 runs passed, including both resolve modes and 1,024 indexed draws per
batch. The slow first revised U GMEM run warrants attention. Its median of
5.361 ms dropped to 2.161 ms in the repeat. Prior U also showed a long tail,
with 5.4988 ms p99 in its second GMEM run. Sysmem produced lower medians for
this particular single-attachment workload. The result cannot establish the
best mode for a game with depth, blending or many subpasses.

## Isolating the U changes

The focused run kept the larger indexed grid, shortened the preceding resolve
test to two passes and ran one compute case afterwards. It used a fresh process
for each variant in the order U, P, H, V, V, H, P, U for each mode.

- U uses the new U defaults. P uses the prior perfU archive.
- H uses the new U binary with the [previous hysteresis values](../../README.md#u-build-settings).
- V uses the new U binary with the four prior VPC sizes via
  `FD_DEV_FEATURES=gmem_vpc_attr_buf_size=16384:gmem_vpc_pos_buf_size=12288:sysmem_vpc_attr_buf_size=32768:sysmem_vpc_pos_buf_size=12288`.

| Variant | GMEM requested, ms | Automatic, ms |
|---|---:|---:|
| U | 2.611 / 2.515 | 2.153 / 2.174 |
| P | 2.068 / 2.160 | 2.128 / 2.049 |
| H | 2.190 / 4.528 | 3.324 / 1.958 |
| V | 2.351 / 2.449 | 2.119 / 2.338 |

All 16 focused runs passed. Averaging the two run medians, U took 2.563 ms
versus P’s 2.114 ms with GMEM requested (+21.2%). With default mode selection,
U took 2.163 versus 2.088 ms (+3.6%). Both revised U GMEM runs also had p99
above 5.4 ms. Reverting the VPC settings alone reduced the GMEM figure to
2.400 ms, still above P. The hysteresis-only results varied widely. The short
series cannot reliably attribute the difference to either setting alone.

## Decision

Keep both archives as test builds. All 49 processes completed and the probes
found no wrong pixels or compute values. The sampled logcat windows contained
no matching GPU fault or device-loss reports. Android thermal status was zero
at the recorded checks. Battery temperature went from 34.2 to 33.4 °C.
Access to GPU clock readings was denied, so frequency changes could affect
comparisons. There was no sustained game run, direct hardware-counter capture
or A812 test.

Keep automatic mode for normal comparisons. Retain perfU as a rollback and
hold performance promotion until a sustained workload reproduces or clears
the GMEM timing difference. The controls passed too, so the audit does not
show that the old settings caused rendering errors. No driver defaults were
changed during the device audit.
