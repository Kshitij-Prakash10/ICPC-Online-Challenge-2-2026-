# WP3: seed diversity and cost-aware trajectory allocation (branch `wp3/trajectory`)

Baseline: main 3e2f4bb. All timed runs used the shared `run.py` (one pinned core per run, 4.4 s
default cutoff, scored by the unmodified scorer) and were compared with `compare.py`. Invalid runs
count as 0. Means are per input: repeats are averaged first, and the CI is a stratified bootstrap
over inputs. Raw rows are in `/tmp/claude-0/s/497404932109/scratchpad/icpc910/wp3/*.jsonl` and are
not in git.

## What changed (commit 631fa65, +12/-3 lines in `an::runSA`)
The drift probe takes the first 10 % of the SA time. When it finds no drift (D < 0.06), the rest of
the time anneals from fraction 0.4 of the geometric schedule instead of 0.1. In temperature, it
jumps from 0.63·T0 to 0.16·T0, and the remaining cooling gets 1.5x more time. When the gate fires,
the run is unchanged.
- Kill switch: `ANNEAL_JUMP=0`. `ANNEAL_JUMP=<f>` sets the fraction. `ANNEAL_NODRIFT=1` also disables it.
- `ANNEAL_JUMP=0` gives output identical to 3e2f4bb in `MERGED_DETERMINISTIC` mode (checked on 4 inputs).
- Compact submission: 51,727 characters (+160).
- Checks: `ANNEAL_SELFTEST` passes, `run_tests.sh quick` reports 0 failures, and an ASan/UBSan build is clean on 4 small runs.

## Start score vs end score (diagnosis, `diag_seedidx.jsonl`)
SA was forced to start from each collected seed in turn (`W3_SEEDIDX`, built by `mkdiag.py`). The
seeds are edf, fb best, fb cheap and the three greedy constructors. This covers 35 screen inputs at
the default seed.
- **The start is mostly forgotten.** At T0 the walk drops far below a good seed within 2 % of the
  run. For example, stmt_risk-n500 falls from 57.1 to 38.5 points, and local_gain from 40.0 to 25.2.
- **The incumbent stays at the start until late.** It first improves after 60-80 % of the run.
- **Start score predicts end score only weakly.**
  - Within-input Spearman correlation between start and end: mean 0.18 (31 inputs with at least 3 feasible seeds).
  - End scores across seeds spread by 0.19 on average. Re-running the same start differs by 0.07 on average.
  - Picking the best end seed per input (an oracle) beats the default best-start rule by only +0.031.
    That is within the bias expected from picking the maximum of noisy runs.
- **Where the start does matter, it is through cost drift.** On local_gain and stress_rand,
  expensive seeds give a drift D < 0.06, so the gate stays off and the run ends 0.4-1.0 lower.
  The default rule (start from the best-scoring seed) already avoids this.
- **Seed diversity is plentiful but buys nothing.** On average there are 4.9 feasible seeds and
  4.0 distinct ones (adjacency overlap < 0.8 with the chosen start).
- **Construction is cheap:** 0.002-0.07 s before SA, at most 1.6 % of the run. On frozen tight
  inputs every seed ends at the same score.

