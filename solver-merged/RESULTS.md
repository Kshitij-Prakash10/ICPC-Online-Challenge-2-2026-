# Merged solver: results

`solver-merged/main.cpp` is the recommended contest program. It is a single C++17 file: one instance on stdin, N space-separated 1-based IDs on stdout. It combines:

- **`namespace fb`** (from `solver-budget/`): the feasibility front end.
  - Window tightening, EDF, the Smith order and the admissible pair bound.
  - Bound-guided and closure greedy constructions. The closure greedy targets the exact minimum-ratio initial set (Sidney module) found by Dinkelbach iteration over min cuts, with a fixpoint-rule fallback.
  - Cost repair: block moves, a 12-wide window DP and a DP over chosen slots.
  - A cost iterated local search with an adaptive kick schedule and noisy closure-greedy restarts that alternate the exact and one-level target rules (the prefix beam was removed after the review; see below).
- **Shared input:** the input is parsed once into an `Instance` that both namespaces copy.
  - Exhaustive search for N ≤ 9.
- **`namespace an`** (from `solver-anneal/`): the score phase.
  - Its own constructors, including the Sidney-style look-ahead, which receive fb's best and cheapest orders as extra seeds.
  - Calibrated simulated annealing on the exact log score under the hard budget, with adjacent, insertion, block, arc (outgoing and incoming neighbour lists), swap and reversed-block moves.
- **Output:** the best order that both namespaces' independent evaluators accept. If no order fits the budget, it prints the cheapest structurally valid order, which scores 0, and says so on stderr.

**Timing:**
- The front end returns as soon as it has a feasible order. Without one, it keeps searching until the cutoff minus 0.35 s.
- After the front end, annealing runs until 4.4 s from process start. Its constructors and the front end's closure greedy check a hard deadline at every slot, so they cannot overrun the cutoff.

## Advanced feasibility update

The front-end changes above were made on branch `optimization/advanced-feasibility`
(`experiments/advanced-feasibility/REPORT.md`). The baseline is c34e471, and every check used the
unmodified scorer.

| | c34e471 | now |
|---|---|---|
| Independent tight set (`reviews/tests/indep_tight`, 16 × 3 seeds) | 45/48 | **48/48** |
| Earlier ultratight set (48 × 3 seeds) | 131/144 | **137/144** |
| Fresh and ID-permuted instances (96 × 3 seeds) | 283/288 | **288/288** |
| Adversarial suites (`gen_adversarial.py`, 60 × 3 seeds) | 180/180 | 180/180, +1.91 ± 1.04 pts; never needs the annealing rescue |
| Release suite (200) | 200/200, 9243.48 | 200/200, 9243.61 |
| Max wall time | 4.422 s | 4.422 s |

### Release suite on merged main (28bb13f)

After PR #1 (forced-order shortcut) and PR #2 (verification suite) were merged, the full
release suite was rerun alone on main at 28bb13f, with the unmodified scorer:

| | Before the PR merges | 28bb13f |
|---|---|---|
| Valid | 200/200 | **200/200** |
| Total points | 9243.61 | **9244.06** |
| Max wall time | 4.422 s | 4.412 s |
| Peak RSS | | 12.7 MB |

By family: gain 4163.42, risk 2554.88, mixed 1661.23, cost 864.53. The +0.45 is run-to-run
noise (about ±1 point between runs of the same build); on the instances compared, the merged
build gives the same orders as e2cdddf in deterministic mode, and the forced-order shortcut never
fires on this suite. First feasible order source: edf 141, exact 40, greedy 10, edf-smith 9; no
instance needed the annealing rescue. Per instance: `release_main_28bb13f.csv`.

## SA improvements (merged 1b74f91)

After the Codeforces preliminary run (882 points, 25/25 tests OK, 25-47.5 each), testers found no
correctness, platform or timing problems; the gap is search quality. Two fixes were merged:
legal-by-construction SA moves with constant-time checks and adaptive operator weights
(`experiments/sa-move-efficiency/`), and a drift-gated cost weight that only switches on for loose
budgets (`experiments/sa-cost-levels/`).

