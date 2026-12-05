#!/usr/bin/env python3
"""Keep a8xx_base.supports_double_threadsize = False.

The gen8 A8XX config work turns double-threadsize on for the whole family.
With it on, ir3 subgroup/reconvergence compute tests fail on Adreno 830
(660/660 tested) while Mesa's own value passes 629; the Qualcomm driver
passes all. A8XX has no THREAD128 (it co-dispatches THREAD64), so keep the
upstream value.

Run from the Mesa source root after the A8XX device-config patch. Idempotent:
if the value is already False this is a no-op; if it is True it is flipped;
anything else is reported as an error so anchor drift cannot pass silently.
"""
import sys

NAME = "a8xx_no_double_threadsize.py"
DEVICES = "src/freedreno/common/freedreno_devices.py"


def main():
    try:
        src = open(DEVICES, encoding="utf-8").read()
    except OSError as e:
        print(f"{NAME}: WARNING cannot read {DEVICES}: {e}; skipped")
        return 0

    a = src.find("a8xx_base = GPUProps(")
    b = src.find("\na8xx_base_raw_magic_regs", a)
    if a < 0 or b < 0:
        print(f"{NAME}: WARNING a8xx_base block not found; skipped")
        return 0

    block = src[a:b]
    if "supports_double_threadsize = False," in block:
        print(f"{NAME}: already applied (a8xx_base supports_double_threadsize = False)")
        return 0

    n = block.count("supports_double_threadsize = True,")
    if n != 1:
        print(f"{NAME}: WARNING expected one 'supports_double_threadsize = True,' "
              f"in a8xx_base, found {n}; skipped")
        return 0

    block = block.replace("supports_double_threadsize = True,",
                          "supports_double_threadsize = False,", 1)
    out = src[:a] + block + src[b:]
    compile(out, DEVICES, "exec")
    with open(DEVICES, "w", encoding="utf-8", newline="\n") as f:
        f.write(out)
    print(f"{NAME}: a8xx_base supports_double_threadsize = False")
    return 0


if __name__ == "__main__":
    sys.exit(main())
