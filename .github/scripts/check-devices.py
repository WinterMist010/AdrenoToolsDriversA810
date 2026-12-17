"""Check the generated Freedreno ID mappings and A81X topology."""
import collections
import re
import sys

table = sys.stdin.read()
entries = re.findall(r'\{\s*\{0,\s*(0x[\da-fA-F]+)\},\s*"[^"]+",\s*&(\w+)', table)
counts = collections.Counter(int(key, 16) for key, _ in entries)
duplicates = [hex(key) for key, count in counts.items() if count > 1]
if duplicates:
    raise SystemExit(f"Duplicate chip IDs: {duplicates}")
devices = {int(key, 16): name for key, name in entries}
ids = (0x44010000, 0x44010200, 0xffff44010000, 0xffff44010200)
if sys.argv[1] == "upstream":
    if any(key in devices for key in ids[:2]):
        raise SystemExit("Redundant KGSL entry shadows wildcard lookup")
    ids = ids[2:]
names = {devices.get(key) for key in ids}
if None in names or len(names) != 1:
    raise SystemExit("Missing or inconsistent A810/812 device entries")
if sys.argv[1] == "upstream":
    if 0xffff44030000 not in devices:
        raise SystemExit("Missing A825 device entry")
    records = dict(re.findall(r"struct fd_dev_info (\w+)\s*=\s*([^;]+);", table))
    for key in (0xffff44010000, 0xffff44030000):
        if not re.search(r"\.chip\s*=\s*8\b", records.get(devices[key], "")):
            raise SystemExit(f"Expected an A8XX record for {key:#x}")
    for name, record in records.items():
        if re.search(r"\.chip\s*=\s*8\b", record) and not re.search(
                r"\.supports_double_threadsize\s*=\s*False\b", record):
            raise SystemExit(f"{name}: THREAD128 must be disabled on A8XX")
    name = names.pop()
    record = records[name]
    for field, value in dict(num_sp_cores=1, num_ccu=1, max_waves=16, max_wg_waves=16,
                             num_slices=1, tile_align_w=32, tile_align_h=16, extra_pvtmem=True,
                             sysmem_vpc_attr_buf_size=32768, sysmem_vpc_pos_buf_size=12288,
                             sysmem_vpc_bv_pos_buf_size=20480, gmem_vpc_attr_buf_size=16384,
                             gmem_vpc_pos_buf_size=12288, gmem_vpc_bv_pos_buf_size=20480,
                             gmem_ccu_color_cache_fraction=3, gmem_ccu_depth_cache_fraction=0,
                             sysmem_ccu_color_cache_fraction=0, sysmem_ccu_depth_cache_fraction=0,
                             has_ray_intersection=False, has_subpass_fence=True,
                             has_fs_tex_prefetch=False, gmem_size=576 * 1024,
                             gmem_per_ccu_color_cache_size=16 * 1024,
                             gmem_per_ccu_depth_cache_size=256 * 1024,
                             sysmem_per_ccu_color_cache_size=128 * 1024,
                             sysmem_per_ccu_depth_cache_size=256 * 1024,
                             has_fs_wave_pair_mode=True, gmem_tile_overhead_bytes=8192,
                             gmem_margin_percent=100, cs_shared_mem_size=32768).items():
        if not re.search(rf"\.{field}\s*=\s*{value}\b", record):
            raise SystemExit(f"{name}: expected {field}={value}")
print(f"Verified {len(entries)} chip IDs and A810/812 mappings")