Paired check of the combined build against the previous main, same seeds 1 and 2, default time,
2 runs at a time, unmodified scorer (`sa_fixes_paired.csv`):

| Set | Pairs | Mean delta (95% CI) | Wins/losses | Worst |
|---|---|---|---|---|
| Release N >= 160 | 160 | +0.069 +/- 0.018 | 124/36 | -0.336 |
| Headroom (statement-like families and corpora) | 216 | +0.124 +/- 0.036 | 146/45 | -0.210 |
| Independent tight set (it) | 32 | +0.280 +/- 0.203 | 14/8 | -0.108 |
| Ultratight (every third) | 32 | +0.024 +/- 0.029 | 8/2 | -0.020 |
| **All** | **440** | **+0.108 +/- 0.024** | **292/91** | **-0.336** |

Validity 440/440 for both builds, no flips; max wall 4.418 s before, 4.417 s after.
The compact judge file is built with `tools/make_submission.py` (51,567 characters).

## Directed reconnections and front-end cost annealing (ICPC910 pass)

Two patches on top of 3e2f4bb: a directed segment-exchange operator in the score annealer (`OP_RCN`,
off with `AN_NORECON=1`) and cost-only annealing stints in the feasibility front end when 1 s of cost
ILS has found no feasible order (off with `FB_CSA=0`). Full report:
`experiments/icpc910-lead/REPORT.md`.

| Check | 3e2f4bb | New |
|---|---|---|
| Hidden holdout, 103 inputs x 3 seeds, mean points | 34.7746 | 34.8929 (+0.118, 95% CI +0.091 to +0.149) |
| Holdout validity | 309/309 | 309/309 |
| 5 hardest tight-budget inputs x 16 seeds, invalid | 39/80 | 3/80 |
| Max wall time on the holdout | 4.413 s | 4.410 s |

The compact judge file is now 57,033 characters. No judge run has been made with it.

## Reproduce

```bash
g++ -O2 -std=c++17 -Wall -Wextra solver-merged/main.cpp -o merged
```

```bash
solver-merged/run_tests.sh /tmp/smw quick
```

```bash
solver-merged/run_tests.sh /tmp/smw bench
```

The ultratight instances come from `solver-budget/make_tight.py` (see `solver-budget/RESULTS.md`). All timings are full-process wall time on a shared 4-CPU container, one solver process at a time. Points come from the unmodified `files/local_scorer.cpp`.

## Correctness (all passed)

- **Samples:** both valid at 14.0714859355 (cost 113) and 0.1836316438 (cost 301). Each finishes in about 1 ms via the exact path.
- **Edge cases:** cost = B, a mandatory first slot, N = 1 with Q = 0, N = 1 with cost = B, and zero quality with zero outputs. All valid, on both the exact and the heuristic path.
- **Exhaustive self-test** (N = 2–8, 210 instances, 412,408 prefixes):
  - EDF mismatches, bound violations, leaf mismatches and filter violations: all 0.
  - 68 instances were declared structurally infeasible, and the oracle confirmed every one.
- **Against the N ≤ 9 oracle:** 80/80 valid and optimal on the heuristic path (`SB_NOEXACT=1`) and 80/80 on the default path.
- **Tight budgets (B = exact minimum cost, N = 10–20, 60 cases):** 60/60 feasible. The first feasible order came in 0.7 ms median and 2.9 ms at most.
- **Move tests:**
  - fb's `SB_MOVETEST`: 7,267 moves and 1,343 DP calls across 10 instances, 0 bad.
  - an's `ANNEAL_SELFTEST`: 422,871 legal and 916,403 illegal proposals across 5 instances, with 0 delta mismatches and 0 legal moves wrongly rejected.

## Performance (default 4.4 s cutoff, one run per instance)

| Set | local | anneal | budget | **merged** |
|---|---|---|---|---|
| Ultratight, 36 instances: valid | 12 | 18 | 31 | **32** |
| Ultratight: total points | 202.59 | 293.26 | 472.92 | **476.22** |
| Trap / trap2, 3 instances: valid | 1 | 3 | 3 | **3** |
| Normal, 16 instances (collab, mixed, risk, cost; N = 150 and 500; seeds 201–202): total points | not run | 486.46 | 483.09 | 485.59* |

