// Host stand-ins for the narrow state and packet interfaces used by extracted
// Mesa functions. This checks real control flow and emitted dword budgets.
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

enum chip { A6XX, A7XX, A8XX };
enum { VK_SUCCESS = 0, VK_ERROR_OUT_OF_DEVICE_MEMORY = -1 };
using VkResult = int;
using VkCommandBuffer = void *;
using VkDevice = void *;
using VkPipeline = void *;
using VkPipelineLayout = void *;
using VkPipelineBindPoint = unsigned;
using VkDescriptorSet = void *;

constexpr unsigned TU_CMD_DIRTY_DRAW_STATE = 1u << 0;
constexpr unsigned TU_CMD_DIRTY_VS_PARAMS = 1u << 1;
constexpr unsigned TU_CMD_DIRTY_PROGRAM = 1u << 2;
constexpr unsigned TU_DRAW_STATE_VS_PARAMS = 7;
constexpr unsigned CP_SET_DRAW_STATE = 0x100;
constexpr unsigned CP_LOAD_STATE6_GEOM = 0x101;
constexpr unsigned SB6_VS_SHADER = 1;
constexpr unsigned ST6_UBO = 2;
constexpr unsigned ST6_CONSTANTS = 3;
constexpr unsigned SS6_DIRECT = 1;
constexpr unsigned SS6_INDIRECT = 2;
#define CP_LOAD_STATE6_0_DST_OFF(x) (x)
#define CP_LOAD_STATE6_0_STATE_TYPE(x) (x)
#define CP_LOAD_STATE6_0_STATE_SRC(x) (x)
#define CP_LOAD_STATE6_0_STATE_BLOCK(x) (x)
#define CP_LOAD_STATE6_0_NUM_UNIT(x) (x)
#define A6XX_UBO_1_SIZE(x) (x)
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define VK_ATTACHMENT_UNUSED UINT32_MAX

struct ir3_driver_params_vs {
   uint32_t dword[40];
};
struct tu_draw_state {
   uint64_t iova = 0;
   uint32_t size = 0;
};
struct tu_cs_entry_bo { uint64_t iova; };
struct tu_cs_entry {
   tu_cs_entry_bo *bo;
   uint32_t offset;
   uint32_t size;
};
struct tu_cs {
   uint32_t dwords = 0;
   uint32_t reserved = 0;
   tu_cs_entry_bo bo{0x10000};
   std::vector<unsigned> events;
};
struct tu_cs_memory {
   uint32_t map[40]{};
   uint64_t iova = 0x8000;
};
struct tu_shader { int unused; };
struct ir3_shader_variant { int unused; };
struct ir3_const_state {
   struct { int32_t idx; uint32_t size; } driver_params_ubo;
};
struct tu_linkage { ir3_const_state const_state; uint32_t constlen = 64; };
struct tu_program { tu_linkage link[1]; };
struct tu_device_info { struct { bool load_shader_consts_via_preamble; } props; };
struct tu_physical_device { tu_device_info *info; };
struct tu_compiler { struct { bool lower_draw_id; } options; };
struct tu_device {
   tu_compiler *compiler;
   tu_physical_device *physical_device;
};
struct tu_last_vs_params {
   uint32_t draw_id = 0, vertex_offset = 0, first_instance = 0;
   uint32_t view_index = 0, draw_id_offset = 0;
   bool sw_multiview = false, indirect = false, empty = true;
};
struct tu_state {
   tu_program *program;
   tu_shader *shaders[1];
   bool sw_multiview = false;
   uint32_t sw_view_index = 0;
   uint32_t dirty = TU_CMD_DIRTY_DRAW_STATE;
   tu_last_vs_params last_vs_params;
   tu_draw_state vs_params;
};
struct tu_vk_cmd { int error = VK_SUCCESS; };
struct tu_cmd_buffer {
   tu_device *device;
   tu_state state;
   tu_cs sub_cs;
   tu_vk_cmd vk;
   uint32_t params_offset = 8;
};

