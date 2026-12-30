#!/usr/bin/env bash
#
# generate-release-notes.sh - build the GitHub release body for the "Turnip
# A81X" AdrenoTools driver packages.
#
# Run it from CI (see .github/workflows/Tu_bd_new.yml and
# .github/workflows/tubdupspatch.yml) so the release body lives in version
# control instead of being duplicated inside every workflow file. The script
# writes a Markdown file that is handed to softprops/action-gh-release via
# "body_path".
#
# Usage:
#   VARIANT=new BUILD_VERSION=3N .github/scripts/generate-release-notes.sh [out.md]
#
# Environment:
#   VARIANT           "new"      -> turnip_builder_new.sh (-N, new-a810 branch)
#                     "upstream" -> upstream_patches.sh   (-U, upstream Mesa)
#   BUILD_VERSION     Version string used for the zip names and the release tag.
#   RELEASE_CHANGES   Optional Markdown for the Highlights section. Overrides
#                     .github/release-notes/changes.md when non-empty.
#   RELEASE_PREV_TAG  Optional previous tag for the changelog. Defaults to the
#                     nearest tag reachable from HEAD (git describe).
#   ARTIFACTS         Optional space separated list of built .zip files; missing files fail generation.
#   PATCH_SET         Space separated patch directories, defaults to base or fork.
#   CHECK_CATALOGUE   Set to 1 to check descriptions in every patch directory.
#   MESA_VERSION      Optional Mesa version string, e.g. 26.3.0.
#   MESA_COMMIT       Optional Mesa source commit (short sha).
#   VULKAN            Optional Vulkan version, e.g. 1.4.370. The builders
#                     export this from include/vulkan/vulkan_core.h.
#   BUILD_DATE        Optional build date (defaults to today, UTC).
#
set -euo pipefail
export LC_ALL=C

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "$script_dir/../.." && pwd)"

VARIANT="${VARIANT:-new}"
BUILD_VERSION="${BUILD_VERSION:-dev}"
RELEASE_CHANGES="${RELEASE_CHANGES:-}"
RELEASE_PREV_TAG="${RELEASE_PREV_TAG:-}"
ARTIFACTS="${ARTIFACTS:-}"
MESA_VERSION="${MESA_VERSION:-}"
MESA_COMMIT="${MESA_COMMIT:-}"
VULKAN="${VULKAN:-}"
BUILD_DATE="${BUILD_DATE:-$(date -u +%Y-%m-%d)}"
OUT="${1:-$repo_root/release-notes.md}"
CHANGES_FILE="$repo_root/.github/release-notes/changes.md"

