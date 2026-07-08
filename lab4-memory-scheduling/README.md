# Lab 4 — Memory Request Scheduling (ATLAS + BLISS)

Extends **Ramulator** (the SAFARI cycle-accurate DRAM simulator) with two memory
scheduling policies — **ATLAS** and **BLISS** — and evaluates them against the
provided FCFS / FRFCFS / FRFCFS_Cap baselines on multi-programmed workloads.

## What was implemented (`ramulator/src/Scheduler.h`, `Controller.h`)

- **ATLAS** — *Adaptive per-Thread Least-Attained-Service* (Kim et al., HPCA 2010).
  Each core accumulates attained service; every **10 M-cycle quantum** the total
  attained service is aged (`TotalAS = α·TotalAS + (1−α)·service`, **α = 0.875**)
  and threads are ranked ascending. Requests from the least-served thread win;
  ties fall back to FR-FCFS. A **T = 100 K-cycle** starvation threshold rescues
  long-waiting requests.
- **BLISS** — *Blacklisting* memory scheduler (Subramanian et al., ICCD 2014).
  A core is blacklisted once it is served **≥ 4** requests in a row
  (Blacklisting Threshold = 4); non-blacklisted cores are prioritized over
  blacklisted ones (ties → FR-FCFS). Blacklists clear every **10 K cycles**.

Both are added as new `Scheduler::Type` values with their own compare functions;
per-thread state is updated from `Controller::tick()` via `on_served()`. The
policy is selectable at runtime with a `scheduler = <NAME>` config line (no
recompile) — see `configs/DDR4-{FCFS,FRFCFS,FRFCFS_Cap,ATLAS,BLISS}.cfg`.

A one-line build fix (`#include <cstdint>` in `StatType.h`) makes the bundled
Ramulator compile on modern g++ (≥ 13).

## Verification / measured results (`results/lab4_scheduler_eval.txt`)

2-core multi-programmed workload `{high-mem-intensity, low-mem-intensity}`,
DDR4, 200 M instructions/core. **IT** = Σ per-core IPC (instruction throughput);
**MS** = max per-core slowdown vs running alone.

| Scheduler | Core0 (high) cyc | Core1 (low) cyc | IT | Max Slowdown |
|-----------|-----------------:|----------------:|------:|-------------:|
| FCFS | 416,056,876 | 67,635,473 | 3.4377 | 1.038 |
| FRFCFS | 400,411,743 | 67,425,351 | 3.4657 | 1.003 |
| FRFCFS_Cap | 400,775,887 | 67,922,572 | 3.4436 | 1.010 |
| **ATLAS** | 401,010,783 | **67,409,265** | 3.4657 | 1.003 |
| **BLISS** | 401,932,497 | 67,839,769 | 3.4457 | 1.009 |

FCFS is clearly worst on both throughput and fairness (row-buffer-oblivious).
FRFCFS/ATLAS/BLISS are close; ATLAS gives the **low-intensity core the best
cycle count** (67.41 M) — its least-attained-service ranking correctly favours
the lighter thread — while matching FRFCFS's throughput and slowdown. The
effects are modest because the workload has only two cores; ATLAS and BLISS are
designed for higher-contention many-core systems, and the *direction* of the
result (both beat FCFS, ATLAS improves the light thread) is as expected.

## Build & run

```bash
cd ramulator && make -j            # builds ./ramulator (needs g++ >= 5)
../scripts/download_traces.sh      # fetch the 110MB high-mem trace (gitignored)
./ramulator configs/DDR4-ATLAS.cfg --mode=cpu --stats out.stats \
    traces/high-mem-intensity.trace traces/low-mem-intensity.trace
../scripts/evaluate_schedulers.sh  # reproduce the table above
```

Built and evaluated on WSL2 Ubuntu with g++ 13. Ramulator is redistributed
under its own MIT license (`ramulator/LICENSE`); only `Scheduler.h`,
`Controller.h` and the `StatType.h` include were modified by us.