struct reg { unsigned dwords; };
#define A6XX_VFD_INDEX_OFFSET(x) reg{3}
#define A6XX_VFD_INSTANCE_START_OFFSET(x) reg{3}
#define SP_UPDATE_CNTL(chip, ...) reg{2}
static void emit_regs(tu_cs *cs, reg a) { cs->dwords += a.dwords; cs->events.push_back(a.dwords); }
static void emit_regs(tu_cs *cs, reg, reg) { cs->dwords += 3; cs->events.push_back(3); }
#define tu_cs_emit_regs(cs, ...) emit_regs((cs), __VA_ARGS__)

static uint32_t vs_params_offset(tu_cmd_buffer *cmd) { return cmd->params_offset; }
static ir3_driver_params_vs tu6_build_driver_params_vs(uint32_t draw_id,
                                                        uint32_t vertex_offset,
                                                        uint32_t first_instance,
                                                        uint32_t view_index,
                                                        uint32_t draw_id_offset)
{
   ir3_driver_params_vs p{};
   p.dword[0] = draw_id;
   p.dword[1] = vertex_offset;
   p.dword[2] = first_instance;
   p.dword[5] = view_index;
   p.dword[6] = draw_id_offset;
   return p;
}
static void tu6_get_driver_params_ubo_info(tu_cmd_buffer *cmd,
                                            int32_t *idx, uint32_t *size_vec4)
{
   const auto &ubo = cmd->state.program->link[0].const_state.driver_params_ubo;
   *idx = ubo.idx;
   *size_vec4 = DIV_ROUND_UP(ubo.size, 4);
}
static bool tu6_allocate_driver_params_vs(tu_cmd_buffer *cmd,
                                           const ir3_driver_params_vs *params,
                                           uint64_t *iova)
{
   tu_cs_memory mem{};
   const unsigned count = DIV_ROUND_UP(sizeof(*params), 16);
   if (count > ARRAY_SIZE(mem.map))
      return false;
   memcpy(mem.map, params, sizeof(*params));
   *iova = mem.iova;
   return true;
}
static void vk_command_buffer_set_error(tu_vk_cmd *vk, int error) { vk->error = error; }
static VkResult tu_cs_begin_sub_stream(tu_cs *parent, uint32_t dwords, tu_cs *out)
{
   (void)parent;
   out->dwords = 0;
   out->reserved = dwords;
   out->events.clear();
   return VK_SUCCESS;
}
static tu_cs_entry tu_cs_end_sub_stream(tu_cs *parent, tu_cs *stream)
{
   assert(stream->dwords == stream->reserved);
   parent->dwords += stream->dwords;
   parent->events.insert(parent->events.end(), stream->events.begin(),
                         stream->events.end());
   return {&parent->bo, 0, stream->dwords * 4};
}
static void tu_cs_emit_pkt7(tu_cs *cs, unsigned opcode, unsigned count)
{
   (void)count;
   cs->events.push_back(opcode);
   ++cs->dwords;
}
static void tu_cs_emit(tu_cs *cs, uint32_t) { ++cs->dwords; cs->events.push_back(1); }
static void tu_cs_emit_qw(tu_cs *cs, uint64_t) { cs->dwords += 2; cs->events.push_back(2); }
static void tu_cs_emit_draw_state(tu_cs *cs, unsigned id, tu_draw_state state)
{
   (void)state;
   cs->events.push_back(id);
   cs->dwords += 3;
}

struct tu_attachment_ref { uint32_t attachment = VK_ATTACHMENT_UNUSED; };
struct tu_subpass {
   uint32_t color_count = 0;
   uint32_t input_count = 0;
   tu_attachment_ref *color_attachments = nullptr;
   tu_attachment_ref *input_attachments = nullptr;
   tu_attachment_ref depth_stencil_attachment;
   bool input_attachments_written = false;
};
struct tu_render_pass {
   uint32_t attachment_count = 0;
   uint32_t subpass_count = 0;
   tu_subpass *subpasses = nullptr;
};
#define STACK_ARRAY(type, name, count) type *name = static_cast<type *>(calloc((count), sizeof(type)))
#define STACK_ARRAY_FINISH(name) free(name)

