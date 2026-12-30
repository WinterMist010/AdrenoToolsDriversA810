"""Summarize complete mesh runs, keeping equal weight per process."""
import sys
from statistics import median, quantiles
from collections import defaultdict

runs = []
for line in open(sys.argv[1]):
    if line.startswith("RUN "):
        runs.append((line.split()[1], {"direct": [], "task": []}))
    elif line.startswith(("direct ", "task ")):
        case, i, time = line.split()
        values = runs[-1][1][case]
        assert int(i) == len(values)
        values.append(float(time))

for case in ("direct", "task"):
    data = defaultdict(list)
    for mode, samples in runs:
        values = sorted(samples[case])
        assert len(values) == 80
        p99 = quantiles(values, n=100, method="inclusive")[98]
        data[mode].append((median(values), values[75], p99, values[79]))
    baseline = median(x[0] for x in data["old"])
    for mode, rows in data.items():
        mid, p95, p99, worst = map(median, zip(*rows))
        print(case, mode, f"{mid:.4f} {p95:.4f} {p99:.4f} {worst:.4f} {(mid/baseline-1)*100:+.1f}%",
              "runs", *(round(x[0], 4) for x in rows))
