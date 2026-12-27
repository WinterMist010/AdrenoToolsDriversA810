#include <cassert>
#include <cstdint>
#include <initializer_list>

enum chip { A6XX, A7XX, A8XX };
enum { VK_SUCCESS, VK_ERROR_OUT_OF_DEVICE_MEMORY };
enum { VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT = 1,
       VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT = 2,
       VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT = 4,
       TU6_EMIT_VERTEX_INPUT_MAX_DWORDS = 65 };
using VkResult = int;
struct tu_device { int pipeline_mutex, pipeline_suballoc; };
struct tu_pipeline { int bo, cs; };
struct tu_pipeline_layout { unsigned walks; };
struct tu_pipeline_builder { unsigned state; };
bool set_combined_state(tu_pipeline_builder *b, tu_pipeline *, unsigned flags) {
   return (b->state & flags) == flags;
}
unsigned tu6_load_state_size(tu_pipeline *, tu_pipeline_layout *l) {
   ++l->walks;
   return 128;
}
void mtx_lock(int *m) { assert(!*m); ++*m; }
void mtx_unlock(int *m) { assert(*m); --*m; }
VkResult tu_suballoc_bo_alloc(int *bo, int *pool, unsigned size, unsigned alignment) {
   assert(alignment == 128);
   if (*pool < 0) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
   *bo = size;
   return VK_SUCCESS;
}
void tu_cs_init_suballoc(int *cs, tu_device *, int *bo) { *cs = *bo; }
#define TU_RMV(...) ((void)0)
#include "allocate.h"

enum { TU_CMD_DIRTY_SHADER_CONSTS = 1, TU_CMD_DIRTY_DESC_SETS = 2,
       TU_CMD_DIRTY_VERTEX_BUFFERS = 4, TU_CMD_DIRTY_VS_PARAMS = 8 };
enum { CP_SET_DRAW_STATE, TU_DRAW_STATE_CONST, TU_DRAW_STATE_DESC_SETS_LOAD,
       TU_DRAW_STATE_VB, TU_DRAW_STATE_VS_PARAMS, TU_DRAW_STATE_FS_PARAMS,
       TU_DRAW_STATE_LRZ_AND_DEPTH_PLANE, TU_DRAW_STATE_DYNAMIC };
struct Group { unsigned size; };
struct Command {
   struct {
      Group load_state, shader_const, vertex_buffers, dynamic_state[2],
            vs_params, fs_params, lrz_and_depth_plane_state;
   } state;
};
struct Packet { unsigned length, emitted, loads; };
void tu_cs_emit_pkt7(Packet *cs, int opcode, unsigned count) {
   assert(opcode == CP_SET_DRAW_STATE && count && !cs->length);
   cs->length = count;
}
void tu_cs_emit_draw_state(Packet *cs, unsigned id, Group) {
   cs->emitted += 3;
   cs->loads += id == TU_DRAW_STATE_DESC_SETS_LOAD;
}
#define util_bitcount __builtin_popcount
#define u_foreach_bit(i, mask) for (unsigned i = 0; i < 2; ++i) if ((mask) & (1u << i))

template<chip CHIP> void check() {
   for (int flags = -1; flags < 8; ++flags) {
      tu_pipeline_builder b{unsigned(flags)};
      tu_pipeline_layout l{};
      tu_pipeline p{};
      tu_device dev{};
      auto allocate = [&] {
         return tu_pipeline_allocate_cs<CHIP>(&dev, &p, &l, flags < 0 ? nullptr : &b);
      };
      assert(allocate() == VK_SUCCESS);
      bool prefetch = CHIP == A6XX && (flags & 6) == 6;
      bool allocate_cs = flags >= 0 || CHIP == A6XX;
      int expected = 1024 + (flags >= 0 && (flags & 1) ? 65 : 0) + (prefetch ? 128 : 0);
      assert(l.walks == unsigned(prefetch));
      assert(p.bo == (allocate_cs ? 4 * expected : 0) && p.cs == p.bo);
      p = {};
      dev.pipeline_suballoc = -1;
      assert(allocate() == (allocate_cs ? VK_ERROR_OUT_OF_DEVICE_MEMORY : VK_SUCCESS));
      assert(!dev.pipeline_mutex && !p.cs);
   }
   for (unsigned mask = 0; mask < 512; mask++) {
      unsigned dirty = mask & 15, dynamic_draw_state_dirty = (mask >> 4) & 3;
      bool dirty_fs_params = mask & 64, dirty_lrz = mask & 128;
      Command command{}, *cmd = &command;
      cmd->state.load_state.size = mask >> 8;
      Packet packet{}, *cs = &packet;
#include "emit.h"
      bool load = (mask & 2) && (CHIP == A6XX || (mask & 256));
      assert(packet.loads == unsigned(load));
      assert(packet.length == packet.emitted);
      assert(packet.length == 3u * (__builtin_popcount(mask & 0xfd) + load));
   }
}
int main() { check<A6XX>(); check<A7XX>(); check<A8XX>(); }
