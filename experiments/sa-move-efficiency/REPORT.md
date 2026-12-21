# SA move efficiency (branch fix/sa-move-efficiency)

Goal: raise the number of useful SA proposals per second in `an::propose` / the move evaluators /
the operator weights of `solver-merged/main.cpp`. `an::runSA`, `movFeasible`, `descend` and the
temperature schedule are unchanged.

## Change

1. **Legality without scanning.** A move used to be checked by walking every agent it jumps over.
   Now a state also keeps prefix sums of O and W along the order and, for k = 1..4, bitsets of the
   positions whose agent has less than k slack to its window on each side. With those:
   * precedence: a block jumping left over [t, a) is illegal iff a member has a direct predecessor
     (transitively reduced DAG) outside the block at a position >= t. Any longer chain passes
     through such a predecessor. The same holds on the right with successors. Swaps work the same way.
   * windows of the jumped agents: one masked bitset test over N/64 words.
   * cost delta: O(1) from the prefix sums. Gain and risk deltas are unchanged but read from an
     interleaved S/R matrix, so one pair costs one cache line.
   `applyMove` refreshes pos, the prefix sums and the bitsets over the range it already rewrites.
2. **Targets clipped to the legal range.** `leftLimit` and `rightLimit` give the exact legal start
   range of a block (precedence, the member windows and the jumped windows). `ins`, `blk` and the
   moving `rev` draw their target inside it: 60 % at distance <= 10, otherwise uniform over the
   legal side. So they are legal by construction unless the block cannot move at all. `swp` clips
   j (or i) to the moving agent's legal side and checks only the other agent. `adj` has an O(1) path.
3. **`arc` fallback.** There are two ways to make y follow x. The second is tried when the first is
   illegal, which is now cheap.
4. **Adaptive operator weights.** `pickOp` re-weights the operators every 65,536 picks. The weight
   is 25 % the default plus 75 % the operator's share of recent improving moves per attempt, from
   the existing SA/descent counters. The prior is the mean rate, worth 2,000 attempts, and updates
   are smoothed (EMA 0.3). No operator falls below a quarter of its default weight.
5. `irand` uses multiply-shift instead of `%` (no 64-bit division per draw).

Exactness: the deltas are computed with the same integer formulas as before. Every incumbent is
still fully re-verified by `promote` and by the top-level `accept`. The old scanning evaluators
were removed, because no operator proposes blocks longer than MAXL = 4. `ANNEAL_SELFTEST=1` now
also checks every fast evaluator on random (a, len, t) against the full evaluator. It checks the
legal-range claim of leftLimit/rightLimit for every target t, and checks the incremental state
(pos, prefix sums, bitsets, C/G/E) against a fresh `init`.

## Validation

Build: `g++ -O2 -std=c++17 -Wall -Wextra`: no warnings.

Self-test (`ANNEAL_SELFTEST=1 SB_NOEXACT=1`, file `selftest_final.txt`) on 19 instances:
N = 10 (x7, gen.py, from unconstrained to forced), 30, 80, 100 (x2), 160, 200 (x2) and 500 (x5:
cost, gain, local_risk_it, unlockhard_ut, stress_entangled_it). All lines show
`delta_mismatch=0 false_illegal=0` and `mismatch=0 range_mismatch=0 state_mismatch=0`.

### Throughput (one run, default TL, seed 1; `throughput.md`; base = base + counters only)

"legal" counts budget-feasible moves; "struct" counts structurally legal ones. M = million per
second of SA.

| instance | base Mprop/s | base legal | base Mlegal/s | base Macc/s | new Mprop/s | new legal | new Mlegal/s | new Macc/s |
|---|---|---|---|---|---|---|---|---|
| corp local_gain_n500_it | 6.93 | 0.28 | 1.93 | 0.52 | 4.87 | 0.71 | 3.46 | 0.77 |
| corp local_risk_n500_it | 9.94 | 0.10 | 0.98 | 0.32 | 6.47 | 0.39 | 2.52 | 0.60 |
| corp rand_n500 | 5.82 | 0.44 | 2.57 | 0.63 | 4.07 | 0.79 | 3.20 | 0.70 |
| corp zeroout_n500 | 5.95 | 0.41 | 2.44 | 0.25 | 4.82 | 0.70 | 3.36 | 0.26 |
| rel gain-n500 | 5.44 | 0.56 | 3.04 | 0.66 | 4.39 | 0.79 | 3.46 | 0.67 |
| rel mixed-n500 | 6.18 | 0.44 | 2.74 | 0.67 | 3.95 | 0.77 | 3.06 | 0.71 |
| stmt collab-n300 | 4.66 | 0.75 | 3.48 | 0.75 | 3.68 | 0.90 | 3.32 | 0.63 |
| stmt collab-n500 | 4.76 | 0.63 | 3.00 | 0.79 | 3.83 | 0.84 | 3.21 | 0.70 |
| stmt cost-n300 | 4.88 | 0.16 | 0.78 | 0.11 | 6.63 | 0.27 | 1.76 | 0.25 |
| stmt cost-n500-s2 | 4.88 | 0.26 | 1.27 | 0.17 | 5.34 | 0.50 | 2.66 | 0.33 |
| stmt cost-n500-s3 | 5.73 | 0.41 | 2.38 | 0.21 | 4.80 | 0.62 | 2.98 | 0.29 |
| stmt risk-n500-s1 | 4.02 | 0.75 | 3.01 | 0.73 | 4.00 | 0.90 | 3.60 | 0.69 |
| stmt risk-n500-s3 | 5.90 | 0.55 | 3.25 | 0.92 | 4.57 | 0.80 | 3.64 | 0.81 |

