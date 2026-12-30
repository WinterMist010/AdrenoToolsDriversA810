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
    # Exercise the optional A810 policy without changing the base checkout.
    (out / src).mkdir(parents=True)
    for name in ("tu_autotune.cc", "tu_autotune.h"):
        (out / src / name).write_bytes((src / name).read_bytes())
    if "tu_a810_bandwidth_enabled(" not in at:
        patches = Path(__file__).resolve().parents[2] / "patches/bandwidth"
        for patch in sorted(patches.glob("*.patch")):
            subprocess.run(["git", "apply", patch], cwd=out, check=True)
    tuned = (out / src / "tu_autotune.cc").read_text()
    if "TU_A810_BLEND_RECOVERY" not in tuned:
        recovery = Path(__file__).resolve().parents[2] / "patches/recovery"
        for patch in sorted(recovery.glob("*.patch")):
            subprocess.run(["git", "apply", patch], cwd=out, check=True)
        tuned = (out / src / "tu_autotune.cc").read_text()
    (out / "history.inc").write_text(
        section(tuned, "template <typename T = double> class exponential_average", "/* An improvement over pure EMA")
        + section(tuned, "   struct bandwidth_algo {", "      render_mode get_optimal_mode(rp_history &history")
        + "};\n")
    (out / "decision.inc").write_text(
        section(tuned, "      if (a810_blend_recovery && tu_a810_track_blend", "      /* A81X perf:"))
    (out / "color.inc").write_text("".join(
        function(tuned, "static bool\ntu_a810_" + name + "(")
        for name in ("bandwidth_enabled", "color_pass", "discard_resolve", "light_color", "track_blend", "heavy_blend")))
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
print("Verified sysmem commands, stencil traffic, tile costs, A810 color policy and history, DX settings and autotune allocation")
