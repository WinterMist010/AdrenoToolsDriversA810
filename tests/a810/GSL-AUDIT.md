# A810 KGSL and libgsl comparison

**Keep the existing defaults.** Stock cleared the power constraint during this test. Turnip's default left it unset. Only the opt-in build configuration requested maximum power. Stock and Turnip used different command buffer allocation strategies.

## Device and method

- ADB, 24115RA8EG, Adreno 810, 4 KiB pages. Initial thermal status 0. The Vulkan HAL SHA-256 matched [the previous phone audit](HAL-AUDIT.md).
- Phone and local copy of `/vendor/lib64/libgsl.so` matched SHA-256 `5f8d5d6f75f3842b16e3712ba19d73d16fef82541586c51a7864a7fdd0a8e957`, build ID `a7458e12cd0337417a16daf9a43455f8`. DriverLab reported the same 2,280,592 bytes. Its two skipped functions were A6x and A7x binning consistency checks. The export contains no hash binding the C to the ELF.
- Used the existing `turnip_workdir/hal-audit/focus/check` with `A810_DRAW=1`. System used the Vulkan loader. Both Turnip runs loaded halAuditU directly (library SHA-256 `d46cd88c1890fb8937a7184ac880474f888b669e7eeaac0050b0bb67d45b0be4`), once at defaults and once with `TU_KGSL_MAX_POWER=true`. This was an archived U binary, not a fresh build of the current tree.
- Separate runs collected all-thread ioctl counts using Android strace and decoded main-thread KGSL arguments using a local observer of the test child. The main thread issued every KGSL call in the strace runs. Two initial U mapping attempts stopped in the observer while reading a tagged pointer. Correcting Android pointer handling allowed both U runs to complete. Local evidence in `turnip_workdir/gsl-audit/` includes `observe.c`, `*.trace`, `*.mapping` and test logs. These files and the vendor binaries are outside version control.
- Each completed run printed 18 PASS lines covering an empty color pass, a 4× resolve, five 1,024-draw update/record/submit iterations and a 16 KiB shared-memory case. Timing under tracing is unsuitable for performance comparisons. The host KGSL power stub also passed all five cases.

## Observations

Flags and property IDs are hexadecimal. Counts are per process. Context flags show the request and the kernel's reply.

| Observation | Stock | U default | U max power |
|---|---:|---:|---:|
| Context flags | 5088d2 → 5088d2 | 13 → 8052 | 813 → 8852 |
| Power property 0x12 | NONE | no call | PWRLEVEL, MAX |
| GPU command requests | 13 | 12 | 12 |
| Command batch flags | 8 | 4 | 4 |
| Top-level command entries | 13 | 17 | 17 |
| Context timestamp waits | 12 | 12 | 12 |
| GPUOBJ_ALLOC / GPUOBJ_FREE | 45 / 45 | 5 / 1 | 5 / 1 |
| GPUMEM_ALLOC_ID / FREE_ID | 0 / 0 | 22 / 26 | 22 / 26 |
| Bind / unbind range operations | 0 / 0 | 3 / 2 | 3 / 2 |

U uses both allocation APIs. Free counts by API alone cannot establish leaks. Stock's two failed GETPROPERTY calls returned EINVAL for 0x26 (GAMING_BIN in Mesa's KGSL header). The workload completed. No failed KGSL call appeared in either U trace.

## Implications for the patches

**0025 and power.** The Vulkan HAL calls `gsl_set_constraint` at 0x15e698. In libgsl, `ioctl_kgsl_setconstraint` at 0x2165e0 maps types 0 and 1 to property 0x12 with a 24-byte constraint. The separate power-control path at 0x21d6d0 uses property 0x0e. Stock requested the context capability bit 0x800, then sent type 0. U power sent type 1 with level 1 successfully. A context bit alone does not establish a boost. This test cannot determine sustained clocks or game-specific policy. Stock also requested Vulkan type 5 and user-generated timestamps. Copying that flag requires compatible timestamp handling.

**0005 and optional 0012.** The HAL has virtual allocation and bind call sites at 0x15d720 and 0x15e290. GSL's bind-sync path at 0x21ae10 includes GPU auxiliary command 0xc0300957. Neither it nor range bind 0xc0200956 appeared on stock. Matching submitted address ranges against allocation info found the first stock entry in ordinary object 3 and the other 12 in ordinary object 22. Both U runs placed 12 entries in virtual object 10 and five in virtual object 20. Both targets carried VBO and VBO_NO_MAP_ZERO and were unbound. The first U bind was a separate target freed before rendering. IDs are local to each run. This covers top-level entries only. Stock used GPUOBJ_FREE and never exercised the FREE_ID path implicated in 0005. Keep the workaround and leave storage reuse experimental pending a long command-pool retirement test.

**57 and 65.** The HAL calls synchronized submission at 0x15cc80 and timeline submission at 0x15cdb4. GSL's GPU command implementation at 0x216ed0 emits 0xc040094a. Stock used CTX_SWITCH and U used SUBMIT_IB_LIST per Mesa's header. Equal CPU timestamp wait counts cannot establish GPU packet ordering or justify replacing WAIT_FOR_IDLE with WAIT_FOR_ME. That comparison needs command-stream captures of real subpass and resolve transitions.
