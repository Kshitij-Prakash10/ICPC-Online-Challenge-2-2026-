# SA cost-drift control (branch `fix/sa-cost-levels`)

The change is in `solver-merged/main.cpp`, `an::runSA` only (+21/-4 lines). The proposal code,
`movFeasible`, fb and the output path are not touched.

## Problem (from the headroom study)
When the budget is loose (cheapest cost well below B), the annealer at high temperature drifts to
expensive orders. Far more legal moves raise C than lower it, and the walk does not come back as it
cools. At N=500 on random-S instances, a 30 s run, or a hard cost cap below B, gained +0.3..+1.4.
A *fixed* cap lost 0.2..0.9 on tight budgets and up to 2.7 on planted sparse high-gain instances.

## Change
* **Probe:** plain SA for the first 10 % of the SA time. Then measure the drift
  D = mean over [5 %, 10 %] of (C_cur − C_start)/B. D is the objective lost to cost, in log units.
* **Gate:** the extra weight below turns on only if **D ≥ 0.06**. Otherwise the run is identical to
  the base solver (same RNG stream).
* **Extra cost weight:** acceptance uses `d − λ·dC`, with λ = 9·(1 − fr/0.85)/B. This means a cost
  weight of 10/B at the start that decays linearly to the true 1/B at 85 % of the SA time. The
  last 15 % and the final descent use the true objective.
* **True objective kept:** promotion and the output always use the true objective. The budget rule
  (C ≤ B) is unchanged, so an over-budget order is never produced.
* **Tight budgets are not affected by construction.** The walk cannot drift more than (B − C0)/B,
  so the gate never fires when Cmin/B ≳ 0.94.
* **Switches:** `ANNEAL_NODRIFT=1` disables the feature for A/B tests. With `MERGED_LOG=1`, stderr
  gets `ANNEAL drift D=.. on=..`.

## Design path (tuning data in `data/tune_r*.csv`, knob build = `exp_knobs.patch`)
All screening runs used the default 4.4 s with 2 processes and 28 dev instances from the headroom
set (`data/dev.txt`).

| variant (dev set, paired vs base) | runs | mean | notes |
|---|---|---|---|
| cap segments: 40 % uncapped, then cap Cmin+0.5(Cbest−Cmin) | 28 | +0.01 | +1.2 rand, −0.6 tight cost, −0.45 adv_gain_risk |
| cap segments, a=0.3 | 28 | −0.08 | time split hurts broadly |
| Lagrangian M0=4 (ungated), end 0.7 | 28 | +0.07 | |
| Lagrangian M0=10 (ungated), end 0.7 | 56 | +0.08 | +1.0 rand/stress/local_gain; −0.44 adv_gain_risk_corr, −0.34 local_risk |
| Lagrangian M0=30 (ungated) | 56 | +0.05 | tight cost −0.9 |
| Lagrangian M0=10, end 0.9 (ungated) | 56 | +0.04 | adv_sparse_high_gain −1.4 |
| Lagrangian M0=10, end 0.5 (ungated) | 56 | −0.00 | gains vanish |
| **drift-gated** M0=10, end 0.7 | 84 | +0.14 ± 0.08 | not triggered: +0.006 ± 0.025 |
| drift-gated M0=20, end 0.7 | 84 | +0.16 ± 0.10 | |

The drift D at 10 % separated gainers from losers on the dev set:

* gainers: rand 0.18–0.22, stress_rand 0.22–0.32, local_gain 0.085–0.095, collab(B=3Cmin) 0.07–0.10
* losers or neutral: adv_gain_risk_corr 0.025, adv_sparse 0.015, local_risk 0.017, tight cost ≤ 0.04,
  risk(B=10Cmin) ≤ 0.05

To check that the threshold was not tuned to the dev set, it was tested on 28 freshly generated
statement-like instances (`mk2.sh`/`mklist.txt`/`gen.py`) and 29 corpus instances: +0.10 overall,
+0.48 on triggered runs.

On a 20-instance triggered set (`data/trig.txt`, seeds 3–4):

| variant | mean vs base |
|---|---|
| M0=10, end 0.7 | +0.42 |
| **M0=10, end 0.85** | **+0.58** |
| M0=15, end 0.7 | +0.42 |
| M0=10, end 0.95 | +0.52 |
| M0=15, end 0.85 | +0.53 |

M0=10 with end 0.85 was chosen.

## Validation (final code vs base = HEAD `solver-merged/main.cpp`)
* **Build:** `g++ -O2 -std=c++17 -Wall -Wextra`, no warnings.
* **Runs:** default time limit, 2 concurrent processes, seeds 11 and 12, paired by
  (instance, seed), 730 pairs. Raw data: `data/validation.csv`; all tables: `data/validation_tables.md`.
