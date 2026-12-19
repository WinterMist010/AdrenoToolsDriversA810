"""Exercise the patched Turnip code with host command and allocation recorders."""
from pathlib import Path
import subprocess
import tempfile

src = Path("src/freedreno/vulkan")
cmd = (src / "tu_cmd_buffer.cc").read_text()
render = (src / "tu_pass.cc").read_text()
at = (src / "tu_autotune.cc").read_text()


def section(source, start, stop):
    i = source.index(start)
    return source[i:source.index(stop, i)]


def function(source, start):
    return section(source, start, "\n}") + "\n}\n"


with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    (out / "resolve.inc").write_text(
        function(render, "uint32_t\ntu_subpass_get_attachment_to_resolve(")
        + function(render, "uint32_t\ntu_subpass_get_attachment_to_unresolve(")
        + function(render, "static void\ntu_render_pass_bandwidth_config(")
        + function(cmd, "static bool\ntu_skip_empty_resolves(")
        + function(cmd, "template <chip CHIP>\nstatic void\ntu6_emit_sysmem_resolves(")
        + function(cmd, "template <chip CHIP>\nstatic void\ntu6_emit_sysmem_unresolves(")
        + function(at, "static bool\ntu_profile_dx("))
    (out / "metrics.inc").write_text(
        section(at, "enum class tu_autotune::algorithm", "union PACKED tu_autotune::packed_config_t"))
    (out / "allocation.inc").write_text(
        section(at, "   bool ready() const", "   rp_gpu_data &get_gpu_data()"))
    (out / "model.inc").write_text(
        section(at, "         uint64_t pass_pixel_count", "         uint64_t sysmem_bandwidth")
        + section(at, "         gmem_bandwidth = (gmem_bandwidth * 11", "         bool select_sysmem"))
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Werror", "-I", tmp,
                    str(Path(__file__).with_suffix(".cpp")), "-o", str(out / "check")], check=True)
    for option in ("off", "on"):
        subprocess.run([out / "check", option], check=True)
print("Verified sysmem commands, stencil traffic, tile costs, DX settings and autotune allocation")