\* The normal set was measured on the build *before* the timing fix. The fix only changes runs where the front end has not found a feasible order, and every normal instance became feasible within milliseconds.

**Merged vs the component solvers on the normal set:**
- vs `solver-anneal`: −0.055 points per test, 7 wins and 8 losses, a range of −0.54 to +0.34. That is a tie within seed noise.
- vs `solver-budget`: +0.156 points per test, 10 wins and 5 losses.

**Ultratight by family (valid out of 9):** costhard 9, mixedhard 8, unlock 8, unlockhard 7.

**Runtime and memory:** worst wall time 4.408 s on the final build and peak resident memory 17.0 MB, against limits of 5 s and 256 MB.

Raw rows are in `ultratight_merged.csv`; the comparison data for the other solvers is in `../solver-comparison-ultratight.csv`.

## Review fixes (applied after `reviews/FINAL_REVIEW.md`)

**Changes:**
1. `slotDP` no longer reads `slots[b]` (one past the end) on the full mask. The same fix is in `solver-budget/main.cpp`.
2. Cost repair caps the streak of failing slot DPs at min(2N, 64) instead of 2N. At N = 500 the old streak made every repair cost 0.1–0.4 s and starved the cost search.
3. The front-end loop no longer runs the prefix beam or re-repairs the cheapest order each iteration. It runs the cost ILS continuously, restarting from a noisy closure-greedy order every 50 kicks.
4. The annealing constructors take a deadline, use the saturated-slot filter and skip the EDF oracle for the minimum-deadline candidate. The front end's closure greedy takes a deadline too.
5. Without a feasible order the front end keeps all but 0.35 s (it previously stopped at TL − 0.6).

**Measured A/B, old vs new build** (one run per instance and seed; 2 runs in parallel on 4 CPUs):

| Set | old valid | new valid | old points | new points |
|---|---|---|---|---|
| 9 hardest ultratight × seeds 1–3 | 5/27 | **14/27** | 79.06 | **185.96** |
| 36 agent1 + 12 tester ultratight, seed 1 | 41/48 | **44/48** | 630.41 | **682.28** |
| 12 trap / trap2 | 12/12 | 12/12 | 150.95 | 150.91 |
| 48 tester stress (planted budgets) | 48/48 | 48/48 | 1540.38 | 1540.85 |
| Evaluator release suite (200)* | 200/200 | 200/200 | 9242.85 | 9243.56 |

\* The old release figure is the tester's run (`reviews/tests/results/release_per_instance.csv`); the new one was run alone on this build. Per instance: 61 wins, 50 losses, range −0.35 to +0.40, max wall time 4.416 s. Raw A/B rows are in `ab_review_fixes/` (columns: instance, build, seed, valid, points, wall seconds).

- On instances valid under both builds, the points difference is within run-to-run noise on every set.
- On the ultratight set, one instance (`costhard_n200_s1_ut`, seed 1) went from valid to invalid; nine runs went from invalid to valid on the hard set.
- Max wall time across all these runs was 4.416 s (release suite), against 4.425 s in the tester's runs of the old build. The staircase-window instance from the review that took 4.886 s now takes 4.406 s, and annealing starts at 0.28 s there instead of after 1.3 s of constructors.
- The quick suite (`run_tests.sh quick`) reports 0 failures, and ASan reports nothing on the reproducer `reviews/tests/asan_slotdp_unlock_n100_s2_ut.in`.

## Deterministic work budgets (`MERGED_DETERMINISTIC=1`)

**What it does.**
- The inner loops add operation counts to 21 work categories (DP states, block sweeps, annealing proposals, legal moves, EDF calls and so on).
- With `MERGED_DETERMINISTIC=1`, every deadline in both phases is measured in fitted *work-seconds*: the sum over categories of count × cost per unit. The cutoffs and time split are unchanged.
- Nothing else in the search depends on the clock, so the same input and seed give the same output.
- A wall-clock safety stop at TL + 0.15 s (4.55 s) still ends the search if the machine is slower than the reference container. Only a run that reaches it can differ between runs.
- The contest default is unchanged and still uses the wall clock. The judge's speed is unknown, and a work budget there could either waste time or depend on the safety stop.

