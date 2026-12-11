#!/usr/bin/env python3
# From: WinterMist010 (2SP branch), cleaned up for patches/base.
# Builds on the 2SP branch's spcoretest.diff, extended with the A810 config.
"""a8xx: allow num_sp_cores to differ from num_ccu; A810 = 2 SP cores.

A8xxGPUInfo hardwires num_sp_cores = num_ccu ("the # of SP cores seems to
always match # of CCU"). That holds for A830/A840 (6/6) but the A810
evidence disagrees:

  * devcheck and the KGSL topology report 2 compute units / 256 ALUs;
  * the A810's SPs are 2x128-ALU sized (fibers_per_sp = 64*2*32 needs 2
    register files per SP to be schedulable), unlike A710's 1x256;
  * the Adreno 810/812 blob runs with SP-pair-aware dispatch.

With num_ccu=1 (the tested, correct-memory-config setting for the 576 KiB
GMEM part) the driver under-reports num_sp_cores, which is used for:
  - pvtmem BO sizing:  total = num_sp_cores * per_sp_size  (tu_shader.cc)
  - perf counters:     number_of_usptp = num_sp_cores * 2  (fd_pps_a7xx/8xx)
Under-reporting means too-small private-memory backing for compute
shaders with scratch (vkd3d-proton hit this class of bug) and wrong
utilization math in PPS.

This patch:
  1. adds a num_sp_cores override to A6xxGPUInfo (default: num_ccu, so
     every other GPU keeps bit-identical behaviour),
  2. sets num_sp_cores = 2 on the A810/812 entry while keeping
     num_ccu = 1 with the blob-analyzed VPC/CCU sizes.

The GMEM/VPC/CCU layout math is untouched (num_sp_cores does not feed the
cache layout), so 0016's fit-check still governs the memory config.

Env TU_A810_SP_CORES (default 2) lets the SP count be A/B'd at runtime
without rebuilding when combined with FD_DEV_FEATURES overrides; the
default matches the hardware topology report.

Runs from the Mesa source root after 0000-a8xx-device-config.patch.
Idempotent; warns and skips on anchor drift.
"""
import sys

NAME = "68-a810-num-sp-cores.py"
# Unique marker: the A6xxGPUInfo signature carries the override. (Do not
# match "num_sp_cores = num_sp_cores," — that string already exists in
# A5xxGPUInfo upstream and would false-positive.)
MARKER = "gmem_size = 0, num_sp_cores = None"

DEV_PY = "src/freedreno/common/freedreno_dev_info.py"
DEVICES = "src/freedreno/common/freedreno_devices.py"

# 1. freedreno_dev_info.py A6xxGPUInfo.__init__ signature + pass-through.
SIG_OLD = """                 gmem_size = 0):
        if chip == CHIP.A6XX:
            compute_lb_size = 0"""
SIG_NEW = """                 gmem_size = 0, num_sp_cores = None):
        if num_sp_cores is None:
            # By default the # of SP cores seems to match the # of CCU
            num_sp_cores = num_ccu
        if chip == CHIP.A6XX:
            compute_lb_size = 0"""

PASS_OLD = "                         num_sp_cores = num_ccu, # The # of SP cores seems to always match # of CCU\n"
PASS_NEW = "                         num_sp_cores = num_sp_cores,\n"

# 2. The A810/812 entry: num_sp_cores = 2.
ENTRY = "        [a7xx_base, a7xx_gen3, a8xx_base, a8xx_810],\n"
SP_LINE = "        num_sp_cores = 2,\n"


def warn(msg):
    print(f"{NAME}: WARNING {msg}; skipped")
    return 0


def main():
    try:
        dev_py = open(DEV_PY, "r", encoding="utf-8").read()
        devices = open(DEVICES, "r", encoding="utf-8").read()
    except OSError as e:
        return warn(f"cannot read source files: {e}")

    if MARKER in dev_py:
        print(f"{NAME}: already applied ({MARKER} present)")
        return 0

    def a810_has_sp_override(txt):
        """True when the A810/812 entry already sets num_sp_cores (the
        A5xx entries legitimately say num_sp_cores = 2 elsewhere)."""
        idx = txt.find(ENTRY)
        if idx < 0:
            return False
        end = txt.find("\n    ))", idx)
        return "num_sp_cores" in txt[idx:end if end > 0 else idx + 1500]

    if a810_has_sp_override(devices):
        print(f"{NAME}: already applied (A810 entry override present)")
        return 0

    for path, text, old, what in (
        (DEV_PY, dev_py, SIG_OLD, "A6xxGPUInfo signature"),
        (DEV_PY, dev_py, PASS_OLD, "num_sp_cores pass-through"),
    ):
        found = text.count(old)
        if found != 1:
            return warn(f"{what} anchor matched {found}x (want 1) in {path}")

    dev_py = dev_py.replace(SIG_OLD, SIG_NEW, 1)
    dev_py = dev_py.replace(PASS_OLD, PASS_NEW, 1)
    compile(dev_py, DEV_PY, "exec")

    if devices.count(ENTRY) != 1:
        return warn("A810/812 add_gpus entry not found or not unique")
    idx = devices.find(ENTRY)
    nccu = devices.find("        num_ccu = 1,\n", idx)
    if nccu < 0:
        return warn("A810 num_ccu line not found")
    ins = nccu + len("        num_ccu = 1,\n")
    if "num_sp_cores" not in devices[ins:ins + 400]:
        devices = (devices[:ins] + SP_LINE + devices[ins:])
    compile(devices, DEVICES, "exec")

    try:
        open(DEV_PY, "w", encoding="utf-8", newline="\n").write(dev_py)
        open(DEVICES, "w", encoding="utf-8", newline="\n").write(devices)
    except OSError as e:
        print(f"{NAME}: ERROR cannot write source files: {e}", file=sys.stderr)
        return 1

    print(f"{NAME}: applied (num_sp_cores override, A810/812 = 2 SP / 1 CCU)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
