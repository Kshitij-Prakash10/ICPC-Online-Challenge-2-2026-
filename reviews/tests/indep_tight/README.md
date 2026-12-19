# Independently certified ultratight instances (review item P2-4)

`budgets.tsv` lists 16 instances: name, planted cost, certified budget, and the cut below the planted cost. The budgets come from `reviews/tests/make_indep_tight.py`:

1. Each instance comes from the tester's generator (`reviews/tests/gen_stress.py`) or `solver-local/gen.py`, with B equal to the planted order's cost.
2. B is lowered by 0.1, 0.25, 0.5, 1, 2 and 4 % in turn, and the search stops at the first cut that fails.
3. A cut is certified when one 15 s run of `solver-local` gives an order that the unmodified scorer accepts. `solver-local` shares no code with `solver-merged`.

So neither the generator nor the certifier is part of the merged solver's pipeline. A budget at 0 % means even the 0.1 % cut was not certified, so B stays at the planted cost.

Rebuild the exact set (about 30 MB, so it is not committed):

```bash
python3 reviews/tests/make_indep_tight.py --rebuild reviews/tests/indep_tight/budgets.tsv /tmp/indep_tight
```

`results.txt` gives one run per line: instance, solver, seed, valid, points. Solvers:
- `orig`: `solver-merged` as shipped before the review fixes;
- `pre`: after the P0/P1 fixes and deterministic budgets;
- `final`: after P2.

The other repository solvers were run at their defaults. `budget_costmin` is `SB_MODE=costmin`. Runs were 3 in parallel on 4 CPUs, at the default 4.4 s.
