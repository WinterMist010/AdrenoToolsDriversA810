"""Compile the actual U Android allocation answer, with host stand-ins for AHB."""
from pathlib import Path
import subprocess
import tempfile

source = Path("src/vulkan/runtime/vk_android.c").read_text()
start = source.index("   if (ahb_usage_props)", source.index("vk_android_get_ahb_image_properties("))
answer = source[start:source.index("\n   }", start) + 5]
# The vendor bit must never enter the shared import requirements or the probe.
assert source.count("ahb_vendor_usage_compressed") == answer.count("ahb_vendor_usage_compressed") == 1
fixture = """
#include <stdint.h>
#include <stddef.h>
#define AHARDWAREBUFFER_USAGE_CPU_READ_MASK 0xf
#define AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK 0xf0
enum { VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_TILING_LINEAR };
static uint64_t query(int tiling, uint64_t ahb_usage, uint64_t vendor, int output)
{
   struct { int tiling; } input = {tiling}, *info = &input;
   struct { uint64_t ahb_vendor_usage_compressed; } dev = {vendor}, *pdevice = &dev;
   struct { uint64_t androidHardwareBufferUsage; } result = {0}, *ahb_usage_props = output ? &result : NULL;
   (void)info;
""" + answer + """
   return result.androidHardwareBufferUsage;
}
int main(void)
{
   const uint64_t bit = 0x10000000;
   for (unsigned cpu = 0; cpu < 256; cpu++) {
      uint64_t usage = 0x300 | cpu;
      if (query(VK_IMAGE_TILING_LINEAR, usage, bit, 1) != usage) return 1;
      if (query(VK_IMAGE_TILING_OPTIMAL, usage, bit, 1) != (usage | (cpu ? 0 : bit))) return 2;
      if (query(VK_IMAGE_TILING_OPTIMAL, usage, 0, 1) != usage) return 3;
      if (query(VK_IMAGE_TILING_OPTIMAL, usage, bit, 0)) return 4;
   }
   return query(VK_IMAGE_TILING_OPTIMAL, 0x200, bit, 1) != 0x10000200;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "check"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-x", "c", "-", "-o", exe],
                   input=fixture, text=True, check=True)
    subprocess.run([exe], check=True)
print("Verified linear, optimal, CPU, no-vendor and absent AHB usage outputs")
