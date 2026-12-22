#!/usr/bin/env bash
# Yönergede istenen beş deneyi aynı makinede sırayla çalıştırır.
set -euo pipefail
cd "$(dirname "$0")/.."
make MODE=full
mkdir -p build/experiments logs
for i in 1 2 3 4 5; do
    if ! grep -Eq '^t:[[:space:]]*60[[:space:]]*$' "configs/experiment$i.txt"; then
        echo "Experiment $i must be configured for 60 seconds" >&2
        exit 1
    fi
    echo "Started experiment $i at $(date -u +%FT%TZ)"
    args=("configs/experiment$i.txt")
    if [[ "$i" == 3 ]]; then args+=(--deadlock); fi
    args+=("build/experiments/experiment$i.events.log")
    timeout 75s ./simulator "${args[@]}" > "logs/experiment$i.log" 2>&1
    grep -q 'Simulation stopped cleanly.' "logs/experiment$i.log"
    grep '^METRICS ' "logs/experiment$i.log"
    {
        printf 'First 30 events (sample; full file is in build/experiments):\n'
        head -30 "build/experiments/experiment$i.events.log"
        printf '\nDeadlock detection events:\n'
        grep 'DEADLOCK ' "build/experiments/experiment$i.events.log" || true
        printf '\nLast 20 events:\n'
        tail -20 "build/experiments/experiment$i.events.log"
    } > "logs/experiment$i.events.sample.log"
done
python3 scripts/summarize_experiments.py
