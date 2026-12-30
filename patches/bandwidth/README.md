# A810 color pass selection for U

**Experimental**. Use `PATCH_SET="base bandwidth" BUILD_VERSION=dram2U bash upstream_patches.sh`.
Install the ZIP in an AdrenoTools-compatible app. Set `TU_A810_BANDWIDTH=false`
and restart to disable both changes. Stock U and N exclude this directory.
See the [measurements](../../tests/a810/BANDWIDTH.md) and
[manual tests](../../tests/a810/GAME-TESTS.md).

## Why two paths

[Turnip's autotuner](https://docs.mesa3d.org/drivers/freedreno.html#autotune)
compares estimated traffic, profiles timings or follows an engine preference.
The [pinned code](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/vulkan/tu_autotune.cc)
normally skips tuning below five draws.
[DXVK and vkd3d](https://gitlab.freedesktop.org/mesa/mesa/-/blob/cad5ef5553b83009f6e5c805011b653bd72a46db/src/freedreno/vulkan/00-turnip-defaults.conf)
normally prefer sysmem. Neither rule considers how much a single large resolve
can cost. In the other direction, when there is little overdraw the existing
bandwidth model can charge a full clear and all the color writes to sysmem.
On this A810 replaying a pass over many tiles can cost more.

The [Khronos MSAA example](https://docs.vulkan.org/samples/latest/samples/performance/msaa/README.html#color-resolve)
explains why resolving a disposable multisampled target before leaving tile
memory can reduce traffic. At 1280×720 an RGBA8 4× surface accounts for
14.06 MiB of logical data. Writing it and reading it back for a separate
resolve would move 28.13 MiB before the 3.52 MiB result. Caches, compression
and implementation details affect physical traffic. The probe times the
passes, without measuring DRAM bytes or inferring a RAM type.

## Guards and thresholds

Both patches target chip ID `0x44010000` ignoring fuse bits. They require
a single full-frame render area of at least 262,144 pixels, one layer, one
subpass, one cleared RGBA8 UNORM color output, at least one draw, no depth
or stencil attachment and no multiview. These are conservative test boundaries,
not hardware limits. A812 is excluded. The existing forced render modes,
GMEM eligibility checks, simultaneous-use fallback, single-primitive mode,
FDM and MSRTSS still take priority. Explicit algorithm or flag settings,
including `TU_A81X_PROFILE_DX=true` when it selects profiling, bypass the
experiment. Startup logging reports whether the policy is active on the device.

- **80, 4× MSAA** uses GMEM when the source is discarded and a live, single-sample
  matching resolve destination is stored without a load. It does this before
  the small-pass fallback and skips the need to collect history for that
  decision. Unused resolve slots, source stores and separate depth/stencil
  resolves do not qualify. The path also applies to the automatic DX engine
  preference. The device no longer assumes all such passes will use sysmem.
- **80, 1× color** keeps the ordinary bandwidth algorithm's sample tracking.
  For a stored single attachment with a nonzero moving average of at most
  1.125 samples passed per pixel, prefer sysmem. The extra 1/8 lets the average
  settle after a high-overdraw scene. A strict 1.0 threshold can miss a
  single layer indefinitely as the average approaches it from above. Above
  the limit, use Mesa's existing estimate, including patch 63. The small-pass
  fallback stays in place.
- **81, DX engine preference** collects samples only on eligible 1× stored
  passes with at least five draws and an estimated color cost consistent with
  a full read and write per draw. The pass starts in sysmem. At four or more
  measured layers on average it switches to GMEM. Only that pass's local
  configuration collects samples. Other DX passes retain their preference
  except for the resolve rule in 80. Measuring adds work even for low
  coverage. The estimate is a proxy for blending and can also match logic ops.

The thresholds are heuristics. Pass history can lag a change in scene,
be shared across similar passes or fragment when attachments change.
Reusing a previously recorded command buffer does not re-run the selection.
There is no change to power, cache sizes, UBWC eligibility, waits, shader
quality, sample count or the 32 KiB compute limit. A successful synthetic
run cannot establish LPDDR5X behavior or whether a game hits these paths.
