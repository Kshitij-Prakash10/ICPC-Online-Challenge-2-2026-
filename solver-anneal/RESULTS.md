# solver-anneal: simulated annealing vs perturb-and-descend

**Question.** Does simulated annealing (SA) beat a simpler perturb-and-descend solver (PD) when both use the same moves and the same time budget?

**Answer.** On these synthetic families, yes. The selected default is `sa` (`ANNEAL_MODE=sa`, `ANNEAL_T1=0.01`). On the held-out seeds SA scored 1180.02 points against 1160.33 for PD. That is +19.69 points over 48 instances (+0.41 per test), with 34 wins, 4 losses and 10 ties. Neither configuration produced an invalid output. The gain comes mostly from the collaboration family (+1.86 per test). On cost-tight instances the difference is within seed noise. This is a local result on our own generator; it does not predict the contest score.

All timings were taken on a shared 4-CPU machine while two other agents were running. One solver process ran at a time. Times are full-process wall-clock times, measured by `runone.py`/`bench.py` around the process.

## What is implemented (`main.cpp`)

- **Input and windows.** An `fread` parser stores Q, S and R in exact thousandths, and cost in `int64`.
- **Structure.** A bitset closure is built. Windows are tightened by closure counts and propagated forward and backward along edges. An EDF pass then builds a structural order, and the same EDF serves as the prefix oracle.
- **Constructors.** All of them are guarded by the EDF prefix oracle:
  - Smith-ratio greedy;
  - a score-aware greedy;
  - a Sidney-style look-ahead greedy, which grows the set an agent releases and uses its best composite O/p_in.
- **Phase-1 objective (no feasible order yet).** Cost only, by cost descent with kicks and noisy greedy restarts. The phase-2 objective is the exact log score.
- **Moves.** Adjacent swap, single insertion, intact block move (length 2–4), arc-guided insertion (towards legal top-10 S/H−0.002R successors) and arbitrary swap.
- **Move deltas.** Each move has O(distance) legality checks and exact deltas ΔC, ΔG and ΔE.
- **Acceptance.** It uses `log1p(ΔG/H) − ΔC/B − 0.002ΔE`. Moves from H=0 to H>0 score +∞ and moves from H>0 to 0 score −∞. When both states have H=0 the comparison is neutral (−ΔC/B − 0.002ΔE).
- **Incumbent.** It is kept separately from the search state. Before promotion it is re-verified by an independent streaming evaluator (permutation, original windows, edges, Cost ≤ B and exact G/E). If no feasible order is found, the program prints the cheapest structural order and logs `FEASIBILITY FAILURE` to stderr.
- **`pd` mode.** Sampled first-improvement descent stops after 30·N straight failures. Then come 2–6 random legal kick moves, and the "better-or-equal" acceptance rule is applied.
- **`sa` mode.** T0 = median|δ| / ln 2, from up to 400 sampled strictly worsening, legal, budget-feasible moves. Cooling is geometric in elapsed time down to T1 = 0.01·T0, followed by a short descent on the incumbent. With fewer than 30 worsening samples, SA falls back to PD; this happened only on tiny cases such as sample 2.
- **Shared parts.** Both modes use the same constructor, operators, RNG (seed `ANNEAL_SEED`, default 20260), timer (cutoff `ANNEAL_TL`, default 4.4 s) and incumbent code.

## Correctness checks

| Check | Result |
|---|---|
| Sample 1 / sample 2 through the unmodified `files/local_scorer.cpp` | valid, 14.0714859355 / 0.1836316438 (same as the README), both modes |
| Fixtures in `tests/`: Cost = B exactly, N=1 with Q=0 and Q>0, zero quality, zero→positive quality, mandatory-first-slot (README slack counterexample) | all valid and equal to the exhaustive optimum |
| EDF structural feasibility vs enumeration (unplanted random DAG and windows, N=1..8) | 400/400 agree (263 feasible, 137 infeasible) |
| Full solver vs exhaustive optimum (planted, N=2..9, 4 families, TL 0.2 s) | pd 160/160 optimal, sa 160/160 optimal, 0 invalid |
| Differential move test (`ANNEAL_SELFTEST`): predicted legality and ΔC/ΔG/ΔE vs full recompute, all 5 operators, N=3..250 | 114 runs, ~11.0 M legal and ≥11.4 M illegal proposals; 0 delta mismatches, 0 legal moves rejected |

