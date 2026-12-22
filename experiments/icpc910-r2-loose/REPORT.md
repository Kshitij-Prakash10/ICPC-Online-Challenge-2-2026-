# ICPC910 round 2, worker loose: window refinement after the walk freezes

Code: 0f146f5, ec151fd and b0b4d2f on top of 12bdc9b, only `solver-merged/main.cpp`, namespace an. The lead has
already merged b0b4d2f into r2/integration. Below, int2 is the build of 12bdc9b. **Recommendation: keep**, and retest it once the cooling patch is merged.

## Result (against r2/lead/int2, 4.4 s, seeds 11 and 12, never used before)

| Set | Inputs x seeds | Mean delta per input [95 % CI] | W/T/L |
|---|---|---|---|
| rep set, all gated on | 40 x 2 | **+0.062 [+0.035, +0.090]** | 31/0/9 |
| six rand_n500 inputs never run before (gated on) | 6 x 2 | +0.332 [+0.158, +0.481] | 5/0/1 |
| loose set (used during development; only the seeds are new) | 14 x 2 | +0.221 [+0.107, +0.352] | 11/0/3 |
| gated off | 12 x 2 | +0.032 [-0.002, +0.069] | 7/1/4 |

- The rep set holds no gated-off input, so the gated-off group is a separate set from the dev split. On all
  12 of them the output is byte-identical to int2 in deterministic mode: the +0.032 is timing noise, and
  it shows how large the noise of such a comparison is.
- By seed on the rep set: +0.067 (seed 11), +0.056 (seed 12). Worst rep inputs: O_sparse_wide_n400 -0.15,
  G_sparse_mid_n500 -0.07. No invalid run in any set (288 runs).
- Wall time: max 4.419 s, int2 4.415 s on the rep set. Peak RSS unchanged (17.8 MB).

## Hypothesis and diagnosis

The starting hypothesis, slow long-range cost ordering, is refuted. On rand_n500 inputs C/B is settled by
about 40 % of the schedule. What separates 4.4 s from 20 s is arc quality (gain and risk), won between
about 35 % and 75 % of the schedule; after that the walk is frozen and gains almost nothing.
On four frozen orders, optimal reassignment of 40 to 100 agents or chains to their places finds nothing on
the three random inputs and up to +0.3 on local_gain: only deeper restructuring helps.

## Mechanism

The walk's mean objective is tracked per 2 % of the time. Once it stops rising the walk ends and the rest of
the time goes to windows of 60 consecutive positions of the incumbent. Each is annealed again from 2.75 x the
freezing temperature down by a factor 2.5, and kept only if better. A window is loaded as an instance of its
own, so the unchanged move code runs on it, and candidate lists hold only partners inside the window.

Gate: the refinement runs only when the cost change of moving an agent by N/8 positions, relative to one arc of
full gain, averages at least 0.08. Below that (stmt_risk, rel_gain, rel_risk, some stmt_collab) good
partners are anywhere in the order; without the gate these inputs lost 0.1 to 0.5.

Kill switch: `AN_NOREFINE=1` (output identical to int2 in deterministic mode).

## Tried and dropped

Against main aa5cf34, 14 loose inputs x 2 seeds unless noted.

| Idea | Delta per input [95 % CI] |
|---|---|
| Candidate lists ranked by the cost of the move in the current order (4 variants) | -0.21 to -0.34, all intervals below 0 |
| Drift weight ending at 50 % instead of 85 % | -0.34 [-0.61, -0.09] |
| Drift weight 4 instead of 10 | -0.02 [-0.18, +0.14] |
| More time in the middle of the schedule | no signal on 6 inputs, stopped early |
| Schedule run 1.25x faster before the refinement | dropped, belongs to the cooling patch |
| Trigger threshold 0.2 instead of 0.1 (on int2, 8 inputs x 2 seeds) | equal overall, stmt_collab -0.2 |

## Correctness

- `selftest-win`: 300 random windows per input; every proposal is spliced into the full order and
  compared with the full evaluator, then the restored full instance is compared. 7 inputs, N = 100 to 500,
  about 177,000 moves, plus the 5 generated inputs of the quick suite (N = 12 to 120): 0 mismatches.
- It caught a real bug: the arcs at the window border were missing and stale entries stayed behind. An earlier
  rep batch ran on that build; it was stopped and never read. All numbers above are from the fixed build.
- The refinement works on a copy of the incumbent and hands over only through `promote`, which verifies the
  full order. It stops at the cutoff minus 1.5 x the measured rebuild time.
- `run_tests.sh quick`: 0 failures. ASan/UBSan: clean on 2 inputs with N = 200.
- The timed binary was built from ec151fd. The final code, b0b4d2f, is a shorter version
  of it with byte-identical output in deterministic mode on 10 inputs.

## Size

+2,729 characters: 66,508 with this patch, **973 over the limit of 65,535**. It does not fit without cuts elsewhere.
Environment knobs (17 statements, 938 characters) and log prints (9 statements, 1,533 characters) in the compact file never act on
the judge. Stripping them in tools/make_submission.py would free about 2,470.

## Limits

- The trigger threshold was chosen under the geometric cooling curve. With another curve the freeze may
  look different, and part of the time gained here may already be used.
- Gains are larger on random structure than on the rep set; expect the rep-set figure, not the others.
- `det.py` runs the work-clock mode; paths in it are those of the session container.
