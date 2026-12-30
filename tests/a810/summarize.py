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
    bandwidth = "bandwidth=1" in settings
    samples = {}
    if bandwidth:
        markers = [re.fullmatch(r"bandwidth-complete cases=(\d+)", line) for line in lines]
        markers = [match for match in markers if match]
        if len(markers) != 1 or int(markers[0].group(1)) <= 0:
            raise ValueError(f"{path}: missing or invalid bandwidth-complete marker")
        expected_cases = int(markers[0].group(1))
        for line in lines:
            if not line.startswith("bandwidth=") or " SKIP " in line:
                continue
            match = re.fullmatch(r"bandwidth=(\S+) (\d+\.\d+)ms PASS", line)
            if not match:
                raise ValueError(f"{path}: incomplete or failed bandwidth case")
            samples.setdefault(f"bandwidth={match.group(1)}", []).append(float(match.group(2)))
        if len(samples) != expected_cases:
            raise ValueError(f"{path}: marker reports {expected_cases} cases, found {len(samples)}")
    else:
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


def recovery_logs(trace):
    lines = trace.read_text(errors="replace").splitlines()
    header = ("A810_RECOVERY_TRACE 1 profile=native rounds=3 "
              "C=80+81 T=80+81+82 R=T+TU_A810_BLEND_RECOVERY=false")
    if not lines or lines[0] != header:
        raise ValueError(f"{trace}: invalid recovery trace header")
    if len(lines) != 10:
        raise ValueError(f"{trace}: expected 9 completed traces, found {len(lines) - 1}")

    expected = {(round_no, row) for round_no in range(1, 4) for row in "CTR"}
    seen = set()
    log_paths = set()
    paths = []
    for line in lines[1:]:
        match = re.fullmatch(r"round=([1-3]) row=([CTR]) profile=native log=(.+)", line)
        if not match:
            raise ValueError(f"{trace}: malformed recovery trace: {line}")
        key = (int(match.group(1)), match.group(2))
        if key in seen:
            raise ValueError(f"{trace}: duplicate round/row trace: {key}")
        seen.add(key)
        path = Path(match.group(3))
        resolved = path.resolve()
        if resolved in log_paths:
            raise ValueError(f"{trace}: duplicate log path: {path}")
        log_paths.add(resolved)
        if not path.is_file():
            raise ValueError(f"{trace}: missing completed log: {path}")

        log_lines = path.read_text(errors="replace").splitlines()
        if not log_lines:
            raise ValueError(f"{path}: empty recovery log")
        settings = log_lines[0].split()
        row = match.group(2)
        expected_override = ["TU_A810_BLEND_RECOVERY=false"] if row == "R" else []
        actual_overrides = [item for item in settings if item.startswith("TU_")]
        if (settings[0] != row or "graphics=1" not in settings or
                "compare=1" not in settings or "draw=0" not in settings or
                "bandwidth=1" not in settings or "power=default" not in settings or
                "A810_ENGINE=" in " ".join(settings) or
                actual_overrides != expected_override):
            raise ValueError(f"{path}: not a clean native recovery-profile run for row {row}")
        paths.append(path)

    if seen != expected:
        missing = sorted(expected - seen)
        extra = sorted(seen - expected)
        raise ValueError(f"{trace}: recovery matrix mismatch; missing={missing}, extra={extra}")
    return paths


if __name__ == "__main__":
    recovery = len(sys.argv) >= 2 and sys.argv[1] == "--recovery"
    if recovery:
        if len(sys.argv) != 3:
            sys.exit("Usage: python3 summarize.py --recovery recovery-trace.txt")
        files = recovery_logs(Path(sys.argv[2]))
    else:
        if len(sys.argv) < 2:
            sys.exit("Usage: python3 summarize.py comparison-log.txt [...]")
        files = [Path(filename) for filename in sys.argv[1:]]
    rows = []
    for filename in files:
        rows.extend(summarize(filename))
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["log", "driver", "power", "case", "median_ms", "p95_ms", "p99_ms"])
    writer.writerows(rows)
