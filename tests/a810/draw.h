// Keep inputs outside the 64x64 readback region. Vulkan guarantees UBO and
// SSBO offset alignment requirements no greater than 256 bytes.
enum { draw_count = 32 * 32, stride = 256, draw_bytes = 4 * stride + 12 };

static void check_draws(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkDevice dev,
                        VkQueue queue, VkCommandPool pool, VkCommandBuffer cmd,
                        VkBuffer buf, void *mapped, VkImage image, VkImageView view, int compare)
{
    LOAD(CreateDescriptorSetLayout); LOAD(CreateDescriptorPool); LOAD(AllocateDescriptorSets);
    LOAD(UpdateDescriptorSets); LOAD(CreatePipelineLayout); LOAD(CreateShaderModule);
    LOAD(CreateGraphicsPipelines); LOAD(BeginCommandBuffer); LOAD(CmdPipelineBarrier);
    LOAD(CmdBeginRendering); LOAD(CmdBindPipeline); LOAD(CmdBindDescriptorSets);
    LOAD(CmdBindIndexBuffer); LOAD(CmdDrawIndexed); LOAD(CmdEndRendering);
    LOAD(CmdCopyImageToBuffer); LOAD(EndCommandBuffer); LOAD(QueueSubmit); LOAD(QueueWaitIdle);
    LOAD(ResetCommandPool); LOAD(DestroyPipeline); LOAD(DestroyShaderModule);
    LOAD(DestroyPipelineLayout); LOAD(DestroyDescriptorPool); LOAD(DestroyDescriptorSetLayout);

    // Two frame tints, two materials, then indices for a quad.
    const float colors[4][4] = {{1,0,0,0}, {0,0,1,0}, {0,0,0,1}, {0,1,0,1}};
    const uint16_t indices[] = {0, 1, 2, 2, 3, 0};
    char *inputs = (char *)mapped + bytes;
    for (unsigned i = 0; i < 4; ++i)
        memcpy(inputs + i * stride, colors[i], sizeof(colors[i]));
    memcpy(inputs + 4 * stride, indices, sizeof(indices));

    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1},
                                    {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, draw_count}};
    VkDescriptorSetLayout layouts[2];
    for (int i = 0; i < 2; ++i) {
        VkDescriptorSetLayoutBinding binding = {0, sizes[i].type, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
        VkDescriptorSetLayoutCreateInfo info = {INIT(DESCRIPTOR_SET_LAYOUT_CREATE_INFO),
            .bindingCount=1, .pBindings=&binding};
        VK(CreateDescriptorSetLayout(dev, &info, NULL, &layouts[i]));
    }
    VkDescriptorPoolCreateInfo pool_info = {INIT(DESCRIPTOR_POOL_CREATE_INFO),
        .maxSets=draw_count+1, .poolSizeCount=2, .pPoolSizes=sizes};
    VkDescriptorPool descriptors;
    VK(CreateDescriptorPool(dev, &pool_info, NULL, &descriptors));
    VkDescriptorSetLayout set_layouts[draw_count+1];
    set_layouts[0] = layouts[0];
    for (unsigned i = 1; i <= draw_count; ++i) set_layouts[i] = layouts[1];
    VkDescriptorSetAllocateInfo sets_info = {INIT(DESCRIPTOR_SET_ALLOCATE_INFO),
        .descriptorPool=descriptors, .descriptorSetCount=draw_count+1, .pSetLayouts=set_layouts};
    VkDescriptorSet sets[draw_count+1];
    VK(AllocateDescriptorSets(dev, &sets_info, sets));
    VkDescriptorBufferInfo buffer = {buf, bytes, sizeof(colors[0])};
    VkWriteDescriptorSet write = {INIT(WRITE_DESCRIPTOR_SET), .dstSet=sets[0],
        .descriptorCount=1, .descriptorType=sizes[0].type, .pBufferInfo=&buffer};
    UpdateDescriptorSets(dev, 1, &write, 0, NULL);

    VkPipelineLayoutCreateInfo layout_info = {INIT(PIPELINE_LAYOUT_CREATE_INFO),
        .setLayoutCount=2, .pSetLayouts=layouts};
    VkPipelineLayout layout;
    VK(CreatePipelineLayout(dev, &layout_info, NULL, &layout));
    VkPipelineShaderStageCreateInfo stages[] = {
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_VERTEX_BIT,
         .module=load_shader(CreateShaderModule, dev, "draw.vert.spv"), .pName="main"},
        {INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_FRAGMENT_BIT,
         .module=load_shader(CreateShaderModule, dev, "draw.frag.spv"), .pName="main"}};
    VkPipelineVertexInputStateCreateInfo vi = {INIT(PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO)};
    VkPipelineInputAssemblyStateCreateInfo ia = {INIT(PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO),
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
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
        .stageCount=2, .pStages=stages, .pVertexInputState=&vi, .pInputAssemblyState=&ia,
        .pViewportState=&vp, .pRasterizationState=&rs, .pMultisampleState=&ms,
        .pColorBlendState=&blend, .layout=layout};
    VkPipeline pipeline;
    VK(CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &info, NULL, &pipeline));

    write.descriptorType = sizes[1].type;
    for (unsigned run = 0; run < (compare ? 110 : 5); ++run) {
        memset(mapped, 0, bytes);
        double start = now();
        for (unsigned i = 0; i < draw_count; ++i) {
            write.dstSet = sets[i+1];
            buffer.offset = bytes + (2 + ((i + i/32 + run) & 1)) * stride;
            UpdateDescriptorSets(dev, 1, &write, 0, NULL);
        }
        double updated = now();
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
        CmdBindIndexBuffer(cmd, buf, bytes + 4 * stride, VK_INDEX_TYPE_UINT16);
        uint32_t offset = (run & 1) * stride;
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, sets, 1, &offset);
        for (unsigned i = 0; i < draw_count; ++i) {
            CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &sets[i+1], 0, NULL);
            CmdDrawIndexed(cmd, 6, 1, 0, 0, i);
        }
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
        double recorded = now();
        VkSubmitInfo submit = {INIT(SUBMIT_INFO), .commandBufferCount=1, .pCommandBuffers=&cmd};
        VK(QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        VK(QueueWaitIdle(queue));
        double done = now();
        for (unsigned i = 0; i < count; ++i) {
            unsigned green = ((i%64)/2 + i/128 + run) & 1;
            uint32_t expected = (offset ? 0xffff0000u : 0xff0000ffu) | (green * 0xff00u);
            uint32_t value = ((uint32_t *)mapped)[i];
            if (value != expected) {
                fprintf(stderr, "draw=verify run=%u pixel=%u got=%08x expected=%08x\n", run, i, value, expected);
                exit(1);
            }
        }
        if (!compare || run >= 10) {
            printf("draw=update1024 %.6fms PASS\n", updated-start);
            printf("draw=record1024 %.6fms PASS\n", recorded-updated);
            printf("draw=submit1024 %.6fms PASS\n", done-recorded);
        }
        VK(ResetCommandPool(dev, pool, 0));
    }
    DestroyPipeline(dev, pipeline, NULL);
    for (int i = 0; i < 2; ++i) DestroyShaderModule(dev, stages[i].module, NULL);
    DestroyPipelineLayout(dev, layout, NULL);
    DestroyDescriptorPool(dev, descriptors, NULL);
    for (int i = 0; i < 2; ++i) DestroyDescriptorSetLayout(dev, layouts[i], NULL);
}