# ---------------------------------------------------------------------------
# Patch catalogue: file name -> what the patch does (with credit).
#
# Keep this in sync with all patch directories. Every file a builder can
# apply should have an entry, otherwise the "Patches applied" section lists it
# with no explanation. Values may span multiple lines.
# ---------------------------------------------------------------------------
declare -A DESC=(
  ["0000-a8xx-device-config.patch"]="Use 48/16/20 KiB A810/812 VPC buffers in both layouts. Keep Mesa topology, KGSL wildcard IDs, scratch padding and the A8xx concurrent binning workaround."
  ["0000-a8xx-tu-workarounds.patch"]="Keep the optional deck_emu identity and render-mode controls. Respect pipeline sample shading and fragment density maps."
  ["0006-tu-sample-shading-gate.patch"]="Experimental sample shading shortcut from Hugo223. Can ignore a requested minimum sample rate."
  ["0013-tu-Fix-bind-buffer-NULL-deref-and-perf-query-leak.patch"]="Guard buffer address reporting and release derived performance counters (whitebelyash/mesa-unified#12)."
  ["0016-freedreno-Reject-A8XX-cache-layouts-that-do-not-fit-GMEM.patch"]="Validate both sysmem and GMEM reservations against the top-level A8XX GMEM capacity."
  ["0018-tu-keep-pvtmem-on-allocation-failure.patch"]="Preserve the previous private-memory buffer and its sizes if growth fails."
  ["0019-tu-make-mesh-emulation-opt-in.patch"]="Require \`TU_MESH_EMULATION=true\` in standard U. Patch 76 changes this default. Its chunk limits are below Vulkan requirements."
  ["0020-tu-a81x-skip-empty-resolves.patch"]="Skip sysmem resolve and unresolve cache work when every slot is unused on A810/812. Set \`TU_SYSMEM_SKIP_EMPTY_RESOLVES=false\` for the original waits."
  ["0021-tu-account-separate-stencil.patch"]="Count separate depth/stencil transfers, actual resolve pairs and large render areas in the bandwidth model. Reset stale attachment costs."
  ["0022-tu-autotune-metric-storage.patch"]="Allocate per-tile timestamps only when requested. Drop inactive metrics, failed allocations and zero-duration timing samples."
  ["0023-tu-log-ubwc-decisions.patch"]="Log image layout and compression decisions with \`TU_LOG_UBWC=true\`. Compression rules are unchanged."
  ["0024-tu-a81x-profile-dx.patch"]="Opt into measured render-mode selection for A810/812 DXVK and vkd3d with \`TU_A81X_PROFILE_DX=true\`. Preserve engine defaults unless enabled."
  ["0025-tu-switchable-kgsl-power.patch"]="Make the V4U KGSL maximum power request available via \`TU_KGSL_MAX_POWER=true\`. Off by default in base. May increase heat and battery use."
  ["0068-tu-a81x-private-memory-padding.patch"]="Keep a second scratch stride on A810/812 without changing Mesa’s SP count."
  ["a81x-shared.patch"]="Raise the A810/812 compute shared-memory limit to 64 KiB for testing. Earlier 64 KiB builds returned incorrect results at 48 KiB on A810."
  ["a81x-waves.patch"]="Experiment with 32 resident waves while retaining the 16-wave workgroup ceiling."
  ["a810-alt-tiling.py"]="Use the former A810/812 64x32 tile alignment for comparison."
  ["0001-a81x-shared-memory.patch"]="Limit A810/812 compute shared memory to 32 KiB. The previous fork returned incorrect data at 48 KiB on A810."
  ["0002-a81x-device-layout.patch"]="Use one CCU, 32×16 alignment, gen1 CCU caches and 48/16/20 KiB VPC buffers on A810/812."
  ["0003-a81x-private-memory-padding.patch"]="Preserve two A810/812 scratch strides independently of the corrected CCU count."
  ["0000-a722-remove-shadowed-entry.patch"]="Remove the duplicate A722 mappings. Keep the fork’s existing first-match FD722 configuration with sysmem rendering."
  # --- patches/base - applied to upstream Mesa by upstream_patches.sh ------
  ["0001-tu-Emulate-VK_EXT_mesh_shader-with-compute.patch"]="Emulate \`VK_EXT_mesh_shader\` with compute shaders - runs titles that require mesh shaders on hardware without native support (mesh series)"
  ["0001A-tu-Mark-compute-state-stale-when-a-secondary-execute.patch"]="mesh: mark the primary's compute state stale after a secondary \`vkCmdExecuteCommands\` so the next dispatch re-emits its state (mesh series)"
  ["0001B-tu-mesh-Size-chunk-tables-per-pipeline-and-advertise.patch"]="mesh: size the chunk tables per pipeline and advertise the resulting limits (mesh series)"
  ["0001C-tu-mesh-Only-flush-for-the-CP-after-the-setup-dispat.patch"]="mesh: only flush for the CP after the setup dispatch instead of unconditionally (mesh series)"
  ["0001D-tu-mesh-Skip-vertex-and-primitive-fetches-for-dead-c.patch"]="mesh: skip vertex/primitive fetches for dead clusters - avoids needless work (mesh series)"
  ["0002-tu-ir3-Support-a-required-subgroup-size-of-half-a-wa.patch"]="tu, ir3: support a required subgroup size of half a wave - prerequisite for mesh-shader emulation (Max's Tech Review)"
  ["0003-ir3-Sanitize-cube-map-directions-on-A8XX.patch"]="ir3: sanitize cube-map directions on A8XX - fixes cubemap sampling (Max's Tech Review)"
  ["0004-tu-Invalidate-bindless-descriptors-through-the-A8XX-.patch"]="tu: invalidate bindless descriptors through the A8XX descriptor path (Max's Tech Review)"
  ["0005-tu-kgsl-Fetch-A8XX-command-streams-through-a-virtual.patch"]="tu/kgsl: fetch A8XX command streams through a virtual BO - fixes command-stream access on KGSL (Max's Tech Review)"
  ["0007-u_gralloc-always-use-ubwc-detection.patch"]="u_gralloc: always use the UBWC detection path - correct tiling on A8XX (whitebelyash)"
  ["0008-tu-mesh-Experimental-indexed-draw-for-mesh-shaders-w.patch"]="mesh: experimental indexed draw for mesh shaders with a direct index buffer (mesh series)"
  ["0009-tu-mesh-Wait-for-the-ME-before-indirect-chunk-draws.patch"]="mesh: wait for the ME before indirect chunk draws - fixes GPU hangs (mesh series)"
  ["0011-tu-a8xx-Reset-LRZ-controls-after-the-end-of-pass-flush.patch"]="tu/a8xx: write zero to GRAS_LRZ_CNTL/GRAS_LRZ_CNTL2 after the end-of-pass LRZ_FLUSH, like freedreno does, so a large fast-cleared LRZ buffer no longer hangs the GPU (device-lost) when the next pass binds a different one (Droid-Deck/Drivers)"
  ["0014-tu-Check-pipeline-CS-allocation-and-free-on-library-error.patch"]="tu: check \`tu_pipeline_allocate_cs()\` for OOM right away (the error was only inspected inside an unrelated branch) and free the pipeline object on the graphics-library state-copy error path (whitebelyash/mesa-unified#12)"
  ["0015-tu-Avoid-emitting-the-MSAA-registers-twice.patch"]="tu: don't emit the six MSAA registers twice for the same draw when the line-mode MSAA disable state changed (whitebelyash/mesa-unified#12)"
  ["0017-ir3-Broadcast-subgroup-shuffles-with-a-uniform-index.patch"]="ir3: lower a uniform \`subgroupShuffle\` index to a broadcast and serve equal source indices together instead of looping over every relative offset; with half-wave subgroups that loop ran ~32 iterations per shuffle. Opt-in until tested: \`TU_IR3_SHUFFLE_BROADCAST=1\` (Droid-Deck/Drivers)"
  ["51-fd810-vsc0d08.py"]="emit \`VSC_UNKNOWN_0D08\` from the per-GPU \`vsc_unknown_0d08\` property (default 0, setting 1 can break GMEM on A810). Runs after the A8XX config patches (WinterMist010)"
  ["52-a8xx-resolve-cr-cntl.py"]="Keep RB_RESOLVE_CR_CNTL=1 provisionally. The A810 HAL defaults bit 0 to zero and permits profile overrides."
  ["54-a8xx-sp-hysteresis.py"]="Initialize A8xx PS, VS and CS hysteresis in the context preamble (Vauzi-17)."
  ["55-a8xx-sp-hysteresis-gs-hs-ds.py"]="Extend preamble initialization to HS, DS and GS."
  ["56-a8xx-sp-hysteresis-tune.py"]="Write all six hysteresis values directly. A810/812 default to zero from the A810 preamble. Other A8xx defaults stay unchanged."
  ["57-tu-sysmem-wfi-relax.py"]="on A8XX, use CP_WAIT_FOR_ME instead of a full WFI on the sysmem subpass-slice wait, so the CP does not drain the shader cores on every subpass (\`TU_SYSMEM_RELAX_WFI=false\` restores WFI) (Vauzi-17)"
  ["58-tu-lrz-preserve-fs-sideeffects.py"]="opt-in LRZ heuristic - temporarily disable LRZ for a single FS-depth-write draw instead of invalidating it for the whole pass. Off by default (\`TU_LRZ_PRESERVE_FS_SIDEEFFECTS=true\` enables it) (Vauzi-17)"
  ["59-tu-draw-state-skip-identical.py"]="skip re-emitting a dynamic draw state (and its CP_SET_DRAW_STATE) when the emitted words are byte-identical to the active one. Cuts CP/packet churn in draw-call-heavy workloads (\`TU_DRAW_STATE_SKIP_IDENTICAL\`) (Vauzi-17)"
  ["60-ir3-sched-prefer-lower-live.py"]="ir3 scheduler prefers ready instructions with a lower live-register effect when breaking ties under pressure, reducing spikes past the small A810/A812 GPR budget (\`TU_IR3_SCHED_LOWER_LIVE\`) (Vauzi-17)"
  ["61-a8xx-lrz-bidir-disable.py"]="set GRAS_SC_BIN_CNTL.FORCE_BI_DIR_LRZ_DISABLE on A8XX sysmem and LRZ-disabled passes, matching blob-captured LRZ coherence (Vauzi-17)"
  ["62-a8xx-lrz-color-comp-mask.py"]="emit GRAS_LRZ_COLOR_COMP_MASK with the MRT write masks on A8XX so early-Z LRZ culling stays coherent across multi-MRT / disabled-attachment draws (Vauzi-17)"
  ["63-autotune-gmem-tile-overhead.py"]="Charge one fixed cost per tile traversal across all views and layers. A810/812 start at 8192 bytes per tile (\`TU_AT_GMEM_TILE_OVERHEAD\`)."
  ["64-tu-pipeline-draw-state-skip-identical.py"]="skips re-emitting identical pipeline draw-state groups on same-object rebinds (\`TU_PIPELINE_DRAW_STATE_SKIP_IDENTICAL\`, default true)."
  ["65-a8xx-sysmem-resolve-wfi-relax.py"]="extends 57's sysmem WFI relaxation to the resolve/unresolve paths; reuses the \`TU_SYSMEM_RELAX_WFI\` knob."
  ["66-tu-desc-sets-skip-identical.py"]="skips re-emitting graphics descriptor-set state when the bound sets and load state are unchanged (\`TU_DESC_SETS_SKIP_IDENTICAL\`, default true)."
  ["perf-kgsl-pwr-constraint.py"]="Enable the V4U KGSL power request by default in this build. Set \`TU_KGSL_MAX_POWER=false\` for normal power management (Vauzi-17)."
  ["69-tu-vb-skip-identical.py"]="Reuse unchanged vertex-buffer bindings while updating dynamic strides. Set \`TU_VB_SKIP_IDENTICAL=false\` to record every bind."
  ["add_ubwc_swapchain_usage.py"]="Request UBWC for eligible Adreno swapchain allocations. Skip explicit linear tiling and CPU access. Keep import requirements unchanged (WinterMist010)."

  # --- standard U draw and descriptor changes ---
  ["70-tu-multidraw-initiator.patch"]="Reuse the indexed multi-draw initiator word within a batch (\`TU_MULTIDRAW_INITIATOR=true\`, off by default)."
  ["72-tu-skip-static-dynamic-upload.patch"]="Reuse the dynamic descriptor allocation on static-only binds. Restore the old upload behavior with \`TU_SKIP_STATIC_DYNAMIC_UPLOAD=false\`."
  ["73-tu-a8xx-ssbo-templates.patch"]="Reuse fixed fields in native A8xx storage buffer descriptors. Set \`TU_SSBO_TEMPLATES=false\` for generic encoding."
  ["74-tu-trim-prefetch-storage.patch"]="Skip unused descriptor prefetch reservations on A7xx and A8xx, including the entire compute pipeline command stream allocation."
  ["75-tu-skip-empty-prefetch-group.patch"]="Skip redundant empty descriptor prefetch groups on incremental A7xx and A8xx draws. Keep full restores and bindless invalidation."
  # --- mesh U additions ---
  ["76-tu-mesh-default.patch"]="Enable experimental mesh emulation in this variant. Set \`TU_MESH_EMULATION=false\` to hide it. Dispatch limits remain below Vulkan requirements."
  ["77-tu-mesh-blocks.patch"]="Skip inactive blocks of 16 chunks on indirect and task-generated mesh launches. Restore individual checks with \`TU_MESH_BLOCKS=false\`."
  ["78-tu-mesh-scan.patch"]="Compute 128 chunk offsets in seven parallel rounds for indirect and task-generated mesh launches. Use \`TU_MESH_PARALLEL_SCAN=false\` for serial setup."
  ["79-tu-mesh-live-indices.patch"]="Keep live non-indexed mesh indices in place and bound vertex fetches in the generated vertex shader."
  ["80-tu-a810-color-passes.patch"]="Tune large A810 RGBA8 color passes. Use GMEM for discarded 4× resolves and sysmem for low measured coverage at 1×. Set \`TU_A810_BANDWIDTH=false\` to disable."
  ["81-tu-a810-dx-overdraw.patch"]="Track high overdraw in eligible A810 DXVK and vkd3d color passes before selecting GMEM."
  ["82-tu-a810-blend-recovery.patch"]="Use three consecutive light blend results to leave GMEM sooner on A810. Requires 80–81. Set \`TU_A810_BLEND_RECOVERY=false\` to disable."
  ["83-tu-preserve-indirect-vs-state.patch"]="Preserve the A750+/A8xx VS invalidation before replacing indirect draw parameters. Includes the local mesh call site. Mesa 7f2a03c1."
  ["84-tu-lrz-input-attachments.patch"]="Disable LRZ writes when the fragment shader reads potentially written input attachments. Mesa cc358607."
  ["85-ir3-check-ubo-range-end.patch"]="Reject overflowing UBO ranges before constant promotion. Mesa 3b9f4532."
  ["86-tu-shader-failure-ownership.patch"]="Handle IR3 compile failures and release partially uploaded or cached shaders through their owners."
  ["87-ir3-reject-oversized-pvtmem.patch"]="Reject shaders exceeding the per-fiber private-memory hardware limit. This is separate from compute shared memory. Mesa d0af0d6e."
  ["88-fdl-wide-slice-layout.patch"]="Use 64-bit slice arithmetic for large images and UBWC metadata, including layout regressions. Mesa 504d7481."
  ["89-tu-reserve-heap-before-bo.patch"]="Reserve heap space before BO allocation, reconcile KGSL padding and avoid a double release on lazy failure. Mesa 6bdce2d3."
  ["90-tu-check-image-size.patch"]="Reject oversized images and explicit pitches, and propagate MSRTSS layout errors. Mesa a90d9204."
  ["91-ir3-key-codegen-options.patch"]="Include the scheduler and subgroup shuffle switches in Turnip pipeline and IR3 disk cache keys. Warm-cache runs now honor each setting."
  ["92-tu-graphics-cache-feedback.patch"]="Report application graphics pipeline cache hits only on complete hits. Skip reinserting and serializing shaders already found during a partial lookup."
  # --- multidraw U addition ---
  ["71-tu-multidraw-fixed-vs.patch"]="Skip repeated vertex parameter checks with a shared vertex offset and no VS driver constants (\`TU_MULTIDRAW_FIXED_VS=true\`, off by default)."

  # --- patches/optional - excluded from default builds ------------
  ["0012-tu-kgsl-Cache-retired-A8XX-IB-storage.patch"]="tu/kgsl: reuse retired A8XX command-stream (IB) storage instead of unbinding/freeing it on every drop. Other A8XX trees dropped this after it broke the Linux driver on some A840 devices; keep it off until device-tested. (maxjivi05)"

)

