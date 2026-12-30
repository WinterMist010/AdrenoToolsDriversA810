"""Summarize a named column of positive per-frame durations in milliseconds."""
import csv
import math
from pathlib import Path
import statistics
import sys


def summarize(path, column):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        rows = csv.DictReader(stream)
        if not rows.fieldnames or rows.fieldnames.count(column) != 1:
            raise ValueError(f"{path}: expected one column named {column!r}")
        times = []
        for row in rows:
            try:
                value = float(row[column])
            except (ValueError, TypeError):
                raise ValueError(f"{path}:{rows.line_num}: missing or invalid duration") from None
            if not math.isfinite(value) or value <= 0:
                raise ValueError(f"{path}:{rows.line_num}: expected positive finite milliseconds")
            times.append(value)
    if not times:
        raise ValueError(f"{path}: no frames")
    times.sort()
    n = len(times)
    seconds = math.fsum(times) / 1000
    return [path.name, n, f"{seconds:.3f}", f"{statistics.median(times):.4f}",
            times[math.ceil(n * .95) - 1], times[math.ceil(n * .99) - 1], f"{n / seconds:.2f}"]


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit("Usage: python3 frame-times.py column_name run.csv [...]")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["file", "frames", "seconds", "median_ms", "p95_ms", "p99_ms", "avg_fps"])
    try:
        for filename in sys.argv[2:]:
            writer.writerow(summarize(Path(filename), sys.argv[1]))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
