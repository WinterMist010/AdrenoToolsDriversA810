// Host doubles for tu_bind_descriptor_sets. Validate UBO offsets, bind-point
// isolation and allocation counts, without emulating GPU descriptor fetch.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#define VK_FROM_HANDLE(type, name, handle) type *name = handle
#define MAX2 std::max
using VkPipelineBindPoint = unsigned;
using VkResult = int;
enum { VK_SUCCESS = 0, VK_PIPELINE_BIND_POINT_GRAPHICS = 0, A8XX = 8,
       VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, TU_CMD_DIRTY_SHADER_CONSTS = 4,
       FDL6_TEX_CONST_DWORDS = 16, BINDLESS_DESCRIPTOR_64B = 1 };
struct tu_descriptor_set_binding_layout { unsigned type, size, array_size; };
struct Layout {
   unsigned dynamic_offset_size, binding_count;
   bool has_inline_uniforms;
   tu_descriptor_set_binding_layout binding[1];
};
struct tu_pipeline_layout { struct { Layout *layout; } set[3]; };
struct tu_descriptor_set { Layout *layout; uint64_t va; uint32_t *dynamic_descriptors; };
struct VkBindDescriptorSetsInfoKHR {
   tu_pipeline_layout *layout;
   unsigned firstSet, descriptorSetCount;
   tu_descriptor_set **pDescriptorSets;
   unsigned dynamicOffsetCount;
   uint32_t *pDynamicOffsets;
};
struct tu_descriptor_state {
   unsigned max_sets_bound, max_dynamic_offset_size;
   tu_descriptor_set *sets[3];
   uint64_t set_iova[4];
   uint32_t dynamic_descriptors[32];
};
struct tu_cs_memory { uint32_t *map; uint64_t iova; };
struct CS { unsigned count; uint32_t data[16][32]; };
struct Physical {
   int reserved_set_idx;
   struct { bool enable_ssbo_emulation; } compiler_options;
};
struct Device { Physical *physical_device; };
struct Program { bool uses_bindless_base_addrs; };
struct tu_cmd_buffer {
   Device *device;
   struct { Program *program; unsigned dirty; } state;
   tu_descriptor_state desc[2];
   CS sub_cs;
   int vk;
};
bool debug_get_bool_option(const char *name, bool fallback) {
   assert(fallback);
   return std::atoi(std::getenv(name));
}
auto tu_get_descriptors_state(tu_cmd_buffer *cmd, unsigned bp) { return &cmd->desc[bp]; }
void tu_dirty_desc_sets(tu_cmd_buffer *cmd, unsigned bp) { cmd->state.dirty |= 1u << bp; }
bool vk_descriptor_type_is_dynamic(unsigned t) { return t == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; }
int tu_cs_alloc(CS *cs, unsigned count, unsigned stride, tu_cs_memory *mem) {
   assert(count <= 2 && stride == 16 && cs->count < 16);
   mem->map = cs->data[cs->count++];
   mem->iova = cs->count * 128;
   return VK_SUCCESS;
}
void vk_command_buffer_set_error(int *, int) { std::abort(); }
// The SSBO and pre-A8xx branches are compiled but never taken.
enum a6xx_format { FMT6_8_UINT, FMT6_16_UINT, FMT6_32_UINT };
enum { A6XX_TEX_MEMOBJ_2_STARTOFFSETTEXELS, FDL6_EMULATED_SSBO_ADDR_DWORD };
template<int> uint64_t tu_desc_get_buffer_addr(uint32_t *) { std::abort(); }
template<int> void tu_desc_set_buffer_addr(uint32_t *, uint64_t) { std::abort(); }
template<int> a6xx_format tu_desc_get_format(uint32_t *) { std::abort(); }
unsigned pkt_field_get(int, unsigned) { std::abort(); }
unsigned pkt_field_set(int, unsigned, unsigned) { std::abort(); }
#include "bind.h"

int main() {
   Physical gpu{3, {}};
   Device device{&gpu};
   tu_cmd_buffer cmd{};
   cmd.device = &device;
   Layout dynamic{64, 1, false, {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 64, 1}}};
   Layout fixed{0, 0, true, {}};
   tu_pipeline_layout layout{{{&dynamic}, {&fixed}, {&dynamic}}};
   uint32_t data[16] = {0x1000};
   tu_descriptor_set ubo{&dynamic, 0x100, data}, other{&fixed, 0x200, nullptr};
   bool skip = debug_get_bool_option("TU_SKIP_STATIC_DYNAMIC_UPLOAD", true);
   for (unsigned bp : {0u, 1u}) {
      auto &state = cmd.desc[bp];
      auto bind = [&](unsigned idx, tu_descriptor_set *set, unsigned offset) {
         bool dyn = set == &ubo;
         VkBindDescriptorSetsInfoKHR info{&layout, idx, 1, &set, unsigned(dyn), &offset};
         cmd.state.dirty = 0;
         tu_bind_descriptor_sets<A8XX>(&cmd, &info, bp);
         assert(cmd.state.dirty == ((1u << bp) | (dyn ? 0u : TU_CMD_DIRTY_SHADER_CONSTS)));
         assert(state.set_iova[idx] == (set->va | 1));
      };
      unsigned start = cmd.sub_cs.count;
      bind(0, &ubo, 256);
      auto first = state.set_iova[3];
      for (unsigned n = 0; n < 4; ++n) {
         other.va += 256;
         bind(1, &other, 0);
         assert((state.set_iova[3] == first) == skip);
      }
      assert(cmd.sub_cs.count - start == (skip ? 1u : 5u));
      bind(2, &ubo, 512);
      bind(0, &ubo, 768);
      assert(state.max_dynamic_offset_size == 128);
      auto last = cmd.sub_cs.data[cmd.sub_cs.count - 1];
      assert(last[0] == 0x1300 && last[16] == 0x1200);
      assert(cmd.sub_cs.data[start][0] == 0x1100);
   }
}
