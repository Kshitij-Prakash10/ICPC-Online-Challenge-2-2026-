# Cross-solver comparison (coordinator check)

Three independent solvers were built from the shared brief in `SOLVER_README.md`:

| Directory | Speciality | Own results |
|---|---|---|
| [`solver-budget/`](solver-budget/RESULTS.md) | Getting a budget-feasible order when B is tight (cost bound, beam, exact subset-DP repair), then annealing | `solver-budget/RESULTS.md` |
| [`solver-local/`](solver-local/RESULTS.md) | Deterministic insertion and block local search, used as the reproducible baseline | `solver-local/RESULTS.md` |
| [`solver-anneal/`](solver-anneal/RESULTS.md) | Simulated annealing compared with perturb-and-descend | `solver-anneal/RESULTS.md` |

Each agent's numbers come from its own generator; see its `RESULTS.md`. The checks below were run by the coordinator, using every solver's default build.

**Setup:**
- Build: `g++ -O2 -std=c++17`, default 4.4 s cutoff.
- Scoring: an unmodified copy of `files/local_scorer.cpp`.
- One process at a time on a shared 4-CPU container.
- None of this predicts a contest score.

## 1. README examples

All three solvers give valid output on both examples: 14.0714859355 (cost 113) and 0.1836316438 (cost 301).

## 2. Ultratight budgets (36 instances)

**Instances:** `solver-budget/make_tight.py` output, families costhard, mixedhard, unlock and unlockhard, each at N = 100/200/500 × 3 seeds.

**Budget:** B is the cost of the cheapest order that a separate 10 s cost-only run found, and the scorer certified that order. So every instance is known to be feasible. One run per solver per instance; raw rows are in `solver-comparison-ultratight.csv`.

| Solver | Valid (of 36) | Total points | Max wall time |
|---|---|---|---|
| solver-budget | **31** | **472.92** | 4.410 s |
| solver-anneal | 18 | 293.26 | 4.408 s |
| solver-local | 12 | 202.59 | 4.408 s |

| Family (9 each) | budget | anneal | local |
|---|---|---|---|
| costhard | 8 | 3 | 3 |
| mixedhard | 8 | 7 | 5 |
| unlock | 8 | 2 | 1 |
| unlockhard | 7 | 6 | 3 |

Every instance solved by local or anneal was also solved by budget. On the 12 instances that all three solved, the totals are the same, 202.59 points each. A budget this tight leaves essentially one affordable order, so the solvers mostly print the same one. **On tight budgets, the only thing that separates the solvers is feasibility.**

## 3. Trap instances from `solver-anneal/gen.py`

In these, a hub agent with a poor output/input-price ratio must run before agents with good ratios, and B is at most 0.2 % above the planted cost.

| Instance | budget | anneal | local |
|---|---|---|---|
| trap 500 1 | valid, 12.26 | valid, 12.28 | valid, 12.09 |
| trap2 200 1 | valid, 12.66 | valid, 12.66 | **over budget, 0** |
| trap2 500 1 | valid, 12.33 | valid, 12.37 | **over budget, 0** |

## Findings and direction

1. **Feasibility outranks search quality.** An over-budget output scores 0. `solver-local` passes its own benchmark perfectly, yet fails 24 of 36 ultratight cases and both trap2 cases. Any merged solver should take `solver-budget`'s feasibility pipeline as its front end.
2. **Feasibility on hard cases varies between runs.** `unlock_n200_s1_ut` failed in the budget agent's runs and passed in this one, so results on it depend on timing. The remaining failures are cases where the pair bound cannot see chains of forced jobs. The proposed fix is a Sidney-style chain term in the bound.
3. **Score search:**
   - On the anneal agent's held-out set, annealing beat perturb-and-descend by +0.41 points per test (34 wins, 4 losses).
   - On the local agent's held-out set, block moves only tied insertion once restarts were on.
   - The local agent found that the planted order still beats its local search on gain- and risk-driven instances with tight windows. That suggests arc-based moves, Or-opt with reversal, or path-patching constructions.
4. **Suggested merge:**
   - `solver-budget` front end (bound, beam, exact set DP);
   - `solver-anneal`'s annealing for score;
   - `solver-local`'s differential move test as the correctness gate.

   Before adopting it, re-run all three benchmark sets at equal time.
