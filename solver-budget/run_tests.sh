#!/usr/bin/env bash
# Reproducible build + test + benchmark for solver-budget. Runs everything sequentially.
# usage: solver-budget/run_tests.sh [WORKDIR] [quick|full|bench]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${1:-/tmp/solver-budget-work}"
WHAT="${2:-quick}"
mkdir -p "$WORK"
g++ -O2 -std=c++17 -Wall -Wextra -o "$WORK/sb" "$HERE/main.cpp"
g++ -O2 -std=c++17 -o "$WORK/oracle" "$HERE/oracle.cpp"
g++ -O2 -std=c++17 -o "$WORK/scorer" "$HERE/../files/local_scorer.cpp"   # unmodified reference scorer
case "$WHAT" in
  quick) python3 "$HERE/tests.py" --bin "$WORK/sb" --scorer "$WORK/scorer" --oracle "$WORK/oracle" --work "$WORK/tests" --quick ;;
  full)  python3 "$HERE/tests.py" --bin "$WORK/sb" --scorer "$WORK/scorer" --oracle "$WORK/oracle" --work "$WORK/tests" ;;
  bench)
    # feasibility phase only (SB_NOIMPROVE), default 4.4 s cutoff, all modes
    python3 "$HERE/bench.py" --bin "$WORK/sb" --scorer "$WORK/scorer" --work "$WORK/feas" \
      --families costhard,unlockhard,mixedhard,unlock --ns 100,200,500 --seeds 1-6 \
      --modes edf,greedy,beam,repair,full --noimprove --csv "$WORK/feas.csv"
    # full default process (feasibility + score SA), default cutoff
    python3 "$HERE/bench.py" --bin "$WORK/sb" --scorer "$WORK/scorer" --work "$WORK/full" \
      --families cost,unlock,mixed,collab,risk,costhard --ns 50,200,500 --seeds 1-2 \
      --modes full --csv "$WORK/full.csv" ;;
esac
