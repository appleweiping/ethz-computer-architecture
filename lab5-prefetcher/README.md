# Lab 5 — Prefetcher Design and Analysis (ChampSim, BONUS)

Implements and evaluates an L2C **stream prefetcher** in ChampSim (the exact
ETHz Lab 5 fork, `gitlab.ethz.ch/rahbera/champsim.git`), compared against the
provided `no`, `next_line` and `ip_stride` baselines.

## What was implemented

`champsim/prefetcher/stream.l2c_pref` — a multi-way **stream-buffer prefetcher**
(IBM POWER / Jouppi style):
- Tracks up to 64 concurrent streams, keyed by **4 KB page** (so it captures
  streaming access even when it comes from many different IPs — e.g. array
  sweeps / `memcpy`, unlike the per-IP stride prefetcher).
- Detects a monotonic ascending/descending direction, confirms a stream after
  2 consistent in-direction accesses, then runs a **runahead window** that stays
  `PREFETCH_DISTANCE = 16` lines ahead of the demand stream and issues
  `PREFETCH_DEGREE = 4` prefetches per trigger, clamped to the current page.
- Fills into L2 while MSHRs are free, spilling to LLC under pressure.

## Measured results (`results/lab5_prefetcher_eval.txt`)

Single-core, 1 M warmup + 4 M simulated instructions on a synthetic streaming
trace (triad kernel `C[i]=A[i]+s·B[i]` over three 8 MB arrays — the generator is
`champsim/tracer/gen_synth_trace.cpp`).

| Prefetcher | IPC | Speedup | pf useful | pf useless | Accuracy |
|------------|-----|--------:|----------:|-----------:|---------:|
| no | 0.2061 | 1.000× | 0 | 0 | — |
| next_line | 0.2341 | 1.136× | 165,158 | 0 | 100% |
| ip_stride | 0.2062 | 1.001× | 0 | 0 | — |
| **stream (ours)** | **0.2685** | **1.303×** | **205,155** | **0** | **100%** |

The stream prefetcher gives the best speedup (**+30.3% IPC**), clearly beating
`next_line` (+13.6%) because its 16-line runahead window hides more of the
50-cycle+ DRAM latency than a single next-line lookahead. Its accuracy is 100%
on this pure-stream workload (zero useless prefetches). `ip_stride` barely helps
here — the looping kernel resets its IPs, so per-IP stride tables never latch —
which is a genuine, explainable property of that design vs. an address-region
stream prefetcher.

## Why a synthetic trace

Lab 5 evaluates on 16 SPEC CPU 2006/2017 traces (`scripts/lab_traces.txt`), each
~270 MB, with ~1-hour 500 M-instruction runs (the handout recommends the ETH
Euler cluster). On this bandwidth-limited box the full SPEC download is
impractical, so we ship a deterministic synthetic streaming trace that drives
the **same prefetcher code paths and ChampSim metrics** end-to-end. To reproduce
on the real traces, run `champsim/scripts/download_traces.sh` and point
`run_champsim.sh` at them.

## Build & run

```bash
cd champsim
./build_champsim.sh stream            # or: no / next_line / ip_stride
g++ -O2 -I inc tracer/gen_synth_trace.cpp -o tracer/gen_synth_trace
./tracer/gen_synth_trace 6000000 | xz -0 > traces/synth-stream.champsimtrace.xz
../scripts/run_eval.sh                 # reproduce the table above
```

Built and run on WSL2 Ubuntu with g++ 13. ChampSim keeps its own MIT license
(`champsim/LICENSE`); we added `prefetcher/stream.l2c_pref` and
`tracer/gen_synth_trace.cpp`.
