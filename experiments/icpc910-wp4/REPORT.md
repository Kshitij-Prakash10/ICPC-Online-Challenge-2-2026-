# ICPC910 work package 4: operator utility and throughput

Branch `wp4/operator-utility`, from 3e2f4bb. Raw data is in
`/tmp/claude-0/s/497404932109/scratchpad/icpc910/wp4/` (scratch, not in git).

## Commits

| commit | content | behaviour |
|---|---|---|
| 3f72b62 | per-position cache of the current order's (S,R) pairs; S/R packed into 32 bits; branchy slack-bit refresh | exact: `MERGED_DETERMINISTIC=1` output is byte-identical to 3e2f4bb |
| 8492080 | xoshiro256** instead of mt19937_64, 1024-slot operator pick table, acceptance: no draw if da < -30T, polynomial 2^x instead of exp | new random stream; `AN_BASERNG=1` restores the 3e2f4bb stream (det output identical) |
| 2e244c4 | `initWeights`: OPW0 normalized, a missing (0) entry gets the mean (neutral prior), prior and 25 % floor use the normalized defaults; self-tests | identical to 8492080 for OP_N = 6 |

Speed-only = 8492080. The weighting rule in force is still the 3e2f4bb rule. How a new operator
declares its default weight: append it to the enum and to `OPW0`. If its entry is missing or 0, it
gets the mean of the declared entries. The entries need not sum to 1.

Assumption: `applyMove` handles blocks with len <= MAXL (4) only. The lead fixed this for
W2's longer OP_RCN segments on the integration branch.

## Measurements (baseline, diag build `mkdiag.py`, split screen, seed default)

SA phases are quarters of the SA time. ns are per attempt (rdtsc, 1 attempt in 16).

* The share of time per operator follows the weights. Cost per attempt: adj 85-120 ns,
  ins/swp 140-185 ns, arc 160-210 ns, blk/rev 190-235 ns.
* Legality: arc 0.37-0.40 (0.03-0.05 on local_gain_n500_it), the others 0.54-0.85.
  Budget failures 11-24 % of legal moves overall, 32-64 % on tight families.
* Phase 3 is the last quarter of SA. Incumbent gain per us there: arc 6.3e-9, blk 1.9e-9,
  adj 1.5e-9, ins 1.3e-9, swp 1.3e-10, rev 4e-11. arc accounts for 721 of the 1047 incumbent
  improvements in that phase. The final descent found none.
* True vs penalized gains: the drift penalty is active on 4 of 28 inputs. Penalized and true
  positive gains differ only there.
* Net true gain per operator (sum of accepted d, both signs) in phases 1-2: arc is positive on
  almost every input, and every random operator is negative. Most of the improvements the
  frequency rule counts are recoveries from the operator's own downhill moves. That is the
  over-reward effect suspected in the brief.
* Promote: under 12 ms per run. Calibration: under 1 ms. RNG: 22 % of instructions
  (callgrind, N=500). The N*N S/R table caused 38 % of the L1 misses.
* Throughput, SA iterations/s, geometric mean over 10 inputs x 2 seeds, noisy at +-10 %:
  3f72b62 1.037x, 8492080 1.20x. Callgrind instructions for the same det work: -16 %.

## Weighting experiments (all at full time, through run.py)

| comparison | panel | delta per input [95 % CI] | W/L |
|---|---|---|---|
| static arc-heavy .40 vs old adaptive | 12 plateau x 2 seeds | +0.083 [+0.040, +0.132] | 9/3 |
| static default weights vs adaptive | same | +0.004 [-0.051, +0.059] | 6/6 |
| low swp/rev static | same | -0.042 [-0.090, +0.005] | 3/9 |
| per-us adaptive (v1) vs old | 12 plateau x 2 | +0.041 [-0.013, +0.114] | 7/5 |
| net-gain-weighted adaptive vs old | same | -0.030 [-0.085, +0.017] | 2/10 |
| arc .4 prior + per-us adaptive vs old | same | +0.021 [-0.026, +0.065] | 8/4 |
| **speed-only vs base** | **screen 35 x 2** | **+0.049 [+0.019, +0.088]** | 17/10 |
| per-us adaptive (v1) vs speed-only | screen 35 x 2 | -0.017 [-0.048, +0.011] | 10/17 |
| static arc .45 vs speed-only | screen 35 x 2 | +0.009 [-0.016, +0.034] | 17/10 |

No weighting variant beats speed-only by more than the noise when compared directly on the screen,
so none was adopted. The arc-heavy signal on the plateau panel did not hold up on the screen. W2's
directed OP_RCN probably covers the same ground.

## Final candidate 2e244c4 vs base (full time, run.py, compare.py)

| split | runs/variant | delta per input [95 % CI] | x25 | W/T/L | invalid base/final |
|---|---|---|---|---|---|
| screen, seeds default,1,2 | 105 | +0.041 [+0.015, +0.073] | +1.03 | 20/8/7 | 0/0 |
| screen, seed default | 35 | +0.087 [+0.025, +0.166] | +2.17 | 18/8/9 | 0/0 |
| dev, seeds default,1 | 218 | +0.022 [+0.010, +0.033] | +0.55 | 53/30/26 | 2/2 |
| dev, seed default | 109 | +0.018 [+0.003, +0.034] | +0.46 | 44/31/34 | 1/1 |

The screen seeds default,1 come from the speed-only binary of the screen run, and seed 2 is a
fresh run of 2e244c4. The two are behaviour-identical (det check above).
Wall time: p95 4.409 s, max 4.418 s, the same as base. Peak RSS 18.1 MB on both.
Worst inputs: screen stmt_collab-n500-s1 -0.045; dev stress_skew_n200_s7_it -0.28 and
stmt_cost-n500-s2 -0.14. Both are within single-seed noise of about +-0.2.
Best families on dev: stress_rand +0.21, stress_sparsegain +0.13, stmt_collab +0.08,
rel_gain +0.08. Frozen families (rel_cost, ut, dense) are unchanged.
The invalid runs are all on `unlockhard_n200_s2_ut` (dev), seeds default and 1. Base and final
both exceed the budget there. This is an existing feasibility failure on main, not new.

## Tests

* `ANNEAL_SELFTEST=1`: delta/legality/state checks, including the pair cache, on N = 12..500. All
  mismatch counters are 0. The new weights check passes: neutral prior, pick table within one
  slice, fexp rel. error 7.2e-7.
* `solver-merged/run_tests.sh quick` (pinned to core 0): FAILURES 0.
* ASan+UBSan (-O1) self-tests on 5 generated cases, plus full runs on 5 screen inputs: clean, valid.
* Det differential (`MERGED_DETERMINISTIC=1 MERGED_TL=0.8 MERGED_HARD_WALL=100`): 3f72b62 is
  byte-identical to base. 8492080/2e244c4 with `AN_BASERNG=1` are byte-identical to base.
  2e244c4 is identical to 8492080. Without `MERGED_HARD_WALL`, a loaded core 0 trips the
  wall-clock safety stop, and outputs then differ.
* `tools/make_submission.py`: 53,553 characters (+1,986 vs 51,567), machine code identical.

## Reproduce

```
python3 mkdiag.py solver-merged/main.cpp diag.cpp && g++ -O2 -std=c++17 diag.cpp -o diag
run.py --variant d=diag:W4OUT=/abs/out.w4 ...; python3 agg.py out.w4 [--per-inst]
python3 mkiter.py SRC DST   # SA iteration dump for throughput (tput.py A.w4 B.w4)
```
