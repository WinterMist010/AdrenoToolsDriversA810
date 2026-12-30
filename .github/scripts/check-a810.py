"""Run against a patched Mesa checkout with -p pointing at generated a6xx.py."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
common = Path("src/freedreno/common")
sys.path.insert(0, str(common.resolve()))
import freedreno_devices as fd

# Exercise the actual generator, including multi-CCU multiplication.
for mode in ("sysmem", "gmem"):
    for capacity in (896, 895):
        override = fd.GPUProps()
        if mode == "gmem":
            # Increase 320 KiB per CCU to 448 KiB, keeping sysmem smaller.
            override.update(gmem_vpc_attr_buf_size=144 * 1024,
                            sysmem_per_ccu_depth_cache_size=128 * 1024)
        try:
            fd.A6xxGPUInfo(fd.CHIP.A8XX, [fd.a8xx_gen1, fd.a8xx_vpc_cache_sm, override],
                          num_ccu=2, gmem_size=capacity * 1024, tile_align_w=32,
                          tile_align_h=16, tile_max_w=16384, tile_max_h=16384,
                          num_vsc_pipes=32, cs_shared_mem_size=32768,
                          wave_granularity=2, fibers_per_sp=4096)
        except ValueError as exc:
            if capacity != 895 or f"A8XX {mode} caches need 917504" not in str(exc):
                raise
        else:
            if capacity != 896:
                raise SystemExit(f"Accepted oversized {mode} reservation")

# Compare capacity and layout fields against the pristine pin for ALL devices.
pin = (root / "upstream_patches.sh").read_text().split('PINNED_MESA_REF="')[1].split('"')[0]
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    for name in ("freedreno_dev_info.py", "freedreno_devices.py"):
        (path / name).write_bytes(subprocess.check_output(["git", "show", f"{pin}:{common}/{name}"]))
    snapshot = """
import freedreno_devices as fd
fields = ('num_sp_cores', 'num_ccu', 'num_slices', 'tile_align_w', 'tile_align_h',
          'gmem_size', 'max_waves', 'max_wg_waves', 'cs_shared_mem_size')
for key, info in fd.s.gpus.items():
    layout = {k: v for k, v in vars(info.props).items() if 'vpc_' in k or 'ccu_' in k}
    # Adjust only the pristine reference for the shared A810/812 record.
    if pristine and key.chip_id in (0xffff44010000, 0xffff44010200):
        for mode in ("sysmem", "gmem"):
            layout[f"{mode}_vpc_attr_buf_size"] = 48 * 1024
            layout[f"{mode}_vpc_pos_buf_size"] = 16 * 1024
    print(key.chip_id, key.gpu_id, [getattr(info, k, None) for k in fields],
          sorted(layout.items()))
"""
    def records(folder):
        return subprocess.check_output([sys.executable, "-c", f"pristine = {folder == path}\n" + snapshot, "-p",
                                        str(Path(fd.args.import_path).resolve())], cwd=folder)
    if records(path) != records(common):
        raise SystemExit("Device IDs, topology or VPC/CCU layout differs from the reviewed Mesa layout")

    source = (common / "freedreno_dev_info.c").read_text()
    compare = source[source.index("static bool\ndev_id_compare"):].split("\n}", 1)[0] + "\n}"
    shader = Path("src/freedreno/vulkan/tu_shader.cc").read_text()
    setup = shader[shader.index("static VkResult\ntu_setup_pvtmem("):].split("\n}", 1)[0] + "\n}"
    (path / "mesa.inc").write_text(compare + "\n" + setup)
    subprocess.run(["g++", "-std=c++17", "-I", tmp, str(root / ".github/scripts/check-a810.cpp"),
                    "-o", str(path / "check")], check=True)
    subprocess.run([path / "check"], check=True)
print("Verified both layouts, pinned topology, fuse IDs and private-memory allocation retries")