struct nir_shader {};
struct nir_src { bool constant = false; uint32_t value = 0; };
struct nir_intrinsic_instr {
   nir_src src[2];
   bool has_range_base = false;
   bool has_offset_shift = false;
   uint32_t range_base = 0, range = 0, offset_shift = 0, dest_components = 0;
};
struct ir3_ubo_range { uint32_t start = 0, end = 0; };
static bool nir_src_is_const(nir_src src) { return src.constant; }
static uint32_t nir_src_as_uint(nir_src src) { return src.value; }
#define nir_intrinsic_has_range_base(i) ((i)->has_range_base)
#define nir_intrinsic_range_base(i) ((i)->range_base)
#define nir_intrinsic_range(i) ((i)->range)
#define nir_intrinsic_has_offset_shift(i) ((i)->has_offset_shift)
#define nir_intrinsic_offset_shift(i) ((i)->offset_shift)
#define nir_intrinsic_dest_components(i) ((i)->dest_components)
static uint64_t align64(uint64_t value, uint32_t alignment)
{
   return (value + alignment - 1) & ~(uint64_t)(alignment - 1);
}
#define ROUND_DOWN_TO(value, alignment) ((value) & ~((alignment) - 1))

#include "extracted_backports.h"

static tu_cmd_buffer make_cmd(bool preamble, int32_t ubo_idx, uint32_t ubo_size)
{
   static tu_device_info info;
   static tu_physical_device physical;
   static tu_compiler compiler;
   static tu_device device;
   static tu_program program;
   info.props.load_shader_consts_via_preamble = preamble;
   physical.info = &info;
   compiler.options.lower_draw_id = true;
   device.compiler = &compiler;
   device.physical_device = &physical;
   program.link[0].const_state.driver_params_ubo.idx = ubo_idx;
   program.link[0].const_state.driver_params_ubo.size = ubo_size;
   tu_cmd_buffer cmd{};
   cmd.device = &device;
   cmd.state.program = &program;
   return cmd;
}

static void check_vs_params()
{
   {
      auto cmd = make_cmd(true, 3, 160);
      tu_cs indirect{};
      tu6_emit_vs_params<A8XX>(&cmd, &indirect, 0, 0, 0, 17, true);
      assert(cmd.sub_cs.events.size() >= 2);
      assert(cmd.sub_cs.events[0] == 2);
      assert(cmd.sub_cs.events[1] == CP_LOAD_STATE6_GEOM);
      assert(cmd.state.vs_params.size == 8);
      assert((cmd.state.dirty & TU_CMD_DIRTY_VS_PARAMS) != 0);
      assert(indirect.dwords == 4);
      assert(indirect.events.size() == 2);
      assert(indirect.events[0] == CP_SET_DRAW_STATE);
      assert(indirect.events[1] == TU_DRAW_STATE_VS_PARAMS);
   }
   {
      auto cmd = make_cmd(true, 3, 160);
      tu6_emit_vs_params<A8XX>(&cmd, nullptr, 2, 5, 7, 0, false);
      assert(cmd.sub_cs.events.size() >= 3);
      assert(cmd.sub_cs.events[0] == 3);
      assert(cmd.sub_cs.events[1] == CP_LOAD_STATE6_GEOM);
      assert(cmd.sub_cs.events[1] != 2);
      assert(cmd.state.vs_params.size == 13);
   }
   {
      auto cmd = make_cmd(true, -1, 0);
      tu_cs indirect{};
      tu6_emit_vs_params<A8XX>(&cmd, &indirect, 0, 0, 0, 9, true);
      assert(cmd.sub_cs.events.empty());
      assert(cmd.state.vs_params.size == 0);
      assert(indirect.dwords == 0 && indirect.events.empty());
   }
   {
      auto cmd = make_cmd(true, -1, 0);
      tu6_emit_vs_params<A8XX>(&cmd, nullptr, 0, 1, 2, 0, false);
      assert(cmd.sub_cs.events.size() >= 2);
      assert(cmd.sub_cs.events[0] == 3);
      assert(cmd.sub_cs.events[1] == CP_LOAD_STATE6_GEOM);
      assert(cmd.state.vs_params.size == 7);
   }
}

