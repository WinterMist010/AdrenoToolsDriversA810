#!/usr/bin/env python3
# From: Vauzi-17
"""ir3: prefer instructions with a lower live-register effect under pressure.

For equally ready instructions, prefer a smaller immediate live-register
increase before using nearest-use distance. This local heuristic can also
extend lifetimes and reduce occupancy. See the host sweep in tests/a810.
Patch 91 samples the switch once and includes it in the shader cache key.

Env TU_IR3_SCHED_LOWER_LIVE (default true):
  true   prefer lower live_effect during pressure increase
  false  rank purely by nearest_use (upstream behaviour)

Runs from the Mesa source root. Idempotent; warns and skips on anchor drift.
"""
import sys

NAME = "60-ir3-sched-prefer-lower-live.py"
MARKER = "IR3_DBG_NO_LOWER_LIVE"
TARGET = "src/freedreno/ir3/ir3_sched.c"

OLD_DECL = (
    "   unsigned chosen_distance = 0;\n"
    "\n"
    "   /* Pick the max delay of the remaining ready set. */\n"
)
NEW_DECL = (
    "   unsigned chosen_distance = 0;\n"
    "   const bool prefer_lower_live = !(ir3_shader_debug & IR3_DBG_NO_LOWER_LIVE);\n"
    "   int chosen_live = 0;\n"
    "\n"
    "   /* Pick the max delay of the remaining ready set. */\n"
)

OLD_PICK = (
    "      unsigned distance = nearest_use(n->instr);\n"
    "\n"
    "      if (!chosen || rank > chosen_rank ||\n"
    "          (rank == chosen_rank && distance < chosen_distance)) {\n"
    "         chosen = n;\n"
    "         chosen_distance = distance;\n"
    "         chosen_rank = rank;\n"
    "      }\n"
)
NEW_PICK = (
    "      unsigned distance = nearest_use(n->instr);\n"
    "      int live = prefer_lower_live ? live_effect(n->instr) : 0;\n"
    "      if (!chosen || rank > chosen_rank ||\n"
    "          (rank == chosen_rank && (live < chosen_live ||\n"
    "           (live == chosen_live && distance < chosen_distance)))) {\n"
    "         chosen = n;\n"
    "         chosen_distance = distance;\n"
    "         chosen_rank = rank;\n"
    "         chosen_live = live;\n"
    "      }\n"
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

    for old, what in ((OLD_DECL, "chosen_distance decl"),
                      (OLD_PICK, "choose_instr_inc pick loop")):
        found = content.count(old)
        if found != 1:
            print(f"{NAME}: WARNING {what} anchor matched {found}x (want 1) in {TARGET}; skipped")
            return 0

    content = content.replace(OLD_DECL, NEW_DECL, 1)
    content = content.replace(OLD_PICK, NEW_PICK, 1)

    try:
        with open(TARGET, "w", encoding="utf-8", newline="\n") as f:
            f.write(content)
    except OSError as e:
        print(f"{NAME}: ERROR cannot write {TARGET}: {e}", file=sys.stderr)
        return 1

    print(f"{NAME}: applied (TU_IR3_SCHED_LOWER_LIVE)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
