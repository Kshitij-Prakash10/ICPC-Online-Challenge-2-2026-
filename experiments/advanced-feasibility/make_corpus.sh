#!/usr/bin/env bash
# Build the advanced-feasibility benchmark corpus (deterministic; about 300 MB) into $1 (default /tmp/af/corpus).
#   it/     16 independently certified tight instances (reviews/tests/indep_tight, rebuilt bit-for-bit)
#   ut/     48 earlier ultratight instances: generator output with the certified budget of ut_budgets.tsv
#   fresh/  unseen generator seeds 11..30 at B = planted cost (deepunlock, sidney, entangled, zeroout, rand)
#   perm/   ID-permuted copies of it/ and of fresh deepunlock / sidney (permute_ids.py)
#   exact/  N = 10..18 instances whose budget is the exact minimum cost (exact_min.cpp)
#   sweep/  N = 10, 20, 50, 100, 200, 500 per family at B = planted cost
#   ex/     both statement samples
#   cm/     20 hard instances at floor(0.98 B) (cost-minimisation probe; no feasible order is expected)
#   dense/  N = 500, M = 5000 arcs (solver-budget/gen.py --edges 5000)
#   rel/    the 200-case release suite of evaluator/benchmark.py
#   advt/, advf/  the adversarial adv-tight (40) and adv-fresh (20) suites, if
#           experiments/verification/gen_adversarial.py is present
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../.."
OUT="${1:-/tmp/af/corpus}"; GEN="$ROOT/reviews/tests/gen_stress.py"
mkdir -p "$OUT"/{it,ut,fresh,perm,exact,sweep,ex,cm,dense,rel}
python3 "$ROOT/reviews/tests/make_indep_tight.py" --rebuild "$ROOT/reviews/tests/indep_tight/budgets.tsv" "$OUT/it" > /dev/null
tail -n +2 "$HERE/ut_budgets.tsv" | while IFS=$'\t' read -r file gen fam n seed cb pb; do
  if [ "$gen" = gen_stress ]; then python3 "$GEN" "$fam" "$n" "$seed"; else python3 "$ROOT/solver-budget/gen.py" "$n" "$fam" "$seed"; fi |
    awk -v b="$cb" 'NR==1{$3=b} {print}' > "$OUT/ut/$file"
done
cp "$ROOT/evaluator/fixtures/sample1.in" "$OUT/ex/example1.in"; cp "$ROOT/evaluator/fixtures/sample2.in" "$OUT/ex/example2.in"
for s in $(seq 11 30); do
  python3 "$GEN" deepunlock 500 $s > "$OUT/fresh/deepunlock_n500_s$s.in"
done
for s in $(seq 11 20); do
  python3 "$GEN" deepunlock 200 $s > "$OUT/fresh/deepunlock_n200_s$s.in"
  for f in sidney entangled zeroout rand; do python3 "$GEN" $f 500 $s > "$OUT/fresh/${f}_n500_s$s.in"; done
done
for f in "$OUT"/it/*.in; do b=$(basename "$f" .in); python3 "$HERE/permute_ids.py" "$f" "$OUT/perm/${b}_perm.in" 101; done
for s in 11 12 13 14 15; do
  for f in deepunlock sidney; do python3 "$HERE/permute_ids.py" "$OUT/fresh/${f}_n500_s$s.in" "$OUT/perm/${f}_n500_s${s}_perm.in" $((200 + s)); done
done
g++ -O2 -std=c++17 "$HERE/exact_min.cpp" -o "$OUT/exact_min"
for n in 10 12 14 16 18; do for f in rand deepunlock sidney entangled zeroout skew; do for s in 1 2; do
  python3 "$GEN" $f $n $s > "$OUT/exact/tmp.in"
  r=$("$OUT/exact_min" < "$OUT/exact/tmp.in" | head -1)
  c=${r#mincost }
  awk -v c="$c" 'NR==1{$3=c} {print}' "$OUT/exact/tmp.in" > "$OUT/exact/${f}_n${n}_s${s}_min.in"
done; done; done
rm -f "$OUT/exact/tmp.in"
for n in 10 20 50 100 200 500; do for f in rand deepunlock sidney entangled zeroout skew; do
  python3 "$GEN" $f $n 41 > "$OUT/sweep/${f}_n${n}_s41.in"
done; done
for f in costhard_n200_s1_ut costhard_n500_s1_ut mixedhard_n200_s1_ut mixedhard_n500_s1_ut unlock_n200_s1_ut unlock_n500_s1_ut \
         unlockhard_n200_s2_ut unlockhard_n500_s1_ut tester_entangled_n500_s1_ut tester_rand_n200_s1_ut tester_rand_n500_s1_ut \
         tester_zeroout_n500_s1_ut; do awk 'NR==1{$3=int($3*0.98)} {print}' "$OUT/ut/$f.in" > "$OUT/cm/${f}_cm.in"; done
for f in it/local_cost_n500_s9_it it/stress_rand_n500_s7_it it/stress_zeroout_n500_s7_it fresh/deepunlock_n500_s12 fresh/entangled_n500_s11 \
         sweep/rand_n100_s41 fresh/rand_n500_s11 sweep/zeroout_n200_s41; do
  awk 'NR==1{$3=int($3*0.98)} {print}' "$OUT/$f.in" > "$OUT/cm/$(basename "$f")_cm.in"; done
for f in collab cost mixed risk unlock; do for s in 77 78; do
  python3 "$ROOT/solver-budget/gen.py" 500 $f $s --edges 5000 > "$OUT/dense/${f}_n500_s${s}_m5000.in"
done; done
( cd "$ROOT/evaluator" && python3 - "$OUT/rel" <<'PY'
import sys
from pathlib import Path
sys.path.insert(0, '.')
import benchmark
for row in benchmark.cases('release'):
    name, data = row[0], row[-1]
    if not isinstance(data, (str, bytes)): data = data.encode()   # Instance object (main) or text
    if isinstance(data, str): data = data.encode()
    Path(sys.argv[1], f'{name}.in').write_bytes(data)
PY
)
ADV="$ROOT/experiments/verification/gen_adversarial.py"
if [ -f "$ADV" ]; then
  python3 "$ADV" build-suite "$OUT/advt" --suite tight > /dev/null
  python3 "$ADV" build-suite "$OUT/advf" --suite fresh > /dev/null
fi
for d in it ut fresh perm exact sweep ex cm dense rel; do echo "$d: $(ls "$OUT/$d"/*.in 2>/dev/null | wc -l)"; done
