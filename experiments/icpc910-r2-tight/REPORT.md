# ICPC910 round 2, worker "tight": binding budgets

**Recommendation: keep the late-start adaptive cost weight** (branch `r2/tight-int`, on top of
`r2/integration` 12bdc9b). +301 characters of submission (63,779 -> 64,080 of 65,535). Kill switch
`AN_NOCW=1`. Compound moves, the original hypothesis, do not work and are not in the patch.

## Measurement first
13 binding inputs, instrumented annealer.
- On stmt_cost, 45 to 80 % of legal proposals are over budget (n500-s3: 13 to 30 %). In the middle and
  end of the run blocked-but-acceptable moves outnumber accepted ones on most of them, by up to 100 times or more late in the run.
- A compensating move exists for 30 to 60 % of them while hot, for about none in the cold half.
- When the budget equals the cheapest cost there is never one.
- The marginal value of cost at the wall is far above its weight 1 in the objective: 0.5 % more budget
  is worth +1.8 points on stmt_cost-n200-s1 and +2.1 on n500-s1 (weight about 12 to 15).

## What was tried
| Change | Data | Delta per input [95 % CI] | Decision |
|---|---|---|---|
| Compound moves (exact pairs, cached local compensators) over main | 16 inputs x 4 seeds | -0.041 [-0.072, -0.009] | dropped |
| Compound moves on top of the cost weight | 16 x 3 | about +0.005 | dropped |
| Cost weight, slack target 5 T/w, over main | 16 x 3 | +0.091 [+0.045, +0.137] | see below |
| same, target 2 / 15 / 50 T/w | 16 x 3 | +0.045 / +0.052 / +0.015 | 5 kept |
| Hotter, colder, shorter inserts for costly moves, other operator credit | 8 x 3 | intervals mostly span 0 | not used |
| Own cost-aware arc lists | 16 x 3 | about +0.02 | replaced by the lead's lists |
| Cost weight from the start ("cw"), over int2 | rep 40 x 2 | +0.011 [-0.019, +0.046] | replaced |
| same, rep and stress inputs that bind at least partly (new seeds, batch cut off at 14 of 18 inputs) | 14 x 3-4 | -0.026 [-0.073, +0.015] | loses on stress_skew_n400, stress_zeroout_n300 |
| **Cost weight from 30 % of the time ("final"), over int2** | bind 27 x 2 | **+0.063 [+0.019, +0.114]** | **keep** |
| same, partly binding inputs | 18 x 3, new seeds | +0.033 [+0.000, +0.075] | |

How it works: at a hard wall the walk keeps a slack of only about T/w (w = marginal value of cost), so most
moves that raise cost are blocked. The walk now carries weight cw/B itself; cw follows T and the current
slack at every clock check so that the slack stays near 5 T/cw. Hard rejection above B is unchanged. The
arc lists use the same weight.

## Rep set, split by activity
"cw" (from the start) by share of the run with cw > 1.05: share >= 10 % (13 inputs) -0.015 [-0.066, +0.029];
1 to 10 % (14) +0.027 [-0.030, +0.102]; below 1 % (13) +0.021 [-0.028, +0.064]. The last group is unaffected by
construction, so +-0.05 there is noise. No real effect on the rep set.

The final version acts after 30 % of the time only. That is 6 of the 40 rep inputs (C_unif_tight x2,
L_log_tight x2, stress_zeroout_n300, stress_skew_n400): **+0.050 [+0.016, +0.098], 6 of 6 up, 3 seeds**.
On the other 34 cw stays at 1 and the walk is that of int2; output was byte-identical in deterministic
mode on all 7 of them checked. The final version was not run on the full rep set in timed mode. The expected
rep mean is about 6/40 x 0.05 = +0.008: this patch is for binding budgets only.

## How the binding set was chosen, and tuning
`bind` = the 3 stmt_cost screen inputs plus all 26 dev inputs with minimum slack below 2 % and best minus mean
score above 0.005 in the round 1 result files. It therefore excludes frozen inputs by rule, and it is
41 % stmt_cost.
- 15 of the 29 inputs were in the 16-input development set where the slack target (5) and the design were
  chosen, with other seeds and on another base. So `bind` is not independent evidence.
- "cw" over int2, seeds 1-2: development inputs +0.075 [+0.035, +0.121] (15), the others +0.092
  [-0.008, +0.249] (13, runs with an invalid output excluded).
- Final, stmt_cost: +0.127 [+0.047, +0.212] (12). Other families: +0.012 [-0.025, +0.052] (15). The gain is
  essentially a stmt_cost gain.
- The start fraction 0.3 was set after seeing the losses of "cw" on the partly binding inputs and the
  activity table of the rep set. It was then checked on those inputs with new seeds only (7-9); one value was tried.
- Two inputs are left out of the final `bind` row (27 of 29): tester_rand_n200_s1_ut and unlockhard_n200_s2_ut,
  where the front end decides between 0 and full points. With them the same batch reads -0.42
  [-1.94, +0.62] for the final version and +0.21 [-0.02, +0.61] for "cw"; see the next section for why this is luck.

## Validity
- Timed, `lead/costsa/hard.txt`, 12 inputs x 4 seeds, core 0: int2 2 invalid of 48, "cw" 5 of 48 (3 on
  tester_rand_n200_s1_ut, 1 on costhard_n200_s1_ut, 1 on unlockhard_n200_s2_ut).
- That difference is not from the patch. All its code runs after a feasible order exists. In deterministic mode int2
  and the final build find the first feasible order at the same work time in 12 of 12 runs (4 inputs x 3
  seeds). Timed repeat of the two worst inputs, 8 seeds each: int2 5 invalid of 16, final 6 of 16.
- These zero-slack inputs do fail often on this container in both builds; the front end is where that can be fixed.
- Slot runs: no invalid output except on tester_rand_n200_s1_ut and unlockhard_n200_s2_ut (both builds). Wall
  p95 4.41 s, max 4.413 s for the final build.

## Correctness
- Acceptance decision with the filters against the exact objective, all operators except ARC (its second
  alternative depends on the filter by design): 4.6 million proposals on 6 inputs, 2.3 million with cw active,
  0 wrong. ARC uses the same final test.
- Built-in self-tests under ASan/UBSan: 0 mismatches.
- `AN_NOCW=1`: byte-identical to int2 in deterministic mode on 12 of 12 inputs.
- Compound moves (commit e5e5663 on `r2/tight`): 25,267 pairs against full recomputation, 12,747 applied, 0 errors in
  legality, deltas, cache or state.

## Notes for the merge
- The start gate reads the time fraction `fr`. If the cooling curve changes, `T < 0.25 * T0g` is the same point on
  the current curve. The controller itself reads only T and the slack.
- CW_ETA = 0.002 per clock check. A check is every 512 iterations here and was every 256 on main; at twice the
  speed the time constant is unchanged.
- 20 s instead of 4.4 s adds about 0.10 per input on 8 binding inputs, on the earlier main-based version.

Scripts: `split.py`, `fin.py` (they read the result files in the scratch directory r2/tight).
