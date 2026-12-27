# Adreno 810 mesh comparison

Phone 24115RA8EG, chip 0x44010000. The harness loaded each Android HAL directly
in a fresh ADB shell process with TU_MESH_EMULATION=true. No system changes.
All 37 measured process starts reported thermal status 0 and battery 32.0–32.1 °C.
GPU clocks and temperature were not continuously sampled. Power denotes the
requested KGSL policy. The pilot pair is excluded.

Each process ran direct mesh then task-driven mesh. Each submission recorded
eight overlapping draws of a full 64×64 grid, 128 groups per draw, eight quads
per group. Each task launches one mesh group with its cell offset in the payload.
The task path has one active mesh chunk, favorable to skipping empty blocks.
Each pass clears and reads back RGBA8. All 7,104 submissions including warmups
matched all 4,096 pixels. Solid color checks coverage. Repeated draws can mask
individual missing primitives. This does not test large dispatches or game FPS.

Times are host milliseconds from queue submit through queue idle including
the copy. Recording, verification and pipeline creation are excluded.
Each process discarded 16 warmups per path and measured 80 submissions per
path. Tables report medians across processes of each run's median and p95
(76th ordered sample). Lower is better.

| Policy | Path | perfU median | meshU median | Change | perfU p95 | meshU p95 |
|---|---|---:|---:|---:|---:|---:|
| Normal | Direct | 0.9633 | 0.9054 | −6.0% | 1.1146 | 1.1083 |
| Normal | Task | 2.2281 | 1.2461 | −44.1% | 2.4678 | 1.4272 |
| Maximum requested | Direct | 0.9426 | 0.8927 | −5.3% | 1.1696 | 1.1441 |
| Maximum requested | Task | 2.1528 | 1.2779 | −40.6% | 2.4467 | 1.4480 |

The task run medians never overlapped. Direct results varied more, including
a higher median of run maxima on meshU with maximum power requested
(2.1123 vs 1.3097 ms). Treat the small direct gain cautiously.

| meshU task controls, maximum requested | Median | p95 |
|---|---:|---:|
| Defaults | 1.2779 | 1.4480 |
| Serial scan (78 disabled) | 1.2874 | 1.4708 |
| Flat checks (77 disabled) | 2.1423 | 2.3988 |
| Both disabled | 2.0911 | 2.3704 |

Patch 77 accounts for most of the observed gain. Patch 78 has no clear
independent benefit here. Patch 79 remains enabled across meshU controls.

## Reproduction

Place the two archives as shown in build.sh and use an authorized phone.
Run from this directory. Normal uses six alternating pairs. The maximum
request matrix rotates five configurations through all five positions.

```bash
bash build.sh
POWER=false bash run.sh old new new old old new new old old new new old > normal.log
POWER=true bash run.sh old new serial flat both new serial flat both old serial flat both old new flat both old new serial both old new serial flat > matrix.log
python3 stats.py normal.log
python3 stats.py matrix.log
```

The saved [normal](normal.txt) and [matrix](matrix.txt) samples start at the
first RUN line. stats.py prints median, p95, median maximum, change vs old and run medians.

SHA-256 of perfU, meshU and the Android executable respectively

```
367ade44a01d18f288a94105ec2ba5e7d98e8fb3e258ee6fe149e583b8d2105b
d930c000a72f3513921263cf395a6037b3412dea884652b9bf1ab0f2f193d696
9c4d983090af748dad441cfcb3c74230dfc9b97b80388ebfae51a07a0178b2a7
```
