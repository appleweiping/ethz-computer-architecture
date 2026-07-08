# Lab 1 — Simulating and Exploring Cache Behavior

Extends the course-provided 5-stage MIPS timing simulator to model L1
instruction and data caches, then explores the cache design space.

## Task 1 — Cache timing model

Added a generic set-associative cache (`src/cache.h`, `src/cache.c`) and wired
it into the pipeline (`src/pipe.c`):

| Cache | Size | Assoc | Block | Sets | Index bits | Miss latency |
|-------|------|-------|-------|------|------------|--------------|
| L1 I-cache | 8 KB | 4-way | 32 B | 64 | PC[10:5] | 50 cycles |
| L1 D-cache | 64 KB | 8-way | 32 B | 256 | addr[12:5] | 50 cycles |

- The **fetch** stage probes the I-cache every cycle; a miss stalls fetch for
  50 cycles, then fills the block (LRU replacement, MRU insertion).
- The **memory** stage probes the D-cache on every load/store; a miss stalls the
  pipeline for 50 cycles. Stores mark the block dirty; dirty evictions are
  modelled as instantaneous write-backs (per the handout).

### Correctness

The architectural output (all 32 registers, HI, LO, PC) must remain identical
to the no-cache baseline — only cycle counts change. Verified with the
course's own `run.py` harness over **all 92 provided test inputs**:

```
PASS (REGISTER CONTENTS OK): 92    ERRORS: 0    TESTS RUN: 92
```

Representative timing effect (base = no-cache baseline, cache = this simulator):

| Test | base cycles | cache cycles | I-hit | D-hit |
|------|-------------|--------------|-------|-------|
| inputs/long/primes.x | 2,995,487 | 3,098,085 | 100.00% | 99.54% |
| inputs/cache/test1.x | 524,294 | 934,042 | 100.00% | 93.75% |
| inputs/long/repmovs.x | 4,515 | 6,063 | 99.89% | 97.40% |

## Task 2 — Cache design-space exploration

`tools/sweep.py` sweeps geometry and policy (via `CA_*` environment variables
read by `pipe_init()`) over memory-exercising benchmarks and writes
`results/lab1_cache_sweep.csv`. Key measured findings:

- **Cache size** (primes.x): D-cache hit-rate climbs 55% → 99.5% as size goes
  4 KB → 64 KB, and cycles fall 13.1M → 3.1M. The working set fits between
  32 KB and 64 KB — a clear capacity cliff.
- **Block size**: larger blocks help spatial locality. random1.x drops from
  54,655 cycles (8 B) to 5,943 (128 B); primes.x D-hit rises 98.2% → 99.9%.
- **Associativity / replacement / insertion**: essentially flat for these
  benchmarks — once the working set fits, there are no conflict misses for a
  smarter policy to eliminate. LRU/MRU/RANDOM/FIFO and MRU/LIP/BIP all tie.
  (LIP/BIP would only pay off on thrashing access patterns larger than the
  cache, as in Qureshi et al., ISCA 2007.)

## Build & run

```bash
make                 # builds ./sim
make run             # runs run.py over all inputs (needs ./basesim; see below)
python3 tools/sweep.py   # Task 2 sweep -> results/lab1_cache_sweep.csv
```

`make run` compares against `./basesim`. Build the baseline from the imported
skeleton (first git commit) to reproduce the register-correctness check.
Runs on Linux/WSL2 with `gcc` + `python3`.
