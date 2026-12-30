#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>

using VkResult = int;
using VkDeviceSize = uint64_t;
using VkDeviceAddress = uint64_t;
using VkMemoryPropertyFlags = uint32_t;

static constexpr VkResult VK_SUCCESS = 0;
static constexpr VkResult VK_ERROR_OUT_OF_DEVICE_MEMORY = -1;
static constexpr VkResult VK_ERROR_OUT_OF_HOST_MEMORY = -2;
static constexpr uint64_t os_page_size = 4096;

enum tu_bo_alloc_flags { TU_BO_ALLOC_NO_FLAGS = 0 };
enum { VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT = 1u << 0 };

struct vk_memory_budget {
   uint64_t used = 0;
   unsigned add_calls = 0;
   unsigned sub_calls = 0;
};
struct tu_memory_heap { uint64_t size = 0; };
struct tu_physical_device {
   tu_memory_heap heap;
   vk_memory_budget *memory_budget = nullptr;
};
struct tu_device {
   tu_physical_device *physical_device = nullptr;
   void *bo_sizes = nullptr;
   unsigned error_calls = 0;
};
struct tu_bo { uint64_t size = 0; uint64_t iova = 0; };
struct vk_object_base {};
struct tu_sparse_vma {};
struct fake_mutex {};
struct tu_device_memory {
   bool lazy = true;
   bool lazy_initialized = false;
   tu_bo *bo = nullptr;
   uint64_t size = 0;
   struct { vk_object_base base; } vk;
   fake_mutex lazy_mutex;
   tu_sparse_vma lazy_vma;
};

static unsigned alloc_calls = 0;
static unsigned finish_calls = 0;
static VkResult alloc_result = VK_SUCCESS;
static uint64_t alloc_bo_size = 0;

static uint64_t align64(uint64_t value, uint64_t alignment)
{
   return (value + alignment - 1) & ~(alignment - 1);
}

static bool vk_memory_budget_try_add(vk_memory_budget *budget,
                                     unsigned heap,
                                     uint64_t size,
                                     uint64_t limit)
{
   (void)heap;
   budget->add_calls++;
   if (size > limit || budget->used > limit - size)
      return false;
   budget->used += size;
   return true;
}

static void vk_memory_budget_sub(vk_memory_budget *budget,
                                 unsigned heap,
                                 uint64_t size)
{
   (void)heap;
   budget->sub_calls++;
   assert(budget->used >= size);
   budget->used -= size;
}

static VkResult vk_errorf(tu_device *dev, VkResult error, const char *message)
{
   (void)message;
   dev->error_calls++;
   return error;
}

static VkResult vk_error(tu_device *dev, VkResult error)
{
   dev->error_calls++;
   return error;
}

static VkResult tu_bo_init_new_explicit_iova(tu_device *dev,
                                              vk_object_base *base,
                                              tu_bo **out_bo,
                                              uint64_t size,
                                              uint64_t align,
                                              uint64_t client_iova,
                                              VkMemoryPropertyFlags mem_property,
                                              tu_bo_alloc_flags flags,
                                              tu_sparse_vma *lazy_vma,
                                              const char *name)
{
   (void)dev;
   (void)base;
   (void)align;
   (void)client_iova;
   (void)mem_property;
   (void)flags;
   (void)lazy_vma;
   (void)name;
   alloc_calls++;
   if (alloc_result != VK_SUCCESS) {
      *out_bo = nullptr;
      return alloc_result;
   }
   *out_bo = new tu_bo{alloc_bo_size ? alloc_bo_size : size, 0};
   return VK_SUCCESS;
}

static void tu_bo_finish(tu_device *dev, tu_bo *bo)
{
   (void)dev;
   assert(bo != nullptr);
   finish_calls++;
}

static void mtx_lock(fake_mutex *mutex) { (void)mutex; }
static void mtx_unlock(fake_mutex *mutex) { (void)mutex; }

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define DIV_ROUND_UP(a, b) (((a) + (b) - 1) / (b))

#include "heap.inc"

static void reset(tu_device &dev, tu_physical_device &physical,
                  vk_memory_budget &budget, uint64_t heap_size,
                  uint64_t already_used = 0)
{
   budget = {};
   budget.used = already_used;
   physical = {};
   physical.heap.size = heap_size;
   physical.memory_budget = &budget;
   dev = {};
   dev.physical_device = &physical;
   alloc_calls = 0;
   finish_calls = 0;
   alloc_result = VK_SUCCESS;
   alloc_bo_size = 0;
}

