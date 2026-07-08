#!/bin/bash
# Full Lab 4 Task 3 evaluation: instruction throughput (IT) and maximum slowdown (MS)
# for FCFS/FRFCFS/FRFCFS_Cap/ATLAS/BLISS on multi-programmed workloads.
# Run from anywhere; paths are resolved relative to this script.
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE/../ramulator"
export TMPDIR="${TMPDIR:-/tmp}"
L=traces/low-mem-intensity.trace
H=traces/high-mem-intensity.trace
mkdir -p "$HERE/../../results"
OUT="$HERE/../../results/lab4_scheduler_eval.txt"

get() { grep -m1 "$1" "$2" 2>/dev/null | awk '{print $2}'; }

# --- single-core alone baselines (for slowdown denominator) ---
echo "computing alone baselines..."
./ramulator configs/DDR4-FRFCFS.cfg --mode=cpu --stats /tmp/alone_H.stats $H >/dev/null 2>&1
./ramulator configs/DDR4-FRFCFS.cfg --mode=cpu --stats /tmp/alone_L.stats $L >/dev/null 2>&1
aloneH=$(get "record_cycs_core_0" /tmp/alone_H.stats)
aloneL=$(get "record_cycs_core_0" /tmp/alone_L.stats)

{
echo "ETHz Computer Architecture Lab 4 - Memory Request Scheduling (ATLAS + BLISS)"
echo "Ramulator DDR4, 200M insts/core. Generated $(date -u +%Y-%m-%dT%H:%MZ), g++ $(g++ -dumpversion)"
echo "ATLAS: quantum=10M, alpha=0.875, T=100K.  BLISS: threshold=4, clear=10K."
echo "==========================================================================="
echo ""
echo "Single-core alone baselines (FRFCFS): high=$aloneH cycles, low=$aloneL cycles"
echo ""
echo "2-core workload: {high-mem, low-mem} (memory contention)"
echo "  IT = sum of per-core IPC.  MS = max per-core slowdown vs alone."
printf "%-12s %-14s %-14s %-10s %-10s %-8s %-8s\n" "scheduler" "c0_cycs(H)" "c1_cycs(L)" "IPC0" "IPC1" "IT" "MaxSlow"
for s in FCFS FRFCFS FRFCFS_Cap ATLAS BLISS; do
  ./ramulator configs/DDR4-$s.cfg --mode=cpu --stats /tmp/mc2_$s.stats $H $L >/dev/null 2>&1
  c0=$(get "record_cycs_core_0" /tmp/mc2_$s.stats); i0=$(get "record_insts_core_0" /tmp/mc2_$s.stats)
  c1=$(get "record_cycs_core_1" /tmp/mc2_$s.stats); i1=$(get "record_insts_core_1" /tmp/mc2_$s.stats)
  awk -v s="$s" -v c0="$c0" -v i0="$i0" -v c1="$c1" -v i1="$i1" -v aH="$aloneH" -v aL="$aloneL" 'BEGIN{
    ipc0=i0/c0; ipc1=i1/c1; it=ipc0+ipc1;
    sd0=c0/aH; sd1=c1/aL; ms=(sd0>sd1?sd0:sd1);
    printf "%-12s %-14s %-14s %-10.4f %-10.4f %-8.4f %-8.3f\n", s, c0, c1, ipc0, ipc1, it, ms;
  }'
done
} | tee "$OUT"
