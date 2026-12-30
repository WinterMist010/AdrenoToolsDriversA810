"""Compile and exercise the extracted Turnip heap helpers on the host."""
from pathlib import Path
import re
import subprocess
import tempfile


src = Path("src/freedreno/vulkan/tu_device.cc")
source = src.read_text()


def section(text, start, stop):
    begin = text.index(start)
    return text[begin:text.index(stop, begin)]


def function(text, start):
    begin = text.index(start)
    return text[begin:text.index("\n}", begin) + 2] + "\n"


# Keep the behavior under test tied to the implementation in tu_device.cc.
helpers = "".join(
    function(source, marker)
    for marker in (
        "static VkResult\ntu_heap_try_add(",
        "static VkResult\ntu_add_to_heap(",
        "static VkResult\ntu_alloc_heap_bo(",
        "VkResult\ntu_allocate_lazy_memory(",
    )
)
assert "align64(size, os_page_size)" in helpers
assert "vk_memory_budget_sub" in helpers

allocate = function(source, "tu_AllocateMemory(VkDevice")
imports = list(re.finditer(r"tu_bo_init_dmabuf\(", allocate))
assert len(imports) == 2, "expected both fd and AHardwareBuffer dmabuf paths"
for match in imports:
    tail = allocate[match.end():match.end() + 500]
    assert re.search(
        r"if\s*\(result == VK_SUCCESS\)\s*"
        r"result = tu_add_to_heap\(device, mem->bo\);", tail
    ), "imported BO is not charged through tu_add_to_heap"

init_memory = function(source, "_tu_init_memory(struct tu_device")
assert "tu_alloc_heap_bo(" in init_memory
lazy = function(source, "VkResult\ntu_allocate_lazy_memory(")
assert "tu_alloc_heap_bo(" in lazy
assert "tu_add_to_heap(" not in lazy
assert "tu_bo_finish(" not in lazy

with tempfile.TemporaryDirectory() as temp:
    out = Path(temp)
    (out / "heap.inc").write_text(helpers)
    exe = out / "check-heap"
    subprocess.run(
        ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", temp,
         str(Path(__file__).with_suffix(".cpp")), "-o", str(exe)],
        check=True,
    )
    subprocess.run([str(exe)], check=True)

print("Verified heap overflow, budget-before-BO, allocation rollback, KGSL size reconciliation, lazy cleanup, and imports")
