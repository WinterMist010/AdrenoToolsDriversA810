"""Write per-run host timings from A810_COMPARE=1 logs."""
import csv
from pathlib import Path
import re
from statistics import median
import sys


def summarize(path):
    lines = path.read_text(errors="replace").splitlines()
    if not lines or "compare=1" not in lines[0]:
        raise ValueError(f"{path}: expected a comparison log")
    settings = lines[0].split()
    samples = {}
    for line in lines:
        if not line.startswith(("resolve=", "draw=", "sharedKiB=")) or " SKIP " in line:
            continue
        if not line.endswith(" PASS"):
            raise ValueError(f"{path}: incomplete or failed case")
        fields = 3 if line.startswith("sharedKiB=") else 1
        case = " ".join(line.split()[:fields])
        samples.setdefault(case, []).extend(map(float, re.findall(r"(\d+\.\d+)ms", line)))
    if not any(case.startswith("sharedKiB=") for case in samples):
        raise ValueError(f"{path}: missing compute results")
    if "draw=1" in settings:
        for phase in ("update", "record", "submit"):
            if f"draw={phase}1024" not in samples:
                raise ValueError(f"{path}: missing draw {phase} results")
    for case, values in samples.items():
        values.sort()
        if len(values) != 100:
            raise ValueError(f"{path}: {case} has {len(values)} samples, expected 100")
        yield [path.name, settings[0], settings[-1], case, f"{median(values):.4f}", values[94], values[98]]


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("Usage: python3 summarize.py comparison-log.txt [...]")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["log", "driver", "power", "case", "median_ms", "p95_ms", "p99_ms"])
    for filename in sys.argv[1:]:
        writer.writerows(summarize(Path(filename)))
