// Compile check.comp or ir3-pressure.comp with a range of specializations.
#include "shim.h"

int main(int argc, char **argv)
{
    REQUIRE(argc == 2 || (argc == 3 && !strcmp(argv[2], "--check-limit")));
    VkInstance instance;
    VkPhysicalDevice gpu;
    VkDevice dev = open_shim(&instance, &gpu);
    PFN_vkGetPipelineExecutableStatisticsKHR stats = (PFN_vkGetPipelineExecutableStatisticsKHR)
        vkGetDeviceProcAddr(dev, "vkGetPipelineExecutableStatisticsKHR");
    REQUIRE(stats);
    VkDescriptorSetLayoutBinding binding = {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo di = {INIT(DESCRIPTOR_SET_LAYOUT_CREATE_INFO), .bindingCount=1, .pBindings=&binding};
    VkDescriptorSetLayout set;
    VK(vkCreateDescriptorSetLayout(dev, &di, NULL, &set));
    VkPipelineLayoutCreateInfo li = {INIT(PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount=1, .pSetLayouts=&set};
    VkPipelineLayout layout;
    VK(vkCreatePipelineLayout(dev, &li, NULL, &layout));
    VkShaderModule module = load_shader(dev, argv[1]);
    const uint32_t shared[] = {256, 1024, 4096, 8192};
    const uint32_t scratch[] = {1, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 48, 64, 96, 128, 256, 16385, 1};
    const unsigned count = sizeof(scratch) / sizeof(scratch[0]);
    for (unsigned w = 0; w < sizeof(shared) / sizeof(shared[0]); ++w) {
        const uint32_t words = shared[w];
        // For check.comp also exceed the per-thread limit and retry a valid case.
        const unsigned cases = argc == 3 && w == 0 ? count : count - 2;
        for (unsigned i = 0; i < cases; ++i) {
            uint32_t values[] = {words, scratch[i], 0};
            VkSpecializationMapEntry entries[] = {{0,0,4}, {1,4,4}, {2,8,4}};
            VkSpecializationInfo spec = {3, entries, sizeof(values), values};
            VkComputePipelineCreateInfo pi = {INIT(COMPUTE_PIPELINE_CREATE_INFO), .layout=layout,
                .flags=VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR,
                .stage={INIT(PIPELINE_SHADER_STAGE_CREATE_INFO), .stage=VK_SHADER_STAGE_COMPUTE_BIT,
                        .module=module, .pName="main", .pSpecializationInfo=&spec}};
            VkPipeline pipeline = VK_NULL_HANDLE;
            VkResult result = vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &pi, NULL, &pipeline);
            printf("sharedWords=%u scratch=%u result=%d", words, scratch[i], result);
            if (scratch[i] > 16384) {
                REQUIRE(result < 0 && pipeline == VK_NULL_HANDLE);
                puts(" rejected");
                continue;
            }
            REQUIRE(result == VK_SUCCESS);
            VkPipelineExecutableInfoKHR info = {INIT(PIPELINE_EXECUTABLE_INFO_KHR), .pipeline=pipeline};
            VkPipelineExecutableStatisticKHR counters[64] = {0};
            uint32_t n = 64;
            for (unsigned j = 0; j < n; j++)
                counters[j].sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR;
            VK(stats(dev, &info, &n, counters));
            REQUIRE(n);
            for (unsigned j = 0; j < n; j++)
                if (counters[j].format == VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR)
                    printf(" %s=%" PRIu64, counters[j].name, counters[j].value.u64);
            puts("");
            vkDestroyPipeline(dev, pipeline, NULL);
        }
    }
    vkDestroyShaderModule(dev, module, NULL);
    vkDestroyPipelineLayout(dev, layout, NULL);
    vkDestroyDescriptorSetLayout(dev, set, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(instance, NULL);
}
