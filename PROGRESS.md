# A810 / A812 investigation log

## Stage 0 · 2026-12-30 · investigation queue before implementation

**Phone unavailable.** No ADB (even discovery), device operations, app launches, installations or hardware benchmarks until the owner explicitly confirms availability. No commits, pushes, releases, system changes or thermal overrides. Keep 32 KiB shared, ordinary KGSL power and full U waits. Never reset the owner's Mesa trees.

Starting point is pre-release 89fcf1c, U cad5ef5553b, N 65ea0568d4c. The uncommitted 80/81 series, benchmark kit, audits, release/CI and docs are user work. Initial tracked diff, file checksums and untracked inventory are in ignored turnip_workdir/review82/initial.{diff,sha256,status}. Work from isolated copies. Only this log added so far. No new builds, measurements or tests yet.

| Priority | Evidence and hypothesis | Return, risk and validation |
|---|---|---|
| 1 | BANDWIDTH.md reports 30–33/100 slow native blend-strips after heavy blending, despite a 43% lower median. Inspect key sharing, samples, costs and replay. | High potential for tail latency, medium selection risk. Replay actual policy on host, then interleave 80/81 vs candidate and rollback. Keep experimental. |
| 2 | UBWC-AUDIT.md and ahb-results.csv show U returns 0x10000300 for explicit linear vs 0x300 stock and N. CPU mask alone misses it. | Concrete allocation mismatch, low implementation risk. Exercise output query code, preserve optimal, CPU and import semantics. Re-query hardware later. |
| 3 | Mesh task median fell 44.1% at normal power, mostly patch 77. Repeated colors hide missing primitives. Inspect scan, chunk boundaries, indirect transitions and output checks. | High correctness impact, high GPU risk. Host boundary tests and shader compilation before device tests. |
| 4 | Audit 59/64/66/69/72–75, IR3 60, cache keys, descriptor/pipeline lifetime, autotune metric allocation and synchronization. | Favor demonstrable stale state or redundant work. Host command recorders and isolated cross-builds. No unsupported occupancy, scratch or wait reductions. |
| 5 | Check Mesa history, public documentation, stock audit, benchmark attribution and failure handling across all stages. | Separate GPU timestamps, CPU recording, submit-to-idle and real frame durations. No game, A812 or LPDDR5X inference from one A810. |

Resume by reviewing the pinned render-pass key, averaging and mode-selection paths, verifying the AHB assignment against Vulkan and checking local tool availability. Compare controls using the unchanged input stack. Record accepted and rejected hypotheses and precise validation status below.

### Stage 1 · render-history diagnosis and stock cross-check

The actual three T logs under turnip_workdir/dram.goyP0q/measure match the CSV. Native blend-strips samples above 0.60 ms were indices 0–29 in all three runs and additionally 44/46/54 in one. The pinned rp_key hashes dimensions, image IDs/view offsets, load/store and in-buffer occurrence. These single-pass buffers reuse the key despite different scissors. With alpha 0.1 the old mean after n light completions is 1 + 7 × 0.9^n layers, crossing 1.125 after 39. Ten warmups plus the one-submission processing lag predict 30 slow timed decisions. This supports a transition experiment, not a claim that every outlier is GMEM. Keep 80/81 independently reproducible and preserve the old mean for general/DX cases.

U pin **committer** date is Dec 13, despite Dec 7 author date. Per-tile sampling (Mesa 0dd04efa, MR 45904), split wave limits and paired dispatch (ae269c12/4a8bf17d), and the follow-up fs->compiler fix (b6d490ea) are already represented. Do not duplicate. Local 72 does run for the second static set following the dynamic UBO in draw.h. No demonstrated 72–75 regression in prior small comparisons.

Next implement the bounded AHB output correction in its owning base script, test against the old output and fresh patched U. Isolated N build preparation and mesh preflight in progress. No hardware activity.

### Stage 2 · U linear AHB correction

Updated patches/base/add_ubwc_swapchain_usage.py in place because its Python transform owns the output assignment and runs after numbered base diffs. No change to import, gralloc handle interpretation, non-linear hints, format probes or N. Added .github/scripts/check-ahb.py, wired patch-audit.yml, revised the generator, SOURCES and UBWC-AUDIT. Test failed with return 1 on pre-change U, passed on fresh U pin with script applied twice, including 256 CPU-mask values, no vendor and absent output. API 30 ahb.c cross-compiled with warnings as errors. Catalogue and diff whitespace passed. decompiled/check-a810.py and all three local ELF hashes agree with recorded audit. No stock evidence to change register 52, wait policy or hardware limits.

Next cross-compile full U and N, test 16 AHB queries per HAL when permitted. Implement separate opt-in native transition patch after 81 and host replay against the real EMA. Continue review of IR3 environment override cache identity.

### Stage 3 · experimental 82 and upstream queue revision

