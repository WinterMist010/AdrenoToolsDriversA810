#!/usr/bin/env python3
# From: Vauzi-17 (methodology), extended
"""Emit per-stage SP hysteresis properties, including literal zero.

The inspected A810 context preamble clears all six registers. Preserve
the existing 54/55 defaults on other A8xx devices."""
import re
import sys

NAME = "56-a8xx-sp-hysteresis-tune.py"
DEV_INFO = "src/freedreno/common/freedreno_dev_info.h"
CMD_BUF = "src/freedreno/vulkan/tu_cmd_buffer.cc"
DEVICES = "src/freedreno/common/freedreno_devices.py"

MARKER = "hp.sp_ps_hysteresis"

DEV_INFO_OLD = "      uint32_t vsc_unknown_0d08;\n"
DEV_INFO_FIELDS = (
    "\n"
    "      /* Shader Processor hysteresis thresholds. zero clears the threshold. */\n"
    "      uint32_t sp_ps_hysteresis;\n"
    "      uint32_t sp_vs_hysteresis;\n"
    "      uint32_t sp_cs_hysteresis;\n"
    "      uint32_t sp_hs_hysteresis;\n"
    "      uint32_t sp_ds_hysteresis;\n"
    "      uint32_t sp_gs_hysteresis;\n"
)
DEV_INFO_NEW = DEV_INFO_OLD + DEV_INFO_FIELDS
# The new-a810 fork predates the vsc_unknown_0d08 prop; anchor after the last
# existing props field instead of failing.
DEV_INFO_FALLBACK = "      uint32_t max_storage_buffer_range_bytes;\n"

BLOCK_RE = re.compile(
    r"   if \(CHIP >= A8XX\) \{\n"
    r"      tu_cs_emit_regs\(cs, SP_ALPHA_TEST_CNTL\(CHIP\)\);\n"
    r"(?:      tu_cs_emit_regs\(cs, SP_(?:PS|VS|CS|HS|DS|GS)_HYSTERESIS\(CHIP[^\n]*\n)+"
    r"   \}\n"
)

CANON = (
    "   if (CHIP >= A8XX) {\n"
    "      const auto &hp = phys_dev->info->props;\n"
    "      tu_cs_emit_regs(cs, SP_ALPHA_TEST_CNTL(CHIP));\n"
    "      tu_cs_emit_regs(cs, SP_PS_HYSTERESIS(CHIP, .dword = hp.sp_ps_hysteresis));\n"
    "      tu_cs_emit_regs(cs, SP_VS_HYSTERESIS(CHIP, .dword = hp.sp_vs_hysteresis));\n"
    "      tu_cs_emit_regs(cs, SP_CS_HYSTERESIS(CHIP, .dword = hp.sp_cs_hysteresis));\n"
    "      tu_cs_emit_regs(cs, SP_HS_HYSTERESIS(CHIP, .dword = hp.sp_hs_hysteresis));\n"
    "      tu_cs_emit_regs(cs, SP_DS_HYSTERESIS(CHIP, .dword = hp.sp_ds_hysteresis));\n"
    "      tu_cs_emit_regs(cs, SP_GS_HYSTERESIS(CHIP, .dword = hp.sp_gs_hysteresis));\n"
    "   }\n"
)

STAGES = ("ps", "vs", "cs", "hs", "ds", "gs")


def warn(msg):
    print(f"{NAME}: WARNING {msg}; skipped")
    return 0


def main():
    try:
        dev_info = open(DEV_INFO, "r", encoding="utf-8").read()
        cmd_buf = open(CMD_BUF, "r", encoding="utf-8").read()
        devices = open(DEVICES, "r", encoding="utf-8").read()
    except OSError as e:
        return warn(f"cannot read source files: {e}")

    if MARKER in cmd_buf:
        print(f"{NAME}: already applied ({MARKER} present)")
        return 0

    # 1. GPU props
    if "uint32_t sp_ps_hysteresis;" not in dev_info:
        if dev_info.count(DEV_INFO_OLD) == 1:
            dev_info = dev_info.replace(DEV_INFO_OLD, DEV_INFO_NEW, 1)
        elif dev_info.count(DEV_INFO_FALLBACK) == 1:
            dev_info = dev_info.replace(
                DEV_INFO_FALLBACK, DEV_INFO_FALLBACK + DEV_INFO_FIELDS, 1)
        else:
            return warn(f"dev_info anchor matched {dev_info.count(DEV_INFO_OLD)}x "
                        f"and fallback {dev_info.count(DEV_INFO_FALLBACK)}x (want 1)")

    # 2. Emit from props (works with or without 55-a8xx-sp-hysteresis-gs-hs-ds.py)
    matches = BLOCK_RE.findall(cmd_buf)
    if len(matches) < 1:
        return warn("A8XX SP hysteresis init block not found in tu_cmd_buffer.cc")
    cmd_buf = BLOCK_RE.sub(CANON, cmd_buf, count=1)

    # 3. Put defaults in the table so zero is also a valid runtime override.
    for group, indent in (("a8xx_base", "        "), ("a8xx_810", "    ")):
        anchor = f"{group} = GPUProps(\n"
        if devices.count(anchor) != 1:
            return warn(f"expected one {group} GPUProps block")
        fields = ""
        for stage in STAGES:
            value = 0xc00 if stage == "ps" else 0x400
            if group == "a8xx_810":
                value = 0
            fields += f"{indent}sp_{stage}_hysteresis = {value:#x},\n"
        devices = devices.replace(anchor, anchor + fields)

    try:
        open(DEV_INFO, "w", encoding="utf-8", newline="\n").write(dev_info)
        open(CMD_BUF, "w", encoding="utf-8", newline="\n").write(cmd_buf)
        open(DEVICES, "w", encoding="utf-8", newline="\n").write(devices)
    except OSError as e:
        print(f"{NAME}: ERROR cannot write source files: {e}", file=sys.stderr)
        return 1

    print(f"{NAME}: applied (per-GPU SP hysteresis props, A810/812 all zero)")
    return 0


if __name__ == "__main__":
    sys.exit(main())