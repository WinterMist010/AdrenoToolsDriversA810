"""Run the actual patched queue creation code against a recording KGSL stub."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory

src = Path("src/freedreno/vulkan").resolve()
code = (src / "tu_knl_kgsl.cc").read_text()
start = code.index("static int\nwnturnip_set_pwr_max_constraint(")
end = code.index("static void\nkgsl_submitqueue_close", start)
with TemporaryDirectory() as folder:
    path = Path(folder)
    (path / "queue.inc").write_text(code[start:end])
    run(["g++", "-std=c++17", "-Wall", "-Werror", "-I", folder, "-I", str(src),
         str(Path(__file__).with_suffix(".cpp")), "-o", str(path / "queue")], check=True)
    for case in ("off", "on", "reject", "oom", "property"):
        run([path / "queue", case], check=True)
print("Verified KGSL power request, disabled path, unsupported flag fallback and error handling")
