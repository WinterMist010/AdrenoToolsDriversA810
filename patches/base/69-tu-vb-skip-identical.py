#!/usr/bin/env python3
# From: WinterMist010 (A81X perf work), building on 59/64/66.
"""tu: skip re-emitting the vertex-buffer draw state when nothing changed.

59/64/66 deduplicated the dynamic draw states, the pipeline program groups
and the descriptor-set state. The remaining bind path that always
re-records is tu_CmdBindVertexBuffers2: every call allocates a fresh
4-dwords-per-binding sub_cs draw state and re-records all
max_vbs_bound VFD_VERTEX_BUFFER_BASE/SIZE pairs, even when the same
buffers/offsets are bound again (or when only a stride changed, which is
recorded in vk dynamic state and not in this draw state at all).

Emulators hit this constantly: DXVK and the Switch emulators re-bind the
same vertex buffers around pipeline state-block flushes, per-pass
transitions and UI passes, and a re-bind with identical base/size values
re-records 8-32 packets + a CP_SET_DRAW_STATE for the GPU to re-fetch.

The emitted dwords depend only on the {base,size} array, so shadow those
(max_vbs_bound * 12 bytes, MAX_VBS=32 -> 384 B in tu_cmd_state) and skip
the sub-stream alloc + re-record when unchanged. The shadow is
invalidated where the group can change behind the bind path's back:
  * tu_CmdExecuteCommands (dirty = ~0u),
  * command buffer begin (state memset; max_vbs_bound reset to 0).

Note the draw-state *emit* at draw time is already skipped through
TU_CMD_DIRTY_VERTEX_BUFFERS, which this patch simply clears when the
re-record is elided, so both the CPU and CS cost go away.

Gated on TU_VB_SKIP_IDENTICAL (default true) for on-device A/B.

Runs from the Mesa source root. Idempotent; warns and skips on drift.
"""
import sys

NAME = "69-tu-vb-skip-identical.py"
MARKER = "TU_VB_SKIP_IDENTICAL"
CMD_CC = "src/freedreno/vulkan/tu_cmd_buffer.cc"
CMD_H = "src/freedreno/vulkan/tu_cmd_buffer.h"

# tu_cmd_buffer.h: shadow next to the vb array.
H_OLD = (
    "   } vb[MAX_VBS];\n"
    "\n"
    "   uint32_t max_vbs_bound;\n"
)
H_NEW = (
    "   } vb[MAX_VBS];\n"
    "\n"
    "   /* TU_VB_SKIP_IDENTICAL: shadow of the last emitted vertex-buffer\n"
    "    * draw state inputs ({base,size} per binding); valid = false =\n"
    "    * re-record.  Compare against vb[] + max_vbs_bound.\n"
    "    */\n"
    "   struct {\n"
    "      uint64_t base;\n"
    "      uint32_t size;\n"
    "   } vb_shadow[MAX_VBS];\n"
    "   bool vb_shadow_valid;\n"
    "\n"
    "   uint32_t max_vbs_bound;\n"
)

# tu_CmdBindVertexBuffers2: early-out when the array is unchanged.
BIND_OLD = (
    "   cmd->state.vertex_buffers.size = 4 * cmd->state.max_vbs_bound;\n"
    "   cmd->state.vertex_buffers.iova =\n"
    "      tu_cs_draw_state(&cmd->sub_cs, &cs, cmd->state.vertex_buffers.size).iova;\n"
)
BIND_NEW = (
    "   {\n"
    "      /* TU_VB_SKIP_IDENTICAL: the emitted dwords depend only on the\n"
    "       * {base,size} array, so a re-bind with identical values does not\n"
    "       * need a new sub-stream or a re-fetch on the GPU.  Strides are\n"
    "       * dynamic state, not part of this draw state.\n"
    "       */\n"
    "      static int skip_identical = -1;\n"
    "      if (skip_identical < 0)\n"
    "         skip_identical = debug_get_bool_option(\n"
    "            \"TU_VB_SKIP_IDENTICAL\", true);\n"
    "\n"
    "      bool same = skip_identical && cmd->state.vb_shadow_valid &&\n"
    "         cmd->state.max_vbs_bound ==\n"
    "            MAX2(cmd->state.max_vbs_bound, firstBinding + bindingCount);\n"
    "      if (same) {\n"
    "         for (uint32_t i = 0; i < cmd->state.max_vbs_bound; i++) {\n"
    "            if (cmd->state.vb[i].base != cmd->state.vb_shadow[i].base ||\n"
    "                cmd->state.vb[i].size != cmd->state.vb_shadow[i].size) {\n"
    "               same = false;\n"
    "               break;\n"
    "            }\n"
    "         }\n"
    "      }\n"
    "      /* i-th bindings just written by this call still match the shadow\n"
    "       * iff they already held these values; the loop above covers that\n"
    "       * because the writes land in vb[] before the compare.\n"
    "       */\n"
    "      if (same)\n"
    "         return;\n"
    "   }\n"
    "\n"
    "   cmd->state.vertex_buffers.size = 4 * cmd->state.max_vbs_bound;\n"
    "   cmd->state.vertex_buffers.iova =\n"
    "      tu_cs_draw_state(&cmd->sub_cs, &cs, cmd->state.vertex_buffers.size).iova;\n"
)

