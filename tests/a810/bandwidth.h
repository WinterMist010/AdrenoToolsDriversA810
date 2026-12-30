// GPU timestamps bracket rendering only. Every submission includes a separate
// readback, including warm-ups. Re-record to allow Turnip to learn across frames.
enum { bw_width = 1280, bw_height = 720 };

static void check_bandwidth(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkDevice dev,
                            VkQueue queue, VkCommandPool pool, VkCommandBuffer cmd,
                            VkBuffer buf, const uint32_t *pixels, VkImage *images, VkImageView *views,
                            int msaa, int compare, VkDeviceMemory readback, uint32_t timestamp_bits, float timestamp_period)
{
    LOAD(InvalidateMappedMemoryRanges);
    LOAD(CreatePipelineLayout); LOAD(CreateShaderModule); LOAD(CreateGraphicsPipelines);
    LOAD(CreateQueryPool); LOAD(CmdResetQueryPool); LOAD(CmdWriteTimestamp); LOAD(GetQueryPoolResults);
    LOAD(BeginCommandBuffer); LOAD(CmdPipelineBarrier); LOAD(CmdBeginRendering); LOAD(CmdBindPipeline);
    LOAD(CmdPushConstants); LOAD(CmdSetScissor); LOAD(CmdDraw); LOAD(CmdEndRendering);
    LOAD(CmdCopyImageToBuffer); LOAD(EndCommandBuffer); LOAD(QueueSubmit); LOAD(QueueWaitIdle);
    LOAD(ResetCommandPool); LOAD(DestroyPipeline); LOAD(DestroyShaderModule);
    LOAD(DestroyPipelineLayout); LOAD(DestroyQueryPool);
    REQUIRE(timestamp_bits && timestamp_bits <= 64 && timestamp_period > 0);
    const uint64_t tick_mask = UINT64_MAX >> (64 - timestamp_bits);
    VkQueryPoolCreateInfo qi = {INIT(QUERY_POOL_CREATE_INFO), .queryType=VK_QUERY_TYPE_TIMESTAMP, .queryCount=2};
    VkQueryPool queries;
    VK(CreateQueryPool(dev, &qi, NULL, &queries));
    VkPushConstantRange push = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8};
    VkPipelineLayoutCreateInfo li = {INIT(PIPELINE_LAYOUT_CREATE_INFO),
        .pushConstantRangeCount=1, .pPushConstantRanges=&push};
    VkPipelineLayout layout;
    VK(CreatePipelineLayout(dev, &li, NULL, &layout));
    VkPipelineShaderStageCreateInfo stages[] = {
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_VERTEX_BIT,
         .module=load_shader(CreateShaderModule, dev, "bandwidth.vert.spv"), .pName="main"},
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_FRAGMENT_BIT,
         .module=load_shader(CreateShaderModule, dev, "bandwidth.frag.spv"), .pName="main"}};
    VkPipelineVertexInputStateCreateInfo vi = {INIT(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO)};
    VkPipelineInputAssemblyStateCreateInfo ia = {INIT(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO),
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport viewport = {0, 0, bw_width, bw_height, 0, 1};
    VkRect2D area = {{0,0}, {bw_width, bw_height}};
    VkPipelineViewportStateCreateInfo vp = {INIT(PIPELINE_VIEWPORT_STATE_CREATE_INFO),
        .viewportCount=1, .pViewports=&viewport, .scissorCount=1};
    VkDynamicState scissor = VK_DYNAMIC_STATE_SCISSOR;
    VkPipelineDynamicStateCreateInfo dyn = {INIT(PIPELINE_DYNAMIC_STATE_CREATE_INFO),
        .dynamicStateCount=1, .pDynamicStates=&scissor};
    VkPipelineRasterizationStateCreateInfo rs = {INIT(PIPELINE_RASTERIZATION_STATE_CREATE_INFO),
        .lineWidth=1.0f};
    VkPipelineMultisampleStateCreateInfo ms = {INIT(PIPELINE_MULTISAMPLE_STATE_CREATE_INFO)};
    VkPipelineColorBlendAttachmentState rgba = {.colorWriteMask=0xf, .srcColorBlendFactor=VK_BLEND_FACTOR_ONE,
        .dstColorBlendFactor=VK_BLEND_FACTOR_ONE, .srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE};
    VkPipelineColorBlendStateCreateInfo blend = {INIT(PIPELINE_COLOR_BLEND_STATE_CREATE_INFO),
        .attachmentCount=1, .pAttachments=&rgba};
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo rendering = {INIT(PIPELINE_RENDERING_CREATE_INFO),
        .colorAttachmentCount=1, .pColorAttachmentFormats=&format};
    VkGraphicsPipelineCreateInfo info = {INIT(GRAPHICS_PIPELINE_CREATE_INFO), .pNext=&rendering,
        .stageCount=2, .pStages=stages, .pVertexInputState=&vi, .pInputAssemblyState=&ia,
        .pViewportState=&vp, .pRasterizationState=&rs, .pMultisampleState=&ms,
        .pColorBlendState=&blend, .pDynamicState=&dyn, .layout=layout};
    const struct { const char *name; unsigned draws, resolve, add, overlap; } cases[] = {
        {"single-1", 1, 0, 0, 0}, {"single-8", 8, 0, 0, 0},
        {"blend-8", 8, 0, 1, 1}, {"blend-strips", 8, 0, 1, 0},
        {"resolve-1", 1, 1, 0, 0}, {"resolve-8", 8, 1, 0, 0},
    };
    unsigned completed = 0;
    for (unsigned c = 0; c < sizeof(cases)/sizeof(cases[0]); ++c) {
        unsigned resolve = cases[c].resolve, draws = cases[c].draws, add = cases[c].add;
        if (resolve && !msaa) continue;
        rgba.blendEnable = add;
        ms.rasterizationSamples = resolve ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
        VkPipeline pipeline;
        VK(CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &info, NULL, &pipeline));
        for (unsigned run = 0; run < (compare ? 110 : 5); ++run) {
            VkCommandBufferBeginInfo begin = {INIT(COMMAND_BUFFER_BEGIN_INFO)};
            VK(BeginCommandBuffer(cmd, &begin));
            CmdResetQueryPool(cmd, queries, 0, 2);
            VkImageMemoryBarrier barrier = {INIT(IMAGE_MEMORY_BARRIER),
                .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
                .subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
                .newLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT};
            for (unsigned i = 0; i <= resolve; ++i) {
                barrier.image = images[i];
                CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                   0, 0, NULL, 0, NULL, 1, &barrier);
            }
            VkRenderingAttachmentInfo color = {INIT(RENDERING_ATTACHMENT_INFO),
                .imageView=views[resolve], .imageLayout=barrier.newLayout,
                .resolveMode=resolve ? VK_RESOLVE_MODE_AVERAGE_BIT : VK_RESOLVE_MODE_NONE,
                .resolveImageView=resolve ? views[0] : VK_NULL_HANDLE, .resolveImageLayout=barrier.newLayout,
                .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp=resolve ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE};
            VkRenderingInfo pass = {INIT(RENDERING_INFO), .renderArea=area, .layerCount=1,
                .colorAttachmentCount=1, .pColorAttachments=&color};
            CmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries, 0);
            CmdBeginRendering(cmd, &pass);
            CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            uint32_t params[] = {run + 256*c, add ? 0x001f1f1fu : 0x00ffffffu};
            CmdPushConstants(cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(params), params);
            for (unsigned i = 0; i < draws; ++i) {
                VkRect2D rect = area;
                if (!cases[c].overlap) {
                    rect.extent.width = bw_width / draws;
                    rect.offset.x = i * rect.extent.width;
                }
                CmdSetScissor(cmd, 0, 1, &rect);
                CmdDraw(cmd, 3, 1, 0, 0);
            }
            CmdEndRendering(cmd);
            CmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 1);
            barrier.image = images[0];
            barrier.oldLayout = barrier.newLayout;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               0, 0, NULL, 0, NULL, 1, &barrier);
            VkBufferImageCopy copy = {.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                      .imageExtent={bw_width, bw_height, 1}};
            CmdCopyImageToBuffer(cmd, images[0], barrier.newLayout, buf, 1, &copy);
            VkMemoryBarrier host = {INIT(MEMORY_BARRIER), .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,
                                    .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                               0, 1, &host, 0, NULL, 0, NULL);
            VK(EndCommandBuffer(cmd));
            VkSubmitInfo submit = {INIT(SUBMIT_INFO), .commandBufferCount=1, .pCommandBuffers=&cmd};
            VK(QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
            VK(QueueWaitIdle(queue));
            uint64_t ticks[2];
            VK(GetQueryPoolResults(dev, queries, 0, 2, sizeof(ticks), ticks, sizeof(*ticks), VK_QUERY_RESULT_64_BIT));
            uint64_t elapsed = (ticks[1] - ticks[0]) & tick_mask;
            REQUIRE(elapsed);
            VkMappedMemoryRange range = {INIT(MAPPED_MEMORY_RANGE), .memory=readback, .size=VK_WHOLE_SIZE};
            VK(InvalidateMappedMemoryRanges(dev, 1, &range));
            for (unsigned y = 0; y < bw_height; ++y) {
                for (unsigned x = 0; x < bw_width; ++x) {
                    uint32_t v = (x + 4096*y + params[0]) * 2654435761u;
                    uint32_t expected = 0xff000000u | (((v ^ (v >> 16)) & params[1]) * (cases[c].overlap ? draws : 1));
                    uint32_t got = pixels[y*bw_width + x];
                    if (got != expected) {
                        fprintf(stderr, "%s run=%u (%u,%u) got=%08x expected=%08x\n",
                                cases[c].name, run, x, y, got, expected);
                        exit(1);
                    }
                }
            }
            if (!compare || run >= 10)
                printf("bandwidth=%s %.6fms PASS\n", cases[c].name, elapsed * (double)timestamp_period / 1e6);
            VK(ResetCommandPool(dev, pool, 0));
        }
        DestroyPipeline(dev, pipeline, NULL);
        ++completed;
    }
    printf("bandwidth-complete cases=%u\n", completed);
    DestroyQueryPool(dev, queries, NULL);
    for (int i = 0; i < 2; ++i) DestroyShaderModule(dev, stages[i].module, NULL);
    DestroyPipelineLayout(dev, layout, NULL);
}