* Structurally legal proposals rose from 0.10–0.75 to 0.39–0.90.
* Legal moves per second rose by 1.1–2.6x on constrained or tight instances (local_*_it and the
  cost family). They rose by about 1.0–1.2x where most proposals were already legal.
* Raw proposals per second dropped, because legal proposals cost a delta evaluation.
* `arc` legality on stmt cost-n500-s2 (self-test proposals from the same random states) went
  from 42 % to 61 %. Budget rejection remains the main limit there; it is untouched here.
* Machine shared with another agent: single runs are noisy (+-15 %).

### Paired quality (`results_full.csv`, `paired_full_*.md`)

Setup: 164 instances x seeds {1, 2}, default TL, `MERGED_SEED` paired, 2 processes at a time,
scored with /tmp/af/scorer. The instances are:
* (a) the 52 headroom instances other than release (`hr-stmt` 32, `hr-corp` 20).
* (b) the evaluator release suite with N >= 160 (80: cost/gain/mixed/risk x N 160/500 x 10).
* (c) /tmp/af/corpus/it (16) and every third ut instance (16).

v4 is the committed code. v3 is the same code without adaptive weights.

| suite | runs | v4 - base | 95 % CI | W/L | worst |
|---|---|---|---|---|---|
| headroom stmt | 64 | +0.108 | ±0.040 | 44/14 | -0.229 |
| headroom corp | 40 | +0.091 | ±0.079 | 17/8 | -0.147 |
| release N>=160 | 160 | +0.061 | ±0.015 | 126/33 | -0.193 |
| corpus it | 32 | +0.067 | ±0.085 | 12/10 | -0.442 |
| corpus ut (1/3) | 32 | +0.012 | ±0.020 | 8/2 | -0.065 |
| **ALL** | **328** | **+0.069** | **±0.017** | **207/67** | **-0.442** |

| release family (N 160+500) | runs | v4 - base | 95 % CI | W/L |
|---|---|---|---|---|
| cost | 40 | +0.001 | ±0.001 | 32/7 |
| gain | 40 | +0.109 | ±0.033 | 35/5 |
| mixed | 40 | +0.063 | ±0.037 | 28/12 |
| risk | 40 | +0.069 | ±0.027 | 31/9 |

* Headroom statement-like families: collab +0.140 ±0.086, cost +0.070 ±0.044, risk +0.142 ±0.095.
* By size: N=50 -0.02 (n=10, converged), N=100 +0.03, N=160 +0.04, N=200 +0.02, N=300 +0.10,
  N=500 +0.10.
* Validity: 328/328 for both. Max wall time: base 4433 ms, new 4423 ms.
* v3 (no adaptive weights) vs base: +0.061 ±0.020.
* v4 vs v3 overall: +0.008 ±0.016, not significant. The adaptive weights help the
  release/statement families (rel +0.028 ±0.016, hr-stmt +0.038 ±0.030). They hurt the
  interval-tight corpus (it -0.101 ±0.083, 4/17). v4 was kept because the release suite is the
  judge-like one, and v4 is still >= base on it.

Families with negative means are all one instance x 2 seeds, so the CIs are not meaningful:
* hr-corp local_cost_n500_it: -0.016, both seeds.
* hr-corp zeroout_n500: -0.13, both seeds.
* it local_mixed: -0.03.
* ut unlock: -0.016.

`stress_rand_n200_s7_it` looks like a real small loss: -0.44, -0.21, and -0.22 in the fresh run,
about -0.6 %.

Fresh check of the final binary (`results_fresh_final.csv`): 19 other N=200 it/ut instances, seed 1.
* Mean -0.035 ±0.034, 0 wins / 6 losses, 13 ties. Most ut instances are forced or converged.
* The losses are -0.22 stress_rand_n200, -0.20 stress_zeroout_n200, -0.19 tester_zeroout_n200
  and -0.05 or less on the rest.
* stress_zeroout_n200 was +0.33 and +0.29 in the full run, so single runs are noise-dominated.
  Still, N=200 tight-corpus instances are the weakest spot of the change.
* Validity 19/19.

## Caveats

* `MERGED_DETERMINISTIC=1`: the work-clock charges of the new code are approximate (an extra
  8*NW MOVE_SCAN units per proposal replaces the old scan charge). Only the default wall-clock
  mode was validated. Det-mode runs may end at the hard wall or slightly early.
* `submission.cpp`, the compact copy, was not regenerated. A rough compaction estimate of the new
  main.cpp is about 61.8 K characters, under the 65,535 limit with about 3.7 K to spare.
* Gains are about +0.07 points per test on average, and +0.1 at N >= 300. On a 25-test judge that
  is about +1.5–2.5 points total if the judge resembles the release and statement families.

Reproduce: `runset.sh OUT instances_full.txt "1 2" BASE_BIN NEW_BIN` then
`paired.py OUT/results.csv base new`. For counters, build with `stats.patch` and use
`throughput.sh` / `tput.py`.
