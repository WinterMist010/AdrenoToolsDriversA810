// Native Turnip regression checks. Create resources without allocating image
// memory or submitting any work. Run with the disk cache disabled.
#include "shim.h"

static void image_limit(VkDevice dev, VkPhysicalDevice gpu)
{
    VkImageCreateInfo info = {INIT(IMAGE_CREATE_INFO), .imageType=VK_IMAGE_TYPE_2D,
        .format=VK_FORMAT_R32G32B32A32_SFLOAT, .extent={16384, 16384, 1}, .mipLevels=1,
        .arrayLayers=1, .samples=VK_SAMPLE_COUNT_1_BIT, .tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_SAMPLED_BIT};
    VkImageFormatProperties props;
    VK(vkGetPhysicalDeviceImageFormatProperties(gpu, info.format, info.imageType,
        info.tiling, info.usage, info.flags, &props));
    REQUIRE(props.maxExtent.width >= 16384 && props.maxExtent.height >= 16384);
    REQUIRE(props.maxResourceSize < (UINT64_C(1) << 32));
    VkImage image;
    REQUIRE(vkCreateImage(dev, &info, NULL, &image) == VK_ERROR_OUT_OF_DEVICE_MEMORY);
    info.extent.height = 1024;
    VK(vkCreateImage(dev, &info, NULL, &image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev, image, &req);
    REQUIRE(req.size >= 16384 * 1024 * 16 && req.size <= props.maxResourceSize);
    vkDestroyImage(dev, image, NULL);
    puts("Image over maxResourceSize rejected, smaller image accepted");
}

static void create(VkDevice dev, VkGraphicsPipelineCreateInfo *info, VkPipelineCache cache,
                   const char *label, VkResult expected, int hit)
{
    VkPipelineCreationFeedback feedback = {0};
    VkPipelineCreationFeedbackCreateInfo request = {INIT(PIPELINE_CREATION_FEEDBACK_CREATE_INFO),
        .pNext=info->pNext, .pPipelineCreationFeedback=&feedback};
    info->pNext = &request;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkResult result = vkCreateGraphicsPipelines(dev, cache, 1, info, NULL, &pipeline);
    info->pNext = request.pNext;
    printf("%s result=%d flags=%u\n", label, result, feedback.flags);
    REQUIRE(result == expected);
    if (result == VK_SUCCESS) {
        REQUIRE(feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT);
        REQUIRE(!!(feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT) == hit);
        vkDestroyPipeline(dev, pipeline, NULL);
    } else {
        REQUIRE(pipeline == VK_NULL_HANDLE);
    }
}

int main(void)
{
    VkInstance instance;
    VkPhysicalDevice gpu;
    VkDevice dev = open_shim(&instance, &gpu);
    image_limit(dev, gpu);
    VkPushConstantRange push = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8};
    VkPipelineLayoutCreateInfo li = {INIT(PIPELINE_LAYOUT_CREATE_INFO),
        .pushConstantRangeCount=1, .pPushConstantRanges=&push};
    VkPipelineLayout layout;
    VK(vkCreatePipelineLayout(dev, &li, NULL, &layout));
    VkPipelineShaderStageCreateInfo stages[] = {
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_VERTEX_BIT,
         .module=load_shader(dev, "bandwidth.vert.spv"), .pName="main"},
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_FRAGMENT_BIT,
         .module=load_shader(dev, "bandwidth.frag.spv"), .pName="main"}};
    VkPipelineVertexInputStateCreateInfo vi = {INIT(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO)};
    VkPipelineInputAssemblyStateCreateInfo ia = {INIT(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO),
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport viewport = {0, 0, 16, 16, 0, 1};
    VkRect2D area = {{0,0}, {16,16}};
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
        .stageCount=2, .pStages=stages, .pVertexInputState=&vi, .pInputAssemblyState=&ia,
        .pViewportState=&vp, .pRasterizationState=&rs, .pMultisampleState=&ms,
        .pColorBlendState=&blend, .layout=layout};

    VkPipelineCacheCreateInfo ci = {INIT(PIPELINE_CACHE_CREATE_INFO)};
    VkPipelineCache full, partial;
    VK(vkCreatePipelineCache(dev, &ci, NULL, &full));
    create(dev, &info, full, "cold", VK_SUCCESS, 0);
    create(dev, &info, full, "warm", VK_SUCCESS, 1);

    // Mesa returns a valid subset containing just one of the two stages.
    size_t size;
    VK(vkGetPipelineCacheData(dev, full, &size, NULL));
    REQUIRE(size > 1);
    void *data = malloc(--size);
    REQUIRE(data);
    REQUIRE(vkGetPipelineCacheData(dev, full, &size, data) == VK_INCOMPLETE);
    REQUIRE(size > sizeof(VkPipelineCacheHeaderVersionOne) + 4);
    ci.initialDataSize = size;
    ci.pInitialData = data;
    VK(vkCreatePipelineCache(dev, &ci, NULL, &partial));
    free(data);
    info.flags = VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT;
    create(dev, &info, partial, "partial, no compile", VK_PIPELINE_COMPILE_REQUIRED, 0);
    info.flags = 0;
    create(dev, &info, partial, "partial, complete", VK_SUCCESS, 0);
    create(dev, &info, partial, "completed", VK_SUCCESS, 1);
    create(dev, &info, VK_NULL_HANDLE, "internal", VK_SUCCESS, 0);
    create(dev, &info, VK_NULL_HANDLE, "internal warm", VK_SUCCESS, 0);
    vkDestroyPipelineCache(dev, partial, NULL);
    vkDestroyPipelineCache(dev, full, NULL);
    for (unsigned i = 0; i < 2; ++i)
        vkDestroyShaderModule(dev, stages[i].module, NULL);
    vkDestroyPipelineLayout(dev, layout, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(instance, NULL);
}