int main()
{
   tu_device dev;
   tu_physical_device physical;
   vk_memory_budget budget;
   tu_bo *bo = nullptr;

   /* align64 overflow must fail before reserving or calling the allocator. */
   reset(dev, physical, budget, UINT64_MAX);
   VkResult result = tu_alloc_heap_bo(
      &dev, nullptr, &bo, UINT64_MAX - 1023, 0, 0, 0,
      TU_BO_ALLOC_NO_FLAGS, nullptr, "overflow");
   assert(result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
   assert(budget.add_calls == 0 && alloc_calls == 0 && budget.used == 0);

   /* A budget rejection must happen before any GEM/BO allocation attempt. */
   reset(dev, physical, budget, 10000, 9000);
   result = tu_alloc_heap_bo(&dev, nullptr, &bo, 4096, 0, 0, 0,
                             TU_BO_ALLOC_NO_FLAGS, nullptr, "budget");
   assert(result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
   assert(budget.add_calls == 1 && alloc_calls == 0 && finish_calls == 0);
   assert(budget.used == 9000);

   /* Failed BO creation rolls its pre-reserved aligned size back. */
   reset(dev, physical, budget, 16384);
   alloc_result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
   result = tu_alloc_heap_bo(&dev, nullptr, &bo, 5000, 0, 0, 0,
                             TU_BO_ALLOC_NO_FLAGS, nullptr, "alloc-fail");
   assert(result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
   assert(alloc_calls == 1 && finish_calls == 0);
   assert(budget.used == 0 && budget.sub_calls == 1);

   /* KGSL rounding upward reserves the extra bytes after the BO is created. */
   reset(dev, physical, budget, 16384);
   alloc_bo_size = 12288;
   result = tu_alloc_heap_bo(&dev, nullptr, &bo, 5000, 0, 0, 0,
                             TU_BO_ALLOC_NO_FLAGS, nullptr, "round-up");
   assert(result == VK_SUCCESS);
   assert(budget.used == 12288 && budget.add_calls == 2);
   assert(finish_calls == 0 && bo && bo->size == 12288);

   /* A smaller returned mapping releases the excess reservation. */
   reset(dev, physical, budget, 16384);
   alloc_bo_size = 4096;
   result = tu_alloc_heap_bo(&dev, nullptr, &bo, 5000, 0, 0, 0,
                             TU_BO_ALLOC_NO_FLAGS, nullptr, "round-down");
   assert(result == VK_SUCCESS);
   assert(budget.used == 4096 && budget.sub_calls == 1);

   /* If the rounded-up delta exceeds the heap, roll back and finish once. */
   reset(dev, physical, budget, 10000);
   alloc_bo_size = 12288;
   result = tu_alloc_heap_bo(&dev, nullptr, &bo, 5000, 0, 0, 0,
                             TU_BO_ALLOC_NO_FLAGS, nullptr, "round-reject");
   assert(result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
   assert(budget.used == 0 && budget.sub_calls == 1);
   assert(finish_calls == 1 && bo == nullptr);

   /* Lazy allocation uses the helper failure cleanup without a second finish. */
   reset(dev, physical, budget, 10000);
   alloc_bo_size = 12288;
   tu_device_memory mem;
   mem.size = 5000;
   result = tu_allocate_lazy_memory(&dev,
                                    reinterpret_cast<tu_device_memory *>(&mem));
   assert(result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
   assert(mem.lazy_initialized && mem.bo == nullptr);
   assert(finish_calls == 1 && budget.used == 0);

   /* Imported BOs are charged by their actual BO size and finished once on rejection. */
   reset(dev, physical, budget, 8192);
   tu_bo imported{4096, 0};
   result = tu_add_to_heap(&dev, &imported);
   assert(result == VK_SUCCESS && budget.used == 4096);
   result = tu_add_to_heap(&dev, &imported);
   assert(result == VK_SUCCESS && budget.used == 8192);
   result = tu_add_to_heap(&dev, &imported);
   assert(result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
   assert(finish_calls == 1 && budget.used == 8192);

   puts("heap helper checks passed");
   return 0;
}
