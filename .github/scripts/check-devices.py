"""Check the generated Freedreno ID mappings and A81X topology."""
import collections
from pathlib import Path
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
records = dict(re.findall(r"struct fd_dev_info (\w+)\s*=\s*([^;]+);", table))
expected = dict(
    chip=8, num_sp_cores=1, num_ccu=1, num_slices=1, num_vsc_pipes=32,
    tile_align_w=32, tile_align_h=16, cs_shared_mem_size=32 * 1024,
    max_waves=16, fibers_per_sp=4096, extra_pvtmem=True, gmem_size=576 * 1024,
    gmem_ccu_color_cache_fraction=3, gmem_ccu_depth_cache_fraction=0,
    sysmem_ccu_color_cache_fraction=0, sysmem_ccu_depth_cache_fraction=0,
    gmem_per_ccu_color_cache_size=16 * 1024, gmem_per_ccu_depth_cache_size=256 * 1024,
    sysmem_per_ccu_color_cache_size=128 * 1024, sysmem_per_ccu_depth_cache_size=256 * 1024,
    has_ray_intersection=False, has_fs_tex_prefetch=False,
)
for mode in ("sysmem", "gmem"):
    for part, kib in (("attr", 48), ("pos", 16), ("bv_pos", 20)):
        expected[f"{mode}_vpc_{part}_buf_size"] = kib * 1024

if sys.argv[1] == "upstream":
    if 0xffff44030000 not in devices:
        raise SystemExit("Missing A825 device entry")
    for key in (0xffff44010000, 0xffff44030000):
        if not re.search(r"\.chip\s*=\s*8\b", records.get(devices[key], "")):
            raise SystemExit(f"Expected an A8XX record for {key:#x}")
    for name, record in records.items():
        if re.search(r"\.chip\s*=\s*8\b", record) and not re.search(
                r"\.supports_double_threadsize\s*=\s*False\b", record):
            raise SystemExit(f"{name}: THREAD128 must be disabled on A8XX")
    expected.update(max_wg_waves=16, disable_concurrent_binning=True, vsc_unknown_0d08=0,
                    has_subpass_fence=True, storage_16bit=True, storage_8bit=True,
                    has_isam_v=True, has_fs_wave_pair_mode=True,
                    gmem_tile_overhead_bytes=8192, gmem_margin_percent=100)

name = names.pop()
record = records[name]
if re.search(r"\.enable_tp_ubwc_flag_hint\s*=\s*True\b", record):
    raise SystemExit("A81x has no TPL1_DBG_ECO_CNTL1 magic entry")
for field, value in expected.items():
    if not re.search(rf"\.{field}\s*=\s*{value}\b", record):
        raise SystemExit(f"{name}: expected {field}={value}")

# A zero in the device table used to select a nonzero fallback at emission.
cmd = Path(sys.argv[2]).read_text() if len(sys.argv) > 2 else None
for stage in ("ps", "vs", "cs", "hs", "ds", "gs"):
    field = f"sp_{stage}_hysteresis"
    for gpu, info in records.items():
        if not re.search(r"\.chip\s*=\s*8\b", info):
            continue
        value = 0 if gpu == name else (0xc00 if stage == "ps" else 0x400)
        if not re.search(rf"\.{field}\s*=\s*{value}\b", info):
            raise SystemExit(f"{gpu}: expected {field}={value}")
    if cmd is not None and f"{field.upper()}(CHIP, .dword = hp.{field})" not in cmd:
        raise SystemExit(f"Expected direct emission of {field}")
print(f"Verified {len(entries)} chip IDs and A810/812 mappings")