# Audit every set without adding unselected patches to the release body.
if [[ "${CHECK_CATALOGUE:-0}" == 1 ]]; then
  missing=0
  for file in "$repo_root"/patches/*/*.{patch,diff,py}; do
    [[ -f "$file" ]] || continue
    name="${file##*/}"
    if [[ -z "${DESC[$name]:-}" ]]; then
      echo "Missing patch description for ${file#"$repo_root"/}" >&2
      missing=1
    fi
  done
  if ((missing)); then exit 1; fi
fi

# Match the builder's extension groups and bytewise order.
list_patches() {
  local dir="$repo_root/patches/$1" f name desc count=0
  for f in "$dir"/*.patch "$dir"/*.diff "$dir"/*.py; do
    [[ -f "$f" ]] || continue
    name="${f##*/}"
    desc="${DESC[$name]:-}"
    if [[ -z "$desc" ]]; then
      echo "Missing patch description for $name" >&2
      desc="${name%.*}"
      desc="${desc//-/ }"
    fi
    printf -- '- `%s` — %s\n' "$name" "$desc"
    ((++count))
  done
  if (( !count )); then echo "No patches in $dir" >&2; return 1; fi
}

# git remote ("git@github.com:o/r.git", "ssh://git@host/o/r", "https://...")
# -> a browsable URL for commit links.
remote_to_web() {
  local url="$1" host path
  url="${url%.git}"
  case "$url" in
    git@*:*)   host="${url#git@}"; host="${host%%:*}"; path="${url#*:}"; url="https://$host/$path" ;;
    ssh://git@*) url="https://${url#ssh://git@}" ;;
  esac
  printf '%s' "$url"
}

