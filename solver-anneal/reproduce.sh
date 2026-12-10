#!/usr/bin/env bash
# Reproduce solver-anneal measurements. Run from anywhere; benchmarks run sequentially.
# usage: solver-anneal/reproduce.sh [WORKDIR]   (full run takes ~20 minutes)
set -euo pipefail
D="$(cd "$(dirname "$0")" && pwd)"; W="${1:-/tmp/solver-anneal-work}"; mkdir -p "$W"
g++ -O2 -std=c++17 -Wall -Wextra "$D/main.cpp" -o "$W/solver"
g++ -O2 -std=c++17 "$D/../files/local_scorer.cpp" -o "$W/scorer"
g++ -O2 -std=c++17 "$D/brute.cpp" -o "$W/brute"
for f in "$D"/tests/*.in; do python3 "$D/runone.py" "$W/solver" "$W/scorer" "$f" | cut -d'|' -f1; done
python3 "$D/test_small.py" "$W/solver" "$W/scorer" "$W/brute" "$W/small" 400 160 0.2
# dev (selection) at default cutoff
python3 "$D/bench.py" "$W/solver" "$W/scorer" "$W/dev3.csv" "$W/dev" cost,collab,risk,mixed,trap 200,500 1-2 \
  'pd:ANNEAL_MODE=pd;sa:ANNEAL_MODE=sa;sa001:ANNEAL_MODE=sa,ANNEAL_T1=0.001'
python3 "$D/summarize.py" "$W/dev3.csv" pd sa
# search-seed variability
python3 "$D/bench.py" "$W/solver" "$W/scorer" "$W/seeds.csv" "$W/dev" cost,collab,risk,mixed 300,500 1 \
  'pd1:ANNEAL_MODE=pd,ANNEAL_SEED=1;sa1:ANNEAL_MODE=sa,ANNEAL_SEED=1;pd2:ANNEAL_MODE=pd,ANNEAL_SEED=2;sa2:ANNEAL_MODE=sa,ANNEAL_SEED=2;pd3:ANNEAL_MODE=pd,ANNEAL_SEED=3;sa3:ANNEAL_MODE=sa,ANNEAL_SEED=3'
python3 "$D/seedsummary.py" "$W/seeds.csv"
# held-out fresh seeds, default binary vs perturb-and-descend
python3 "$D/bench.py" "$W/solver" "$W/scorer" "$W/holdout.csv" "$W/holdout" cost,collab,risk,mixed,trap,trap2 50,150,300,500 101-102 \
  'pd:ANNEAL_MODE=pd;sa:'
python3 "$D/summarize.py" "$W/holdout.csv" pd sa
