// One process per driver. Use the system loader or open a Mesa Android HAL.
#define _POSIX_C_SOURCE 200809L
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#ifdef __ANDROID__
#include <hardware/hwvulkan.h>
#endif
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); exit(1); } } while (0)
#define VK(x) do { VkResult r = (x); if (r) { fprintf(stderr, "%s returned %d\n", #x, r); exit(1); } } while (0)
#define LOAD(f) PFN_vk##f f = (PFN_vk##f)get(instance, "vk" #f); REQUIRE(f)
#define INIT(type) .sType = VK_STRUCTURE_TYPE_##type
enum { groups = 64, count = groups * 64, bytes = count * 4 };

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static VkShaderModule load_shader(PFN_vkCreateShaderModule CreateShaderModule, VkDevice dev, const char *path)
{
    FILE *file = fopen(path, "rb");
    REQUIRE(file);
    uint32_t code[16384];
    size_t length = fread(code, 1, sizeof(code), file);
    REQUIRE(feof(file) && length && length % 4 == 0);
    fclose(file);
    VkShaderModuleCreateInfo mi = {INIT(SHADER_MODULE_CREATE_INFO), .codeSize=length, .pCode=code};
    VkShaderModule module;
    VK(CreateShaderModule(dev, &mi, NULL, &module));
    return module;
}

#include "draw.h"
#include "bandwidth.h"
#include "render.h"

