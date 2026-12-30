// Host-only test doubles for the two loops extracted by check-multidraw.sh.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <vector>

struct VkMultiDrawIndexedInfoEXT {
   uint32_t firstIndex, indexCount;
   int32_t vertexOffset;
};
struct tu_cs { std::vector<uint64_t> words; };
struct Shader { bool variant; };
struct tu_cmd_buffer {
   tu_cs draw_cs;
   unsigned rp_trace = 0, init_calls = 0, vs_calls = 0;
   bool driver_params, draw_ready = false;
   struct {
      Shader *shaders[1];
      unsigned dirty = 0, vs_params = 0;
      uint64_t index_va = 0x123456789;
      unsigned max_index_count = 100;
   } state;
};
using VkCommandBuffer = tu_cmd_buffer *;
#define VK_FROM_HANDLE(type, name, handle) type *name = handle
#define MAX2 std::max
enum { MESA_SHADER_TESS_CTRL, TU_CMD_DIRTY_VS_PARAMS, CP_SET_DRAW_STATE,
       TU_DRAW_STATE_VS_PARAMS, CP_DRAW_INDX_OFFSET, DI_SRC_SEL_DMA };

bool debug_get_bool_option(const char *name, bool fallback) {
   assert(!fallback);
   return std::atoi(std::getenv(name));
}
unsigned vs_params_offset(VkCommandBuffer cmd) { return cmd->driver_params; }
unsigned tu_draw_initiator(VkCommandBuffer cmd, unsigned source) {
   assert(cmd->draw_ready);
   ++cmd->init_calls;
   return source | (cmd->state.shaders[MESA_SHADER_TESS_CTRL]->variant ? 0x100 : 0);
}
void tu_cs_emit(tu_cs *cs, uint64_t value) { cs->words.push_back(value); }
void tu_cs_emit_qw(tu_cs *cs, uint64_t value) { tu_cs_emit(cs, value); }
void tu_cs_emit_pkt7(tu_cs *cs, unsigned op, unsigned n) {
   tu_cs_emit(cs, op);
   tu_cs_emit(cs, n);
}
void tu_cs_emit_draw_state(tu_cs *cs, unsigned group, unsigned params) {
   tu_cs_emit_pkt7(cs, group, params);
}
void trace_end_draw(unsigned *trace, tu_cs *) { ++*trace; }
template<int CHIP>
void tu6_emit_vs_params(VkCommandBuffer cmd, void *, unsigned id,
                         unsigned vertex, unsigned instance) {
   ++cmd->vs_calls;
   if (id && !cmd->driver_params && vertex == cmd->state.vs_params)
      return;
   cmd->state.vs_params = vertex;
   cmd->state.dirty |= TU_CMD_DIRTY_VS_PARAMS;
   tu_cs_emit_pkt7(&cmd->draw_cs, id, instance);
}
template<int CHIP>
void tu6_draw_common(VkCommandBuffer cmd, tu_cs *cs, bool indexed, unsigned count) {
   assert(indexed);
   cmd->draw_ready = true;
   tu_cs_emit_pkt7(cs, count, cmd->state.vs_params);
   cmd->state.dirty = 0;
}
#include "loops.h"

int main() {
   struct Record { VkMultiDrawIndexedInfoEXT draw; unsigned padding; };
   Record draws[] = {{{4, 6, -5}, 0}, {{7, 0, 3}, 0}, {{0, 12, 3}, 0}};
   const int32_t shared = -9;
   for (unsigned n : {0u, 1u, 3u})
   for (bool fixed : {false, true})
   for (bool params : {false, true})
   for (bool tess : {false, true})
   for (unsigned stride : {0u, unsigned(sizeof(Record))}) {
      Shader shader{tess};
      tu_cmd_buffer a{};
      a.state.shaders[0] = &shader;
      a.driver_params = params;
      auto b = a, base = a;
      auto offset = fixed ? &shared : nullptr;
      baseline<8>(&a, n, &draws[0].draw, 2, 7, stride, offset);
      base_loop<8>(&base, n, &draws[0].draw, 2, 7, stride, offset);
      assert(a.draw_cs.words == base.draw_cs.words && a.rp_trace == base.rp_trace);
      assert(a.state.dirty == base.state.dirty && a.state.vs_params == base.state.vs_params);
      tu_CmdDrawMultiIndexedEXT<8>(&b, n, &draws[0].draw, 2, 7, stride, offset);
      assert(a.draw_cs.words == b.draw_cs.words && a.rp_trace == b.rp_trace);
      assert(a.state.dirty == b.state.dirty && a.state.vs_params == b.state.vs_params);
      bool reuse = debug_get_bool_option("TU_MULTIDRAW_INITIATOR", false);
      bool skip = debug_get_bool_option("TU_MULTIDRAW_FIXED_VS", false);
      assert(b.init_calls == (reuse && n ? 1 : n));
      assert(base.init_calls == b.init_calls && base.vs_calls == n);
      assert(b.vs_calls == (skip && fixed && !params && n ? 1 : n));
   }
}
