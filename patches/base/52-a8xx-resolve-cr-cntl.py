#!/usr/bin/env python3
# From: Vauzi-17
"""Keep the trace-derived A8XX RB_RESOLVE_CR_CNTL=1 workaround provisionally.

The inspected A810 HAL defaults the controlling bit to zero. App profiles
can change it. The device profile library did not establish the active value."""
import sys

NAME = "52-a8xx-resolve-cr-cntl.py"
MARKER = "REG_A8XX_RB_RESOLVE_CR_CNTL"
DEVICES = "src/freedreno/common/freedreno_devices.py"

OLD_CHUNK = (
    "        [A6XXRegs.REG_A7XX_RB_LRZ_CNTL2,      0x00000000],\n"
    "        [A6XXRegs.REG_A8XX_RB_RESOLVE_CNTL_5, 0x00000001],\n"
)

NEW_CHUNK = (
    "        [A6XXRegs.REG_A7XX_RB_LRZ_CNTL2,      0x00000000],\n"
    "        [A6XXRegs.REG_A8XX_RB_RESOLVE_CR_CNTL, 0x00000001],\n"
    "        [A6XXRegs.REG_A8XX_RB_RESOLVE_CNTL_5, 0x00000001],\n"
)


def main():
    try:
        content = open(DEVICES, "r", encoding="utf-8").read()
    except OSError as e:
        print(f"{NAME}: WARNING cannot read {DEVICES}: {e}; skipped")
        return 0

    if MARKER in content:
        print(f"{NAME}: already applied ({MARKER} present)")
        return 0

    if OLD_CHUNK not in content:
        print(f"{NAME}: ERROR target anchor not found in {DEVICES}", file=sys.stderr)
        return 1

    new_content = content.replace(OLD_CHUNK, NEW_CHUNK, 1)
    try:
        open(DEVICES, "w", encoding="utf-8").write(new_content)
    except OSError as e:
        print(f"{NAME}: ERROR cannot write {DEVICES}: {e}", file=sys.stderr)
        return 1

    print(f"{NAME}: applied successfully (added {MARKER}=1 to a8xx_base_raw_magic_regs)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
