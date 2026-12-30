// Common setup for the native Mesa no-op DRM tests. No queue submission.
#pragma once

#include <vulkan/vulkan.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); exit(1); } } while (0)
#define VK(x) do { VkResult r = (x); if (r != VK_SUCCESS) { fprintf(stderr, "%s: %d\n", #x, r); exit(1); } } while (0)
#define INIT(type) .sType = VK_STRUCTURE_TYPE_##type

static VkDevice open_shim(VkInstance *out, VkPhysicalDevice *physical)
{
    const char *preload = getenv("LD_PRELOAD");
    REQUIRE(preload && strstr(preload, "libfreedreno_noop_drm_shim.so"));
    REQUIRE(getenv("VK_DRIVER_FILES") && getenv("FD_CHIP_ID"));
    setbuf(stdout, NULL);
    VkApplicationInfo app = {INIT(APPLICATION_INFO), .pApplicationName="a810-ir3", .apiVersion=VK_API_VERSION_1_3};
    VkInstanceCreateInfo ci = {INIT(INSTANCE_CREATE_INFO), .pApplicationInfo=&app};
    VkInstance instance;
    VK(vkCreateInstance(&ci, NULL, &instance));
    uint32_t n = 1;
    VkPhysicalDevice gpu;
    VK(vkEnumeratePhysicalDevices(instance, &n, &gpu));
    REQUIRE(n == 1);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu, &props);
    printf("GPU=%s id=%x shared=%u\n", props.deviceName, props.deviceID, props.limits.maxComputeSharedMemorySize);
    REQUIRE(props.vendorID == 0x5143 && (props.deviceID == 0x44010000 || props.deviceID == 0x44010200));
    REQUIRE(props.limits.maxComputeSharedMemorySize == 32768);
    VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR exec = {
        INIT(PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR)};
    VkPhysicalDeviceFeatures2 f = {INIT(PHYSICAL_DEVICE_FEATURES_2), .pNext=&exec};
    vkGetPhysicalDeviceFeatures2(gpu, &f);
    REQUIRE(exec.pipelineExecutableInfo);
    VkPhysicalDeviceVulkan13Features features = {INIT(PHYSICAL_DEVICE_VULKAN_1_3_FEATURES),
        .dynamicRendering=VK_TRUE, .pipelineCreationCacheControl=VK_TRUE};
    exec.pNext = &features;
    const char *extension = VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME;
    float priority = 1;
    VkDeviceQueueCreateInfo q = {INIT(DEVICE_QUEUE_CREATE_INFO), .queueCount=1, .pQueuePriorities=&priority};
    VkDeviceCreateInfo dc = {INIT(DEVICE_CREATE_INFO), .pNext=&exec, .queueCreateInfoCount=1,
        .pQueueCreateInfos=&q, .enabledExtensionCount=1, .ppEnabledExtensionNames=&extension};
    VkDevice dev;
    VK(vkCreateDevice(gpu, &dc, NULL, &dev));
    *out = instance;
    *physical = gpu;
    return dev;
}

static VkShaderModule load_shader(VkDevice dev, const char *path)
{
    FILE *file = fopen(path, "rb");
    REQUIRE(file);
    uint32_t code[16384];
    size_t len = fread(code, 1, sizeof(code), file);
    REQUIRE(feof(file) && len && len % 4 == 0);
    fclose(file);
    VkShaderModuleCreateInfo si = {INIT(SHADER_MODULE_CREATE_INFO), .codeSize=len, .pCode=code};
    VkShaderModule module;
    VK(vkCreateShaderModule(dev, &si, NULL, &module));
    return module;
}
