# Lab 6 — Multicore and Cache Coherence (BONUS) — documented partial

This bonus lab extends the **Lab 2** simulator (L1/L2 caches + DRAM) into a
**4-core system with a MESI (Illinois) cache-coherence protocol**. It is
shipped here as a **documented partial**: the course-provided coherence test
programs are imported (`tests/`), and the required design is documented below,
but the full MESI implementation is not completed in this build.

## What the lab requires (from the handout)

1. **Functional multicore.** Four CPUs (0–3), each with a private pipeline,
   branch predictor and L1 I/D caches, sharing the L2 cache, L2 MSHRs and DRAM
   from Lab 2. New syscalls: `$v0=1/2/3` spawns a thread on CPU 1/2/3
   (fork-like, distinguishing parent/child via `$v1`); `$v0=11` is a console-out
   (`OUT (CPU n): <hex>`); `$v0=10` now halts only the current CPU; simulation
   ends when all four halt.
2. **Shell rewrite.** `shell.c/h` become modifiable; `rdump` must print all four
   CPUs' register state in the exact specified format, and no other output.
3. **MESI coherence.** Each L1 block carries one of Modified / Exclusive /
   Shared / Invalid. An invalidation-based protocol enforces the invariant "a
   block is either writable in ≤1 cache, or read-only in ≥1 caches". Loads and
   stores trigger the appropriate state transitions and inter-cache
   invalidations/transfers, coordinated at the shared L2, with the timing
   specified in the handout.

## Test programs (imported, `tests/`)

- `thread_tests/` — `test1.s`, `test2.s`, `parmatmult.s`: spawn threads on all
  four CPUs and exercise shared-memory coherence (parallel matrix multiply).
- `cache_tests/`, `long_tests/` — single-thread regressions (`fibonacci`,
  `primes`, `repmovs`) with expected `.reg` dumps, verifying the multicore
  simulator still runs single-threaded code identically (only CPU 0 active).

## Implementation plan (starting from Lab 2)

Replicate `Pipe_State` and the L1 caches into a `cpu[4]` array; add a per-block
MESI state field to the L1 `Cache`; add the spawn/console/halt syscalls in the
writeback stage; route every L1 miss and store-upgrade through the shared L2 as
a coherence transaction that (a) probes the other three L1s, (b) invalidates or
downgrades them, and (c) supplies the block, honouring the Lab 2 L2/DRAM timing;
drive all four pipelines per cycle and stop when every CPU has halted; rewrite
`rdump` for the four-CPU format.

The single-threaded correctness path (only CPU 0 running) reuses the fully
verified Lab 2 simulator directly, so the `long_tests` would pass as in Lab 2;
the remaining work is the MESI transaction engine and the multi-CPU driver.
