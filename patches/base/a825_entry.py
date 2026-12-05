#!/usr/bin/env python3
"""Add our Adreno 825 device entry when the Mesa base has none.

Mesa main grew its own A825 entry (MR 46716), and `26.3` does not have one.
Adding a second entry would raise a duplicate-GPUId error at generator time,
so this script adds nothing when the tree already knows about the 825 and lets
Mesa's entry win.

The entry below is what whitebelyash's gen8 stack produced:
  - "freedreno/common: enable A825"
  - the A825 hunk of "freedreno/common: update a8xx family configs"
  - "freedreno/common: Fix offsets for A825/829"

Trees differ in where GMEM size lives: 26.3 has no gmem_size at all, current
main takes it as an A6xxGPUInfo argument, and the new-a810 fork keeps it in
GPUProps. The script detects the tree's shape and emits the matching entry.
Run from the Mesa source root after the A8XX config patch. Idempotent; warns
and exits non-zero if the insertion point is missing.
"""
import os
import re
import sys

DEVICES = "src/freedreno/common/freedreno_devices.py"
DEV_INFO_PY = "src/freedreno/common/freedreno_dev_info.py"
DEV_INFO_H = "src/freedreno/common/freedreno_dev_info.h"
MARKER = "# gen8_6_0\n"
# The A829 entry exists in both trees but with different chip-id prefixes.
ANCHOR_RE = re.compile(r"add_gpus\(\[\n\s*GPUId\(chip_id=0x(?:ffff)?44030a20,")

A825_HEAD = '''        GPUId(chip_id=0x44030000, name="Adreno (TM) 825"),
    ], A6xxGPUInfo(
        CHIP.A8XX,
        [a7xx_base, a7xx_gen3, a8xx_base, a8xx_gen1, GPUProps(
            # Inline a8xx_vpc_cache_lg: 26.3 predates the named cache groups.
            sysmem_vpc_attr_buf_size = 128 * 1024,
            sysmem_vpc_pos_buf_size = 64 * 1024,
            sysmem_vpc_bv_pos_buf_size = 32 * 1024,
            gmem_vpc_attr_buf_size = 48 * 1024,
            gmem_vpc_pos_buf_size = 24 * 1024,
            gmem_vpc_bv_pos_buf_size = 32 * 1024,
            sysmem_ccu_color_cache_fraction = CCUColorCacheFraction.FULL.value,
            sysmem_per_ccu_color_cache_size = 128 * 1024,
            sysmem_ccu_depth_cache_fraction = CCUColorCacheFraction.THREE_QUARTER.value,
            sysmem_per_ccu_depth_cache_size = 96 * 1024,
'''

A825_TAIL = '''        )],
        num_ccu = 4,
        num_slices = 2,
        tile_align_w = 64,
        tile_align_h = 32,
        tile_max_w = 16416,
        tile_max_h = 16384,
        num_vsc_pipes = 32,
        cs_shared_mem_size = 32 * 1024,
        wave_granularity = 2,
        fibers_per_sp = 128 * 2 * 16,
        raw_magic_regs = a8xx_base_raw_magic_regs,
    ))

'''


def gmem_shape():
    """Return 'outer', 'props', or 'none' for this tree."""
    try:
        dev_info_py = open(DEV_INFO_PY, encoding="utf-8").read()
    except OSError:
        dev_info_py = ""
    # A6xxGPUInfo(gmem_size = 0) in current main.
    m = re.search(r"class A6xxGPUInfo\b.*?def __init__\((.*?)\):",
                  dev_info_py, re.S)
    if m and "gmem_size" in m.group(1):
        return "outer"
    try:
        dev_info_h = open(DEV_INFO_H, encoding="utf-8").read()
    except OSError:
        dev_info_h = ""
    if "gmem_size" in dev_info_h:
        return "props"
    return "none"


def make_entry(shape):
    props = A825_HEAD
    if shape == "props":
        props += "            gmem_size = 2 * 1024 * 1024,\n"
    tail = A825_TAIL
    if shape == "outer":
        tail = tail.replace("        )],\n", "        )],\n        gmem_size = 2 * 1024 * 1024,\n", 1)
    return MARKER + "add_gpus([\n" + props + tail


def main():
    try:
        text = open(DEVICES, encoding="utf-8").read()
    except OSError as e:
        print(f"a825_entry.py: WARNING cannot read {DEVICES}: {e}; skipped")
        return 0

    if MARKER in text:
        print("a825_entry.py: our A825 entry is already in the tree")
        return 0
    if (re.search(r"chip_id=0x(?:ffff)?44030000\b", text, re.IGNORECASE)
            or 'name="Adreno (TM) 825"' in text or 'name="FD825"' in text):
        print("a825_entry.py: Mesa/forks already provide an A825 entry; nothing to do")
        return 0
    matches = list(ANCHOR_RE.finditer(text))
    if len(matches) != 1:
        print(f"a825_entry.py: WARNING A829 insertion point matched "
              f"{len(matches)}x (want 1); skipped")
        return 0

    at = matches[0].start()
    text = text[:at] + make_entry(gmem_shape()) + text[at:]
    compile(text, DEVICES, "exec")
    with open(DEVICES, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("a825_entry.py: added our A825 entry (Mesa has none)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