# ---------------------------------------------------------------------------
# Per-variant configuration
# ---------------------------------------------------------------------------
case "$VARIANT" in
  upstream)
    SOURCE="Upstream Mesa (-U)"
    PATCH_SET="${PATCH_SET:-base}"
    ;;
  new)
    SOURCE="Fork (-N) · \`${MESA_FORK_REPO:-WinterMist010/mist-mesa-unified}\`"
    PATCH_SET="${PATCH_SET:-fork}"
    ;;
  *) echo "Unknown variant: $VARIANT" >&2; exit 1 ;;
esac
[[ "$PATCH_SET" =~ ^[a-zA-Z0-9_-]+(\ +[a-zA-Z0-9_-]+)*$ ]] || exit 1
CHANGES="$RELEASE_CHANGES"
if [[ -z "${CHANGES//[[:space:]]/}" && -f "$CHANGES_FILE" ]]; then
  CHANGES="$(cat "$CHANGES_FILE")"
fi

if [[ "$VARIANT" == upstream && "$PATCH_SET" == pristine ]]; then
    CHANGES="Unpatched Mesa comparison build."
elif [[ "$VARIANT" == upstream && "$PATCH_SET" == upstream ]]; then
    CHANGES="Standalone Mesa fixes and layout validation only."
elif [[ "$VARIANT" == upstream && -z "${CHANGES//[[:space:]]/}" ]]; then
    if [[ "$PATCH_SET" == base ]]; then
        CHANGES="$(cat "$repo_root/.github/release-notes/upstream.md")"
    else
        CHANGES="Experimental patch selection: \`$PATCH_SET\`."
        for dir in $PATCH_SET; do
            case "$dir" in
                bandwidth) note='Experimental A810 color pass selection. Set `TU_A810_BANDWIDTH=false` to restore the previous policy.' ;;
                recovery) note='Experimental A810 native blend recovery after 80–81. Set `TU_A810_BLEND_RECOVERY=false` to keep the previous averaging policy.' ;;
                power) note='Requests KGSL maximum power by default. Set `TU_KGSL_MAX_POWER=false` to disable. Monitor heat and battery use.' ;;
                relaxed) note='Relaxes A8xx sysmem waits. Set `TU_SYSMEM_RELAX_WFI=false` for full waits.' ;;
                sample-gate) note='May ignore requested sample shading and change MSAA results.' ;;
                shared) note='Raises A810/812 compute shared memory to 64 KiB. Earlier builds with this limit failed the 48 KiB test on A810.' ;;
                waves) note='Models 32 resident waves on A810/812.' ;;
                optional) note='Uses 64×32 A810/812 tile alignment and experimental A8xx IB caching.' ;;
                mesh) note='Enables experimental mesh emulation with reduced dispatch limits. Set `TU_MESH_EMULATION=false` to disable.' ;;
                multidraw) note='Adds the fixed vertex offset experiment. Set `TU_MULTIDRAW_FIXED_VS=true` to enable.' ;;
                *) continue ;;
            esac
            CHANGES+=$'\n'"- $note"
        done
    fi
