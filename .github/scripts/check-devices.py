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
names = {devices.get(key) for key in ids}
if None in names or len(names) != 1:
    raise SystemExit("Missing or inconsistent A810/812 device entries")
if sys.argv[1] == "upstream":
    name = names.pop()
    record = re.search(rf"\b{name}\s*=\s*([^;]+);", table)
    for field, value in dict(num_sp_cores=2, num_ccu=1, max_resident_waves=32,
                             has_fs_wave_pair_mode=True, gmem_tile_overhead_bytes=8192,
                             gmem_margin_percent=100, cs_shared_mem_size=65536).items():
        if not record or not re.search(rf"\.{field}\s*=\s*{value}\b", record[1]):
            raise SystemExit(f"{name}: expected {field}={value}")
print(f"Verified {len(entries)} chip IDs and A810/812 mappings")
