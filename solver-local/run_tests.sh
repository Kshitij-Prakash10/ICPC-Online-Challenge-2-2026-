#!/usr/bin/env bash
# Reproducible correctness suite for solver-local (runs one solver at a time).
# usage: solver-local/run_tests.sh [BIN_DIR]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
BIN="${1:-/tmp/claude-0/s/497404932109/scratchpad/agent2/bin}"
mkdir -p "$BIN"
CXX="g++ -std=c++17 -O2"
$CXX -o "$BIN/solver" "$HERE/main.cpp"
$CXX -o "$BIN/scorer" "$HERE/../files/local_scorer.cpp"          # unmodified reference scorer
$CXX -o "$BIN/brute" "$HERE/brute.cpp" 2>/dev/null
$CXX -o "$BIN/test_moves" "$HERE/test_moves.cpp" 2>/dev/null

echo "== published examples (README.md) through the reference scorer"
python3 - "$HERE/../README.md" "$BIN" <<'PY'
import re, sys
s = open(sys.argv[1]).read()
for i, (a, b) in enumerate(re.findall(r"\*\*Input:\*\*\n```text\n(.*?)```\n\*\*Output:\*\*\n```text\n(.*?)```", s, re.S), 1):
    open(f"{sys.argv[2]}/ex{i}.in", "w").write(a)
PY
for i in 1 2; do
  "$BIN/solver" < "$BIN/ex$i.in" > "$BIN/ex$i.out"
  echo "example $i: $(cat "$BIN/ex$i.out") -> $("$BIN/scorer" "$BIN/ex$i.in" "$BIN/ex$i.out" | tr '\n' ' ')"
done

echo "== differential move test (legality + dC/dG/dE + dlog + apply vs full recomputation)"
"$BIN/test_moves" 3000 1

echo "== boundary fixtures vs exhaustive oracle"
python3 "$HERE/fixtures.py" "$BIN"

echo "== small planted instances (N=2..9, 4 families x 5 seeds) vs exhaustive oracle"
python3 "$HERE/small_vs_brute.py" "$BIN" 5 0.05
