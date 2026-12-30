// Reuse the probe's coherent buffer for a 64x64 RGBA8 readback.
// Zero draws intentionally exercise Turnip's small-pass sysmem fallback.
static void check_rendering(PFN_vkGetInstanceProcAddr get, VkInstance instance, VkDevice dev,
                            VkQueue queue, VkCommandPool pool, VkCommandBuffer cmd,
                            const VkPhysicalDeviceMemoryProperties *memory,
                            VkBuffer output, void *mapped, int msaa, int compare, int draw,
                            int bandwidth, VkDeviceMemory readback, uint32_t timestamp_bits, float timestamp_period)
{
    LOAD(CreateImage); LOAD(GetImageMemoryRequirements); LOAD(AllocateMemory);
    LOAD(BindImageMemory); LOAD(CreateImageView); LOAD(BeginCommandBuffer);
    LOAD(CmdPipelineBarrier); LOAD(CmdBeginRendering); LOAD(CmdEndRendering);
    LOAD(CmdCopyImageToBuffer); LOAD(EndCommandBuffer); LOAD(QueueSubmit);
    LOAD(QueueWaitIdle); LOAD(ResetCommandPool); LOAD(DestroyImageView);
    LOAD(DestroyImage); LOAD(FreeMemory);
    enum { side = 64 };
    _Static_assert(side * side * 4 == bytes, "readback size");
    const VkExtent3D extent = bandwidth ? (VkExtent3D){bw_width, bw_height, 1} : (VkExtent3D){side, side, 1};
    const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImage images[2];
    VkDeviceMemory allocations[2];
    VkImageView views[2];
    for (int i = 0; i <= msaa; ++i) {
        VkImageCreateInfo info = {
            INIT(IMAGE_CREATE_INFO), .imageType=VK_IMAGE_TYPE_2D, .format=VK_FORMAT_R8G8B8A8_UNORM,
            .extent=extent, .mipLevels=1, .arrayLayers=1,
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

    if (bandwidth)
        check_bandwidth(get, instance, dev, queue, pool, cmd, output, mapped, images, views,
                        msaa, compare, readback, timestamp_bits, timestamp_period);

    // Alternate empty and real resolves when available. Warm up each path ten times.
    const int paths = msaa ? 2 : 1;
    for (int run = 0; !bandwidth && run < (compare ? 110 * paths : 6); ++run) {
        const int resolve = msaa && (run & 1);
        VkCommandBufferBeginInfo begin = {INIT(COMMAND_BUFFER_BEGIN_INFO)};
        VK(BeginCommandBuffer(cmd, &begin));
        VkImageMemoryBarrier barrier = {
            INIT(IMAGE_MEMORY_BARRIER), .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED, .subresourceRange=range,
            .oldLayout=VK_IMAGE_LAYOUT_UNDEFINED, .newLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
        for (int i = 0; i <= resolve; ++i) {
            barrier.image = images[i];
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                               0, 0, NULL, 0, NULL, 1, &barrier);
        }
        // Leave slot 0 unused and vary both the color and slot 1 resolve mode.
        VkRenderingAttachmentInfo slots[2] = {
            {INIT(RENDERING_ATTACHMENT_INFO)},
            {INIT(RENDERING_ATTACHMENT_INFO), .imageView=views[resolve], .imageLayout=barrier.newLayout,
             .resolveMode=resolve ? VK_RESOLVE_MODE_AVERAGE_BIT : VK_RESOLVE_MODE_NONE,
             .resolveImageView=resolve ? views[0] : VK_NULL_HANDLE, .resolveImageLayout=barrier.newLayout,
             .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp=VK_ATTACHMENT_STORE_OP_STORE}};
        slots[1].clearValue.color.float32[run % 3] = 1.0f;
        slots[1].clearValue.color.float32[3] = 1.0f;
        VkRenderingInfo rendering = {INIT(RENDERING_INFO), .renderArea={{0, 0}, {side, side}},
            .layerCount=1, .colorAttachmentCount=2, .pColorAttachments=slots};
        CmdBeginRendering(cmd, &rendering);
        CmdEndRendering(cmd);
        barrier.image = images[0];
        barrier.oldLayout = barrier.newLayout;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           0, 0, NULL, 0, NULL, 1, &barrier);
        VkBufferImageCopy copy = {.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                  .imageExtent={side, side, 1}};
        CmdCopyImageToBuffer(cmd, images[0], barrier.newLayout, output, 1, &copy);
        VkMemoryBarrier host = {INIT(MEMORY_BARRIER), .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,
                                .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                           0, 1, &host, 0, NULL, 0, NULL);
        VK(EndCommandBuffer(cmd));
        VkSubmitInfo submit = {INIT(SUBMIT_INFO), .commandBufferCount=1, .pCommandBuffers=&cmd};
        memset(mapped, 0, bytes);
        double start = now();
        VK(QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        VK(QueueWaitIdle(queue));
        double elapsed = now() - start;
        const uint32_t expected = 0xff000000u | (0xffu << (8 * (run % 3)));
        for (unsigned i = 0; i < count; ++i) {
            uint32_t value = ((uint32_t *)mapped)[i];
            if (value != expected) {
                fprintf(stderr, "resolve=%d pixel=%u got=%08x expected=%08x\n", resolve, i, value, expected);
                exit(1);
            }
        }
        if (compare && run >= 10 * paths)
            printf("resolve=%d %.3fms PASS\n", resolve, elapsed);
        else if (!compare)
            printf("dynamic rendering %s color=%08x PASS\n", resolve ? "4x resolve" : "empty", expected);
        VK(ResetCommandPool(dev, pool, 0));
    }
    if (draw)
        check_draws(get, instance, dev, queue, pool, cmd, output, mapped, images[0], views[0], compare);
    for (int i = 0; i <= msaa; ++i) {
        DestroyImageView(dev, views[i], NULL);
        DestroyImage(dev, images[i], NULL);
        FreeMemory(dev, allocations[i], NULL);
    }
}