static void check_attachment_history()
{
   tu_attachment_ref first_color[] = {{0}};
   tu_attachment_ref first_input[] = {{1}, {VK_ATTACHMENT_UNUSED}};
   tu_attachment_ref second_input[] = {{0}, {1}};
   tu_subpass subpasses[2]{};
   subpasses[0].color_count = 1;
   subpasses[0].color_attachments = first_color;
   subpasses[0].input_count = 2;
   subpasses[0].input_attachments = first_input;
   subpasses[1].input_count = 2;
   subpasses[1].input_attachments = second_input;
   tu_render_pass pass{2, 2, subpasses};
   tu_render_pass_mark_input_attachments_written(&pass);
   assert(!subpasses[0].input_attachments_written);
   assert(subpasses[1].input_attachments_written);

   tu_attachment_ref later_color[] = {{0}};
   tu_attachment_ref earlier_input[] = {{0}};
   tu_subpass order[2]{};
   order[0].input_count = 1;
   order[0].input_attachments = earlier_input;
   order[1].color_count = 1;
   order[1].color_attachments = later_color;
   tu_render_pass later_writer{1, 2, order};
   tu_render_pass_mark_input_attachments_written(&later_writer);
   assert(!order[0].input_attachments_written);

   tu_attachment_ref color[] = {{2}};
   tu_attachment_ref input[] = {{2}};
   tu_subpass same{};
   same.color_count = 1;
   same.color_attachments = color;
   same.input_count = 1;
   same.input_attachments = input;
   tu_render_pass same_subpass{3, 1, &same};
   tu_render_pass_mark_input_attachments_written(&same_subpass);
   assert(same.input_attachments_written);

   tu_attachment_ref depth_inputs[] = {{1}};
   tu_subpass depth{};
   depth.depth_stencil_attachment.attachment = 1;
   depth.input_count = 1;
   depth.input_attachments = depth_inputs;
   tu_render_pass depth_same{2, 1, &depth};
   tu_render_pass_mark_input_attachments_written(&depth_same);
   assert(depth.input_attachments_written);
}

static void check_ubo_ranges()
{
   nir_shader shader{};
   ir3_ubo_range range{};
   nir_intrinsic_instr dynamic{};
   dynamic.has_range_base = true;
   dynamic.range_base = 64;
   dynamic.range = 20;
   assert(get_ubo_load_range(&shader, &dynamic, 4, &range));
   assert(range.start == 64 && range.end == 128);

   nir_intrinsic_instr constant{};
   constant.src[1] = {true, 13};
   constant.dest_components = 1;
   assert(get_ubo_load_range(&shader, &constant, 1, &range));
   assert(range.start == 0 && range.end == 32);

   constant.src[1] = {true, 60};
   assert(get_ubo_load_range(&shader, &constant, 4, &range));
   assert(range.start == 0 && range.end == 64);

   constant.src[1] = {true, 13};
   constant.has_offset_shift = true;
   constant.offset_shift = 2;
   assert(get_ubo_load_range(&shader, &constant, 2, &range));
   assert(range.start == 32 && range.end == 64);
   constant.has_offset_shift = false;

   constant.src[1] = {true, 0xfffffff0u};
   assert(!get_ubo_load_range(&shader, &constant, 1, &range));
   constant.src[1] = {true, 0xffffffe0u};
   assert(get_ubo_load_range(&shader, &constant, 1, &range));
   assert(range.start == 0xffffffe0u && range.end == 0xfffffff0u);

   dynamic.range = UINT32_MAX;
   assert(!get_ubo_load_range(&shader, &dynamic, 1, &range));
   dynamic.has_range_base = false;
   dynamic.range = UINT32_MAX;
   assert(!get_ubo_load_range(&shader, &dynamic, 1, &range));
}

int main()
{
   check_vs_params();
   check_attachment_history();
   check_ubo_ranges();
}
