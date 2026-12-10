#!/usr/bin/env bash
# Build and test the merged solver. Runs sequentially; uses the unmodified reference scorer.
# usage: solver-merged/run_tests.sh [WORKDIR] [quick|bench]
#   quick: samples, edge cases, exhaustive EDF/bound/filter self-test, N<=9 oracle optimality,
#          tight budgets at the exact minimum cost, and both differential move tests (~10 min)
#   bench: default-cutoff runs on generated normal, trap and ultratight instances (~6 min)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/.."
WORK="${1:-/tmp/solver-merged-work}"; WHAT="${2:-quick}"
mkdir -p "$WORK"
g++ -O2 -std=c++17 -Wall -Wextra -o "$WORK/merged" "$HERE/main.cpp"
g++ -O2 -std=c++17 -o "$WORK/scorer" "$ROOT/files/local_scorer.cpp"
g++ -O2 -std=c++17 -o "$WORK/oracle" "$ROOT/solver-budget/oracle.cpp"
case "$WHAT" in
  quick)
    python3 "$ROOT/solver-budget/tests.py" --bin "$WORK/merged" --scorer "$WORK/scorer" \
      --oracle "$WORK/oracle" --work "$WORK/tests" --quick
    for t in "collab 30 5" "risk 60 6" "mixed 120 7" "trap2 40 8" "cost 12 9"; do
      python3 "$ROOT/solver-anneal/gen.py" $t > "$WORK/st.in"
      SB_NOEXACT=1 ANNEAL_SELFTEST=1 MERGED_TL=0.5 "$WORK/merged" < "$WORK/st.in" 2>&1 >/dev/null | grep -i selftest
    done ;;
  bench)
    mkdir -p "$WORK/inst"; rm -f "$WORK"/*.csv
    for fam in collab mixed risk cost; do for n in 150 500; do for s in 201 202; do
      python3 "$ROOT/solver-anneal/gen.py" $fam $n $s > "$WORK/inst/${fam}_${n}_$s.in"; done; done; done
    for t in "trap 500 1" "trap2 200 1" "trap2 500 1"; do
      python3 "$ROOT/solver-anneal/gen.py" $t > "$WORK/inst/$(echo $t | tr ' ' _).in"; done
    python3 "$HERE/bench.py" "$WORK/merged" "$WORK/scorer" "$WORK/bench.csv" merged "$WORK"/inst/*.in
    echo "results: $WORK/bench.csv (ultratight instances: solver-budget/make_tight.py, see RESULTS.md)" ;;
esac