int main(int argc, char **argv)
{
    setbuf(stdout, NULL);
    REQUIRE(argc <= 2);
    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr get;
    PFN_vkCreateInstance create;
#ifdef __ANDROID__
    if (argc == 2) {
        void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        if (!lib) { fprintf(stderr, "%s\n", dlerror()); return 1; }
        hw_module_t *module = dlsym(lib, "HMI");
        REQUIRE(module && !strcmp(module->id, HWVULKAN_HARDWARE_MODULE_ID));
        hw_device_t *device = NULL;
        REQUIRE(!module->methods->open(module, HWVULKAN_DEVICE_0, &device));
        hwvulkan_device_t *hal = (hwvulkan_device_t *)device;
        get = hal->GetInstanceProcAddr;
        create = hal->CreateInstance;
    } else
#endif
    {
        void *lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
#ifndef __ANDROID__
        if (!lib) lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
        if (!lib) { fprintf(stderr, "%s\n", dlerror()); return 1; }
        get = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
        REQUIRE(get);
        create = (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
    }
    REQUIRE(get && create);
    VkApplicationInfo app = {INIT(APPLICATION_INFO), .pApplicationName="a810-check", .apiVersion=VK_API_VERSION_1_3};
    // Exercise Mesa's engine-specific configuration with the same native draws.
    const char *engine = getenv("A810_ENGINE");
    if (engine && *engine) {
        REQUIRE(!strcmp(engine, "DXVK") || !strcmp(engine, "vkd3d-proton"));
        app.pEngineName = engine;
        printf("Synthetic engine name=%s (native Vulkan)\n", engine);
    }
    VkInstanceCreateInfo ci = {INIT(INSTANCE_CREATE_INFO), .pApplicationInfo=&app};
    VK(create(&ci, NULL, &instance));
    LOAD(EnumeratePhysicalDevices); LOAD(GetPhysicalDeviceProperties2);
    LOAD(GetPhysicalDeviceFeatures2); LOAD(GetPhysicalDeviceMemoryProperties);
    LOAD(GetPhysicalDeviceQueueFamilyProperties); LOAD(CreateDevice); LOAD(DestroyInstance);
    uint32_t n = 1;
    VkPhysicalDevice gpu;
    VK(EnumeratePhysicalDevices(instance, &n, &gpu));
    REQUIRE(n == 1);
    VkPhysicalDeviceSubgroupSizeControlProperties sizes = {INIT(PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES)};
    VkPhysicalDeviceSubgroupProperties sub = {INIT(PHYSICAL_DEVICE_SUBGROUP_PROPERTIES), .pNext=&sizes};
    VkPhysicalDeviceProperties2 props = {INIT(PHYSICAL_DEVICE_PROPERTIES_2), .pNext=&sub};
    GetPhysicalDeviceProperties2(gpu, &props);
    VkPhysicalDeviceProperties *p = &props.properties;
    printf("GPU=%s vendor=%x device=%x driver=%x api=%x shared=%u subgroup=%u range=%u..%u\n",
           p->deviceName, p->vendorID, p->deviceID, p->driverVersion, p->apiVersion,
           p->limits.maxComputeSharedMemorySize, sub.subgroupSize, sizes.minSubgroupSize, sizes.maxSubgroupSize);
    REQUIRE(p->apiVersion >= VK_API_VERSION_1_3);
    REQUIRE(sub.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT);
    REQUIRE(sub.supportedOperations & VK_SUBGROUP_FEATURE_SHUFFLE_BIT);
    VkPhysicalDeviceSubgroupSizeControlFeatures control = {INIT(PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES)};
    const int compare = getenv("A810_COMPARE") && !strcmp(getenv("A810_COMPARE"), "1");
    const int draw = getenv("A810_DRAW") && !strcmp(getenv("A810_DRAW"), "1");
    const int bandwidth = getenv("A810_BANDWIDTH") && !strcmp(getenv("A810_BANDWIDTH"), "1");
    REQUIRE(!bandwidth || !draw);
    const int graphics = bandwidth || draw || (getenv("A810_GRAPHICS") && !strcmp(getenv("A810_GRAPHICS"), "1"));
    VkPhysicalDeviceDynamicRenderingFeatures dynamic = {INIT(PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES)};
    if (graphics) control.pNext = &dynamic;
    VkPhysicalDeviceFeatures2 features = {INIT(PHYSICAL_DEVICE_FEATURES_2), .pNext=&control};
    GetPhysicalDeviceFeatures2(gpu, &features);
    if (graphics) REQUIRE(dynamic.dynamicRendering);
    control.computeFullSubgroups = VK_FALSE;
    VkQueueFamilyProperties queues[64];
    n = 64;
    GetPhysicalDeviceQueueFamilyProperties(gpu, &n, queues);
    uint32_t family = 0;
    VkQueueFlags wanted = VK_QUEUE_COMPUTE_BIT | (graphics ? VK_QUEUE_GRAPHICS_BIT : 0);
    while (family < n && (queues[family].queueFlags & wanted) != wanted) ++family;
    REQUIRE(family < n);
    float priority = 1;
    VkDeviceQueueCreateInfo qci = {INIT(DEVICE_QUEUE_CREATE_INFO), .queueFamilyIndex=family,
                                    .queueCount=1, .pQueuePriorities=&priority};
    VkDeviceCreateInfo dci = {INIT(DEVICE_CREATE_INFO), .pNext=&control,
                               .queueCreateInfoCount=1, .pQueueCreateInfos=&qci};
    VkDevice dev;
    VK(CreateDevice(gpu, &dci, NULL, &dev));
    LOAD(GetDeviceQueue); LOAD(CreateBuffer); LOAD(GetBufferMemoryRequirements);
    LOAD(AllocateMemory); LOAD(BindBufferMemory); LOAD(MapMemory);
    LOAD(CreateDescriptorSetLayout); LOAD(CreateDescriptorPool); LOAD(AllocateDescriptorSets);
    LOAD(UpdateDescriptorSets); LOAD(CreatePipelineLayout); LOAD(CreateShaderModule);
    LOAD(CreateComputePipelines); LOAD(CreateCommandPool); LOAD(AllocateCommandBuffers);
    LOAD(BeginCommandBuffer); LOAD(CmdBindPipeline); LOAD(CmdBindDescriptorSets);
    LOAD(CmdDispatch); LOAD(CmdPipelineBarrier); LOAD(EndCommandBuffer);
    LOAD(QueueSubmit); LOAD(QueueWaitIdle); LOAD(ResetCommandPool); LOAD(DestroyPipeline);
    LOAD(DestroyShaderModule); LOAD(DestroyCommandPool); LOAD(DestroyPipelineLayout);
    LOAD(DestroyDescriptorPool); LOAD(DestroyDescriptorSetLayout); LOAD(UnmapMemory);
    LOAD(DestroyBuffer); LOAD(FreeMemory); LOAD(DestroyDevice);
    VkQueue queue;
    GetDeviceQueue(dev, family, 0, &queue);
    VkBufferCreateInfo bi = {INIT(BUFFER_CREATE_INFO), .size=bytes, .usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    if (graphics) bi.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (bandwidth) bi.size = bw_width * bw_height * 4;
    if (draw) {
        bi.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        bi.size += draw_bytes;
    }
    VkBuffer buf;
    VK(CreateBuffer(dev, &bi, NULL, &buf));
    VkMemoryRequirements req;
    GetBufferMemoryRequirements(dev, buf, &req);
    VkPhysicalDeviceMemoryProperties mem;
    GetPhysicalDeviceMemoryProperties(gpu, &mem);
    uint32_t flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t i = 0;
    while (i < mem.memoryTypeCount && (!(req.memoryTypeBits & (1u<<i)) ||
           (mem.memoryTypes[i].propertyFlags & flags) != flags)) ++i;
    // Avoid streaming hundreds of full images through an uncached CPU mapping.
    // Only the bandwidth probe uses this buffer exclusively for readback.
    if (bandwidth) {
        const uint32_t cached = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        for (uint32_t j = 0; j < mem.memoryTypeCount; ++j) {
            if ((req.memoryTypeBits & (1u << j)) && (mem.memoryTypes[j].propertyFlags & cached) == cached) {
                i = j;
                break;
            }
        }
    }
    REQUIRE(i < mem.memoryTypeCount);
    VkMemoryAllocateInfo ai = {INIT(MEMORY_ALLOCATE_INFO), .allocationSize=req.size, .memoryTypeIndex=i};
    VkDeviceMemory alloc;
    VK(AllocateMemory(dev, &ai, NULL, &alloc));
    VK(BindBufferMemory(dev, buf, alloc, 0));
    void *mapped;
    VK(MapMemory(dev, alloc, 0, VK_WHOLE_SIZE, 0, &mapped));
    VkDescriptorSetLayoutBinding binding = {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo li = {INIT(DESCRIPTOR_SET_LAYOUT_CREATE_INFO), .bindingCount=1, .pBindings=&binding};
    VkDescriptorSetLayout sets;
    VK(CreateDescriptorSetLayout(dev, &li, NULL, &sets));
    VkDescriptorPoolSize poolSize = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    VkDescriptorPoolCreateInfo pi = {INIT(DESCRIPTOR_POOL_CREATE_INFO), .maxSets=1, .poolSizeCount=1, .pPoolSizes=&poolSize};
    VkDescriptorPool pool;
    VK(CreateDescriptorPool(dev, &pi, NULL, &pool));
    VkDescriptorSetAllocateInfo si = {INIT(DESCRIPTOR_SET_ALLOCATE_INFO), .descriptorPool=pool,
                                      .descriptorSetCount=1, .pSetLayouts=&sets};
    VkDescriptorSet set;
    VK(AllocateDescriptorSets(dev, &si, &set));
    VkDescriptorBufferInfo db = {buf, 0, bytes};
    VkWriteDescriptorSet write = {INIT(WRITE_DESCRIPTOR_SET), .dstSet=set, .descriptorCount=1,
                                  .descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo=&db};
    UpdateDescriptorSets(dev, 1, &write, 0, NULL);
    VkPipelineLayoutCreateInfo layoutInfo = {INIT(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount=1, .pSetLayouts=&sets};
    VkPipelineLayout layout;
    VK(CreatePipelineLayout(dev, &layoutInfo, NULL, &layout));
    VkShaderModule module = load_shader(CreateShaderModule, dev, "check.spv");
    VkCommandPoolCreateInfo poolInfo = {INIT(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex=family};
    VkCommandPool commands;
    VK(CreateCommandPool(dev, &poolInfo, NULL, &commands));
    VkCommandBufferAllocateInfo cmdInfo = {INIT(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool=commands, .commandBufferCount=1};
    VkCommandBuffer cmd;
    VK(AllocateCommandBuffers(dev, &cmdInfo, &cmd));
    if (graphics) {
        LOAD(GetPhysicalDeviceImageFormatProperties);
        VkImageFormatProperties format;
        VK(GetPhysicalDeviceImageFormatProperties(gpu, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TYPE_2D,
           VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 0, &format));
        int msaa = !!(format.sampleCounts & VK_SAMPLE_COUNT_4_BIT);
        if (!msaa) puts("4x resolve SKIP unsupported format sample count");
        check_rendering(get, instance, dev, queue, commands, cmd, &mem, buf, mapped, msaa, compare,
                        draw, bandwidth, alloc, queues[family].timestampValidBits, p->limits.timestampPeriod);
    }
    const uint32_t cases[][3] = {{16,1,0}, {32,1,0}, {48,1,0}, {64,1,0}, {16,256,0}, {16,1,32}, {16,1,64}};
    unsigned passed = bandwidth;
    for (unsigned c = 0; !bandwidth && c < sizeof(cases)/sizeof(cases[0]); ++c) {
        uint32_t kb = cases[c][0], size = cases[c][2];
        printf("sharedKiB=%u privateWords=%u requested=%u ", kb, cases[c][1], size);
        if (compare && kb > 32) {
            puts("SKIP comparison capped at 32 KiB");
            continue;
        }
        if (kb*1024 > p->limits.maxComputeSharedMemorySize ||
            (size && (!control.subgroupSizeControl || size < sizes.minSubgroupSize ||
                      size > sizes.maxSubgroupSize || !(sizes.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT)))) {
            puts("SKIP outside advertised limits");
            continue;
        }
        uint32_t data[] = {kb*256, cases[c][1], size};
        VkSpecializationMapEntry entries[] = {{0,0,4}, {1,4,4}, {2,8,4}};
        VkSpecializationInfo spec = {3, entries, sizeof(data), data};
        VkPipelineShaderStageRequiredSubgroupSizeCreateInfo required = {
            INIT(PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO), .requiredSubgroupSize=size};
        VkComputePipelineCreateInfo pipelineInfo = {INIT(COMPUTE_PIPELINE_CREATE_INFO), .layout=layout,
            .stage={INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .pNext=size ? &required : NULL,
                    .stage=VK_SHADER_STAGE_COMPUTE_BIT, .module=module, .pName="main", .pSpecializationInfo=&spec}};
        VkPipeline pipeline;
        VK(CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &pipelineInfo, NULL, &pipeline));
        VkCommandBufferBeginInfo begin = {INIT(COMMAND_BUFFER_BEGIN_INFO)};
        VK(BeginCommandBuffer(cmd, &begin));
        CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, NULL);
        CmdDispatch(cmd, groups, 1, 1);
        VkMemoryBarrier barrier = {INIT(MEMORY_BARRIER), .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,
                                    .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                           0, 1, &barrier, 0, NULL, 0, NULL);
        VK(EndCommandBuffer(cmd));
        VkSubmitInfo submit = {INIT(SUBMIT_INFO), .commandBufferCount=1, .pCommandBuffers=&cmd};
        for (int run = compare ? -10 : 0; run < (compare ? 100 : 5); ++run) {
            memset(mapped, 0, bytes);
            double start = now();
            VK(QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
            VK(QueueWaitIdle(queue));
            if (run >= 0) printf("%.3fms ", now()-start);
            for (i = 0; i < count; ++i) {
                uint32_t value = ((uint32_t *)mapped)[i];
                if (value != 0x81000000u) {
                    printf("FAIL lane=%u value=%08x\n", i, value);
                    return 1;
                }
            }
        }
        puts("PASS");
        ++passed;
        VK(ResetCommandPool(dev, commands, 0));
        DestroyPipeline(dev, pipeline, NULL);
    }
    DestroyCommandPool(dev, commands, NULL);
    DestroyShaderModule(dev, module, NULL);
    DestroyPipelineLayout(dev, layout, NULL);
    DestroyDescriptorPool(dev, pool, NULL);
    DestroyDescriptorSetLayout(dev, sets, NULL);
    UnmapMemory(dev, alloc);
    DestroyBuffer(dev, buf, NULL);
    FreeMemory(dev, alloc, NULL);
    DestroyDevice(dev, NULL);
    DestroyInstance(instance, NULL);
    REQUIRE(passed);
    return 0;
}
