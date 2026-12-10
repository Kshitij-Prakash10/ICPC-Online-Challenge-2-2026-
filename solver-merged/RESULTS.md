# Merged solver: results

`solver-merged/main.cpp` is the recommended contest program. It is a single C++17 file: one instance on stdin, N space-separated 1-based IDs on stdout. It combines:

- **`namespace fb`** (from `solver-budget/`): the feasibility front end.
  - Window tightening, EDF, the Smith order and the admissible pair bound.
  - Bound-guided and closure greedy constructions.
  - Cost repair: block moves, a 12-wide window DP and a DP over chosen slots.
  - A prefix beam and a cost iterated local search.
  - Exhaustive search for N ≤ 9.
- **`namespace an`** (from `solver-anneal/`): the score phase.
  - Its own constructors, including the Sidney-style look-ahead, which receive fb's best and cheapest orders as extra seeds.
  - Calibrated simulated annealing on the exact log score under the hard budget.
- **Output:** the best order that both namespaces' independent evaluators accept. If no order fits the budget, it prints the cheapest structurally valid order, which scores 0, and says so on stderr.

**Timing:**
- The front end stops at the cutoff minus 0.6 s, or as soon as it has a feasible order. An earlier build let it use the full cutoff, and the annealing constructors then pushed one run to 4.585 s.
- After the front end, annealing runs until 4.4 s from process start.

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

## Known failure

Four ultratight instances still fail on the final build and score 0:

- `mixedhard_n500_s1_ut`
- `unlock_n500_s1_ut`
- `unlockhard_n200_s2_ut`
- `unlockhard_n500_s1_ut`

**Feasibility on these instances varies from run to run.** Across the two benchmark runs, `unlock_n100_s1_ut`, `costhard_n200_s1_ut` and `mixedhard_n500_s1_ut` each passed once and failed once. The cause is the one `solver-budget` identified: the pair bound cannot see chains of forced jobs, so the beam gets little pruning.

The budget on these instances is the cheapest cost that a separate 10 s search could reach. How often the real tests are this tight is unknown.

## Next steps

1. Add a Sidney-style chain term to the cost bound, which would let the beam prune.
2. Make the feasibility search deterministic, so failures can be reproduced.
3. Add arc-based or Or-opt-with-reversal moves for the gain- and risk-driven gaps that `solver-local` found.
4. Re-run all benchmark sets with several seeds before changing the defaults.