Added patches/recovery/82-tu-a810-blend-recovery.patch and README, catalogue, optional/SOURCES docs, run.sh forwarding and check-bandwidth.{cpp,py} tests. The actual EMA and decision code in host replay move the light shortcut from pass 41 to 5 after sustained 8× coverage, retain the mean and reject short/alternating runs. The same test checks zero, ineligible and high 64-bit sample counts. These are modeled decisions, no measured GPU gains. Unchanged 80–81 still independently selectable. Stage 2 U cross-build passed all 690 steps (review82/u/base, no install or commit). Mesh preflight review found clear-alpha and offscreen cases to correct before use.

Public GitLab API returned 74 post-pin commits for src/freedreno through Dec 29 (review82/upstream.json). Ten original patches retrieved into review82/upstream. Raise priority of 7f2a03c1 (indirect VS state overwritten), cc358607 (input attachment LRZ), 3b9f4532 (UBO end wrap), d0af0d6e (unsupported scratch), and MR 47010 (size wrap, lazy BO double finish). All pass individual git apply --check on patched U. Do not stack a1715ff7 on local 72, which already addresses the static bind and avoids the prefix walk. f968168a is Gallium, not Turnip. Resist unverified native mesh exposure from new register names. Next verify integration with patches 58–75 and optional variants, add targeted tests, then compile final stacks. IR3 60/0017 currently bypass shader cache identity, requiring a separate fix.

### Stage 4 · integration in progress

N completed 686/686 Android ARM64 steps at 65ea0568d4c, preserving its original clone. Helper under review82/build.sh applies mail patches via git apply in a fresh local clone without commits and compiles only the library for ZIP staging. U base, bandwidth and recovery build running in review82/u/base_bandwidth_recovery, log 90.log.

Added post-pin 83 (7f2a03c1 plus local mesh template call, adapted optional 71 and check-multidraw.cpp, host loop matrix passed), 84 (cc358607 input LRZ), 85 (3b9f4532 UBO bounds), 87 (d0af0d6e private memory), 88/89/90 (504d7481/6bdce2d3/a90d9204 large image and heap fixes). Preserved attribution. Updated release catalogue. Standalone 87 would return a null variant into an unchecked ir3_exceeds_safe_constlen dereference. Local 86 now checks both variants, routes failed uploads through cache-object cleanup and centralizes reference release on partial graphics failure, including COMPILE_REQUIRED. Next run failure injection, compile and test optional stacks. Inspect cache reinsertion, Android deferred chains and retry safety. Hardware still gated.

### Stage 5 · IR3 reproduction and hardware gate

U base + bandwidth + recovery through 90 passed 690 Android steps. ZIP integrity checks passed for this, base (AHB-only delta) and N. Native U rebuilt with Mesa's no-op DRM shim, 4/4 Mesa tests passed including the new wide fd6 layout cases, fd5 layout, IR3 disassembly and delay. New tests/a810/ir3.c creates compute pipelines without queue submission. On each modeled 0x44010000 / 0x44010200, 16 scratch sizes × 4 shared sizes compiled with both 60 settings. 16,385 private words returned -13 with a null pipeline and a subsequent valid pipeline succeeded each time. Both still report 32 KiB shared. Evidence in review82/stats-*.txt.

One check.comp shader family, 64 cases per modeled chip. Enabling 60 increased reported registers in 22, reduced the Max Waves Per Core estimate in 10 and did the opposite in zero. Instruction counts rose in 8 and fell in 5. With a shared fresh disk cache, a second process with 60 disabled matched the enabled results in all 64 cases (warm-*.txt). Do not draw game or time conclusions. Next implement cache identity for both IR3 switches, independently verify cold/warm results, broaden the corpus before any default change, then resolve graphics-cache and Android error paths. Owner notified of readiness for initial correctness checks. Still **no hardware permission**.

### Stage 6 · cache identity and feedback

New 91 centralizes both TU_IR3 options at IR3 debug initialization and keys both Turnip and IR3 caches. Adapted 60's Python tie-breaker to consume that value. Initial A810 no-op run gave four distinct output hashes across the 2×2 settings, each identical across its own cold vs shared-disk-cache run (review82/91-*.txt). Both defaults still unchanged. Additional shader family and replay script in progress.

New tests/a810/shim.h and pipeline.c reproduce app-cache hit bit 3 (valid + hit) on the first creation with an empty cache and on completing a one-stage cache (review82/pre92.log). 92 now requires a complete application hit, and skips reinserting held stage references after a partial compile. Both modeled chips passed empty / warm / incomplete disallow-compile / complete / warm / internal / internal-warm with flags 1/3/0/1/3/1/1. Partial + disallow returned VK_PIPELINE_COMPILE_REQUIRED. vkCreateImage also rejected 4 GiB RGBA32F with VK_ERROR_OUT_OF_DEVICE_MEMORY and created a smaller image, no image backing or queue submissions. See [Khronos feedback flags](https://docs.vulkan.org/refpages/latest/refpages/source/VkPipelineCreationFeedbackFlagBits.html) and [image limits](https://docs.vulkan.org/refpages/latest/refpages/source/VkImageCreateInfo.html). No timing or game speed claim. Added both catalogue entries. Native rebuild succeeded. Android rebuild pending.

Next check Android import ownership and deferred pNext chains, add fixture coverage, then validate the full stack and CI. Keep disk cache enabled for cache comparison only, disable it for the partial-cache test. Hardware remains unavailable.
