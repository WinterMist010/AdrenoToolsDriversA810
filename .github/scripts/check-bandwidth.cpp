// Minimal host fixtures. The functions under test come from the patched Mesa tree.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

static bool enabled, dri_override;
bool debug_get_bool_option(const char *, bool) { return enabled; }
const char *os_get_option(const char *) { return dri_override ? "prefer_sysmem" : nullptr; }

enum chip { A8XX };
enum event { FD_CCU_CLEAN_COLOR, FD_CCU_CLEAN_DEPTH, FD_CACHE_INVALIDATE,
             FD_CCU_INVALIDATE_COLOR, FD_CCU_INVALIDATE_DEPTH, WAIT, BLIT };
enum { VK_FORMAT_D32_SFLOAT_S8_UINT = 1, VK_FORMAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT };
constexpr uint32_t VK_ATTACHMENT_UNUSED = UINT32_MAX;
constexpr unsigned VK_IMAGE_ASPECT_DEPTH_BIT = 2, VK_IMAGE_ASPECT_STENCIL_BIT = 4;
bool vk_format_is_depth_or_stencil(int format) { return format != 0; }
struct tu_subpass_attachment { uint32_t attachment = VK_ATTACHMENT_UNUSED; };
struct tu_subpass {
   unsigned resolve_count, unresolve_count, color_count, multiview_mask;
   bool resolve_depth_stencil;
   tu_subpass_attachment *resolve_attachments;
   tu_subpass_attachment unresolve_attachments[3];
   tu_subpass_attachment color_attachments[2], depth_stencil_attachment;
};
struct tu_render_pass_attachment {
   unsigned format, cpp, samples, clear_mask;
   bool load, store, load_stencil, store_stencil;
};
struct tu_render_pass {
   unsigned attachment_count, subpass_count, gmem_bandwidth_per_pixel, sysmem_bandwidth_per_pixel;
   tu_render_pass_attachment attachments[3];
   tu_subpass subpasses[1];
};
struct physical { struct { uint64_t chip_id; } dev_id; };
struct Device { physical *physical_device; };
struct tu_cmd_buffer { Device *device; struct { tu_render_pass *pass; } state; };
struct tu_cs { std::vector<event> packets; };
template <chip> void tu_emit_event_write(tu_cmd_buffer *, tu_cs *cs, event e) { cs->packets.push_back(e); }
void tu_cs_emit_wfi(tu_cs *cs) { cs->packets.push_back(WAIT); }
// V4U can opt into a shorter wait. Exercise its full-wait setting here.
bool debug_get_option_tu_sysmem_relax_wfi() { return false; }
constexpr event CP_WAIT_FOR_ME = WAIT;
void tu_cs_emit_pkt7(tu_cs *cs, event packet, unsigned) { cs->packets.push_back(packet); }
template <chip> void tu6_emit_sysmem_resolve(tu_cmd_buffer *, tu_cs *cs, unsigned, unsigned, unsigned)
{ cs->packets.push_back(BLIT); }
template <chip> void tu6_emit_sysmem_unresolve(tu_cmd_buffer *, tu_cs *cs, unsigned, unsigned, unsigned)
{ cs->packets.push_back(BLIT); }
#include "resolve.inc"

