# ICPC910: integration report

Baseline: main 3e2f4bb (judge: 887.7840 on 25 preliminary tests, 25/25 OK). Candidate branch:
`icpc910/candidate`, `submission.cpp` 57,033 characters,
sha256 `0dc81c97d390ce2771cb4612290bc4d0a3aba09d7f5c06558e1be3e4e7b9d3c0`. Goal of the pass: 910 preliminary points (+0.889 per test).

**Outcome.** The candidate gains +0.118 points per input on a hidden holdout (95 % interval +0.091 to +0.149) and removes most of the invalid outputs that main produces on
tight budgets. **910 is not verified and is not expected**: the measured local gain is about
13 % of what 910 needs. No judge run has been made with this build.

## What is in the candidate

| Patch | Source | Why it is in |
|---|---|---|
| Directed segment exchange `OP_RCN`, tournament endpoints, periodic re-ranking of the arc lists | WP2, 52c22a3 | nearly all of the score gain |
| Cost-only annealing in the feasibility front end | lead, `icpc910/fb-cost-anneal` | repairs guaranteed-feasible inputs that main gets wrong |

Kill switches: `AN_NORECON=1`, `FB_CSA=0`. The 4.4 s cutoff, the exact small solver, the forced-order
shortcut, the structural construction, the budget repair and the validated fallback are unchanged.

## Hidden holdout (103 inputs, 3 seeds, packaged `submission.cpp` against main)

| | Inputs x seeds | main total | candidate total | Delta per input [95 % CI] | x25 | W/T/L |
|---|---|---|---|---|---|---|
| All seeds (default, 1, 2) | 103 x 3 | 10745.3609 | 10781.8960 | **+0.1182 [+0.0905, +0.1494]** | +2.96 | 67/17/19 |
| Default seed only | 103 x 1 | 3582.4553 | 3594.5686 | +0.1176 [+0.0870, +0.1520] | +2.94 | 65/17/21 |
| 25-case mixed panel, all seeds | 25 x 3 | 2732.0914 | 2743.0232 | +0.1458 [+0.0804, +0.2166] | +3.64 | 16/5/4 |
| 25-case mixed panel, default seed | 25 x 1 | 910.9831 | 914.9479 | +0.1586 [+0.0888, +0.2416] | +3.96 | 16/5/4 |

The panel total of 914.9 is **not** a judge estimate: main itself scores 911.0 on that panel and
887.8 on the judge. Only the differences carry over, and only roughly.

- Validity: 309 of 309 runs valid for both builds; no crash or timeout.
- Wall time: p95 4.407 s for both, max 4.413 s main and 4.410 s candidate. Peak RSS 18.9 MB for both.
- Family deltas: stress_rand +0.61, stmt_collab +0.48, stress_zeroout +0.43, rel_gain +0.23,
  rel_risk +0.19, sagen_mixed +0.18, stress_skew +0.16, rel_mixed +0.13, stmt_risk +0.11. Unchanged:
  rel_cost, sagen_cost, sagen_collab, stress_entangled and most tight `adv_*` inputs. Lower:
  stress_sidney -0.04, stmt_cost -0.008.
- Worst inputs: stmt_cost_n300_s44 -0.11, stress_sidney_n500_s7415 -0.08, stmt_cost_n300_s45 -0.07.
  All are three-seed means on inputs whose budget binds, where single runs of one build already
  differ by about that much. No family shows a consistent loss.
- Raw paired rows: `holdout_paired.csv`.

The holdout was fixed before either patch in the candidate was committed, was not shown to the
workers, was not used for any tuning, and was run once, on the frozen candidate only.

## Ablation

Mean paired points per input, 95 % bootstrap interval over inputs within families.

| Change | Data | Delta per input | Decision |
|---|---|---|---|
| WP1 exact partial reordering (4 variants) | screen 35 | -0.028 to -0.002 | rejected |
| WP2 segment exchange alone | screen 35 x 3 seeds | +0.096 [+0.057, +0.138] | in |
| WP2 final (with endpoints and re-ranking) | screen 35 x 3 | +0.129 [+0.065, +0.206] | in |
| WP2 final | dev 109 x 2 | +0.106 [+0.079, +0.137] | in |
| WP3 schedule jump alone | dev 109 x 2 | +0.023 [+0.009, +0.038] | not on top of WP2, see below |
| WP4 speed patch alone | dev 109 x 2 | +0.022 [+0.010, +0.033] | not on top of WP2, see below |
| WP3 + WP4 on top of WP2 | dev 108 x 2 | +0.006 [-0.008, +0.019] | left out |
| WP3 + WP4 on top of the candidate | screen + dev 144 x 2, new seeds | +0.006 [-0.005, +0.018] | left out |
| WP3 on top of the candidate | same | -0.062 [-0.193, +0.012], one invalid run | left out |
| Cost-annealed start for the score annealer | 4 inputs x 3 seeds | -0.04 optional, -0.60 forced (0 of 12 won) | rejected |

