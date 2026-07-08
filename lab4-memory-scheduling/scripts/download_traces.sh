#!/bin/bash
# Download the large high-mem-intensity CPU trace for Lab 4.
# The trace (~110 MB) is gitignored; fetch it from the ETHz course media store.
# The low-mem-intensity trace and the cpu/dram sample traces are committed.
set -e
DIR="$(cd "$(dirname "$0")/../ramulator/traces" && pwd)"
UA="Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/120 Safari/537.36"
URL="https://safari.ethz.ch/architecture/fall2022/lib/exe/fetch.php?media=ramulator_lab.zip"

if [ -f "$DIR/high-mem-intensity.trace" ]; then
  echo "high-mem-intensity.trace already present."
  exit 0
fi

echo "Downloading ramulator_lab.zip (contains the traces) ..."
tmp="$(mktemp -d)"
for attempt in 1 2 3; do
  if curl -fSL -A "$UA" -o "$tmp/ramulator_lab.zip" "$URL"; then break; fi
  echo "  retry $attempt ..."; sleep 3
done
echo "Extracting high-mem-intensity.trace ..."
unzip -o -j "$tmp/ramulator_lab.zip" "ramulator_lab/traces/high-mem-intensity.trace" -d "$DIR"
rm -rf "$tmp"
echo "Done: $DIR/high-mem-intensity.trace"
