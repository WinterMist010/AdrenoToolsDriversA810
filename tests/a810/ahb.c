// One process per driver. Use the system loader or open a Mesa Android HAL.
#define _POSIX_C_SOURCE 200809L
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <hardware/hwvulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); exit(1); } } while (0)
#define VK(x) do { VkResult r = (x); if (r) { fprintf(stderr, "%s returned %d\n", #x, r); exit(1); } } while (0)
#define LOAD(f) PFN_vk##f f = (PFN_vk##f)get(instance, "vk" #f); REQUIRE(f)
#define INIT(type) .sType = VK_STRUCTURE_TYPE_##type
#include <vulkan/vulkan_android.h>
#include <vndk/hardware_buffer.h>
#include <sys/stat.h>
#include <inttypes.h>

static void buffers(void)
{
    void *lib = dlopen("libnativewindow.so", RTLD_NOW);
    REQUIRE(lib);
    const native_handle_t *(*handle)(const AHardwareBuffer *) =
        dlsym(lib, "AHardwareBuffer_getNativeHandle");
    REQUIRE(handle);
    // Pairs with and without Qualcomm vendor bit 28 for GPU, composer and CPU access.
    const unsigned usage[] = {0x300, 0x10000300, 0xb00, 0x10000b00, 0x332, 0x10000332};
    const unsigned format[] = {AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
        AHARDWAREBUFFER_FORMAT_R5G6B5_UNORM, AHARDWAREBUFFER_FORMAT_R16G16B16A16_FLOAT,
        AHARDWAREBUFFER_FORMAT_R10G10B10A2_UNORM};
    const unsigned dims[][2] = {{1280,720}, {1081,2411}};
    for (unsigned i=0; i<sizeof(format)/sizeof(*format); i++)
    for (unsigned j=0; j<sizeof(dims)/sizeof(*dims); j++)
    for (unsigned k=0; k<sizeof(usage)/sizeof(*usage); k++) {
        AHardwareBuffer_Desc d = {.width=dims[j][0], .height=dims[j][1], .layers=1,
                                  .format=format[i], .usage=usage[k]};
        AHardwareBuffer *b = NULL;
        int rc = AHardwareBuffer_allocate(&d, &b);
        printf("AHB fmt=%u size=%ux%u usage=%x rc=%d",format[i],d.width,d.height,usage[k],rc);
        if (!rc) {
            const native_handle_t *h = handle(b);
            REQUIRE(h && h->numFds>0 && h->numInts>=2);
            struct stat st;
            REQUIRE(!fstat(h->data[0], &st));
            AHardwareBuffer_describe(b, &d);
            const int *data = h->data+h->numFds;
            printf(" stride=%u bytes=%lld magic=%x flags=%x ubwc=%d", d.stride,
                   (long long)st.st_size, data[0], data[1], !!(data[1]&0x08000000));
            AHardwareBuffer_release(b);
        }
        puts("");
    }
    dlclose(lib);
}
int main(int argc, char **argv)
{
    setbuf(stdout, NULL);
    REQUIRE(argc <= 2);
    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr get;
    PFN_vkCreateInstance create;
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
    } else {
        void *lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        if (!lib) { fprintf(stderr, "%s\n", dlerror()); return 1; }
        get = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
        REQUIRE(get);
        create = (PFN_vkCreateInstance)get(NULL, "vkCreateInstance");
    }
    REQUIRE(get && create);
    VkApplicationInfo app = {INIT(APPLICATION_INFO), .pApplicationName="a810-check", .apiVersion=VK_API_VERSION_1_3};
    VkInstanceCreateInfo ci = {INIT(INSTANCE_CREATE_INFO), .pApplicationInfo=&app};
    VK(create(&ci, NULL, &instance));
    LOAD(EnumeratePhysicalDevices);
    LOAD(DestroyInstance);
    uint32_t n = 1;
    VkPhysicalDevice gpu;
    VK(EnumeratePhysicalDevices(instance, &n, &gpu));
    REQUIRE(n == 1);
    LOAD(GetPhysicalDeviceImageFormatProperties2);
    const VkFormat formats[] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R5G6B5_UNORM_PACK16,
        VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_A2B10G10R10_UNORM_PACK32};
    for (unsigned i=0; i<sizeof(formats)/sizeof(*formats); i++)
    // Color attachment, then sampled variants with optimal, mutable and linear layouts.
    for (unsigned mode=0; mode<4; mode++) {
        VkPhysicalDeviceExternalImageFormatInfo ext = {
            INIT(PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO),
            .handleType=VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID};
        VkPhysicalDeviceImageFormatInfo2 info = {INIT(PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2),
            .pNext=&ext, .type=VK_IMAGE_TYPE_2D, .format=formats[i],
            .tiling=mode==3 ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL,
            .flags=mode==2 ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0,
            .usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (mode ? VK_IMAGE_USAGE_SAMPLED_BIT : 0)};
        VkAndroidHardwareBufferUsageANDROID usage = {INIT(ANDROID_HARDWARE_BUFFER_USAGE_ANDROID)};
        VkExternalImageFormatProperties external = {INIT(EXTERNAL_IMAGE_FORMAT_PROPERTIES), .pNext=&usage};
        VkImageFormatProperties2 out = {INIT(IMAGE_FORMAT_PROPERTIES_2), .pNext=&external};
        VkResult result = GetPhysicalDeviceImageFormatProperties2(gpu, &info, &out);
        printf("VK fmt=%d mode=%u rc=%d usage=%" PRIx64 "\n",
               formats[i],mode,result,usage.androidHardwareBufferUsage);
    }
    DestroyInstance(instance,NULL);
    if (argc==1) buffers();
    return 0;
}
