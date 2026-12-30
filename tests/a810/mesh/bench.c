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
#include <stdbool.h>
#include <string.h>
#include <time.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); exit(1); } } while (0)
#define VK(x) do { VkResult r = (x); if (r) { fprintf(stderr, "%s returned %d\n", #x, r); exit(1); } } while (0)
#define LOAD(f) PFN_vk##f f = (PFN_vk##f)get(instance, "vk" #f); REQUIRE(f)
#define INIT(type) .sType = VK_STRUCTURE_TYPE_##type
#ifdef PREFLIGHT
#define DIRECT_SHADER "preflight-direct.spv"
#define CHILD_SHADER "preflight-child.spv"
#define TASK_SHADER "preflight-task.spv"
#define MIXED_TASK_SHADER "preflight-task-mixed.spv"
#define ZERO_TASK_SHADER "preflight-task-zero.spv"
#define FRAG_SHADER "preflight-frag.spv"
#else
#define DIRECT_SHADER "direct.spv"
#define CHILD_SHADER "child.spv"
#define TASK_SHADER "task.spv"
#define MIXED_TASK_SHADER "task.spv"
#define ZERO_TASK_SHADER "task.spv"
#define FRAG_SHADER "frag.spv"
#endif
enum { side = 64, count = side * side, bytes = count * 4 };
#ifndef PREFLIGHT
enum { groups = 64 };

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}
#endif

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

#ifdef PREFLIGHT
static void check_preflight_image(const uint32_t *pixels, unsigned groups,
                                  bool zero, bool mixed)
{
    for (unsigned y = 0; y < 64; y++) {
        for (unsigned x = 0; x < 64; x++) {
            unsigned group = (y / 4) * 16 + x / 4;
            unsigned code = !zero && group < groups && group < 256 &&
                            (!mixed || group != 63) ? group + 1 : 0;
            uint32_t expected = code ? 0xff000000u | (code & 0xffu) |
                                      ((code >> 8) << 8) : 0;
            if (pixels[y * 64 + x] != expected) {
                fprintf(stderr,
                        "preflight mismatch zero-task=%u mixed-task=%u groups=%u at (%u,%u): "
                        "got %08x expected %08x\n",
                        zero, mixed, groups, x, y, pixels[y * 64 + x], expected);
                exit(1);
            }
        }
    }
}
#endif


