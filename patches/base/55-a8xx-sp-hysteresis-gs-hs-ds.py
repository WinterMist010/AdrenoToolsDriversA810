#!/usr/bin/env python3
# From: Vauzi-17 (methodology), extended
"""Extend patch 54 to HS/DS/GS before patch 56 selects device values."""
import sys

NAME = "55-a8xx-sp-hysteresis-gs-hs-ds.py"
TARGET = "src/freedreno/vulkan/tu_cmd_buffer.cc"
MARKER = "SP_GS_HYSTERESIS(CHIP"

OLD = (
    "      tu_cs_emit_regs(cs, SP_CS_HYSTERESIS(CHIP, .dword = 0x00000400));\n"
    "   }\n"
)

NEW = (
    "      tu_cs_emit_regs(cs, SP_CS_HYSTERESIS(CHIP, .dword = 0x00000400));\n"
    "      tu_cs_emit_regs(cs, SP_HS_HYSTERESIS(CHIP, .dword = 0x00000400));\n"
    "      tu_cs_emit_regs(cs, SP_DS_HYSTERESIS(CHIP, .dword = 0x00000400));\n"
    "      tu_cs_emit_regs(cs, SP_GS_HYSTERESIS(CHIP, .dword = 0x00000400));\n"
    "   }\n"
)


def main():
    try:
        content = open(TARGET, "r", encoding="utf-8").read()
    except OSError as e:
        print(f"{NAME}: WARNING cannot read {TARGET}: {e}; skipped")
        return 0

    if MARKER in content:
        print(f"{NAME}: already applied ({MARKER} present)")
        return 0

    found = content.count(OLD)
    if found != 1:
        print(f"{NAME}: WARNING anchor matched {found}x (want 1) in {TARGET}; skipped")
        return 0

    try:
        with open(TARGET, "w", encoding="utf-8", newline="\n") as f:
            f.write(content.replace(OLD, NEW, 1))
    except OSError as e:
        print(f"{NAME}: ERROR cannot write {TARGET}: {e}", file=sys.stderr)
        return 1

    print(f"{NAME}: applied (SP_HS/DS/GS_HYSTERESIS = 0x00000400)")
    return 0


if __name__ == "__main__":
    sys.exit(main())