static void check_resolves()
{
   physical gpu{{0x44010000}};
   Device dev{&gpu};
   tu_render_pass pass{};
   tu_cmd_buffer cmd{&dev, {&pass}};
   auto &s = pass.subpasses[0];
   tu_cs cs;
   auto emit = [&] {
      cs.packets.clear();
      tu6_emit_sysmem_resolves<A8XX>(&cmd, &cs, &s);
      tu6_emit_sysmem_unresolves<A8XX>(&cmd, &cs, &s);
   };
   emit();
   assert(cs.packets.empty()); // No list allocated.
   tu_subpass_attachment slots[3]{};
   s.resolve_attachments = slots;
   emit();
   assert(cs.packets.empty() == enabled); // Allocated, zero count.
   s.resolve_count = s.unresolve_count = s.color_count = 2;
   gpu.dev_id.chip_id = 0x123444010200;
   emit();
   assert(cs.packets.empty() == enabled);
   gpu.dev_id.chip_id = 0x44030000;
   emit();
   assert(cs.packets.size() == 9);
   gpu.dev_id.chip_id = 0x44010000;
   s.color_attachments[1].attachment = 0;
   s.resolve_attachments[1].attachment = s.unresolve_attachments[1].attachment = 1;
   emit();
   assert((cs.packets == std::vector<event>{
      FD_CCU_CLEAN_COLOR, FD_CACHE_INVALIDATE, WAIT, BLIT,
      FD_CCU_CLEAN_COLOR, FD_CACHE_INVALIDATE, WAIT, BLIT,
      FD_CCU_CLEAN_COLOR, FD_CCU_INVALIDATE_COLOR, WAIT}));
   s.resolve_depth_stencil = true;
   s.resolve_count = s.unresolve_count = 3;
   s.depth_stencil_attachment.attachment = 0;
   s.resolve_attachments[2].attachment = s.unresolve_attachments[2].attachment = 2;
   pass.attachments[2].format = VK_FORMAT_S8_UINT;
   emit();
   assert(std::count(cs.packets.begin(), cs.packets.end(), BLIT) == 4);
   assert(std::count(cs.packets.begin(), cs.packets.end(), FD_CCU_CLEAN_DEPTH) == 2);
   assert(std::count(cs.packets.begin(), cs.packets.end(), WAIT) == 3);
}

static void check_stencil()
{
   tu_render_pass pass{};
   auto check = [&](unsigned gmem, unsigned sysmem) {
      tu_render_pass_bandwidth_config(&pass);
      assert(pass.gmem_bandwidth_per_pixel == gmem && pass.sysmem_bandwidth_per_pixel == sysmem);
   };
   pass.attachment_count = 1;
   auto &a = pass.attachments[0];
   a = {VK_FORMAT_D32_SFLOAT_S8_UINT, 16, 4, VK_IMAGE_ASPECT_STENCIL_BIT, true, false, false, true};
   check(20, 4);
   a.load_stencil = a.store = true;
   a.clear_mask |= VK_IMAGE_ASPECT_DEPTH_BIT;
   check(40, 20);
   a.format = VK_FORMAT_D24_UNORM_S8_UINT;
   a.load_stencil = a.store_stencil = false;
   check(32, 16);
   pass.subpass_count = 1;
   pass.attachment_count = 2;
   auto &s = pass.subpasses[0];
   s.resolve_depth_stencil = true;
   tu_subpass_attachment slots[2]{};
   s.resolve_attachments = slots;
   s.resolve_count = 1;
   s.depth_stencil_attachment.attachment = 0;
   s.resolve_attachments[0].attachment = 1;
   a = {VK_FORMAT_D32_SFLOAT_S8_UINT, 16, 4};
   pass.attachments[1] = {VK_FORMAT_D32_SFLOAT_S8_UINT, 4, 1, 0, false, true, false, true};
   check(5, 25);
   pass.attachments[1] = {VK_FORMAT_S8_UINT, 1, 1, 0, false, true};
   check(1, 5);
   s.resolve_depth_stencil = false;
   s.resolve_count = s.color_count = 2;
   s.color_attachments[0].attachment = 0;
   a = {0, 16, 4};
   pass.attachments[1] = {0, 4, 1, 0, false, true};
   check(4, 20); // 4x color resolve and an unused second slot.
   slots[0].attachment = VK_ATTACHMENT_UNUSED;
   check(4, 0);
}

#define BIT(i) (1u << (i))
#define PACKED
namespace tu_autotune {
enum class algorithm : uint8_t;
enum class mod_flag : uint8_t;
enum class metric_flag : uint8_t;
struct config_t;
}
#include "metrics.inc"
using namespace tu_autotune;
struct alignas(16) rp_gpu_data { uint64_t words[8]; };
struct tile_gpu_data { uint64_t start, end; };
using VkResult = int;
constexpr int VK_SUCCESS = 0;
void mesa_loge(const char *, int) {}
struct Buffer { unsigned size; bool fail; uint8_t memory[256]; };
int tu_suballoc_bo_alloc(Buffer *bo, int *, unsigned size, unsigned)
{
   bo->size = size;
   assert(size <= sizeof(bo->memory));
   return bo->fail;
}
void *tu_suballoc_bo_map(Buffer *bo) { return bo->memory; }
struct Allocator { std::mutex suballoc_mutex; int suballoc; };
struct Entry {
   Allocator allocator;
   struct { Allocator *autotune; } dev{&allocator}, *device = &dev;
   Buffer bo{};
   config_t config{algorithm::BANDWIDTH, 0};
   bool sysmem;
   unsigned tile_count;
   uint8_t *map = nullptr;
#include "allocation.inc"
};

