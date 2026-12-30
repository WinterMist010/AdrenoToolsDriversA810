#!/usr/bin/env python3
"""Select the V4U power request by default in the explicit base power build."""
from pathlib import Path

target = Path("src/freedreno/vulkan/tu_knl_kgsl.cc")
text = target.read_text()
off = 'debug_get_bool_option("TU_KGSL_MAX_POWER", false)'
on = 'debug_get_bool_option("TU_KGSL_MAX_POWER", true)'
if text.count(off) + text.count(on) != 1:
    raise SystemExit("Expected exactly one KGSL power option from base patch 0025")
if off in text:
    target.write_text(text.replace(off, on))
print("KGSL PWR_MAX default enabled (TU_KGSL_MAX_POWER=false disables)")
