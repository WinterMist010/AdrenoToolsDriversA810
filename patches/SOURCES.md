# Patch provenance

Pinned source bases used by the builders:

| Build | Source | Pinned ref |
|---|---|---|
| `-U` | upstream Mesa (`gitlab.freedesktop.org/mesa/mesa`) | `8d2f221fb675f26970e3b22b6d65bec5a3ef4e1d` (Mesa 27.0.0-devel, Vulkan 1.4.368) |
| `-N` | `WinterMist010/mist-mesa-unified`, branch `new-a810` | `65ea0568d4c3e497d85942dc30b5cfe4b214e1f2` (Mesa 26.3.0-devel) |

The `-N` branch is still based on 26.3.0; rebasing it onto 26.3.1 is an external
follow-up. Both builders accept an override (`MESA_REF`, `MESA_FORK_REF`) for a
deliberate test, but releases should use the pins above.

## `patches/base` (`-U`)

| File | Origin / upstream change | Notes |
|---|---|---|
| `0000-a8xx-device-config.patch` | Rebased from whitebelyash/DVD's gen8 stack, Banners-Turnip `a8xx_gen8.patch`, and this repo's A810 tuning. Upstream `3c1e29e0` moved `gmem_size` into the device entry, and `ce19b2e1`/MR 46716 added A812/A825. | Keeps the A810 `a8xx_810` group, A810/A812 KGSL IDs, A829 tuning, and `disable_concurrent_binning`; does not duplicate upstream's A812/A825 entries. |
| `0000-a8xx-tu-workarounds.patch` | DECK_EMU (Karmjit Mahil), `disable_gmem` (whitebelyash), A8XX pipeline gating (DVD), ir3 UBO coalescing (DVD). | LLM-generated `ir3_gpu_profile` helpers and the always-true A830 condition were removed; the A830 gate now compares every A830/A830v1/A831 chip ID. |
| `0001`–`0017` | Mesh-emulation series (Max's Tech Review), Hugo223, Vauzi-17, Droid-Deck/Drivers, whitebelyash/mesa-unified#12. | Rebased onto `cmd->state.program->fs_state` / `tu6_emit_vs_params(..., NULL, ...)` where needed. |
| `51`–`52`, `54`–`62` | whitebelyash, Vauzi-17 | Anchored Python patches; A702/A7XX paths must stay unchanged. |
| `a825_entry.py` | whitebelyash's A825 entry (MR 46716 equivalent) | Adds A825 only when the base lacks it; no-op on current main and on the `new-a810` fork. |
| `a8xx_no_double_threadsize.py` | Banners-Turnip `a8xx_no_double_threadsize.py` | Idempotent guard: A8XX has no THREAD128. |
| `a8xx_shared_mem.py` | whitebelyash `dcbb41b2` | Global `cs_shared_mem_size` 32K -> 64K replacement. |
| `add_ubwc_swapchain_usage.py` | WinterMist010 | Requests UBWC-compressed swapchain buffers. |

Dropped or moved:

- `patches/sync2/*` — merged upstream by MR 44838 (`1da50a1b940`, `e984ef294ea`).
- `0000`'s drm-shim hunks — upstream `f1cf7ad1` makes the shim use the device table.
- `0000`'s process-heap patch — upstream `a5b7ecdf` tracks the heap budget across instances.
- `0010` (KGSL I/O coherency) — upstream now detects `KGSL_MEMFLAGS_IOCOHERENT` with
  `kgsl_is_memory_type_supported()` and advertises `has_cached_coherent_memory`, so the patch is
  redundant and was removed.
- IB-cache patch (`0012`) — moved to `patches/optional/`; unsafe on some A840 devices
  (Banners `1c8d3bf1`).
- `63`–`66` and `perf-kgsl-pwr-constraint.py` — kept in `patches/base` and applied by `-U`.
  They remain experimental and are gated by `TU_AT_GMEM_TILE_OVERHEAD`,
  `TU_PIPELINE_DRAW_STATE_SKIP_IDENTICAL`, `TU_SYSMEM_RELAX_WFI`, and
  `TU_DESC_SETS_SKIP_IDENTICAL`; the PWR_MAX constraint is on by default.

## `patches/fork` (`-N`)

| File | Origin | Notes |
|---|---|---|
| `54`–`57` | Same as `patches/base` | The `new-a810` branch already carries the A8XX device configs, A812/A825 entries, and `supports_double_threadsize=False`; only these extra Python patches are applied. |
| `58`–`66`, `perf-kgsl-pwr-constraint.py` | Not applied to `-N` | These are `-U` performance patches; the fork has its own config path and has not been validated with them. |

## Numbering gap

There is intentionally no `53-*` file. It was dropped during the performance
patch series and the gap is kept so existing references and release notes do
not have to be renumbered.
