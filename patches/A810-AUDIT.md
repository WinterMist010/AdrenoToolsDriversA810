# Adreno 810 audit for Mesa cad5ef5553b

The working tree entering the review applied 41 changes to upstream Mesa. The first audit left 38 changes at `4c23dec`. The bandwidth review adds five and revises patch 63, bringing U to 43 at `bedf359`. Patch 0025 brings the current base to 44. This is a source and build audit. No A810 trace, retail firmware dump or on-device test result was available for independent verification. The separate N fork was outside the review.

## Bandwidth review

A810 and A812 share a GPU record across memory configurations. Peak bandwidth alone does
not predict frame time. The effective cost also depends on cache reuse, compression, binning,
overdraw and whether the game is CPU-limited. The following changes retain shader quality,
sampling, physical cache sizes and the automatic power policy.

- **0020** — `tu_setup_dynamic_render_pass` assigns resolve slots even with
  `VK_RESOLVE_MODE_NONE`. The sysmem helpers used to clean caches and wait before
  discovering that every slot was unused. Check the final slot list first on the two
  A81x chip IDs, ignoring fuse bits. Real blits retain all cache operations and waits.
  The check sits inside the two blit helpers, so it cannot skip caller-side clears,
  subpass barriers or epilogues. Test subsequent reads for stale data on hardware.
- **0021 and 63** — Count separate D32S8 planes, charge fixed-function resolves by source
  and destination, and clear stale dynamic depth/stencil costs. Use 64-bit pixel counts.
  The non-FDM tile loop calls `tu6_render_tile` once per grid position. Layer count already
  affects tile size and pixel traffic. Charge the 8192-byte estimate once per position,
  with overflow checks on overrides. The model still approximates cache and compression effects.
- **0022** — `rp_gpu_data` holds the per-tile sample accumulator. Reserve the extra
  16 bytes per tile only for tile timestamps. Recompute active metrics when flags change,
  ignore unavailable buffers and skip zero-duration timing samples. This reduces allocator
  and initialization work. The saving is not a measurement of external DRAM traffic.
- **0023** — Log per-plane layout decisions after `fdl6_layout_image`. A81x inherits storage
  image UBWC support. A mutable format list can still include incompatible formats or be
  absent. Host transfers, linear modifiers and separate stencil constrain compression.
  An Android allocation request does not prove a compressed import. Keep Mesa's checks and
  the existing swapchain request. Inspect final layouts with `TU_LOG_UBWC=true`.
- **0024** — The pinned `00-turnip-defaults.conf` prefers sysmem for DXVK and vkd3d.
  The optional profile mode measures eligible passes including binning time. Resolve
  the policy per device so another instance cannot inherit it. Forced render modes,
  application exceptions and explicit algorithm overrides retain priority. The profiler
  can explore slow modes and split history when translation layers split passes.