static void check_metrics()
{
   Entry entry;
   auto &cfg = entry.config;
   cfg.enable(mod_flag::PREEMPT_OPTIMIZE);
   assert(cfg.test(metric_flag::TS_TILE));
   cfg.disable(mod_flag::PREEMPT_OPTIMIZE);
   assert(!cfg.test(metric_flag::TS_TILE) && !cfg.test(metric_flag::TS));
   assert(cfg.test(metric_flag::SAMPLES));
   entry.bo.fail = true;
   entry.allocate(false, 128);
   assert(!entry.ready());
   entry.bo.fail = false;
   entry.allocate(false, 128);
   assert(entry.ready() && entry.bo.size == sizeof(rp_gpu_data));
   Entry timed;
   timed.config.set_algo(algorithm::PROFILED);
   assert(!timed.config.test(metric_flag::SAMPLES) && timed.config.test(metric_flag::TS));
   timed.config.enable(mod_flag::PREEMPT_OPTIMIZE);
   timed.allocate(false, UINT32_MAX);
   assert(!timed.ready() && timed.bo.size == 0);
   timed.allocate(false, 6);
   assert(timed.ready() && timed.bo.size == sizeof(rp_gpu_data) + 6 * sizeof(tile_gpu_data));
}

#define MAX2 std::max
struct VkExtent2D { uint32_t width, height; };
static uint64_t model(uint64_t gmem_tile_overhead, uint32_t gmem_margin_percent, bool layered)
{
   struct Pass { unsigned num_views; } pass{2};
   struct Framebuffer { unsigned layers; } fb{32};
   struct Tiling { struct { VkExtent2D tile_count; } vsc; } tiling{{{3, 4}}};
   struct {
      Pass *pass;
      Framebuffer *framebuffer;
      Tiling *tiling;
      bool per_layer_render_area;
      struct { VkExtent2D extent; } render_areas[2];
   } state{&pass, &fb, &tiling, layered, {{{16384, 16384}}, {{2, 3}}}};
   auto *cmd_state = &state;
   uint64_t gmem_bandwidth = 100, total_draw_call_bandwidth = 0;
#include "model.inc"
   assert(pass_pixel_count == (layered ? (1ull << 28) + 6 : (1ull << 33)));
   return gmem_bandwidth;
}

int main(int argc, char **argv)
{
   assert(argc == 2);
   enabled = std::string_view(argv[1]) == "on";
   check_resolves();
   check_stencil();
   check_metrics();
   assert(model(8192, 100, false) == 110 + 12 * 8192);
   assert(model(8192, 100, true) == 110 + 12 * 8192);
   assert(model(0, 0, false) == 110);
   assert(model(0, 135, false) == 148);
   assert(model(INT64_MAX, 100, false) == UINT64_MAX);
   assert(model(UINT64_MAX / 12, 100, false) == UINT64_MAX);
   assert(model(1ull << 44, UINT32_MAX, false) == UINT64_MAX);
   assert(tu_profile_dx(0x44010000, "DXVK", "prefer_sysmem") == enabled);
   assert(tu_profile_dx(0xffff44010200, "vkd3d-proton", "prefer_sysmem") == enabled);
   assert(!tu_profile_dx(0x44010000, "DXVK", "prefer_gmem"));
   assert(!tu_profile_dx(0x44010000, nullptr, "prefer_sysmem"));
   assert(!tu_profile_dx(0x44010000, "Zink", "prefer_sysmem"));
   assert(!tu_profile_dx(0x44030000, "DXVK", "prefer_sysmem"));
   dri_override = true;
   assert(!tu_profile_dx(0x44010000, "DXVK", "prefer_sysmem"));
}