# Record the shadow where the recorded state is finished.
RECORD_OLD = (
    "   for (uint32_t i = 0; i < cmd->state.max_vbs_bound; i++) {\n"
    "      tu_cs_emit_regs(&cs,\n"
    "                      A6XX_VFD_VERTEX_BUFFER_BASE(i, .qword = cmd->state.vb[i].base),\n"
    "                      A6XX_VFD_VERTEX_BUFFER_SIZE(i, cmd->state.vb[i].size));\n"
    "   }\n"
    "\n"
    "   cmd->state.dirty |= TU_CMD_DIRTY_VERTEX_BUFFERS;\n"
)
RECORD_NEW = (
    "   for (uint32_t i = 0; i < cmd->state.max_vbs_bound; i++) {\n"
    "      tu_cs_emit_regs(&cs,\n"
    "                      A6XX_VFD_VERTEX_BUFFER_BASE(i, .qword = cmd->state.vb[i].base),\n"
    "                      A6XX_VFD_VERTEX_BUFFER_SIZE(i, cmd->state.vb[i].size));\n"
    "   }\n"
    "\n"
    "   /* TU_VB_SKIP_IDENTICAL: remember what we recorded. */\n"
    "   cmd->state.vb_shadow_valid = true;\n"
    "   memcpy(cmd->state.vb_shadow, cmd->state.vb,\n"
    "          sizeof(cmd->state.vb));\n"
    "\n"
    "   cmd->state.dirty |= TU_CMD_DIRTY_VERTEX_BUFFERS;\n"
)

# Secondaries and cmd-buffer begin: forget the shadow.
EXEC_OLD = "   cmd->state.dirty = ~0u; /* TODO: set dirty only what needs to be */\n"
EXEC_NEW = (
    "   /* TU_VB_SKIP_IDENTICAL */\n"
    "   cmd->state.vb_shadow_valid = false;\n"
    "\n"
    "   cmd->state.dirty = ~0u; /* TODO: set dirty only what needs to be */\n"
)

BEGIN_OLD = "   cmd_buffer->state.max_vbs_bound = 0;\n"
BEGIN_NEW = (
    "   cmd_buffer->state.max_vbs_bound = 0;\n"
    "   /* TU_VB_SKIP_IDENTICAL: state was memset above. */\n"
    "   cmd_buffer->state.vb_shadow_valid = false;\n"
)

INC_OLD = '#include "tu_trace_bin_layout.h"\n'
INC_NEW = (
    '#include "tu_trace_bin_layout.h"\n'
    '\n'
    '#include "util/u_debug.h"\n'
)


def warn(msg):
    print(f"{NAME}: WARNING {msg}; skipped")
    return 0


def main():
    try:
        cc = open(CMD_CC, "r", encoding="utf-8").read()
        h = open(CMD_H, "r", encoding="utf-8").read()
    except OSError as e:
        return warn(f"cannot read source files: {e}")

    if MARKER in cc or MARKER in h:
        print(f"{NAME}: already applied")
        return 0

    for path, text, old, what in (
        (CMD_H, h, H_OLD, "vb array member"),
        (CMD_CC, cc, BIND_OLD, "BindVertexBuffers2 alloc"),
        (CMD_CC, cc, RECORD_OLD, "VB draw-state record"),
        (CMD_CC, cc, EXEC_OLD, "ExecuteCommands dirty line"),
        (CMD_CC, cc, BEGIN_OLD, "cmd begin max_vbs_bound"),
    ):
        found = text.count(old)
        if found != 1:
            return warn(f"{what} anchor matched {found}x (want 1) in {path}")

    if '#include "util/u_debug.h"' not in cc:
        if cc.count(INC_OLD) != 1:
            return warn("include anchor not found")
        cc = cc.replace(INC_OLD, INC_NEW, 1)

    h = h.replace(H_OLD, H_NEW, 1)
    cc = cc.replace(BIND_OLD, BIND_NEW, 1)
    cc = cc.replace(RECORD_OLD, RECORD_NEW, 1)
    cc = cc.replace(EXEC_OLD, EXEC_NEW, 1)
    cc = cc.replace(BEGIN_OLD, BEGIN_NEW, 1)

    if MARKER not in h or cc.count(MARKER) < 5:
        return warn("replacement did not take; skipped")

    try:
        open(CMD_CC, "w", encoding="utf-8", newline="\n").write(cc)
        open(CMD_H, "w", encoding="utf-8", newline="\n").write(h)
    except OSError as e:
        print(f"{NAME}: ERROR cannot write source files: {e}", file=sys.stderr)
        return 1

    print(f"{NAME}: applied (TU_VB_SKIP_IDENTICAL, default true)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