## Ablation (paired vs base)
| idea | set | delta per input [95 % CI] | W/L | verdict |
|---|---|---|---|---|
| probes: 3 distinct seeds × 5 % of the schedule, continue the best (mean score over the probe's second half) | 12 screen inputs (N ≥ 300) × 2 seeds | +0.032 [-0.032, +0.116] | 4/8 | removed. Driven by 2 high-variance inputs; small losses elsewhere match the ~10 % time cost |
| unconditional skip of the first 40 % of the schedule | same 12 × 2 | -0.021 [-0.153, +0.087] | 8/4 | rejected: stress_rand -0.72, stmt_collab-n300 -0.25 (gate-firing inputs) |
| jump to 0.25 when the gate is off | 18 gate-off screen inputs × 2 seeds | -0.001 [-0.037, +0.032] | 9/9 | |
| **jump to 0.40 when the gate is off** | same 18 × 2 | +0.038 [+0.005, +0.072] | 12/6 | **kept** |
| jump to 0.55 when the gate is off | same 18 × 2 | -0.071 [-0.154, -0.001] | 9/9 | too far (zeroout -0.42..-0.63) |
| feedback cost weight (gate unchanged; ×1.3 when a 1 % window raises C without paying for it, ÷1.3 when C falls; capped 1..30/B; linear decay to 0.85 kept) | 16 drift-sensitive inputs × 2 seeds | -0.022 [-0.202, +0.182] | 4/10 | rejected. The cooling trend lowers λ too early, so cost ends higher: stress_rand_n500 -0.83 (C/B 0.29 → 0.32), local_gain -0.35. One win: stress_rand_n300 +1.15 |

**Seed policy alone:** no change is recommended. The current best-start rule is not beaten (see the diagnosis).
**Penalty policy alone:** the current drift gate is kept as it is; the feedback variant lost.
**Combined:** the shipped change is the schedule jump only, which is tied to the gate decision.
Results for the jump fractions 0.25 / 0.40 / 0.55 do not change monotonically. Read the 0.40 result as weak evidence.

## Final candidate (631fa65) vs base 3e2f4bb
| set | runs/variant | delta per input [95 % CI] | x25 | W/T/L (inputs) | invalid base/cand | wall p95 / max (s) base, cand | peak RSS |
|---|---|---|---|---|---|---|---|
| screen, 35 inputs, seeds default,1,2 | 105 | +0.018 [-0.004, +0.041] | +0.46 | 19/7/9 | 0/0 | 4.411/4.418, 4.410/4.412 | 17.8 MB |
| screen, seed default only | 35 | -0.037 [-0.097, +0.013] | -0.93 | 14/7/14 | 0/0 | | |
| dev, 109 inputs, seeds default,1 | 218 | +0.023 [+0.009, +0.038] | +0.57 | 52/28/29 | 3/3 | 4.409/4.419, 4.409/4.416 | 18.2 MB |
| dev, seed default only | 109 | +0.026 [+0.009, +0.044] | +0.66 | | | | |
| screen + dev pooled, 144 inputs | 323 | +0.022 [+0.010, +0.035] | +0.54 | | 3/3 | | |

- **Validity.** The 3+3 invalid runs are the same runs on both sides: tester_rand_n200_s1_ut (seed
  default) and unlockhard_n200_s2_ut (both seeds). There, the front end finds no feasible order and
  SA never starts. There is no new validity failure.
- **Screen split by code path.**
  - On the 4 inputs where the gate fires, the code path is identical, so the delta measures noise:
    +0.031 (worst input stress_rand_n200 -0.26).
  - On the 8 frozen inputs: -0.000.
  - On the 23 inputs where the jump is active: +0.023 (16 wins, 7 losses).
- **Families.**
  - Gains: dev it +0.078, stmt_collab +0.090, rel_risk +0.070, rel_mixed +0.046, stmt_risk +0.042.
    Screen stmt_risk +0.060, rel_risk +0.054, stmt_cost +0.044.
  - Losses: ut -0.013 to -0.015, dev stmt_cost -0.014. Worst single inputs are about -0.20
    (stress_zeroout_n200_s917 and tester_zeroout_n200_s1_ut). Zero-output instances are the
    consistent weak spot; at 0.55 the losses on them grew to -0.4 to -0.6.

## Recommendation
- **Default: jump to 0.4 on, for integration.** The kill switch is `ANNEAL_JUMP=0`.
  - Pooled gain over 144 inputs is +0.022 per input (CI above 0). That is +0.54 points per 25 tests.
  - The gain is about 2 % of the +0.89 planning target.
  - It costs 160 characters, adds no time, and leaves validity unchanged.
  - It is weak: the default-seed screen run was negative, and the result does not change
    monotonically across fractions. The lead's private holdout should decide.
- **Seed policy:** keep the current rule (start from the best-scoring feasible seed). Probes,
  archives and diversity are not worth it.
- **Penalty policy:** keep the current drift gate unchanged.
- **Ceiling for this work package.** 20 s runs gain only +0.124 per input on screen (lead's
  diagnosis). Any scheduling-only change can at best emulate more time, so none can approach the
  target. Nothing here is judge evidence.
- **Integration note.** The change touches only the `fr`/`T` lines of the runSA time-check block.
  A change from W4 to the loop body would merge without conflict.

## Reproduce
```
python3 experiments/icpc910-wp3/mkdiag.py solver-merged/main.cpp diag.cpp && g++ -O2 -std=c++17 diag.cpp -o diag
python3 run.py --variant best=diag:MERGED_LOG=1,W3_SEEDLOG=1,W3_TRACE=1 --variant s0=diag:MERGED_LOG=1,W3_SEEDLOG=1,W3_TRACE=1,W3_SEEDIDX=0 ... --split screen --out seedidx.jsonl
python3 experiments/icpc910-wp3/seedtab.py seedidx.jsonl
python3 run.py --variant base=bin/base_3e2f4bb --variant cand=<build of 631fa65> --split screen --seeds default,1,2 --out final_screen.jsonl
python3 run.py ... --split dev --seeds default,1 --out final_dev.jsonl; python3 compare.py final_*.jsonl --a base --b cand
```
The probe code is in commit 9d2eb7a (`ANNEAL_PROBE=1`). The feedback variant was never committed.