Validity is reported separately from points. Zero-quality fixtures are valid with 0 points.

## Most important failure case: budget repair

- **Trap family.** A hub with a bad O/p_in ratio must precede several agents with very good ratios, and B is at most 0.2% above the planted cost.
- **First version.** The Smith greedy, followed by local cost repair, produced **no** feasible order (0 points, `FEASIBILITY FAILURE`) on trap N=200 (1 of 3 seeds) and N=500 (3 of 3), measured at 1 s.
- **One-level look-ahead.** This fixed `trap`. All of `trap2` (two-level hubs, N=200 and N=500, 6 of 6) still failed.
- **Without the generalised look-ahead.** Running with `ANNEAL_NOLOOKAHEAD=1` at the default 4.4 s still fails on `trap_500_1`, `trap2_200_1` and `trap2_500_1`. The local repair moves (insertion, block, swap, kicks) cannot carry a hub and its released agents together.
- **Generalised look-ahead.** This version grows the released set up to 24 steps. It found a feasible order on every dev trap/trap2 instance and on all 16 held-out trap/trap2 instances.
- **Remaining risk.** The fix was designed against these traps. Deeper or window-entangled traps could still defeat it: the cost repair is a weak local search, and window DP and a prefix beam are not implemented.

## Paired SA − PD comparisons (points; same instance and same binary)

**Selection on development seeds 1–2.** Results are in `results/dev2.csv` and `results/dev3.csv`.

| Setting | n | mean Δ | wins/losses |
|---|---|---|---|
| TL=1.0 s, SA T1=0.01 | 30 | +0.316 | 23/3 |
| TL=1.0 s, SA T1=0.001 | 30 | +0.239 | 23/4 |
| TL=1.0 s, SA T1=0.1 | 30 | −0.133 | 18/9 |
| TL=1.0 s, PD kicks 1–3 with stall 10·N, vs PD default | 30 | −0.074 | 13/13 |
| default 4.4 s, SA T1=0.01 | 20 | +0.388 | 16/3 |
| default 4.4 s, SA T1=0.001 | 20 | +0.414 | 17/2 |

T1=0.01 was chosen: it was the best setting at 1 s and close to the best at 4.4 s.

**Held-out evaluation.** Fresh seeds 101–102; N ∈ {50, 150, 300, 500}; 6 families × 4 N × 2 seeds = 48 instances; default 4.4 s. Results are in `results/holdout.csv`.

| Family | n | mean Δ | median Δ | W/L/T | min / max |
|---|---|---|---|---|---|
| cost | 8 | +0.0034 | +0.0020 | 4/2/2 | −0.024 / +0.026 |
| collab | 8 | +1.858 | +2.494 | 5/0/3 | 0 / +3.728 |
| risk | 8 | +0.246 | +0.125 | 6/2/0 | −0.016 / +1.108 |
| mixed | 8 | +0.335 | +0.379 | 7/0/1 | 0 / +0.652 |
| trap | 8 | +0.009 | +0.005 | 6/0/2 | 0 / +0.038 |
| trap2 | 8 | +0.011 | +0.008 | 6/0/2 | 0 / +0.035 |
| **all** | 48 | **+0.410** | | 34/4/10 | |