**Calibration** (`det_calibration/`):
- Each category's cost per unit is a small floor (so no loop can run without advancing the clock) plus a non-negative least-squares fit to wall-clock runs: 55 instances at 4.4 s and 2.0 s.
- The result is then scaled ×1.17, so that the fastest-running instance seen still ends inside the cutoff.
- On 36 held-out instances, work-seconds ÷ real seconds ranged from 1.07 to 1.64 (median 1.20). A deterministic run therefore takes about 3.4–4.1 s of real time.
- `fit_weights.py` reproduces the weights in `main.cpp` from the saved dumps.

**Measured:**

| Check | Result |
|---|---|
| 24 mixed instances (release, ultratight, trap, stress, staircase), 2 runs each, 2 in parallel | 24/24 byte-identical; real time 3.03–4.48 s |
| Same 24 again with 4 busy loops on 4 CPUs | 22 reached the safety stop and 8 of them differed; max 4.586 s |
| Release suite (200), deterministic, run alone | 200 valid, 9240.91 points (−2.65 vs the wall-clock build, 0.03 %); median 3.83 s, max 4.562 s |
| The 10 release cases that reached the safety stop in that run, rerun alone twice | 10/10 identical, 3.36–3.76 s (the stops came from momentary machine slowdowns) |
| Release suite (200), default wall-clock mode with the counters compiled in | 200 valid, 9242.56 points vs 9243.56 before the counters (noise level); max 4.421 s |
| `run_tests.sh quick` | 0 failures |

**Use:** to replay a failure, run with the same seed and `MERGED_DETERMINISTIC=1` on a quiet machine. `MERGED_WORKDUMP=1` prints the counters for recalibration, and `MERGED_TIME_SCALE=<x>` stretches or shrinks the work clock.

## P2 items from the review

**P2-3: one shared parse (done).**
- The input is parsed once into a shared `Instance`, and both namespaces copy their model from it.
- Each namespace still builds its own structure and keeps its own independent evaluator.
- Check: in deterministic mode with seed 7, outputs were byte-identical to the previous build on 30 instances (`ab_p2/shared_parse_identical.txt`).
- All 48 whitespace and edge-case inputs from the tester stayed valid.

**P2-2: Or-opt with reversal and incoming neighbour lists in the annealing phase (done).**
- **New move `rev`:** moves a block of 2–4 agents, in place or to a random distance, and reverses its order. It is rejected when one member of the block is an ancestor of a later member, or when a window or an exterior precedence would break. The cost, gain and risk deltas are computed exactly.
- **Arc moves:** half now pick a target agent and one of its 10 best predecessors (new `nbPred` lists), instead of always starting from a successor list.
- **Self-test** (`ANNEAL_SELFTEST`, 9 instances, N = 9–500, under ASan/UBSan): 0 delta mismatches and 0 legal moves wrongly rejected, with 3,802–35,328 legal `rev` moves checked per instance.
- **A/B against the previous build:** release gain and risk families, N = 30–500, 10 instances per size, 3 seeds, one run each (`ab_p2/`):

| Group | Mean change per test | Wins / losses |
|---|---|---|
| All 240 paired runs | −0.002 ± 0.006 | 99 / 81 |
| risk, N = 500 | **+0.042 ± 0.015** | 22 / 8 |
| gain, N = 160 | −0.027 ± 0.022 (vs the mean of two baseline runs) | |
| gain, N = 80 | −0.026 ± 0.026 (vs the mean of two baseline runs) | |
| N = 30 (both families) | 0 (the exact path decides) | |

  - Two runs of the *unchanged* build differed by −0.019 and −0.027 per test on the gain groups, so those dips are noise.
  - Risk N = 500, the family where the tester found the gap to the planted order, is the only group that moved by more than two standard errors.
  - An ablation (successor/predecessor lists only, or the reversal only) was weaker on risk N = 500 than the two together (+0.022 and +0.014).

**P2-4: ultratight budgets from an independent source (done).**
- `reviews/tests/make_indep_tight.py` builds 16 instances whose budgets were certified by `solver-local`, from generators that are not the ones the merged solver was tuned on.
- The set and its rebuild command are in `reviews/tests/indep_tight/`.