int main(int argc, char **argv)
{
    setbuf(stdout, NULL);
#ifndef __ANDROID__
    (void) argv;
#endif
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
    VkPhysicalDeviceMeshShaderFeaturesEXT mesh = {INIT(PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT)};
    const char *ext = VK_EXT_MESH_SHADER_EXTENSION_NAME;
    const int graphics=1, msaa=0;
    VkPhysicalDeviceDynamicRenderingFeatures dynamic = {INIT(PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES), .pNext=&mesh};
    if (graphics) control.pNext = &dynamic;
    VkPhysicalDeviceFeatures2 features = {INIT(PHYSICAL_DEVICE_FEATURES_2), .pNext=&control};
    GetPhysicalDeviceFeatures2(gpu, &features);
    if (graphics) REQUIRE(dynamic.dynamicRendering);
    REQUIRE(mesh.meshShader && mesh.taskShader); mesh = (VkPhysicalDeviceMeshShaderFeaturesEXT){INIT(PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT),.meshShader=1,.taskShader=1};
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
    VkDeviceCreateInfo dci = {INIT(DEVICE_CREATE_INFO), .enabledExtensionCount=1,.ppEnabledExtensionNames=&ext, .pNext=&control,
                               .queueCreateInfoCount=1, .pQueueCreateInfos=&qci};
    VkDevice dev;
    VK(CreateDevice(gpu, &dci, NULL, &dev));
    LOAD(GetDeviceQueue); LOAD(CreateBuffer); LOAD(GetBufferMemoryRequirements);
    LOAD(AllocateMemory); LOAD(BindBufferMemory); LOAD(MapMemory);
    LOAD(UpdateDescriptorSets); LOAD(CreatePipelineLayout); LOAD(CreateShaderModule);
    LOAD(CreateCommandPool); LOAD(AllocateCommandBuffers); LOAD(DestroyPipeline);
    LOAD(DestroyShaderModule); LOAD(DestroyCommandPool);
    LOAD(DestroyDescriptorPool); LOAD(DestroyDescriptorSetLayout); LOAD(UnmapMemory);
    LOAD(DestroyBuffer); LOAD(FreeMemory); LOAD(DestroyDevice);
    VkQueue queue;
    GetDeviceQueue(dev, family, 0, &queue);
    VkBufferCreateInfo bi = {INIT(BUFFER_CREATE_INFO), .size=bytes, .usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    if (graphics) bi.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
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
    REQUIRE(i < mem.memoryTypeCount);
    VkMemoryAllocateInfo ai = {INIT(MEMORY_ALLOCATE_INFO), .allocationSize=req.size, .memoryTypeIndex=i};
    VkDeviceMemory alloc;
    VK(AllocateMemory(dev, &ai, NULL, &alloc));
    VK(BindBufferMemory(dev, buf, alloc, 0));
    void *mapped;
    VK(MapMemory(dev, alloc, 0, bi.size, 0, &mapped));
    VkCommandPoolCreateInfo poolInfo = {INIT(COMMAND_POOL_CREATE_INFO), .queueFamilyIndex=family};
    VkCommandPool commands;
    VK(CreateCommandPool(dev, &poolInfo, NULL, &commands));
    VkCommandBufferAllocateInfo cmdInfo = {INIT(COMMAND_BUFFER_ALLOCATE_INFO), .commandPool=commands, .commandBufferCount=1};
    VkCommandBuffer cmd;
    VK(AllocateCommandBuffers(dev, &cmdInfo, &cmd));
    const VkPhysicalDeviceMemoryProperties *memory=&mem;
    LOAD(CreateImage); LOAD(GetImageMemoryRequirements);
    LOAD(BindImageMemory); LOAD(CreateImageView); LOAD(BeginCommandBuffer);
    LOAD(CmdPipelineBarrier); LOAD(CmdBeginRendering); LOAD(CmdEndRendering);
    LOAD(CmdCopyImageToBuffer); LOAD(EndCommandBuffer); LOAD(QueueSubmit);
    LOAD(QueueWaitIdle); LOAD(ResetCommandPool); LOAD(DestroyImageView);
    LOAD(DestroyImage);
    _Static_assert(side * side * 4 == bytes, "readback size");
    const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImage images[2];
    VkDeviceMemory allocations[2];
    VkImageView views[2];
    for (int i = 0; i <= msaa; ++i) {
        VkImageCreateInfo info = {
            INIT(IMAGE_CREATE_INFO), .imageType=VK_IMAGE_TYPE_2D, .format=VK_FORMAT_R8G8B8A8_UNORM,
            .extent={side, side, 1}, .mipLevels=1, .arrayLayers=1,
            .samples=i ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT,
            .usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (i ? 0 : VK_IMAGE_USAGE_TRANSFER_SRC_BIT)};
        VK(CreateImage(dev, &info, NULL, &images[i]));
        VkMemoryRequirements req;
        GetImageMemoryRequirements(dev, images[i], &req);
        uint32_t type = 0;
        while (type < memory->memoryTypeCount &&
               (!(req.memoryTypeBits & (1u << type)) ||
                (memory->memoryTypes[type].propertyFlags &
                 (VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT)))) ++type;
        REQUIRE(type < memory->memoryTypeCount);
        VkMemoryAllocateInfo alloc = {INIT(MEMORY_ALLOCATE_INFO), .allocationSize=req.size, .memoryTypeIndex=type};
        VK(AllocateMemory(dev, &alloc, NULL, &allocations[i]));
        VK(BindImageMemory(dev, images[i], allocations[i], 0));
        VkImageViewCreateInfo view = {INIT(IMAGE_VIEW_CREATE_INFO), .image=images[i],
            .viewType=VK_IMAGE_VIEW_TYPE_2D, .format=info.format, .subresourceRange=range};
        VK(CreateImageView(dev, &view, NULL, &views[i]));
    }
    LOAD(CmdDrawMeshTasksEXT); LOAD(CreateGraphicsPipelines); LOAD(CmdBindPipeline);
    LOAD(DestroyPipelineLayout);
    VkPipelineLayoutCreateInfo li={INIT(PIPELINE_LAYOUT_CREATE_INFO)};
    VkPipelineLayout layout;
    VK(CreatePipelineLayout(dev,&li,NULL,&layout));
#ifdef PREFLIGHT
    for(int task=0;task<4;task++){
#else
    for(int task=0;task<2;task++){
#endif
    VkImage image=images[0];
    VkImageView view=views[0];
    VkPipelineShaderStageCreateInfo stages[] = {
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_MESH_BIT_EXT,.module=load_shader(CreateShaderModule,dev,task?CHILD_SHADER:DIRECT_SHADER),.pName="main"},
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_FRAGMENT_BIT,.module=load_shader(CreateShaderModule,dev,FRAG_SHADER),.pName="main"},
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO),.stage=VK_SHADER_STAGE_TASK_BIT_EXT,.module=task==1?load_shader(CreateShaderModule,dev,TASK_SHADER):task==2?load_shader(CreateShaderModule,dev,ZERO_TASK_SHADER):task==3?load_shader(CreateShaderModule,dev,MIXED_TASK_SHADER):VK_NULL_HANDLE,.pName="main"}};
    VkViewport viewport = {0, 0, 64, 64, 0, 1};
    VkRect2D area = {{0,0}, {64,64}};
    VkPipelineViewportStateCreateInfo vp = {INIT(PIPELINE_VIEWPORT_STATE_CREATE_INFO),
        .viewportCount=1, .pViewports=&viewport, .scissorCount=1, .pScissors=&area};
    VkPipelineRasterizationStateCreateInfo rs = {INIT(PIPELINE_RASTERIZATION_STATE_CREATE_INFO),
        .lineWidth=1.0f};
    VkPipelineMultisampleStateCreateInfo ms = {INIT(PIPELINE_MULTISAMPLE_STATE_CREATE_INFO),
        .rasterizationSamples=VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState rgba = {.colorWriteMask=0xf};
    VkPipelineColorBlendStateCreateInfo blend = {INIT(PIPELINE_COLOR_BLEND_STATE_CREATE_INFO),
        .attachmentCount=1, .pAttachments=&rgba};
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo rendering = {INIT(PIPELINE_RENDERING_CREATE_INFO),
        .colorAttachmentCount=1, .pColorAttachmentFormats=&format};
    VkGraphicsPipelineCreateInfo info = {INIT(GRAPHICS_PIPELINE_CREATE_INFO), .pNext=&rendering,
        .stageCount=2+(task != 0),.pStages=stages,
        .pViewportState=&vp, .pRasterizationState=&rs, .pMultisampleState=&ms,
        .pColorBlendState=&blend, .layout=layout};
    VkPipeline pipeline;
    VK(CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &info, NULL, &pipeline));