fi

REPO_SHA="$(git -C "$repo_root" rev-parse --short HEAD 2>/dev/null || echo unknown)"
REPO_URL=""
if git -C "$repo_root" rev-parse --git-dir >/dev/null 2>&1; then
  REPO_URL="$(remote_to_web "$(git -C "$repo_root" remote get-url origin 2>/dev/null || true)")"
fi

MESA_BASE_DISPLAY="${MESA_VERSION:-unknown}"
[ -n "$MESA_COMMIT" ] && MESA_BASE_DISPLAY="${MESA_BASE_DISPLAY} \`${MESA_COMMIT}\`"

# ---------------------------------------------------------------------------
# Changelog: commits to main since the previous release
# ---------------------------------------------------------------------------
PREV_TAG="$RELEASE_PREV_TAG"
if [ -z "$PREV_TAG" ] && git -C "$repo_root" rev-parse --git-dir >/dev/null 2>&1; then
  PREV_TAG="$(git -C "$repo_root" describe --tags --match "tu_v*" --abbrev=0 \
      --exclude "tu_v${BUILD_VERSION}" --exclude "tu_v${BUILD_VERSION}-*" 2>/dev/null || true)"
fi

COMMITS=""
COMMIT_COUNT=0
CHANGELOG_HEADING="Repository changelog"
if git -C "$repo_root" rev-parse --git-dir >/dev/null 2>&1; then
  log_args=(--no-merges --pretty='%h%x09%s')
  if [ -n "$PREV_TAG" ] && git -C "$repo_root" rev-parse -q --verify "${PREV_TAG}^{commit}" >/dev/null 2>&1; then
    CHANGELOG_HEADING="Commits since \`${PREV_TAG}\`"
    log_args+=("${PREV_TAG}..HEAD")
  else
    CHANGELOG_HEADING="Recent commits (no previous tag found)"
    log_args+=(-n 15 HEAD)
  fi
  while IFS=$'\t' read -r sha subject; do
    [ -n "$sha" ] || continue
    COMMIT_COUNT=$((COMMIT_COUNT + 1))
    if [ -n "$REPO_URL" ]; then
      COMMITS="${COMMITS}- [\`${sha}\`](${REPO_URL}/commit/${sha}) ${subject}"$'\n'
    else
      COMMITS="${COMMITS}- \`${sha}\` ${subject}"$'\n'
    fi
  done < <(git -C "$repo_root" log "${log_args[@]}" 2>/dev/null)
