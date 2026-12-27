#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>

enum chip { A7XX, A8XX };
enum fdl_ssbo_emulation_mode { FDL_SSBO_EMULATION_DISABLED, FDL_SSBO_EMULATION_ENABLED };
enum { PIPE_FORMAT_R8_UINT = 1, PIPE_FORMAT_R16_UINT = 2, PIPE_FORMAT_R32_UINT = 4 };
struct VkDescriptorAddressInfoEXT { uint64_t address, range; };
struct fd_dev_info { struct { bool storage_16bit, has_isam_v, storage_8bit; } props; };
struct phys {
   fd_dev_info *info;
   struct { bool enable_ssbo_emulation; } compiler_options;
};
struct tu_device { phys *physical_device; };

static bool enabled;
static unsigned calls;
static bool debug_get_bool_option(const char *name, bool dfault)
{
   assert(!strcmp(name, "TU_SSBO_TEMPLATES") && dfault);
   return enabled;
}

#define FDL6_TEX_CONST_DWORDS 16
#define tu_swiz(...) 0
#define COND(cond, val) ((cond) ? (val) : 0)
#define A8XX_TEX_MEMOBJ_0_INSTANCE_DESC_BASE_LO(x) uint32_t(x)
#define A8XX_TEX_MEMOBJ_1_BASE_HI(x) ((x) & 0x1ffff)
#define A8XX_TEX_MEMOBJ_1_TYPE(x) (4u << 17)
#define A8XX_TEX_MEMOBJ_1_STRUCTSIZETEXELS(x) ((x) << 20)
#define A8XX_TEX_MEMOBJ_2_NUM_ELEMENTS(x) (x)
#define A8XX_TEX_MEMOBJ_3_FMT(x) (x)
#define A8XX_TEX_MEMOBJ_3_SWAP(x) (0u)
#define A8XX_TEX_MEMOBJ_4_TILE_MODE(x) (0u)
#define A8XX_TEX_MEMOBJ_4_SRGB (1u << 5)
#define fd6_texture_format(f, ...) (f)
#define util_format_is_srgb(f) false
template <chip CHIP> unsigned fdl6_texswiz(int *, bool) { return 0x135400; }

template <chip CHIP>
void fdl6_buffer_view_init(uint32_t *descriptor, unsigned buffer_format, int args,
                           uint64_t iova, uint32_t size, unsigned struct_size_texels = 1,
                           fdl_ssbo_emulation_mode mode = FDL_SSBO_EMULATION_DISABLED)
{
   ++calls;
   memset(descriptor, 0, 64);
   unsigned elements = size / buffer_format;
#include "pack.h"
   // Mark fallback cases so a misplaced fast path also fails byte comparison.
   descriptor[15] = (CHIP == A7XX || mode == FDL_SSBO_EMULATION_ENABLED);
}
#include "original.h"
#include "patched.h"

template <chip CHIP>
void compare(fd_dev_info info, bool emulate, const VkDescriptorAddressInfoEXT *addr)
{
   phys physical{&info, {emulate}};
   tu_device device{&physical};
   std::array<uint32_t, 34> expected, actual;
   expected.fill(0xdeadbeef);
   actual = expected;
   calls = 0;
   original<CHIP>(&device, expected.data() + 1, addr);
   const auto baseline = calls;
   calls = 0;
   write_buffer_descriptor_addr<CHIP>(&device, actual.data() + 1, addr);
   assert(actual == expected);
   const bool cached = enabled && CHIP == A8XX && info.props.storage_8bit &&
                       !emulate && addr && addr->address;
   assert(calls == (cached ? 0 : baseline));
}

int main(int argc, char **)
{
   enabled = argc == 1;
   fd_dev_info full{{true, true, true}};
   phys physical{&full, {false}};
   tu_device device{&physical};
   uint32_t dst[32];
   VkDescriptorAddressInfoEXT warmup{64, 512};
   write_buffer_descriptor_addr<A8XX>(&device, dst, &warmup);
   assert(calls == 2);
   compare<A8XX>(full, false, nullptr);
   for (uint64_t va : {0ull, 4ull, 0xfffffffcull, 0x100000000ull, 0x1fffffffffffCull}) {
      for (uint64_t range : {0ull, 1ull, 2ull, 3ull, 65537ull, 0xffffffffull, ~0ull}) {
         VkDescriptorAddressInfoEXT addr{va, range};
         compare<A8XX>(full, false, &addr);
         compare<A8XX>(full, true, &addr);
         compare<A7XX>(full, false, &addr);
         compare<A8XX>({{true, true, false}}, false, &addr);
         compare<A8XX>({{true, false, false}}, false, &addr);
         compare<A8XX>({{false, false, false}}, false, &addr);
      }
   }
}