- **By N.** At N=50 the mean is −0.001 (1 win, 2 losses, the rest ties). At N=150, 300 and 500 the means are +0.385, +0.705 and +0.552.
- **Invalid outputs.** None: 0/48 for PD and 0/48 for SA.
- **Wall time.** PD: max 4.405 s, mean 4.403 s. SA: max 4.418 s, mean 4.405 s.
- **Time to best.** The median is 3.55 s for PD and 3.02 s for SA. SA often keeps improving until near the cutoff.
- **Memory.** Peak RSS is about 14 MB.

**Search-seed variability.** Default 4.4 s, 8 dev instances, search seeds 1, 2 and 3 for each mode. Results are in `results/seeds.csv`.

| Instance | PD mean±sd | SA mean±sd | Δ | every SA seed > every PD seed |
|---|---|---|---|---|
| collab_300_1 | 49.308±0.139 | 50.955±0.456 | +1.646 | yes |
| collab_500_1 | 52.365±0.540 | 55.191±0.443 | +2.826 | yes |
| cost_300_1 | 12.1730±0.0025 | 12.1773±0.0017 | +0.004 | no |
| cost_500_1 | 12.0395±0.0003 | 12.0433±0.0026 | +0.004 | no |
| mixed_300_1 | 24.279±0.166 | 25.189±0.158 | +0.910 | yes |
| mixed_500_1 | 20.574±0.277 | 21.216±0.149 | +0.642 | yes |
| risk_300_1 | 24.094±0.059 | 24.338±0.025 | +0.244 | yes |
| risk_500_1 | 19.297±0.047 | 19.340±0.018 | +0.043 | no |

On the collaboration, mixed and risk-300 instances the gain repeats across seeds. On cost-tight instances the gain is in the same range as seed noise.

**Operator counters.** The format is attempted/legal/accepted/improving, from collab N=500, seed 101, 4.4 s.
- SA: adj 6.23M/4.58M/1.16M/0.57M, ins 12.5M/2.99M/0.74M/0.36M, blk 8.3M/1.05M/0.25M/0.12M, arc 8.3M/0.28M/0.11M/0.086M, swp 6.2M/1.57M/0.36M/0.18M.
- PD: the accepted count equals the improving count (2–4 thousand per operator), because kick moves are not counted.
- Every run's counters are in the `stats` column of the CSVs.

## Caveats

- **Generator.** Only our own planted generator was used (`gen.py`). The cost and trap families are tight relative to a near-Smith or planted order, not relative to a certified optimum.
- **Unimplemented parts.** Window DP and a prefix beam are not implemented.
- **Repository version.** The tests ran on checkout `1945b26`, which adds SOLVER_README.md on top of the reviewed baseline `51efa03`.

## Reproduction

```bash
cd /home/user/ICPC-Online-Challenge-2-2026-
g++ -O2 -std=c++17 -Wall -Wextra solver-anneal/main.cpp -o solver        # contest binary, default sa, 4.4 s
g++ -O2 -std=c++17 files/local_scorer.cpp -o scorer
./solver < solver-anneal/tests/sample1.in > out.txt && ./scorer solver-anneal/tests/sample1.in out.txt
solver-anneal/reproduce.sh /tmp/solver-anneal-work                     # all tests + dev/seed/holdout benches (~20 min)
# single-instance knobs: ANNEAL_MODE=pd|sa ANNEAL_TL=<s> ANNEAL_SEED=<n> ANNEAL_T1=<frac> ANNEAL_STATS=1
# failure ablation: python3 solver-anneal/gen.py trap2 500 1 > t.in; ANNEAL_NOLOOKAHEAD=1 ANNEAL_STATS=1 ./solver < t.in
```

Files:
- `gen.py`: planted generator for the families cost, collab, risk, mixed, trap and trap2, plus `raw` (unplanted).
- `brute.cpp`: exhaustive oracle.
- `test_small.py`: EDF and optimality tests against the oracle.
- `runone.py`, `bench.py`, `summarize.py`, `seedsummary.py`: benchmark harness.
- `tests/`: samples and fixtures.
- `results/`: raw CSVs.
