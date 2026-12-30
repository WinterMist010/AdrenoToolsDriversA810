#!/usr/bin/env python3
"""Compile host fixtures around selected real Turnip/IR3 routines.

Usage: check-backports.py /path/to/patched/mesa-upstream
"""

from __future__ import annotations

import argparse
import subprocess
import tempfile
from pathlib import Path


def extract_function(path: Path, marker: str) -> str:
    source = path.read_text(encoding="utf-8")
    marker_at = source.find(marker)
    if marker_at < 0:
        raise RuntimeError(f"missing extraction marker {marker!r} in {path}")

    start = source.rfind("\n", 0, marker_at) + 1
    brace_at = source.find("{", marker_at)
    if brace_at < 0:
        raise RuntimeError(f"missing function body after {marker!r} in {path}")

    depth = 0
    state = "code"
    i = brace_at
    while i < len(source):
        char = source[i]
        nxt = source[i + 1] if i + 1 < len(source) else ""
        if state == "code":
            if char == '"':
                state = "string"
            elif char == "'":
                state = "char"
            elif char == "/" and nxt == "*":
                state = "block_comment"
                i += 1
            elif char == "/" and nxt == "/":
                state = "line_comment"
                i += 1
            elif char == "{":
                depth += 1
            elif char == "}":
                depth -= 1
                if depth == 0:
                    return source[start : i + 1]
        elif state == "string":
            if char == "\\":
                i += 1
            elif char == '"':
                state = "code"
        elif state == "char":
            if char == "\\":
                i += 1
            elif char == "'":
                state = "code"
        elif state == "line_comment":
            if char == "\n":
                state = "code"
        elif state == "block_comment":
            if char == "*" and nxt == "/":
                state = "code"
                i += 1
        i += 1
    raise RuntimeError(f"unbalanced function body after {marker!r} in {path}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("mesa_root", type=Path)
    args = parser.parse_args()
    root = args.mesa_root.resolve()

    functions = [
        (
            "static void\n",
            root / "src/freedreno/vulkan/tu_cmd_buffer.cc",
            "tu6_emit_driver_params_ubo(struct tu_cs *cs,",
        ),
        (
            "static void\n",
            root / "src/freedreno/vulkan/tu_cmd_buffer.cc",
            "tu6_emit_driver_params_consts(struct tu_cs *cs,",
        ),
        (
            "template <chip CHIP>\nstatic void\n",
            root / "src/freedreno/vulkan/tu_cmd_buffer.cc",
            "tu6_emit_vs_params(struct tu_cmd_buffer *cmd,",
        ),
        (
            "static void\n",
            root / "src/freedreno/vulkan/tu_pass.cc",
            "tu_render_pass_mark_input_attachments_written(struct tu_render_pass *pass)",
        ),
        (
            "static bool\n",
            root / "src/freedreno/ir3/ir3_nir_analyze_ubo_ranges.c",
            "get_ubo_load_range(nir_shader *nir, nir_intrinsic_instr *instr,",
        ),
    ]

    extracted = []
    for prefix, path, marker in functions:
        extracted.append(prefix + extract_function(path, marker))

    with tempfile.TemporaryDirectory(prefix="check-backports-") as temp:
        temp_dir = Path(temp)
        header = temp_dir / "extracted_backports.h"
        header.write_text("\n\n".join(extracted) + "\n", encoding="utf-8")
        binary = temp_dir / "check-backports"
        script_dir = Path(__file__).resolve().parent
        subprocess.run(
            [
                "g++",
                "-std=c++20",
                "-Wall",
                "-Werror",
                "-Wno-sign-compare",
                "-Wno-unused-parameter",
                "-I",
                str(temp_dir),
                str(script_dir / "check-backports.cpp"),
                "-o",
                str(binary),
            ],
            check=True,
        )
        subprocess.run([str(binary)], check=True)
    print("check-backports: extracted VS params, attachment history, and UBO range checks passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