| Solver | Runs | Valid | Points per run |
|---|---|---|---|
| merged, final | 48 (3 seeds) | 45 | 24.70 |
| merged, before P2 | 48 | 45 | 24.73 |
| merged, as shipped before the review | 48 | 45 | 24.74 |
| solver-anneal | 16 | 15 | 24.66 |
| solver-budget | 16 | 15 | 24.32 |
| solver-local (4.4 s) | 16 | 13 | 22.80 |
| solver-path | 16 | 13 | 21.91 |
| solver-budget costmin | 16 | 15 | 14.95 |

  - Every merged build fails only `stress_deepunlock_n500_s7`, whose budget is its planted cost. No solver in the repository solves it in 4.4 s; `solver-local` needed its 15 s certification run.
  - The P0/P1 fixes make no difference on this set. Their gains on the earlier ultratight set therefore came from budgets set by the front end's own search, as the review suspected. The fixes cost nothing here either.
  - Deep hub chains with bad Smith ratios at the planted budget (`deepunlock`) are the clearest remaining feasibility target.

**P2-1: Sidney chain term in the cost bound (not done).**
- The review recommended it only if the prefix beam was kept. The beam was removed in P1-2.
- The bound's remaining users are the exhaustive N ≤ 9 search, already optimal on every oracle test, and the pruning in two constructors. Neither has a measured gap that a stronger bound would close.

**Release suite (200) on the final build:** 200 valid, 9242.53 points, against 9242.56 for the build before P2. By family: risk +0.25, gain +0.05, cost −0.01, mixed −0.31; all within run-to-run noise. Max wall time 4.418 s. Raw: `ab_p2/release_final.json`.

## Known failure

Ultratight budgets (B = the cheapest cost a separate 10 s search reached) can still end over budget, and which instances fail varies from run to run because the default search is bounded by wall-clock time (use `MERGED_DETERMINISTIC=1` to replay a run). In the A/B above, 4 of 48 still failed. The budget on these instances is extreme; how often the real tests are this tight is unknown. The front-end cost annealing above removes most of these failures; `tester_rand_n200_s1_ut` still fails on some seeds.

## Next steps

1. Recalibrate the work clock on the judge machine, if its speed becomes known, before considering deterministic mode as the default.
2. A Sidney-style chain term in the cost bound, only if a prefix search is reintroduced.
3. Feasibility on `deepunlock`-style hub chains at the planted budget (`reviews/tests/indep_tight/`).
4. A tight-budget family in the evaluator, so the release suite exercises the repair code.

## Round 2: combined solver

Changes over `aa5cf34` in the annealer (`namespace an`): faster packed state and early rejection; candidate lists ranked by reduced cost; cross exchanges and chained exchanges in the last 8.5 % of the time (ported from the improve-900 submissions); arc choice by reduced cost; window refinement once the walk is frozen; acceptance-driven cooling where the refinement gate is off; adaptive cost weight for binding budgets.

| Build | Judge, 25 preliminary tests |
|---|---|
| `aa5cf34` | 895.89 |
| improve-900 | 899.51 |
| `12bdc9b` (speed and reduced-cost lists) | 900.88 |
| this version | not judged yet |

- **Hidden holdout** (103 inputs not used for tuning, 2 seeds, 4.4 s, against `12bdc9b`): +0.136 points per input, 95 % interval [+0.079, +0.215]; 69 better, 16 equal, 18 worse; 0 of 206 runs invalid; slowest run 4.42 s. One tight-budget input accounts for +3.5; without it the mean is +0.103.
- **Checks:** quick suite 0 failures, both samples match, 53 edge inputs and 12 hard tight inputs valid, self-tests 0 mismatches, ASan/UBSan clean.
- **Headroom:** with 60 s instead of 4.4 s the combined solver gains +0.49 per input over `aa5cf34` on 10 inputs (one seed). 910 needs +0.56, and is not verified.
- **Submission file:** `submission.cpp`, 65,434 characters, made by `tools/make_submission.py`, which now also drops test switches, logs and the deterministic work clock (`--keep-clock` keeps the clock).
