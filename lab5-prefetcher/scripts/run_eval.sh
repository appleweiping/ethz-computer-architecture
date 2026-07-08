#!/bin/bash
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
CS="$HERE/../champsim"
RES="$HERE/../../results"
cd "$CS"; export TMPDIR="${TMPDIR:-/tmp}"
TRACE=traces/synth-stream.champsimtrace.xz
mkdir -p "$RES"

g() { grep -m1 "$1" "$2" 2>/dev/null | awk '{print $2}'; }

{
echo "ETHz Computer Architecture Lab 5 - L2C Prefetcher Evaluation (ChampSim)"
echo "Synthetic streaming trace (triad kernel), 1M warmup + 4M sim instructions."
echo "Generated $(date -u +%Y-%m-%dT%H:%MZ), g++ $(g++ -dumpversion), single-core."
echo "NOTE: the SPEC CPU traces (lab_traces.txt) are ~273MB each and were not"
echo "      downloaded on this bandwidth-limited box; this synthetic stream trace"
echo "      exercises the same prefetcher code paths and metrics end-to-end."
echo "==========================================================================="
printf "%-11s %-8s %-9s %-11s %-10s %-9s\n" "prefetcher" "IPC" "speedup" "pf_useful" "pf_useless" "accuracy"
base=""
for p in no next_line ip_stride stream; do
  bin=bin/perceptron-no-$p-no-ship-1core
  ./run_champsim.sh "$bin" 1 4 "$TRACE" > /tmp/l5_$p.log 2>&1
  ipc=$(g "Core_0_IPC" /tmp/l5_$p.log)
  pu=$(g "Core_0_L2C_prefetch_useful" /tmp/l5_$p.log)
  pl=$(g "Core_0_L2C_prefetch_useless" /tmp/l5_$p.log)
  [ "$p" = "no" ] && base=$ipc
  awk -v p="$p" -v ipc="$ipc" -v base="$base" -v pu="$pu" -v pl="$pl" 'BEGIN{
    sp = base>0 ? ipc/base : 1;
    acc = (pu+pl)>0 ? 100.0*pu/(pu+pl) : 0;
    printf "%-11s %-8.4f %-9.3f %-11s %-10s %-8.2f%%\n", p, ipc, sp, pu, pl, acc;
  }'
done
} | tee "$RES/lab5_prefetcher_eval.txt"
