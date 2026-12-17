"""Opt into the previous A81x tile alignment after the base stack."""
from pathlib import Path

path = Path("src/freedreno/common/freedreno_devices.py")
text = path.read_text()
prefix = """        ), a8xx_810],
        gmem_size = 576 * 1024,
        num_ccu = 1,
        num_slices = 1,
"""
old = prefix + "        tile_align_w = 32,\n        tile_align_h = 16,\n"
new = prefix + "        tile_align_w = 64,\n        tile_align_h = 32,\n"
if text.count(prefix) != 1 or text.count(old) + text.count(new) != 1:
    raise SystemExit("Unexpected A81x tile configuration")
if old in text:
    path.write_text(text.replace(old, new))
    print("Applied A81x 64x32 tiles")
else:
    print("A81x 64x32 tiles already applied")
