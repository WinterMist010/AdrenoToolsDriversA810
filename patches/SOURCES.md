# Patch provenance

Pinned source bases used by the builders:

| Build | Source | Pinned ref |
|---|---|---|
| `-U` | upstream Mesa (`gitlab.freedesktop.org/mesa/mesa`) | `cad5ef5553b83009f6e5c805011b653bd72a46db` (Mesa 27.0.0-devel, Vulkan 1.4.370) |
| `-N` | `WinterMist010/mist-mesa-unified`, branch `new-a810` | `65ea0568d4c3e497d85942dc30b5cfe4b214e1f2` (Mesa 26.3.0-devel) |

The `-N` branch is still based on 26.3.0; rebasing it onto 26.3.1 is an external
follow-up. Both builders accept an override (`MESA_REF`, `MESA_FORK_REF`) for a
deliberate test, but releases should use the pins above.

## `patches/base` (`-U`)

| File | Origin / upstream change | Notes |
|---|---|---|
| `0000` device and workarounds | whitebelyash/DVD, Banners-Turnip, WinterMist010 and Karmjit Mahil | Keep A81x scratch and UBWC controls, binning workaround, deck_emu and render-mode controls. Inherit the pinned topology and cache layouts. |
| `0001`–`0017` | Max's Tech Review, Hugo223, Vauzi-17, Droid-Deck/Drivers, whitebelyash/mesa-unified#12 and local fixes | Mesh and subgroup emulation, cache and KGSL fixes. 0006 is now opt-in. 0014 also releases partial pipeline state. 0016 checks both layouts. |
| `0018`, `0019`, `0068` | A810 audit and WinterMist010's 2SP experiment | Retry-safe private memory, bounded mesh emulation opt-in and extra scratch without SP count changes. |
| `0020`–`0024` | Local U bandwidth review against cad5ef5553b | A81x empty resolve checks, bandwidth estimates, autotune storage, UBWC diagnostics and optional DX profiling. |
| `0025` | Vauzi-17's V4U power patch and local changes | Optional per-context request with fallback for unsupported flags. The `power` script changes its default. |
| `51`–`52`, `54`–`56`, `58`–`64`, `66`, `69` | whitebelyash, Vauzi-17, WinterMist010 | Register workarounds, LRZ, state reuse and scheduling. 66 now avoids dynamic descriptors. |
| `add_ubwc_swapchain_usage.py` | WinterMist010 | Request UBWC swapchain allocation. |

See the [hardware audit](A810-AUDIT.md) for evidence and dispositions. The
[standalone Mesa patches](upstream/) apply directly to the U pin with
`PATCH_SET=upstream`. Use `PATCH_SET=pristine` for the unpatched control.
The [experimental sets](optional/README.md) are separate from the default build.

The previous U pin was `8d2f221fb675f26970e3b22b6d65bec5a3ef4e1d` at builder
`0d6ee01`. Use that builder for comparisons because its patch stack targets the old API.

- Mesa `4a8bf17d034` and `ae269c12731` replace the wave-pair implementation in 67.
  Keep the upstream 16/16 limits and use max_wg_waves for 0002.
- Mesa now supplies A825, A81x wildcard IDs, THREAD128 restrictions, ray
  intersection and texture prefetch settings. CI verifies generated records.
- Mesa `0dd04efa` accumulates samples per tile. Patch 63 still estimates
  fixed bandwidth overhead per tile. Patch 60 breaks ties among ready
  instructions after the scheduler applies the dependencies from `c0eb605a`.

## `patches/multidraw` (experimental U only)

Local patches 70 and 71 target `tu_CmdDrawMultiIndexedEXT` after the base stack.
Both runtime switches default to off. See the [comparison procedure](multidraw/README.md).

## Dropped or moved

- `patches/sync2/*` — merged upstream by MR 44838 (`1da50a1b940`, `e984ef294ea`).
- `0000`'s drm-shim hunks — upstream `f1cf7ad1` makes the shim use the device table.
- `0000`'s process-heap patch — upstream `a5b7ecdf` tracks the heap budget across instances.
- `0010` (KGSL I/O coherency) — upstream now detects `KGSL_MEMFLAGS_IOCOHERENT` with
  `kgsl_is_memory_type_supported()` and advertises `has_cached_coherent_memory`, so the patch is
  redundant and was removed.
- IB-cache patch (`0012`) — moved to `patches/optional/`; unsafe on some A840 devices
  (Banners `1c8d3bf1`).

## `patches/fork` (`-N`)

| File | Origin | Notes |
|---|---|---|
| `0000-a722-remove-shadowed-entry.patch` | Local fix for the pinned fork | Both 722 chip IDs were registered twice. Preserve the first-match FD722 sysmem configuration used by `fd_dev_info_raw`. |
| `54`–`57` | Vauzi-17 | The `new-a810` branch already carries the A8XX device configs, A812/A825 entries, and `supports_double_threadsize=False`; 54–56 match base and 57 matches the optional relaxed set. |
| `58`–`69`, `perf-kgsl-pwr-constraint.py` | Not applied to `-N` | These are `-U` performance patches; the fork has its own config path and has not been validated with them. |

## Numbering gap

There is intentionally no `53-*` file. It was dropped during the performance
patch series and the gap is kept so existing references and release notes do
not have to be renumbered.
