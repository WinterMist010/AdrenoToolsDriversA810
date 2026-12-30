# A810 system driver cross-check

The default U and N layouts agree on the main A810 dimensions. **U forces a resolve bit that stock can change and exposes an additional subgroup width.** The optional 64 KiB shared-memory setting conflicts with the system limit and has prior correctness failures.

## Evidence and scope

The local `decompiled/vulkan.adreno.so` has build ID `5b85ac7a4f8604cf10bd8f20ae4adc91` and SHA-256 `6b6ebdc210842c552d673c7913411589c45f48b042c5c80cd9dd19fa86ac216b`. This matches the [recorded phone audit](../tests/a810/HAL-AUDIT.md). Addresses below refer to that ELF. The eight-digit address at the start of each decompiled C filename identifies the function. Two functions are missing from the C export, as listed in `skipped.tsv`.

I applied all 49 base files to Mesa `cad5ef5553b` (U) and all 8 fork files to `65ea0568d4c` (N) in separate temporary trees. Both generated tables passed [check-devices.py](../.github/scripts/check-devices.py), including the emission check, with 53 and 48 IDs respectively. Each optional set applied independently after U. The standalone upstream set applied to the clean U pin. These checks establish what the patch sets configure. Runtime comparisons use existing logs under `turnip_workdir/hal-audit/`, including `stock.log`, `kgsl.log` and the halAuditU/N runs. No new phone run or packet capture was performed.

## Differences that matter

| Area | System evidence | Patched behavior and assessment |
|---|---|---|
| Resolve control | Function `001d86b0` lines 1123–1128 derives bit 0 from setting `+0x3d98 != 0`. Function `001dbbf0` lines 71 and 92–93 sends that word to register `0x8816`. The [prior audit](A810-AUDIT.md#hardware-evidence) records an initial zero. | [U 52](base/52-a8xx-resolve-cr-cntl.py) writes 1 in the common A8xx table. N has no equivalent explicit entry there. Both set the separate `RB_RESOLVE_CNTL_5` to 1. Stock's active profile is unknown. Compare U with and without the forced bit on identical clear/resolve workloads before changing it. |
| Subgroups | Stock reports 64, range 64–64. | N matches. U reports 64, range 32–64. U 0002 implements 32 through two logical subgroups per wave. This expands the API without changing native width. |
| VSC register `0x0d08` | Function `001c1610` lines 84 and 303–304 emits 1 only when setting `+0x3c30` equals 1. | U 51 defaults to 0 and N emits 0. Both agree when the condition is false. A constant stock zero cannot be assumed. |
| Compute shared memory | Stock reports 32 KiB. | Both defaults match. The generated [shared variant](shared/a81x-shared.patch) advertises 64 KiB. Earlier 64 KiB builds [returned incorrect data at 48 KiB](../tests/a810/RESULTS.md#shared-memory-failure-and-correction). Keep it out of releases. |
| Bank bit and fuse | KGSL returned bank bit 14 and UBWC mode 4. | U/N bank fallbacks are 15/16. The kernel value takes priority on this phone. Generated `has_sw_fuse` is true/false respectively. Both disable ray intersection. The HAL evidence does not settle the fuse flag. |
| Identity | Stock reports vendor `0x5143`, device `0x44010000`. Function `00155d00` lines 2499–2507 distinguishes `0x44010100`. | Both match by default. Debug option `deck_emu` substitutes `0x1002/0x163f`. This A810 cannot validate the shared A812 mapping `0x44010200`. |

## Layout and register evidence

- **VPC** — Function `00186680` lines 550–592 starts one pair at 32/12 KiB with 20 KiB for binning. Instructions at `0x18528c–0x1852cc` clamp four fields using upper bounds 128/128/64/64 at `0x12be0` and lower bounds 48/48/16/16 at `0x13280`. U 0000 and N 0002 use 48/16/20 KiB in both modes. Those values fit the bounds. Profiles can select larger values.
- **GMEM** — KGSL reported 589,824 bytes. Each generated record uses one CCU and 576 KiB. The A810 multiplier at `+0x3ff8` is one. The [cache calculation](A810-AUDIT.md#gmem-arithmetic) leaves 108 KiB in sysmem and 220 KiB in GMEM after the respective 128/256 and 16/256 KiB color/depth reservations and 84 KiB VPC. The GMEM color fraction is a Mesa choice. The multiplier alone cannot prove physical SP count.
- **Bins** — Function `001c1610` lines 298–302 encodes 32×16 units and a 32-word pipe block. Both defaults agree. The optional 64×32 alignment is a stricter multiple of those units.
- **SP hysteresis** — The six register/value pairs at `0x55548–0x55577` have zero values for `a9be, a9ab, a826, a866, a83e, a897`. Both stacks finish with six zeros after script 56. Earlier scripts 54/55 alone do not describe final emission.
- **Scratch and waves** — Both use 4,096 fibers and extra backing. Neither the factor 32 in scratch sizing nor the allocation padding establishes occupancy. U defaults to 16/16 resident/workgroup waves. The generated waves variant uses 32/16. Stock parity for that override is unproven.

## Limits of the comparison

U keeps full waits for real resolves by default. N includes [57](fork/57-tu-sysmem-wfi-relax.py) with relaxed subpass waits enabled. U makes 57 and 65 optional. No equivalent stock ordering guarantee was established. LRZ 61/62 also depend on draw state. Stock uses conditional LRZ programming in `001c3000` and `001fc100`, which does not establish identical conditions or component masks.

The remaining compiler, allocation, descriptor, draw, mesh, sample-shading, gralloc, power and synchronization changes require behavior tests. The 8,192-byte tile cost in 63 and the [bandwidth thresholds](bandwidth/README.md) in 80/81 are Turnip estimates. A successful patch application or a matching chip ID cannot validate those heuristics. See the [patch dispositions](A810-AUDIT.md) and [device results](../tests/a810/RESULTS.md) for coverage.