- The WP3 row with the invalid run is timing luck on `tester_rand_n200_s1_ut`: the front end of the
  two builds is the same code.
- The forced cheap start loses because the start temperature is calibrated on the start order and
  comes out at less than half its usual value there.
- The trial build with all patches needed two interaction fixes (`applyMove` pair cache for long
  segments, operator table built after the operator weights). They live on `icpc910/integration`.

## Front end: cost annealing

`unlockhard_n200_s2_ut` always stopped 0.158 % over budget. WP1 located the reason: the known valid
order is behind a cost barrier of 1.3 to 1.9 %, higher than any kick-and-repair step climbs. The new
stage anneals cost alone with single inserts and exchanges at any distance. It starts after 1 s of
the old search without a feasible order, runs in 0.8 s stints, and repairs the best order of each
walk's cold half. Inputs solved before that point are untouched (byte-identical in deterministic mode
on the inputs checked).

| Set (feasibility phase only) | main invalid | new invalid |
|---|---|---|
| 5 hardest tight inputs, seeds 51-66 | 39 / 80 | 3 / 80 |
| 48 tight inputs, seeds 7-9 (earlier schedule) | 8 / 144 | 2 / 144 |
| 7 random-structure N = 500 inputs, budget 0.5 / 2 / 4 % above the cheapest known cost, seeds 5-7 (earlier schedule) | 14 / 63 | 0 / 63 |

The budgets of the last row come from the cheapest cost either build found, usually the new one, so
that row favours the new build. The first row's inputs were also used for tuning, with other seeds.

## Where the remaining gap is

- The best score ever recorded per screening input (any variant, seed or run length up to 20 s) was
  0.10 per input above the combined trial build, 0.20 above main.
- The best of 4 to 8 seeds beats the average seed by 0.065 on average over 142 inputs. Only
  random-structure inputs with loose budgets show more (up to 0.57).
- 65 of 141 inputs sit within 1 % of the budget. For the tight fixtures probed the budget is the
  cheapest known cost, so there is nothing left to trade.
- The previous score patch measured +0.108 per run locally and gave +5.8 on the judge in total. One
  data point; it does not justify a forecast.

## Correctness

- Official samples and the quick suite (`solver-merged/run_tests.sh WORK quick`): 0 failures.
- Fuzz on the packaged file: 180 cases, N <= 11 against the optimum, 0 issues. On the same source
  built from `main.cpp`: 265 cases including 50 under ASan/UBSan, 0 issues.
- Operator self-tests under sanitizers on 6 inputs: every mismatch counter 0, including the full
  state comparison after accepted moves.
- Cost annealer against full recomputation (`csa_check.py`): 3.7 million accepted and rejected
  proposals on 6 inputs, 0 mismatches.
- Deadline interruption (0.02 to 1.1 s, 40 runs): the same 8 invalid runs as main, all on two tight
  inputs stopped within 0.4 s.
- `files/local_scorer.cpp` unchanged (sha256 b667d71c...).

## Remaining risks

- `tester_rand_n200_s1_ut` (zero slack) can still end over budget: 3 of 16 seeds, main 8 of 16.
- Search is bounded by wall-clock time, so a borderline input can flip between runs.
- A much slower judge machine shortens the search; the local gains assume this container's speed.

## Reproduce

Scripts here use the absolute paths of the session container; adjust them elsewhere.

```
python3 tools/make_submission.py
g++ -O2 -std=c++17 submission.cpp -o final
python3 run.py --variant base=BASE_BIN --variant final=final --manifest manifest_holdout.tsv \
    --split holdout --seeds default,1,2 --out holdout.jsonl
python3 compare.py holdout.jsonl --a base --b final --csv holdout_paired.csv [--panel manifest_holdout.tsv]
python3 csa_check.py WORKDIR tight_input.in ...
```

`manifest_screen_dev.tsv` (35 + 109 inputs) and `manifest_holdout.tsv` (103 inputs, `panel` marks the
25-case panel) carry the sha256 of every input. `build_holdout.py` rebuilds the holdout. Worker
reports are in `experiments/icpc910-wp1` to `-wp4`.
