// Exercise Mesa's actual matcher and scratch setup with a failing allocator.
#include <cassert>
#include <cstdint>
#include <cstring>

struct fd_dev_id { uint32_t gpu_id; uint64_t chip_id; };
struct fd_dev_info {
   unsigned fibers_per_sp = 4096, num_sp_cores = 1;
   struct { bool extra_pvtmem = true; } props;
};
struct tu_bo { uint64_t iova, size; };
struct tu_pvtmem_bo {
   bool mtx;
   tu_bo *bo;
   uint32_t per_fiber_size, per_sp_size;
};
struct tu_device {
   struct physical { fd_dev_info *info; } *physical_device;
   tu_pvtmem_bo wave_pvtmem_bo, fiber_pvtmem_bo;
};
struct tu_shader { tu_bo *pvtmem_bo; };
struct tu_pvtmem_config {
   bool per_wave;
   uint32_t per_fiber_size, per_sp_size;
   uint64_t iova;
};
using VkResult = int;
constexpr int VK_SUCCESS = 0, TU_BO_ALLOC_INTERNAL_RESOURCE = 1;
#define FD_QUIRK(info, name) true
static bool fail;
static int live;
void mtx_lock(bool *lock) { assert(!*lock); *lock = true; }
void mtx_unlock(bool *lock) { assert(*lock); *lock = false; }
uint32_t align(uint32_t n, unsigned a) { return (n + a - 1) & ~(a - 1); }
uint32_t util_next_power_of_two(unsigned n) { return 1u << (32 - __builtin_clz(n - 1)); }
tu_bo *tu_bo_get_ref(tu_bo *bo) { assert(bo); return bo; }
void tu_bo_finish(tu_device *, tu_bo *bo) { --live; delete bo; }
int tu_bo_init_new(tu_device *, void *, tu_bo **out, uint64_t bytes, int, const char *) {
   if (fail) return -1;
   *out = new tu_bo{42, bytes};
   ++live;
   return 0;
}
#include "mesa.inc"

int main() {
   for (unsigned i = 0; i < 2; ++i) {
      fd_dev_id id{0, 0x44010000u + i * 0x200u};
      fd_dev_id ref{0, id.chip_id | UINT64_C(0xffff00000000)};
      assert(dev_id_compare(&ref, &id));
      id.chip_id |= UINT64_C(0x123400000000);
      assert(dev_id_compare(&ref, &id));
      id.chip_id ^= 0x200;
      assert(!dev_id_compare(&ref, &id));

      fd_dev_info info;
      tu_device::physical gpu{&info};
      tu_device dev{&gpu, {}, {}};
      tu_shader shader{};
      tu_pvtmem_config cfg{};
      auto &cache = i ? dev.wave_pvtmem_bo : dev.fiber_pvtmem_bo;
      auto setup = [&](unsigned n) {
         int ret = tu_setup_pvtmem(&dev, &shader, &cfg, n, i);
         assert(!cache.mtx);
         return ret;
      };
      fail = true;
      assert(setup(512) && !cache.bo && !cache.per_fiber_size);
      fail = false;
      assert(!setup(512) && cache.bo->size == (2u << i) * 512 * 4096);
      auto *old = cache.bo;
      fail = true;
      assert(setup(1024) && live == 1 && cache.bo == old);
      assert(!setup(512) && cfg.per_fiber_size == 512 && cfg.per_sp_size == (512u << i) * 4096);
      fail = false;
      assert(!setup(1024) && live == 1 && cache.bo->size == (2u << i) * 1024 * 4096);
      tu_bo_finish(&dev, cache.bo);
      assert(live == 0);
   }
}
