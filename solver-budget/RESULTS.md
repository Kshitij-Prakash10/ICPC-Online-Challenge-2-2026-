# solver-budget: results (Agent 1, budget-feasible construction and repair)

All timings were measured on a **shared 4-CPU machine**: two other agents were running at the same time. Solver runs were strictly sequential (one solver process at a time). Every output was checked by an unmodified copy of `files/local_scorer.cpp`. A run counts as **valid** only when the scorer says `valid: yes`; points are reported separately. "ff" is the time to the first budget-feasible order, from the clock start (before parsing) to the moment the order was found, as logged by the solver. "wall" is the full-process time measured by the harness.

## Build and reproduce

```
g++ -O2 -std=c++17 -Wall -Wextra -o sb solver-budget/main.cpp
solver-budget/run_tests.sh /tmp/sbw quick   # samples, exhaustive checks, tight-B, move test (~1 min)
solver-budget/run_tests.sh /tmp/sbw full    # same with more seeds (~4 min)
solver-budget/run_tests.sh /tmp/sbw bench   # feasibility benchmark (all modes) + full-process points
```

Environment knobs are for testing only. With none of them set, the solver uses the contest settings.

- `SB_TIME` sets the cutoff (default 4.4 s).
- `SB_MODE` picks the feasibility portfolio: `edf`, `greedy`, `beam`, `repair` or `full` (default `full`). `costmin` is an instance-making tool.
- `SB_NOIMPROVE=1` stops after the feasibility phase.
- `SB_SEED` sets the random seed. `SB_LOG=1` writes one summary line to stderr.
- `SB_SELFTEST=1` and `SB_MOVETEST=k` run the built-in checks. `SB_NOEXACT=1` disables exhaustive search for N ≤ 9.

Files:

- `gen.py`: planted generator. Families are `cost`, `collab`, `risk`, `mixed` and `unlock`, plus `*hard` variants (the plant is cost-polished by legal adjacent swaps, then B = Cost(plant)). `--wild` draws windows independently of the plant, so the instance may be infeasible; it is used for EDF tests only.
- `oracle.cpp`: subset-DP minimum cost (N ≤ 22) and exhaustive best points (N ≤ 9).
- `make_tight.py`: "ultratight" instances. B is the cost of the cheapest order found by a 10 s cost-only run with a different seed; that order is certified by the scorer.
- `tests.py`, `bench.py`, `run_tests.sh`.
- `results/`: raw logs and CSVs for every number below.

## Modes (feasibility portfolio)

| mode | contents |
|---|---|
| edf | Propagated windows (edges plus closure counts) and EDF with ties broken by ID |
| greedy | edf, EDF with Smith tie-break, and the bound-guided greedy (smallest increase in the admissible pair bound, then deadline). Uses the slack filter and the EDF prefix oracle. Noisy restarts until the cutoff |
| beam | greedy, then a beam over prefixes: prune when L > B, rank by L, keep 4 children per state, keep the lower-L prefix among those with the same executed set (Zobrist), width 8→4096 doubling. Promising prefixes are completed by EDF |
| repair | greedy, the closure-ratio (Sidney-style) greedy, then cost repair: best-improvement block moves (length 1–4) and non-adjacent exchanges, contiguous-window DP (b = 12), and **exact DP over arbitrary slot sets** (13 flexible slots around 1–2 centres). After that, a cost ILS of kicks plus repair |
| full (default) | everything; the beam gets 20 % of the remaining time per round |

After feasibility, every mode runs SA on the exact log-score (block moves and exchanges, hard budget). The output is the best re-verified feasible order. If none was found, the output is the cheapest structural order, which scores 0 and is logged as a feasibility failure.

## Correctness (tests_full.log, 0 failures)

- **Samples:** 14.0714859355 and 0.1836316438, exactly.
- **Exhaustive self-test, N = 2..8:** 840 instances (5 families × 12 seeds × plant/wild), 808,382 completable prefixes.
  - EDF completability agreed with brute force on every prefix: 0 mismatches. 263 wild instances were declared infeasible by tightening, and the oracle confirmed every one.
  - Bound above the true cheapest completion: **0**. Leaf bound ≠ exact cost: 0. Slack filter rejected a completable choice: 0.
  - The mean ratio of variable bound to variable true cost is 0.984.