* **Suites:**
  * A = all 76 headroom instances (stmt cost/collab/risk, release subset, corpora), with dev
    instances reported separately, plus 28 generated holdout instances (`hold/`, including tight
    cost B ≤ 1.05·Cmin and moderate B ≥ 1.2·Cmin) and 29 corpus holdout instances (fresh/sweep).
  * B = evaluator release suite, 200 instances (`benchmark.py export release`).
  * C = /tmp/af/corpus/it (16) plus every third ut instance (16).
* **Validity:** 730/730 valid for both. **Max wall:** 4.42 s base, 4.42 s final.

### Per suite

| group | runs | mean delta ± 95% CI | W/L | worst | best | triggered | positive-score base/final | max wall base/final (s) |
|---|---|---|---|---|---|---|---|---|
| A-dev(tuned) | 56 | +0.1449 ± 0.1397 (*) | 22/28 | -0.631 | +2.380 | 10 | 56/56 | 4.41/4.42 |
| A-headroom(rest) | 96 | +0.0123 ± 0.0228 | 44/38 | -0.306 | +0.495 | 6 | 96/96 | 4.41/4.41 |
| A-holdout-corpus | 58 | +0.1599 ± 0.1235 (*) | 21/9 | -0.604 | +1.903 | 14 | 58/58 | 4.41/4.41 |
| A-holdout-gen | 56 | +0.1048 ± 0.0924 (*) | 30/26 | -0.561 | +1.303 | 16 | 56/56 | 4.41/4.41 |
| B-release | 400 | +0.0033 ± 0.0062 | 119/104 | -0.313 | +0.302 | 0 | 400/400 | 4.42/4.41 |
| C-it | 32 | +0.1569 ± 0.1694 | 13/9 | -0.248 | +1.978 | 6 | 32/32 | 4.41/4.41 |
| C-ut | 32 | -0.0077 ± 0.0093 | 2/6 | -0.136 | +0.027 | 0 | 32/32 | 4.41/4.41 |
| ALL | 730 | +0.0418 ± 0.0188 (*) | 251/220 | -0.631 | +2.380 | 52 | 730/730 | 4.42/4.42 |
| ALL excluding A-dev(tuned) | 674 | +0.0332 ± 0.0166 (*) | 229/192 | -0.604 | +1.978 | 42 | 674/674 | 4.42/4.41 |
| triggered runs only | 52 | +0.6536 ± 0.1776 (*) | 45/7 | -0.604 | +2.380 | 52 | 52/52 | 4.41/4.41 |
| not-triggered runs | 678 | -0.0051 ± 0.0071 | 206/213 | -0.631 | +0.357 | 0 | 678/678 | 4.42/4.42 |


(*) means the 95 % CI excludes 0 in favour of the change; (-) means it excludes 0 against it.

Selected families (the full list is in `data/validation_tables.md`):

| family | runs | mean ± CI | triggered |
|---|---|---|---|
| holdout corpus rand_n200/n500 | 14 | +0.72 ± 0.38 | 14 |
| it stress_rand | 4 | +1.01 ± 0.94 | 4 |
| it local_gain | 2 | +0.69 | 2 |
| holdout gen cost, B ≥ 1.2·Cmin | 14 | +0.27 ± 0.28 | 8 |
| holdout gen collab, B ≥ 1.2·Cmin | 18 | +0.12 ± 0.13 | 6 |
| holdout gen cost, B ≤ 1.05·Cmin (tight) | 12 | −0.05 ± 0.14 | 0 |
| headroom stmt-cost (tight) | 24 | +0.02 ± 0.04 | 0 |
| release, all 20 families | 400 | +0.003 ± 0.006 | 0 |
| ut (tight) | 32 | −0.008 ± 0.009 | 0 |

No family is significantly negative except two families where the gate never fired: dev `gain`
(4 runs, −0.07) and ut `unlock` (6 runs, −0.013). Untriggered runs execute the same search as the
base solver, so these differences are wall-clock noise. Across all 678 untriggered pairs the mean
is −0.005 ± 0.007. A same-binary repeat on the dev set (`tune_r3.csv` tag m0 vs base) showed
per-run noise of up to ±0.5–1.3.

## Assessment
* The change is a no-op unless the walk visibly drifts to expensive orders (D ≥ 0.06). When it fires,
  the gain is +0.65 ± 0.18 per run (45 of 52 runs win, worst −0.60).
* **Expected judge impact is small.** None of the 200 release-suite instances and none of the tight
  corpora trigger. The judge's scores (25–47) suggest budget-pressured instances, where the gate
  stays off. The gain appears only on loose or moderate budgets with random S, at N ≥ 200.
* **Risks:**
  * The threshold 0.06 and the weight 10/B are empirical. They were checked on held-out instances,
    but the triggered set is small (about 25 distinct instances).
  * `adv_gain_risk_corr`-type instances (cheap basin has much worse gain) lose about 0.3–1 when the
    weight is forced on. They have D ≈ 0.025, below the gate.