fi
if [ -n "$COMMITS" ]; then
  CHANGELOG_HEADING="${CHANGELOG_HEADING} (${COMMIT_COUNT})"
else
  COMMITS="_No commits to display._"
fi

# ---------------------------------------------------------------------------
# Artifacts + checksums
# ---------------------------------------------------------------------------
ARTIFACT_ROWS=""
for a in $ARTIFACTS; do
  [[ -f "$a" ]] || { echo "Missing artifact: $a" >&2; exit 1; }
  size="$(stat -c %s "$a")"
  [ -n "$size" ] || size="?"
  sum="$(sha256sum "$a" | awk '{print $1}')"
  [ -n "$sum" ] || sum="unavailable"
  ARTIFACT_ROWS="${ARTIFACT_ROWS}| \`$(basename "$a")\` | ${size} | \`${sum}\` |"$'\n'
done
if [ -z "$ARTIFACT_ROWS" ]; then
  ARTIFACT_ROWS="| _(no artifacts checksummed)_ | - | - |"$'\n'
fi

# ---------------------------------------------------------------------------
# Emit the release body
# ---------------------------------------------------------------------------
{
  printf '# Turnip A81X V%s\n\n' "$BUILD_VERSION"
  printf 'Experimental Vulkan driver for Android arm64 (API 28+). Import the ZIP directly in your app’s driver manager. Report build issues here or to `voided.exe_` on Discord.\n\n'
  printf '| Source | Mesa | Vulkan headers | Build date (UTC) | Builder revision |\n'
  printf '|---|---|---|---|---|\n'
  printf '| %s | %s | %s | %s | `%s` |\n\n' "$SOURCE" "$MESA_BASE_DISPLAY" "${VULKAN:-unknown}" "$BUILD_DATE" "$REPO_SHA"
  printf 'Release tag `tu_v%s`\n\n' "$BUILD_VERSION"
  printf '## Downloads\n\n| File | Bytes | SHA-256 |\n|---|---:|---|\n%s\n' "$ARTIFACT_ROWS"
  if [[ -n "${CHANGES//[[:space:]]/}" ]]; then
    printf '## Highlights\n\n%s\n\n' "$CHANGES"
  fi
  if [[ -n "$REPO_URL" ]]; then
    printf '[Installation, GPU support and troubleshooting](%s/blob/%s/README.md)\n\n' "$REPO_URL" "$REPO_SHA"
  fi
  printf '## Patches applied\n\n'
  if [[ "$VARIANT" == new ]]; then
    printf 'The fork includes its own device configurations. Only the extra patches are listed here.\n\n'
  fi
  for dir in $PATCH_SET; do
    if [[ "$VARIANT" == upstream && "$PATCH_SET" == pristine ]]; then
      printf 'No local patches.\n\n'
      continue
    fi
    printf '<details>\n<summary>patches/%s</summary>\n\n' "$dir"
    list_patches "$dir"
    printf '\n</details>\n\n'
  done
  if [[ " $PATCH_SET " != *" optional "* ]]; then
    printf '<details>\n<summary>Optional patches (not applied)</summary>\n\n'
    list_patches optional
    printf '\n</details>\n\n'
  fi
  printf '## Changelog\n\n%s\n\n%s\n' "$CHANGELOG_HEADING" "$COMMITS"
} > "$OUT"

printf 'Release notes written to %s\n' "$OUT"
