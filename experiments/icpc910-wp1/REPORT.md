# ICPC910 WP1: exact partial reordering (verdict: no gain, kept off)

Baseline: main 3e2f4bb (judged source). `exact_reorder.patch` applies to `solver-merged/main.cpp` at that
commit and is exactly the binary screened as `exp2` below. The solver on this branch is unchanged: the
hook does not pay, and it would cost +7,593 compact characters (59,160 vs 51,567).

## What the patch adds (namespace an)
* `exactReorder(State&, a[], len[], K)`, K <= 10 units. Units are either single positions anywhere ("holes";
  all other agents keep their slots) or K consecutive segments of one window (inner orders kept, which is
  exact Or-opt/3-opt within the window). DP over (placed set, last unit), slots filled left to right:
  * cost: unit in slot t pays W*(O of fixed agents before) + O*(W of fixed after), plus W*O(placed set);
  * gain/risk: unary terms for the fixed neighbours of a slot, a pair term for consecutive slots;
  * legality: start range from member windows and reduced edges to fixed agents, and a mask for
    precedence between units; a state dies once an unplaced unit can no longer start;
  * labels (c, g, w = -c/B - 0.002e/1000). Dominance is exact (c is only used when some completion could
    exceed B). An exact bound uses log1p(x) <= x to drop labels that cannot beat the current order
    (disabled when Q+G = 0). If a state exceeds 64 labels it keeps the best 64 by the tangent (counted
    as approximate). The result is applied only if strictly better with C <= B, then `refresh` + deltas.
* hole pickers (scatter / arc sites from nbSucc/nbPred / 2-3 short sites), a segment picker, `reorderPhase`.
* call sites in `runSA`, env only (default off): `AN_RK=1` uses `AN_RK_F` (default 4 %) of the SA time
  from `AN_RK_FR0` (0.5) on `cur`, in 2 ms batches. `AN_RK=2` is an end polish: SA stops `AN_RK_R`
  (0.1 s) early, then DP and descent run on the best. `AN_RK_SEGP` (0.5) is the share of segment
  neighbourhoods. With `AN_RK` unset the output is bit-identical to base (checked with MERGED_DETERMINISTIC=1).

## Differential tests (inside `ANNEAL_SELFTEST`, stripped by make_submission)
DP optimum vs brute force over all permutations (holes K<=7, segments K<=6), the applied order vs the full
evaluator, and the incremental State vs a fresh init. 2,500 + 2,500 neighbourhoods per instance on gen.py
collab30, risk60, mixed120, trap2-40, cost12, cost80 (C/B=1.000), a zero-quality copy (Q=S=0) and a C=B
copy (B = an achieved cost). Result: opt_mismatch=0, state_mismatch=0 everywhere, also under
`-fsanitize=address,undefined`. Existing selftest/selftest-fast lines are unchanged.

## Results
**Room at the end of the run** (probe: `mkprobe.py`; SA to MERGED_TL=3.0 or 2.4, then 0.2-0.25 s per mode on the
incumbent; 35 screen inputs). Improving neighbourhoods are rare. On most inputs there are none. The best
gains are 0.001-0.003 log (0.02-0.08 points) on local_cost/local_gain_it, adv_staircase,
adv_zero_out_readers, stress_rand and stress_zeroout. A plain descent for the same time often finds as
much (stmt_risk, stress_rand).
Throughput at N=500 after the unified version (live-mask layers, bound): holes 4-24k neighbourhoods/s,
segments 14-190k/s.

**Frozen inputs** (lead's list): SA to 2.4 s or 3.0 s, then the probe. Holes = 5-10 separated positions.

| input | hole nbh | seg nbh | improving | capped states | single moves legal / feasible / improving |
|---|---|---|---|---|---|
| stress_entangled_n500_s7_it | 589,888 | 133,616 | 0 | 0 | 119k / 116k / 0 |
| stress_entangled_n200_s902 | 658,521 | 133,660 | 0 | 0 | 79k / 72k / 0 |
| adv_narrow_windows_n300 | 364,276 | 127,200 | 0 | 0 | 269k / 262k / 0 |
| unlockhard_n200_s1_ut | 147,548 | 106,588 | 0 | 0 | 626k / **0** / 0 |
| costhard_n500_s1_ut | 62,753 | 70,604 | 1 move, +0.000141 log (~+0.002 pt) | 103 | 536k / 31k / 0 |
| mixedhard_n200_s2_ut | 11,527 | 30,648 | 0 | 18 | 1.51M / 69k / 0 |
| stress_deepunlock_n200 | 8,263 | 29,516 | 0 | 833 | 1.16M / 122k / 0 |
| adv_sparse_high_gain_n300 | 16,821 | 18,536 | 0 | 0 | 1.73M / 1.73M / 0 |

The incumbents are optimal for these exchanges: neighbourhoods without capped states were completed
exactly. In the same time, descent found 0 improvements; the lead's 20 s runs found 0. On unlockhard no
single legal move stays within budget.

**Paired screens** (run.py, split screen, 35 inputs x seeds default,1, vs bin/base_3e2f4bb; compare.py):

| variant | mean delta / input [95% CI] | x25 | W/T/L | invalid | wall p95/max |
|---|---|---|---|---|---|
| exp1 in-SA 4 % (old two-DP code) | -0.002 [-0.028, +0.021] | -0.06 | 16/8/11 | 0 | 4.411/4.418 |
| exp1 end polish 0.1 s | -0.006 [-0.047, +0.029] | -0.14 | 17/8/10 | 0 | 4.412/4.415 |
| exp2 in-SA 4 % (unified DP) | -0.028 [-0.057, +0.001] | -0.69 | 12/8/15 | 0 | <=4.418 |
| exp2 end polish 0.1 s | -0.016 [-0.040, +0.006] | -0.40 | 12/8/15 | 0 | <=4.418 |

Base wall p95 is 4.411 s and its max 4.418 s. Peak RSS is 18-21 MB for every variant.
Per input, the end polish gained on tester_zeroout (+0.08), local_gain (+0.26 in exp1), mixed-n500 and
stress_sparsegain. It lost on stress_rand_n500 (-0.31/-0.49) and stmt_cost-n500/n300 (-0.07..-0.10).
The baseline-vs-itself noise is about ±0.03 per input.

## Recommendation
Keep it off and do not integrate. Neither form beats the SA at equal time, and the frozen inputs show no
locally recoverable gap. The patch remains as a verified exact neighbourhood evaluator, for example
for offline bounds or for checking k-exchange optimality.

## Reproduce
```
git apply experiments/icpc910-wp1/exact_reorder.patch
g++ -O2 -std=c++17 -Wall -Wextra solver-merged/main.cpp -o /tmp/rk
SB_NOEXACT=1 ANNEAL_SELFTEST=1 MERGED_TL=0.5 /tmp/rk < inst.in 2>&1 >/dev/null | grep reorder
python3 experiments/icpc910-wp1/mkprobe.py solver-merged/main.cpp /tmp/probe.cpp   # AN_RPROBE=<s>
python3 run.py --variant base=bin/base_3e2f4bb --variant rk2=/tmp/rk:AN_RK=2 --manifest manifest.tsv \
  --split screen --seeds default,1 --out rows.jsonl && python3 compare.py rows.jsonl --a base --b rk2
```
Raw rows: /tmp/claude-0/s/497404932109/scratchpad/icpc910/wp1/{screen_exp1,screen_exp2,probe1,probe3,probe6_frozen}.jsonl