The host checks exercise patched code with mock command recording and allocation. See the
[device protocol](../tests/a810/README.md#bandwidth-comparison) before changing defaults.

## V4U comparison

The published [V4U release](https://github.com/WinterMist010/AdrenoToolsDriversA810/releases/tag/tu_v4U)
used builder `0d6ee01` and Mesa `8d2f221fb675f26970e3b22b6d65bec5a3ef4e1d`.
The power patch ran in that release. It was moved out of base before both the first
audit control and the bandwidth build. Patch 0025 restores the KGSL context flag
and power property as a runtime option. The default stays off in base. A successful
ioctl establishes kernel acceptance only. Thermal and firmware limits still apply.

The public [DriverLab speed runner](https://github.com/The412Banner/DriverLab/blob/df958fb5b722d0e40e7e6d6cb9d4317295f894b6/native/dlbench/dlbench.c)
uses Vulkan 1.0 render passes with one sample, no resolve attachments and no DX engine name.
The compute and bandwidth scenes dispatch compute. Neither the DX algorithm override nor
the dynamic rendering empty-slot guard should directly speed these paths under normal
settings. Several scenes record once and resubmit the same commands. Compare GPU and
wall times separately. The installed DriverLab version and thermal state remain unknown.

Other differences include the shader compiler, descriptor prefetch, modeled resident
waves, render cache reservations, alignment, waits and the Mesa revision. The historical
stack also suppresses some requested sample shading. Preserve current rendering rules
in the power comparison. Do not infer a specific cause from the aggregate score.

## Hardware evidence

The [Linux A810 enablement proposal](https://lore.gitlab.freedesktop.org/drm-ai-reviews/review-overall-20260502-adreno-810-v5-0-bc9fd2bb788d%40pm.me/t/) independently identifies SM7635, chip ID `0x44010000`, gen1 and 512 + 64 KiB GMEM. It is a kernel proposal. It does not establish SP count, shared-memory limits or cache register values on a retail Android kernel.

The [Mesa device table](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/common/freedreno_devices.py#L1493) and [constructor](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/common/freedreno_dev_info.py#L259) are the software baseline. A810 and A812 share a record. Keep this grouping pending separate A812 evidence. No A812 test is implied.

| Question | Before | Revised U and rationale |
|---|---|---|
| IDs | Two extra KGSL entries | Remove. [Mesa lookup](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/common/freedreno_dev_info.c#L24) ORs wildcard fuse bits into the incoming ID. The earlier wildcard already matched the bare and fused forms. |
| SPs / CCUs / slices | 2 / 1 / 1 | Use Mesa 1 / 1 / 1. One SP is a constructor assumption. Reported compute units, ALU counts and paired waves do not resolve the private-memory addressing unit. Keep two strides of backing for now. |
| Wave width and occupancy | 64 lanes, 32 resident waves, 16 per workgroup | Keep 64 lanes, no THREAD128, 16/16. [IR3](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/ir3/ir3.c#L254) models register and barrier limits separately. Wave pairing alone cannot justify doubling occupancy. D-waves isolates this. |
| Compute shared memory | 64 KiB across A8xx | Restore Mesa 32 KiB on A81x. This feeds the Vulkan limit and compiler. D-shared tests 64 KiB on the shared A81x entry alone. A passing shader is evidence for that workload only. |
| Tile alignment | 64×32 | Restore 32×16. Larger alignment may increase tile count or padding. D-tiles compares both. |
| RT, fuse and shading rate | Local fuse and Vulkan encoding overrides | Inherit Mesa. Ray intersection is already false. The shading-rate encoding affects IR3 translation and needs a rate-pattern test. Retain the local texture UBWC hint as a compatibility setting. |

### GMEM arithmetic

[fd6_gmem_cache.h](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/common/fd6_gmem_cache.h#L42) subtracts five per-CCU regions for each mode independently. All numbers below are KiB for one CCU. The final column is the returned arithmetic remainder for that layout, before other rendering constraints.

| Layout | VPC attr + pos + BV | Color + depth | Reserved | Left from 576 |
|---|---:|---:|---:|---:|
| Previous sysmem | 48 + 16 + 20 | 128 + 256 | 468 | 108 |
| Mesa / revised sysmem | 32 + 12 + 20 | 128 + 256 | 448 | 128 |
| Previous GMEM | 48 + 24 + 20 | 32 + 64 | 188 | 388 |
| Mesa / revised GMEM | 16 + 12 + 20 | 16 + 256 | 320 | 256 |

Both previous layouts fit arithmetically. The old 608 KiB example used the large VPC template. The pinned A810 uses the small template. The old 32/64 KiB GMEM reservations also inherited EIGHTH/FULL register selectors associated with 16/256 KiB in gen1. [Turnip emits the selectors separately](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/vulkan/tu_cmd_buffer.cc#L771). Fit alone cannot prove the programmed cache will respect the reservation. Restore the coherent upstream tuple. This reduces modeled tile space and may change performance. Revisit only with decoded selector and offset evidence for the same pass and device.

## Patch decisions

Numbers refer to the incoming stack. A workaround remains provisional until its specific comparison passes on the phone. Performance claims require measurements.

| Patch | Decision and verification target |
|---|---|
| 0000 device | Correct as above. Drop unrelated A829 layout overrides, which included half color with a full-sized reservation. Preserve the existing A8xx binning opt-out for reported hangs. Recheck by enabling it under sustained tiled workloads. |
| 0000 workarounds | Keep optional identity spoof and render-mode controls. Remove forced FDM and sample-interpolation suppression. Remove the process-global IR3 descriptor-prefetch flag and speculative UBO merging. A neighbor merge could span an additional gap without charging it to the remaining upload budget. Test separate UBO ranges and layered density maps. |
| 0001 | Experimental compute mesh emulation, gated by 0019. It forces sysmem for mesh passes and consumes compute state. |
| 0001A | Keep with mesh. Secondary execution merges pass state and marks compute stale. Test a secondary mesh draw followed by a primary dispatch. |
| 0001B | Keep bounded tables. Test indirect counts around chunk boundaries and task amplification. The finite table cannot guarantee every legal dispatch. |
| 0001C | Keep with mesh. Test setup writes consumed by indirect command reads across repeated submissions. |
| 0001D | Keep with mesh. Compare fully culled, partially culled and live clusters. |
| 0002 | Keep half-wave emulation for 32-wide requests. Native thread width remains 64. The subgroup count uses max_wg_waves. Check ballots, divergent scans and shuffle boundaries with fresh caches. |
| 0003 | Keep hang workaround for undefined cube directions. Check valid faces and seams against stock. Remove if equivalent upstream sanitization lands or affected firmware is ruled out. |
| 0004 | Keep and port independently. [A8xx XML](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/registers/adreno/a6xx.xml#L4958) lacks the older SP_UPDATE_CNTL bindless fields. Upstream handles explicit flushes but still uses the old fields on rebinding. Test alternating graphics and compute descriptors, clears and blits. |
| 0005 | Keep KGSL virtual IB alias workaround only where sparse support exists. Stress command pool retirement. Remove when ordinary free survives the same workload. |
| 0006 | Experimental only in `sample-gate`. Ignoring a pipeline request based on static shader use can violate [Vulkan sample shading](https://docs.vulkan.org/spec/latest/chapters/primsrast.html#primsrast-sampleshading). Check MSAA sample counts and interpolated values. |
| 0007 | Keep Android fallback for handles missing the old magic. Two integers do not prove a Qualcomm layout. Test linear and compressed imports independently and retire once reliable modifier metadata is available. |
| 0008 | Keep indexed mesh disabled by default. Compare reused indices and clipped primitives with per-primitive fallback. |
| 0009 | Keep the indirect ME wait with mesh. Test back-to-back indirect count changes. |
| 0011 | Keep LRZ reset workaround. Test a depth pass followed by clears and reversed depth. Remove on upstream equivalence or clean repeated A/B. |
| 0013 | Keep defensive null BO report guard and fix duplicated raw-query predicate. Derived counter release is unreachable upstream. No valid null-memory bind scenario is claimed. |
| 0014 | Correct. Check pipeline CS failure immediately, release shader references and executable storage as well as the object, and free the library object on state-copy failure. Test with allocation failure injection. |
| 0015 | Keep. Suppress only the second MSAA write when the disable transition already emitted state. Check line mode and sample-count transitions. |
| 0016 | Correct. Check top-level gmem_size after templates, both layouts and CCU multiplication. The old props lookup skipped the guard. Upstream runtime assertions alone disappear in release builds. |
| 0017 | Keep shuffle broadcast opt-in. Compare uniform, repeated and divergent indices with half-wave lowering. |
| 51 | Keep zero for VSC_UNKNOWN_0D08. Upstream already emits zero. The patch supplies a troubleshooting property. |
| 52 | Keep resolve preamble workaround pending trace confirmation. Check color clears and resolves. |
| 54, 55, 56 | Keep configurable stage thresholds. 54 initializes VS/PS/CS, 55 extrapolates to HS/DS/GS, 56 selects higher A81x values. These are tuning choices. Compare frame-time distributions and tessellation stability against zero overrides selecting the script defaults. |
| 57, 65 | Move subpass and resolve wait relaxation together to `relaxed`. CP ordering alone does not establish completion of cache work. Test multi-subpass MSAA and depth resolves. |
| 58 | Keep LRZ side-effect preservation off. Check depth writes and shader side effects before considering it. |
| 59 | Keep dynamic packet comparison. Test pipeline, FDM, secondary and dynamic state transitions. |
| 60 | Keep switchable scheduler tie-breaker. Compare spills and shader time. It is a compiler heuristic affecting other IR3 targets too. |
| 61, 62 | Keep LRZ direction disable and MRT component mask workarounds. Compare depth direction flips and masked MRT writes. Retire separately on equivalent upstream programming. |
| 63 | Keep switchable 8192-byte tile cost and neutral margin. This is an estimate, separate from physical GMEM. Remeasure after the layout change. |
| 64 | Keep same-pipeline reuse. Check rebind after secondary execution and full-state invalidation. |
| 66 | Correct. Bypass reuse with dynamic descriptors because the reserved IOVA may lie outside max_sets_bound. Check changing dynamic offsets at fixed set count. |
| 68 | Replace topology override with 0068 scratch padding. Keep QCTDD10982019 per-wave sizing intact. Compare private-memory workloads with extra_pvtmem disabled. |
| 69 | Keep vertex binding comparison. Check changed stride, smaller ranges, command reset and secondary execution. |
| a8xx_shared_mem | Remove global override. Use `shared` for A81x testing only. |
| add_ubwc_swapchain_usage | Keep Android usage workaround pending tests with compressed and linear swapchains. App and allocator support determine the result. |
| perf-kgsl-pwr-constraint | Move to `power`. A maximum power request changes thermals and confounds sustained comparisons. |

### New changes and separate experiments

- **0018** fixes a failure in [upstream private-memory growth](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/vulkan/tu_shader.cc#L3166). Publish new sizes and backing only after successful allocation. This temporarily holds both buffers. The host test exercises initial failure, failed growth, smaller reuse and successful retry for per-wave and per-fiber memory.
- **0019** gates emulation with `TU_MESH_EMULATION=true`. The emulated mesh limit is 65,536 total workgroups and the [Vulkan minimum](https://docs.vulkan.org/spec/latest/chapters/limits.html#limits-maxMeshWorkGroupTotalCount) is 4,194,304. Enabling it is a compatibility experiment. The gate does not lift the limit.
- **Optional 0012** stays out. It changes IB lifetime with previous A840 regression reports. **Alternate tiling** is now idempotent. **70 and 71** stay independently off. The host model tests all four indexed multi-draw switch combinations. Confirm real Vulkan call counts and output before attributing a speedup.
- **Standalone series** in [upstream](upstream/) includes 0004 adapted for a mesh-free tree, 0013, 0014, 0016 and 0018. The generator guard is preventive hardening. No failing upstream A810 layout or proven alternate SP count was found. No upstream submissions were made.

See [device tests](../tests/a810/README.md) for the comparison matrix. Build success, generated records and host tests cannot establish physical capacity, rendering correctness or performance.
