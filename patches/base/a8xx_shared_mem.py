#!/usr/bin/env python3
"""Apply whitebelyash's 64 KiB shared-memory change (dcbb41b2) to A8XX only."""
import ast
from pathlib import Path

path = Path("src/freedreno/common/freedreno_devices.py")
source = path.read_text()
lines = source.splitlines(keepends=True)
entries = 0
changed = 0
for node in ast.walk(ast.parse(source)):
    if not (isinstance(node, ast.Call) and isinstance(node.func, ast.Name)
            and node.func.id == "A6xxGPUInfo" and node.args
            and ast.unparse(node.args[0]) == "CHIP.A8XX"):
        continue
    entries += 1
    fields = [kw.value for kw in node.keywords if kw.arg == "cs_shared_mem_size"]
    if len(fields) != 1 or ast.unparse(fields[0]) not in ("32 * 1024", "64 * 1024"):
        raise SystemExit(f"Unexpected A8XX shared memory at line {node.lineno}")
    value = fields[0]
    if value.left.value == 32:
        index = value.lineno - 1
        line = lines[index]
        lines[index] = line[:value.col_offset] + "64" + line[value.left.end_col_offset:]
        changed += 1

if not entries:
    raise SystemExit("No A8XX devices found")
if changed:
    updated = "".join(lines)
    compile(updated, str(path), "exec")
    path.write_text(updated)
print(f"a8xx_shared_mem.py: updated {changed} of {entries} A8XX entries")
