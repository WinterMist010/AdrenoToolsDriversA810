#!/usr/bin/env python3
# From: WinterMist010 (A81X perf work), building on 59/64/66.
"""Skip redundant Turnip vertex-buffer draw-state recording.

Compare the base and size of each updated binding with its current vb[]
entry. Re-record when the bound count grows, values change, or the
record was invalidated. Dynamic binding strides are updated normally.

TU_VB_SKIP_IDENTICAL defaults to true. Set it to false for A/B runs.
Run from the pinned Mesa source root.
"""
import sys
from pathlib import Path

NAME = "69-tu-vb-skip-identical.py"
CMD_CC = "src/freedreno/vulkan/tu_cmd_buffer.cc"
CMD_H = "src/freedreno/vulkan/tu_cmd_buffer.h"

H_OLD = """   } vb[MAX_VBS];

   uint32_t max_vbs_bound;
"""
H_NEW = H_OLD + "   bool vertex_buffers_valid;\n"

ALLOC_OLD = """   cmd->state.vertex_buffers.size = 4 * cmd->state.max_vbs_bound;
   cmd->state.vertex_buffers.iova =
      tu_cs_draw_state(&cmd->sub_cs, &cs, cmd->state.vertex_buffers.size).iova;
"""
BIND_OLD = ALLOC_OLD + """
   for (uint32_t i = 0; i < bindingCount; i++) {
      if (pBuffers[i] == VK_NULL_HANDLE) {
         cmd->state.vb[firstBinding + i].base = 0;
         cmd->state.vb[firstBinding + i].size = 0;
      } else {
         struct tu_buffer *buf = tu_buffer_from_handle(pBuffers[i]);
         cmd->state.vb[firstBinding + i].base = vk_buffer_address(&buf->vk, pOffsets[i]);
         cmd->state.vb[firstBinding + i].size =
            vk_buffer_range(&buf->vk, pOffsets[i], pSizes ? pSizes[i] : VK_WHOLE_SIZE);
      }
   }
"""
BIND_NEW = """   static const bool skip_identical =
      debug_get_bool_option("TU_VB_SKIP_IDENTICAL", true);
   bool changed = !skip_identical || !cmd->state.vertex_buffers_valid ||
                  cmd->state.vertex_buffers.size != 4 * cmd->state.max_vbs_bound;

   for (uint32_t i = 0; i < bindingCount; i++) {
      auto &binding = cmd->state.vb[firstBinding + i];
      uint64_t base = 0;
      decltype(binding.size) size = 0;
      if (pBuffers[i] != VK_NULL_HANDLE) {
         struct tu_buffer *buf = tu_buffer_from_handle(pBuffers[i]);
         base = vk_buffer_address(&buf->vk, pOffsets[i]);
         size = vk_buffer_range(&buf->vk, pOffsets[i],
                                pSizes ? pSizes[i] : VK_WHOLE_SIZE);
      }
      changed = changed || binding.base != base || binding.size != size;
      binding.base = base;
      binding.size = size;
   }
"""

RECORD_OLD = """   for (uint32_t i = 0; i < cmd->state.max_vbs_bound; i++) {
      tu_cs_emit_regs(&cs,
                      A6XX_VFD_VERTEX_BUFFER_BASE(i, .qword = cmd->state.vb[i].base),
                      A6XX_VFD_VERTEX_BUFFER_SIZE(i, cmd->state.vb[i].size));
   }

   cmd->state.dirty |= TU_CMD_DIRTY_VERTEX_BUFFERS;
"""
RECORD_NEW = """   if (changed) {
      cmd->state.vertex_buffers.size = 4 * cmd->state.max_vbs_bound;
      cmd->state.vertex_buffers.iova =
         tu_cs_draw_state(&cmd->sub_cs, &cs, cmd->state.vertex_buffers.size).iova;

      for (uint32_t i = 0; i < cmd->state.max_vbs_bound; i++) {
         tu_cs_emit_regs(&cs,
                         A6XX_VFD_VERTEX_BUFFER_BASE(i, .qword = cmd->state.vb[i].base),
                         A6XX_VFD_VERTEX_BUFFER_SIZE(i, cmd->state.vb[i].size));
      }

      cmd->state.vertex_buffers_valid = true;
      cmd->state.dirty |= TU_CMD_DIRTY_VERTEX_BUFFERS;
   }
"""

EXEC_OLD = "   cmd->state.dirty = ~0u; /* TODO: set dirty only what needs to be */\n"
EXEC_NEW = "   cmd->state.vertex_buffers_valid = false;\n" + EXEC_OLD
BEGIN_OLD = "   cmd_buffer->state.max_vbs_bound = 0;\n"
BEGIN_NEW = BEGIN_OLD + "   cmd_buffer->state.vertex_buffers_valid = false;\n"

INC_OLD = '#include "tu_trace_bin_layout.h"\n'
DEBUG_INC = '#include "util/u_debug.h"\n'


def replace_once(text, old, new, label):
    if text.count(new) == 1 and old not in text.replace(new, "", 1):
        return text
    if new not in text and text.count(old) == 1:
        return text.replace(old, new, 1)
    raise ValueError(f"{label}: expected one original or corrected anchor")


def main():
    try:
        originals = {path: Path(path).read_text(encoding="utf-8")
                     for path in (CMD_CC, CMD_H)}
        cc = originals[CMD_CC]
        h = replace_once(originals[CMD_H], H_OLD, H_NEW, "VB state")
        if DEBUG_INC not in cc:
            cc = replace_once(cc, INC_OLD, INC_OLD + "\n" + DEBUG_INC, "debug include")
        cc = replace_once(cc, BIND_OLD, BIND_NEW, "VB binding update")
        cc = replace_once(cc, RECORD_OLD, RECORD_NEW, "VB draw-state record")
        cc = replace_once(cc, EXEC_OLD, EXEC_NEW, "ExecuteCommands invalidation")
        cc = replace_once(cc, BEGIN_OLD, BEGIN_NEW, "command-buffer begin invalidation")

        files = {CMD_H: h, CMD_CC: cc}
        changed = [path for path in files if files[path] != originals[path]]
        for path in changed:
            Path(path).write_text(files[path], encoding="utf-8", newline="")
    except (OSError, ValueError) as error:
        print(f"{NAME}: ERROR {error}", file=sys.stderr)
        return 1

    print(f"{NAME}: {'applied' if changed else 'already applied'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
