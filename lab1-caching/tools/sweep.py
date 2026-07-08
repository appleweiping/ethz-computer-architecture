#!/usr/bin/env python3
"""
Lab 1 Task 2: Cache design-space exploration.

Runs the timing simulator (built as ./sim) over a set of memory-exercising
benchmarks while sweeping cache geometry and replacement/insertion policy via
the CA_* environment variables that pipe_init() reads. For each configuration
it records the total cycle count and IPC, and writes a CSV to results/.

The simulator is driven exactly like run.py: we feed "go / rdump / quit" on
stdin and parse the Cycles/IPC lines from stdout. Cache hit-rates are parsed
from the [cache-stats] block the simulator prints on stderr.

Usage (from the lab1-caching directory, after `make`):
    python3 tools/sweep.py                 # full sweep, default benchmarks
    python3 tools/sweep.py inputs/long/primes.x inputs/random/random1.x
"""
import os, sys, subprocess, re, csv, glob

SIM = "./sim"
DRIVE = b"\ngo\nrdump\nquit\n"

REPL_NAMES = {0: "LRU", 1: "MRU", 2: "RANDOM", 3: "FIFO"}
INS_NAMES  = {0: "MRU", 1: "LIP", 2: "BIP"}


def run_once(binfile, env_over):
    env = dict(os.environ)
    env.update({k: str(v) for k, v in env_over.items()})
    cmdfile = os.path.splitext(binfile)[0] + ".cmd"
    stdin = b""
    if os.path.exists(cmdfile):
        stdin += open(cmdfile, "rb").read()
    stdin += DRIVE
    p = subprocess.run([SIM, binfile], input=stdin,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    out = p.stdout.decode("utf-8", "replace")
    err = p.stderr.decode("utf-8", "replace")
    cycles = ipc = None
    for line in out.splitlines():
        m = re.match(r"Cycles:\s*(\d+)", line)
        if m: cycles = int(m.group(1))
        m = re.match(r"IPC:\s*([0-9.]+)", line)
        if m: ipc = float(m.group(1))
    ihit = dhit = None
    m = re.search(r"I-cache:.*hit-rate ([0-9.]+)%", err)
    if m: ihit = float(m.group(1))
    m = re.search(r"D-cache:.*hit-rate ([0-9.]+)%", err)
    if m: dhit = float(m.group(1))
    return cycles, ipc, ihit, dhit


def main():
    benches = sys.argv[1:] or [
        "inputs/long/primes.x",
        "inputs/random/random1.x",
        "inputs/random/random2.x",
        "inputs/long/repmovs.x",
    ]
    benches = [b for b in benches if os.path.exists(b)]
    os.makedirs("../results", exist_ok=True)

    rows = []

    def record(dim, label, env, bench):
        c, ipc, ih, dh = run_once(bench, env)
        rows.append(dict(sweep=dim, config=label, benchmark=bench,
                         cycles=c, ipc=ipc, icache_hit=ih, dcache_hit=dh))
        print(f"  [{dim:10s}] {label:22s} {os.path.basename(bench):18s} "
              f"cycles={c:<10} ipc={ipc:<6} D-hit={dh}%")

    for bench in benches:
        print(f"\n=== benchmark: {bench} ===")

        # Baseline reference (handout config)
        record("baseline", "handout-default", {}, bench)

        # 1) D-cache size sweep (4KB..256KB), fixed 8-way, 32B blocks
        print(" -- D-cache size sweep --")
        for kb in (4, 8, 16, 32, 64, 128, 256):
            record("dcache-size", f"{kb}KB", {"CA_DCACHE_SIZE": kb * 1024}, bench)

        # 2) Block size sweep (8..128B), fixed 64KB 8-way
        print(" -- block size sweep --")
        for bs in (8, 16, 32, 64, 128):
            record("block-size", f"{bs}B", {"CA_BLOCK": bs}, bench)

        # 3) Associativity sweep (1..16 way) at fixed 64KB, 32B
        print(" -- associativity sweep --")
        for a in (1, 2, 4, 8, 16):
            record("dcache-assoc", f"{a}-way", {"CA_DCACHE_ASSOC": a}, bench)

        # 4) Replacement policy sweep
        print(" -- replacement policy sweep --")
        for r in (0, 1, 2, 3):
            record("replacement", REPL_NAMES[r], {"CA_REPL": r}, bench)

        # 5) Insertion policy sweep
        print(" -- insertion policy sweep --")
        for ins in (0, 1, 2):
            record("insertion", INS_NAMES[ins], {"CA_INS": ins}, bench)

    out_csv = "../results/lab1_cache_sweep.csv"
    with open(out_csv, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["sweep", "config", "benchmark",
                                          "cycles", "ipc", "icache_hit", "dcache_hit"])
        w.writeheader()
        w.writerows(rows)
    print(f"\nWrote {len(rows)} rows to {out_csv}")


if __name__ == "__main__":
    main()
