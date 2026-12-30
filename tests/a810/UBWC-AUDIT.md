# A810 Android buffer and UBWC audit

**U agrees with stock for the optimal images tested and adds the compression request on explicit linear queries. N omits it on optimal queries.** The results support keeping the vendor request for eligible optimal images and testing a linear-tiling guard in [the U script](../../patches/base/add_ubwc_swapchain_usage.py). These observations predate the linear guard below.

## Evidence

The 24115RA8EG's `/vendor/lib64/libadreno_utils.so` is 102,008 bytes, build ID `ebbd307d3073b292435098e396a085af`. The phone and local binary have SHA-256 `2beed61f187177f00c2a032f77b02b7964052d66dc6299df554135dcc2aab9cc`. DriverLab reported that size and indexed 106 functions. Its C export has no matching digest.

| Function address | A810 result |
|---|---|
| 0x9020, 0x9cb0, 0xa5b0 | Chip 0x44010000 maps to family 7, internal ID 0x70d100 and revision 0xd100000a |
| 0xb230 and 0xcbd0 | Slice and macro base alignment 4096 |
| 0xb710 and 0xc6f0 | Minimum line offset and additional pixel alignment each return 64 |
| 0xbbf0 | Pitch padding threshold 512 |
| 0xc1e0 and 0x16b50 | UBWC flag buffer block alignment 16, confirmed in A8xx ARM64 code |
| 0x16b60 | A8xx UBWC block dimensions depend on the vendor format and parameters |

These helper values describe surface layout. They do not set GMEM rendering tile dimensions or patch 63's bandwidth cost. Vendor format numbers and Vulkan enums are separate.

## Device results

The [probe](ahb.c) ran twice. Both passes produced identical logs. [Results](ahb-results.csv) contain one pass. Usage, magic and flags are hexadecimal. Stock used the Android Vulkan loader. U and N used the archived [halAuditU and halAuditN](HAL-AUDIT.md) libraries directly in separate processes. The four color formats were RGBA8, RGB565, RGBA16F and RGB10A2. All 48 Vulkan queries succeeded.

| Mode | Vulkan image query | Stock | U | N |
|---|---|---:|---:|---:|
| 0 | Optimal color attachment | 10000200 | 10000200 | 200 |
| 1 | Optimal color attachment and sampled | 10000300 | 10000300 | 300 |
| 2 | Mode 1 with mutable format and no format list | 10000300 | 10000300 | 300 |
| 3 | Linear color attachment and sampled | 300 | 10000300 | 300 |

U checks CPU usage bits before adding 0x10000000. Explicit linear tiling did not produce CPU bits here. The revised U script now skips the vendor request for explicit linear tiling in the allocation answer only. The shared import requirements and format probe stay unchanged. The [host regression](../../.github/scripts/check-ahb.py) checks the patched code. Repeat modes 0–3 on hardware and verify that only mode 3 changes to 0x300. Removing this hint cannot guarantee the layout returned by every allocator. N needs its own port and regression tests if the same optimal allocation policy is desired.

### Android allocations

Independent of Vulkan, the probe allocated 48 one-layer Android hardware buffers at 1280×720 and 1081×2411. All succeeded. Each had the old 0x676d736d magic, so [0007](../../patches/base/0007-u_gralloc-always-use-ubwc-detection.patch) made no difference to this handle check. The second integer's 0x08000000 bit was set on 12 allocations.

- Starting from 0x300 or 0xb00, adding 0x10000000 set the UBWC flag for RGBA8, RGBA16F and RGB10A2 at both dimensions. RGB565 stayed unflagged.
- CPU-access usage 0x332 remained unflagged with or without the vendor bit. Every control without the vendor bit was unflagged.
- For all 12 flagged allocations, the first file descriptor size matched the single-level Mesa calculation from `fd6_layout.c` and `freedreno_layout.h`. Round width to 64 pixels and height to 16 rows, multiply by bytes per pixel and align to 4096. For metadata, count 16×4 blocks for 4-byte pixels or 8×4 for 8-byte pixels, rounding up. Align the block counts to 64 columns and 16 rows, multiply and round to 4096. Add both sizes. For 1280×720 RGBA8 the total was 3,686,400 + 24,576 = 3,710,976 bytes.

These measurements establish allocation behavior for the tested descriptors. They do not verify an actual swapchain import, pixel correctness after presentation, compression ratio, DRAM traffic or performance gains from patches 80–81.

## Reproduction

From the repository root, using the local NDK and Mesa headers, build with the following command.

```sh
turnip_workdir/android-ndk-r29/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android30-clang \
  -O2 -Wall -Werror -std=c11 -Iturnip_workdir/mesa-upstream/include/android_stub \
  tests/a810/ahb.c -ldl -landroid -o turnip_workdir/ahb
```

Place the executable and the extracted HALs in a temporary directory on the phone. Run `./ahb`, `./ahb ./U.so` and `./ahb ./N.so` separately there. Only the first invocation runs the independent Android allocation matrix. The private handle fields are Qualcomm-specific.
