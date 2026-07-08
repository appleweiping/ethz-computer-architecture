# Lab 2 — Memory Hierarchy (unified L2 cache + DRAM)

Extends the Lab 1 simulator: the constant 50-cycle L1 miss latency is replaced
by a variable latency produced by a **unified L2 cache** backed by a
**cycle-accurate FR-FCFS DRAM** main memory. Implemented in `src/memsys.c` /
`src/memsys.h`; the L1 fetch/memory stages issue requests into it and stall
until the block is filled.

## Modelled system (from the handout)

**Unified L2 cache** — 256 KB, 16-way, 32 B blocks (512 sets, index addr[13:5]),
true LRU, 16 MSHRs.
- L2 hit → fill notification after **15 cycles**.
- L2 miss → after 5 cycles a request is sent to the memory controller; when
  DRAM returns the block, after another 5 cycles it is inserted into L2 and the
  L1 fill is delivered.

**DRAM** — 1 channel, 1 rank, 8 banks, 64K rows × 8 KB. bank = addr[7:5],
row = addr[31:16]. Open-row policy with an **FR-FCFS** controller that each
cycle picks the highest-priority *schedulable* request: (1) row-buffer hits,
(2) earlier arrival, (3) memory-stage source. Command timing: each command
occupies the cmd/addr bus 4 cycles and makes the bank busy 100 cycles; data
transfer occupies the data bus 50 cycles, 100 cycles after RD/WR. Row status
selects the command sequence: hit `RD`, miss `ACT,RD`, conflict `PRE,ACT,RD`.
Bus/bank conflicts are enforced via interval reservations.

## Correctness

Architectural output (registers, HI, LO, PC) is identical to the no-cache
baseline — only cycle counts change. Verified with the course's `run.py` over
**all 92 provided inputs**:

```
PASS (REGISTER CONTENTS OK): 92    ERRORS: 0    TESTS RUN: 92
```

## Measured results (`results/lab2_memsys_results.txt`)

| Benchmark | base cyc | L2+DRAM cyc | D-hit | L2-hit | DRAM row-hits |
|-----------|----------|-------------|-------|--------|---------------|
| cache/test1.x | 524,294 | 1,841,692 | 93.75% | 0% | 8160 / 8195 |
| long/primes.x | 2,995,487 | 3,325,405 | 99.54% | 0% | 2040 / 2052 |
| long/primes.x **(L1D=1 KB)** | 2,995,487 | 6,326,185 | 55.05% | **42.55%** | 2040 / 2052 |
| random/random1.x | 2,635 | 45,905 | 99.60% | 0% | 254 / 264 |

The **L1D=1 KB** row deliberately shrinks the L1 data cache (via `CA_DCACHE_SIZE`)
so that blocks evicted from L1 are re-referenced from L2 — this exercises and
confirms the L2 hit path (1520 L2 hits, 42.55%). With the default 64 KB L1, the
small benchmarks' working sets are captured by L1, so L1 misses are compulsory
and never re-hit L2 (0% is the expected result). DRAM row-hits dominate for the
sequential access patterns (e.g. 2040/2052 for primes.x), with exactly 8 cold
row-misses — one per bank — confirming the open-row FR-FCFS behaviour.

## Build & run

```bash
make                 # builds ./sim  (picks up memsys.c + cache.c automatically)
python3 run.py       # register-correctness vs ./basesim over all inputs
```

Runs on Linux/WSL2 with `gcc` + `python3`. Extra credit (write-backs, DRAM
refresh) is not implemented; the correct base Lab 2 system is.
