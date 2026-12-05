# AdrenoTools Turnip drivers for Adreno 810 / 812 (A81X)

Driver packages (`libvulkan_freedreno.so` + `meta.json`) for **AdrenoTools** loaders, bringing up
**Adreno 810 / 812** — and the wider **Adreno 8XX** family — on Vulkan through Mesa's **Turnip**
Freedreno Vulkan driver.

> [!WARNING]
> **Experimental.** There might be rendering glitches, crashes and performance regressions in some titles.
> This project is **not affiliated with** Mesa, Qualcomm, Google, or any of the applications used to
> test it. **Do not** report bugs caused by these builds to Mesa or to whitebelyash — report them to
> the maintainer (see *Contact*).

## Which download do I want? (build suffixes)

The build variant is carried in the release version as a **suffix** — e.g. `tu_v3N` and `tu_v3U`.

| Suffix | Builder | Source | Mesa base | Use it? |
|:------:|---------|--------|-----------|:-------:|
| **`-N`** | `turnip_builder_new.sh` | pinned `new-a810` commit of [mist-mesa-unified](https://github.com/WinterMist010/mist-mesa-unified) — whitebelyash's **`turnip/gen8`** tree | **Mesa 26.3.0 (pinned)** | ✅ stable 26.3 variant |
| **`-U`** | `upstream_patches.sh` | [upstream Mesa](https://gitlab.freedesktop.org/mesa/mesa) + `patches/base` | **Mesa 27.0.0-devel, pinned SHA** | ✅ primary build / closest to Mesa |
| **`-M`** / anything else | legacy, no longer built | old `turnip/gen8` | out of date | ❌ legacy, ignore |

### `-N` — the `new-a810` build (recommended for Adreno 810/812)

Built by `turnip_builder_new.sh` from a **pinned commit** of the **`new-a810`** branch of
[mist-mesa-unified](https://github.com/WinterMist010/mist-mesa-unified).

**`new-a810` is not some random branch:** it is whitebelyash's **`turnip/gen8`** Turnip tree,
rebased onto **Mesa 26.3.0**, with the custom A810/812 (and wider A8XX) device configs and
workarounds living directly in the branch. One artifact is produced:
`Turnip-A81X-V<version>.zip`. The old `-sync` artifact is gone; the KGSL sync fixes it carried were
merged upstream (MR 44838).

The branch has not yet been rebased onto Mesa 26.3.1; the builder pins a tested commit so a release
cannot silently float. Rebasing the external fork is tracked as a follow-up.

### `-U` — upstream Mesa + patches

Built by `upstream_patches.sh` from **upstream Mesa** — the **Mesa 27.0.0-devel** cycle pinned to a
compile-tested commit (`8d2f221fb675…` by default) — with the patches in `patches/base` applied on
top. This is the build to use if you want to track upstream as closely as possible.

One artifact is produced: `Turnip-A81X-V<version>.zip`. `patches/sync2` (the old `-U -sync`
artifact) was merged upstream by MR 44838 and has been removed.

### `-M` / anything else — legacy (do not use)

Any other suffix (including `-M`) comes from the **old** `legacy/turnip_builder.sh`
(`legacy/turnip_builder_haks.sh` for the "haks" experiments) and is **out of date**. It builds the
older `turnip/gen8` tree without the current fixes — safe to ignore.

### The `-sync` artifacts are gone

Both builders used to emit a second `.zip` with a `-sync` suffix. That stack has been retired:

- The `-U` `patches/sync2` fixes were merged upstream (MR 44838), so the default `-U` build already
  has them.
- The `-N` timeline-sync rework was slower than the stock syncobj path and was never device-tested
  across the A8XX family, so it is no longer built.

## Supported GPUs (-U)

- **Adreno 8XX:** 840, 840 (8 Elite Gen 5V version), 830, 829, 825, 812 (untested — expected to behave like an overclocked 810),
  810. Upstream `main` now owns the A812 and A825 entries; the A810 tuning is still applied on top.
- **Adreno 7XX:** 710 to 750.
- **Adreno 6XX:** whatever upstream Turnip supports.

## Supported GPUs (-N)

- **Adreno 8XX:** 840, 830, 829, 825, 812 (untested — expected to behave like an overclocked 810),
  810.
- **Adreno 7XX:** whatever upstream Turnip supports (+710/720/722 sysmem only).
- **Adreno 6XX:** whatever upstream Turnip supports.

Adreno 830/840 have the most stable configs. Adreno 810/812 may have **better** configs here than
upstream, but may also have more bugs.

## Installation

1. Download the `.zip` from the releases page — **do not** extract it.
2. Open your app's driver manager (Eden, Skyline, Winlator, Yuzu forks, …) and import the `.zip` as
   a custom Turnip / AdrenoTools driver.
3. Select the imported driver and launch. Some apps want the extracted `libvulkan_freedreno.so` +
   `meta.json` instead — follow that app's own instructions.

## Usage notes

- Disable `DXVK_HUD` if you see weird black artifacts.
- Swizzling glitches in Eden and other emulators: try increasing the render scale.
- Games that demand an AMD/NVIDIA GPU: a Steam Deck spoof patch is included — set
  `TU_DEBUG=deck_emu`.
- GMEM rendering produces a glitchy picture on A830 (write page faults); disable it with
  `TU_DEBUG=sysmem`. It is mostly useless for PC emulation anyway.
- Runtime knobs added by the performance patch set (defaults are the perf-friendly choice
  unless noted):
  - `TU_SYSMEM_RELAX_WFI=false` — restore the upstream full WFI on A8XX sysmem subpass-slice
    waits (the default uses `CP_WAIT_FOR_ME`).
  - `TU_DRAW_STATE_SKIP_IDENTICAL=false` — always re-emit dynamic draw state.
  - `TU_PIPELINE_DRAW_STATE_SKIP_IDENTICAL=false` — always re-emit pipeline draw-state groups.
  - `TU_DESC_SETS_SKIP_IDENTICAL=false` — always re-emit graphics descriptor-set state.
  - `TU_AT_GMEM_TILE_OVERHEAD=0` — disable the per-tile GMEM term in the autotuner.
  - `TU_IR3_SCHED_LOWER_LIVE=false` — restore the upstream ir3 scheduling order.
  - `TU_LRZ_PRESERVE_FS_SIDEEFFECTS=true` — **opt-in** (off by default): keep LRZ across
    fragment-shader depth-write/side-effect draws instead of invalidating it for the pass.
    Can misrender when depth direction is genuinely unknown.
  - `FD_DEV_FEATURES=disable_concurrent_binning=0` — re-enable concurrent binning on A8XX. It is
    off by default because the IMR workloads these parts usually run do not benefit and it has
    caused hangs.
  - `TU_IR3_SHUFFLE_BROADCAST=1` — **opt-in**: lower a uniform `subgroupShuffle` index to a
    broadcast instead of a loop over every relative offset.
- The retired IB-cache patch (`0012-…`) lives in `patches/optional/`. Other A8XX trees dropped it
  after it broke the Linux driver on some A840 devices; do not enable it without device testing.
- The KGSL PWR_MAX constraint (`perf-kgsl-pwr-constraint.py`) ships in `patches/base` and is applied
  by default. It trades battery life/thermals for peak clocks; build locally without it if that is
  not what you want for a specific device.
- `63`–`66` also ship in `patches/base` and are gated by the env knobs above. Set the boolean knobs
  to `false` to restore upstream behaviour without rebuilding.

### Per-GPU property overrides (`FD_DEV_FEATURES`)

Every GPU property in `freedreno_devices.py` can be overridden at runtime without rebuilding, which
is the quickest way to A/B a suspected driver issue:

```bash
# try the A810 binning value the blob writes, or rule out LRZ fast-clear
FD_DEV_FEATURES=vsc_unknown_0d08=1
FD_DEV_FEATURES=enable_lrz_fast_clear=0
```

Useful ones for A810/A812: `vsc_unknown_0d08`, `enable_lrz_fast_clear`, `has_lrz_feedback`,
`has_fs_tex_prefetch`, `enable_tp_ubwc_flag_hint`, `autotune_max_tile_count_big_gmem`, and the
`sysmem_per_ccu_*_cache_size` / `gmem_per_ccu_*_cache_size` values. A misspelled name makes the
driver exit at load time with `Invalid feature`.

> The A8XX cache layout is carved out of GMEM and validated while building the tables: a layout
> that does not fit fails the build instead of rendering a black screen, so keep
> `num_ccu * (VPC + CCU)` below `gmem_size` when experimenting with those properties.
## Building locally

Run from the repository root; both scripts download the Android NDK and Mesa source into
`turnip_workdir/` and write `.zip` packages to `/tmp/`.

- **`-N` fork build:** `bash ./turnip_builder_new.sh`
  - Pin a fork commit with `MESA_FORK_REF=<sha>` (the default is a tested `new-a810` commit).
- **`-U` upstream build:** `bash ./upstream_patches.sh`
  - `MESA_REF` defaults to a tested Mesa SHA; override it only for a deliberate test, e.g.
    `MESA_REF=<tag-or-sha> BUILD_VERSION=12 bash ./upstream_patches.sh`
  - Patch application is strict by default: a rejected hunk or a skipped Python anchor fails the
    build. `ALLOW_FUZZY=1` restores the old best-effort behavior for local experiments only.

> The old builders now live under `legacy/` and are kept only for historical builds; they are
> **out of date** — use `upstream_patches.sh` or `turnip_builder_new.sh`.

## Releases and release notes

Releases are tagged `tu_v<version>` (the build suffix, e.g. `-N` / `-U`, is part
of the version string). The release workflows reject a tag that already exists and run one build per
version via a concurrency group. The GitHub release body is generated by
`.github/scripts/generate-release-notes.sh`, which the build workflows run, and
it includes:

- the **patches applied** by that builder, with a one-line explanation for each
  (plus the optional/experimental list and, for `-N`, the equivalent branch stack),
- the **commits to `main` since the previous release**,
- the downloadable artifact names, sizes and **SHA-256 checksums**.

The **Highlights** section is editable: put your notes in
`.github/release-notes/changes.md` before dispatching a release, or pass the
`changes` input when you run the workflow (the input wins when non-empty).

## Attributions

This project stands entirely on other people's work. Thanks to:

| Person / project | Contribution |
|---|---|
| **Mesa / Freedreno contributors** | Turnip and the Freedreno driver itself. |
| **whitebelyash** | The `mesa-unified` / `turnip/gen8` tree and many of the A8XX patches this is built on. |
| **WinterMist010** *(me)* | The `new-a810` branch, the A810/812 bring-up work, mesh shader emulation improvement patches, testing, and the builders. |
| **StevenMXZ** | Sync patches for upstream. |
| **ilhan-athn7** | The original `freedreno_turnip-CI` builder scripts this repo descends from. |
| **bylaws** | [libadrenotools](https://github.com/bylaws/libadrenotools) — how these packages get loaded. |
| **The412Banner** | [Banners-Turnip](https://github.com/The412Banner/Banners-Turnip) `a8xx-winnative` patches. |
| **Max's Tech Review** | Mesh-shader emulation and the A8XX correctness patches in `patches/base`. |
| **Hugo223** | Sample-shading gate patch. |
| **Vauzi-17** | A710/720/722 sysmem patches, the A8XX Shader-Processor hysteresis patch (and the HS/DS/GS completion + per-GPU tuning built on it), the A8XX LRZ coherence patches (`FORCE_BI_DIR_LRZ_DISABLE`, `GRAS_LRZ_COLOR_COMP_MASK`), the sysmem WFI relaxation, dynamic draw-state de-duplication, the ir3 lower-live scheduler heuristic, and the A810 blob analysis. |
| **Karmjit Mahil (Igalia)** | Upstream Freedreno work that these patches build on. |


## References

- Turnip on Adreno (XDA): https://forum.xda-developers.com/t/getting-freedreno-turnip-mesa-vulkan-driver-on-a-poco-f3.4323871/
- Mesa freedreno/turnip issue tracker: https://gitlab.freedesktop.org/mesa/mesa/-/issues/6802
- libadrenotools: https://github.com/bylaws/libadrenotools

## Contact

Discord: **voided.exe_**

## AI disclaimer

Some code and documentation in this project were generated with AI, or written with the help of AI.
Anything that ships in a major release (the builds labelled *"vvexp"* or anything tagged as a pre-release (PR)) is tested before it goes
out — but treat all of it as experimental, and please report anything that breaks.