- **Small optimum, N = 2..9:** 320 instances. 320/320 valid and 320/320 equal to the oracle's optimal points, both through the heuristic path (`SB_NOEXACT=1`, 0.3 s) and the default path.
- **Edge fixtures** (`tests/edge_*.in`): N = 1 with Q = 0, N = 1 with Cost = B, Cost = B at N = 3, Q + G = 0 with zero outputs, and a mandatory first slot. All valid.
- **Move test:** about 7,000 block and exchange moves, with deltas and legality checked against full re-evaluation, plus about 1,300 slot-DP calls. 0 bad.

## Feasibility benchmarks (`SB_NOIMPROVE=1`, default 4.4 s cutoff)

**1. Tight B = exact minimum cost** (subset DP), N ∈ {10..20}, 5 families × 5 seeds = 150 instances, 1.0 s cutoff:

| mode | feasible | ff median / max |
|---|---|---|
| edf | 60/150 (40.0 %) | 0.6 ms / 1.1 ms |
| greedy | 119/150 (79.3 %) | 0.6 ms / 3.4 ms |
| beam | 144/150 (96.0 %) | 0.6 ms / 1.9 ms |
| repair | 150/150 | 0.6 ms / 3.8 ms |
| full | 150/150 | 0.6 ms / 1.6 ms |

**2. Planted B = Cost(plant)**, families costhard, unlockhard, mixedhard and unlock, N ∈ {100, 200, 500}, seeds 1–6, 72 instances:

| mode | valid | ff median / p95 / max | max wall |
|---|---|---|---|
| edf | 12/72 | 2.5 ms / 19 ms / 19 ms | 0.03 s |
| greedy | 59/72 | 4.0 ms / 0.45 s / 0.62 s | 4.41 s |
| beam | 67/72 | 4.7 ms / 94 ms / 0.98 s | 4.22 s |
| repair | 72/72 | 4.6 ms / 52 ms / 0.28 s | 0.95 s |
| full | 72/72 | 4.7 ms / 52 ms / 0.24 s | 0.83 s |

The edf, greedy, beam and repair rows come from build v1. It differs from the final build only in parts those modes do not run with `SB_NOIMPROVE` (SA exchange moves, the beam time share in `full`, and the costmin tool). The full row was re-run with the final build.

**3. Ultratight B** (certified by a 10 s run with a different seed; 0–41 % below the planted cost), 36 instances. The same 36 instances generated table 2's seeds 1–3, with B tightened:

| mode | valid |
|---|---|
| edf | 3/36 |
| greedy | 7/36 |
| beam | 18/36 |
| repair | 32/36 |
| full, earlier beam share of 50 % | 31/36 |
| **full, final** | **33/36** |

The final full build reached ff median 10 ms, p95 3.1 s and max 4.14 s, with max wall 4.403 s.

## Full-process points (default build and cutoff, feasibility plus SA)

The set is families cost, unlock, mixed, collab, risk and costhard, N ∈ {50, 200, 500}, seeds 1–2, 36 instances.

- **full:** 36/36 valid, 780.07 total points, ff max 49 ms, wall max 4.404 s, peak RSS 15.9 MB. The beam reached up to 48 MB in other runs.
- **edf-only feasibility plus the same SA:** 16/36 valid and 465.54 points. Every loss comes from the budget.

These are synthetic instances. Do not read them as a contest score.

## Most important failure case

Instance `unlock_n200_s1_ut` (`gen.py 200 unlock 1`, B lowered to 209,658,698,220 by `make_tight.py`):

- full and repair both stop at **211,317,895,819 (0.79 % over B)**, so the run scores 0 points.
- The admissible root bound is only 110,966,542,065. The pair bound cannot see the "unlock" structure: a reader with a tiny output and an expensive input can go before x only if its big-output key also goes before x. So the bound does not prune, and the beam (which ranks by L) cannot find it either.
- The other two final failures are of the same kind:
  - `unlockhard_n200_s2_ut`: 0.42 % over B.
  - `mixedhard_n500_s1_ut`: 1,406 cost units over B, 3·10⁻⁸ relative.

  In all three, B is the best cost found by a 10 s run, and the 4.4 s run does not reach it.
- On planted budgets the closure-ratio greedy plus arbitrary-slot DP solved every unlock case. The slot DP fixed a case where a 3-agent rotation through fixed-window slots (`[k,k]`) was needed. No block insertion or exchange can do that rotation.

Next steps that would help:

- a bound with a chain or Sidney term, to make beam pruning effective on unlock;
- a longer, smarter cost ILS before the beam.