#ifdef PREFLIGHT
    static const unsigned cases[] = {1, 15, 16, 17, 63, 64, 65, 127, 128, 255, 256};
    unsigned case_count = task == 2 ? 1 : sizeof(cases) / sizeof(cases[0]);
    for (unsigned test = 0; test < case_count; test++) {
        unsigned groups = cases[test];
#else
    for(int run=-16;run<80;run++){
#endif
        memset(mapped,0,bytes);
        VkCommandBufferBeginInfo begin = {INIT(COMMAND_BUFFER_BEGIN_INFO)};
        VK(BeginCommandBuffer(cmd, &begin));
        VkImageMemoryBarrier barrier = {INIT(IMAGE_MEMORY_BARRIER), .image=image,
            .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
            .subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
            .newLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                           0, 0, NULL, 0, NULL, 1, &barrier);
        VkRenderingAttachmentInfo attachment = {INIT(RENDERING_ATTACHMENT_INFO), .imageView=view,
            .imageLayout=barrier.newLayout, .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp=VK_ATTACHMENT_STORE_OP_STORE};
        VkRenderingInfo pass = {INIT(RENDERING_INFO), .renderArea=area, .layerCount=1,
            .colorAttachmentCount=1, .pColorAttachments=&attachment};
        CmdBeginRendering(cmd, &pass);
        CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
#ifdef PREFLIGHT
        if (task == 2)
            CmdDrawMeshTasksEXT(cmd, 1, 1, 1);
        else
            CmdDrawMeshTasksEXT(cmd, groups, 1, 1);
#else
        for(int j=0;j<8;j++) CmdDrawMeshTasksEXT(cmd,128,1,1);
#endif
        CmdEndRendering(cmd);
        barrier.oldLayout = barrier.newLayout;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           0, 0, NULL, 0, NULL, 1, &barrier);
        VkBufferImageCopy copy = {.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                  .imageExtent={64, 64, 1}};
        CmdCopyImageToBuffer(cmd, image, barrier.newLayout, buf, 1, &copy);
        VkMemoryBarrier host = {INIT(MEMORY_BARRIER), .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,
                                .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                           0, 1, &host, 0, NULL, 0, NULL);
        VK(EndCommandBuffer(cmd));
#ifndef PREFLIGHT
        double recorded = now();
#endif
        VkSubmitInfo submit = {INIT(SUBMIT_INFO), .commandBufferCount=1, .pCommandBuffers=&cmd};
        VK(QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        VK(QueueWaitIdle(queue));
#ifndef PREFLIGHT
        double done = now();
#endif
#ifdef PREFLIGHT
            check_preflight_image(mapped, groups, task == 2, task == 3);
            VK(ResetCommandPool(dev,commands,0));
        }
        printf("preflight %s passed\n", task == 0 ? "direct" : task == 1 ? "task/payload" : task == 2 ? "zero-task" : "mixed-zero/task-payload");
#else
        for(unsigned i=0;i<count;i++) REQUIRE(((uint32_t*)mapped)[i]==0xffff00ff);
        if(run>=0) printf("%s %d %.6f\n",task?"task":"direct",run,done-recorded);
        VK(ResetCommandPool(dev,commands,0));
    }
#endif
    DestroyPipeline(dev,pipeline,NULL);
    for(int i=0;i<2+(task != 0);i++) DestroyShaderModule(dev,stages[i].module,NULL);
    }
    DestroyPipelineLayout(dev,layout,NULL);
    DestroyCommandPool(dev,commands,NULL);
    DestroyImageView(dev,views[0],NULL);
    DestroyImage(dev,images[0],NULL);
    FreeMemory(dev,allocations[0],NULL);
    UnmapMemory(dev,alloc);
    DestroyBuffer(dev,buf,NULL);
    FreeMemory(dev,alloc,NULL);
    DestroyDevice(dev,NULL);
    DestroyInstance(instance,NULL);
}
