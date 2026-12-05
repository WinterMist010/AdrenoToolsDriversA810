# patches/optional

Opt-in patches that are **not** applied by `turnip_builder_new.sh`,
`upstream_patches.sh` or `build_local.sh`. They are here so they can be tested
without changing the default release builds.

To enable one, copy it into the relevant applied directory (usually
`patches/base/` for `-U` or `patches/fork/` for `-N`) before building:

```bash
cp patches/optional/a810-alt-tiling.py patches/base/
```

The Python scripts are anchored and fail their builder's strict check on drift
(the builder treats a skipped anchor as an error by default).

| Script / patch | What it does | Why it is opt-in |
|---|---|---|
| `0012-tu-kgsl-Cache-retired-A8XX-IB-storage.patch` | Reuse retired A8XX command-stream (IB) storage instead of unbinding/freeing it. | Other A8XX trees dropped this after it broke the Linux driver on some A840 devices. Do not enable without device testing. |
| `a810-alt-tiling.py` | A/B toggle for the A810 `tile_align_*` values (`64x32` vs `32x16`). | Changing tile size on a 576 KiB-GMEM part needs on-device measurement. |

The rest of the performance set (`54`–`66` and `perf-kgsl-pwr-constraint.py`)
ships in `patches/base` and is applied by the default `-U` build.
