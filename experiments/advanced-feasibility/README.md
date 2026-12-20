# experiments/advanced-feasibility

Agent 1's budget-feasibility work on `solver-merged`, from baseline commit c34e471. Start with
`REPORT.md`. It has the findings, the tables, the remaining failures and the recommendation.

## Files

| File | What it is |
|---|---|
| `REPORT.md` | Technical report: reproduction, instrumentation, experiments A–D, final validation, remaining failures |
| `main_experimental.cpp` | Full experimental solver. Every variant is behind an env switch (see below). The production `solver-merged/main.cpp` keeps only the promoted parts. |
| `bench.py` | Parallel runner. Each output is checked by the unmodified `files/local_scorer.cpp`. Output is CSV, one row per (instance, seed). |
| `costmin_probe.py` | Cost-minimisation probe (`FB_COSTMIN=1`): cheapest cost at the front-end cutoff and time to reach B |
| `compare.py` | Paired baseline-vs-candidate markdown table from `bench.py` CSVs |
| `summarize.py` | Per-label, per-set summary of `bench.py` CSVs |
| `make_corpus.sh` | Builds the whole benchmark corpus, deterministically and byte-for-byte |
| `ut_budgets.tsv` | Generator, family, N, seed and certified budget of the 48 ultratight instances |
| `permute_ids.py` | Seeded agent relabelling. Same problem, different numbering. |
| `exact_min.cpp` | Exact minimum cost by subset DP (N ≤ 22). Used for the B = min-cost instances. |
| `detcheck.py` | Deterministic-mode check: two runs per instance, identical output, wall time, peak RSS, validity |
| `incr_rejected.patch` | The rejected incremental window-DP skip (`FB_INCR`), as a patch on the production solver |
| `results/` | Raw CSVs and logs of every run quoted in the report (instance paths point into `/tmp/af/corpus`) |

## Reproduce

```bash
g++ -O2 -std=c++17 solver-merged/main.cpp -o /tmp/af/final
git show c34e471:solver-merged/main.cpp > /tmp/af/base.cpp && g++ -O2 -std=c++17 /tmp/af/base.cpp -o /tmp/af/bin_base
g++ -O2 -std=c++17 files/local_scorer.cpp -o /tmp/af/scorer
experiments/advanced-feasibility/make_corpus.sh /tmp/af/corpus
python3 experiments/advanced-feasibility/bench.py --bin /tmp/af/final --scorer /tmp/af/scorer \
    --label final --seeds 1,2,3 --jobs 3 --out /tmp/af/final_it.csv /tmp/af/corpus/it/*.in
python3 experiments/advanced-feasibility/compare.py base final <base csv> <final csv>
```

The 48 ultratight instances (`ut/`) got their budgets from earlier time-limited runs, so the
budgets cannot be recomputed (`reviews/TEST_REPORT.md`, section F1). The instances themselves are
generator output (`solver-budget/gen.py` or `reviews/tests/gen_stress.py`), and `ut_budgets.tsv`
records each certified budget, so `make_corpus.sh` rebuilds them byte-for-byte. `it/` is rebuilt
from `reviews/tests/indep_tight/budgets.tsv`, and the release suite comes from
`evaluator/seeds.json`. The adversarial suites (`advt/`, `advf/`) need
`experiments/verification/gen_adversarial.py` from the verification branch. The script was
checked by rebuilding the corpus and comparing it with the one used for the report: zero differing files.

## Experimental switches (`main_experimental.cpp`)

The defaults of this file are `FB_CG=1` with every other switch off. Every experiment in the
report passed its switches explicitly. `FB_CG=2 FB_VNS=4` here equals the production solver run
with `FB_CGFB=0 FB_RESTART=2` (no fixpoint fallback, exact-rule restarts only): in deterministic mode the two print
byte-identical orders (checked on 4 instances). The fallback and the restart rule were added to
production after the experiments (REPORT.md, sections 6.4–6.5).

| Env | Values | Meaning |
|---|---|---|
| `FB_CG` | 0 / 1 / 2 / 3 | Closure target: one-level greedy (c34e471) / fixpoint unlock extension / exact Sidney (Dinkelbach + min cut) / fixpoint then exact |
| `FB_SLOT` | 0..4 | Slot-DP set: random / inversion / chain / hub / mixed |
| `FB_SLOTK` | 2..16 | Slot-DP width |
| `FB_WR`, `FB_WRK` | 1, K | Sidney window-rebuild sweep inside costRepair, window K |
| `FB_BSN` | k | Balas–Simonetti DP inside costRepair |
| `FB_ILS` | 1 / 2 | Elite-pool ILS, fixed operator mix / adaptive operator choice |
| `FB_VNS` | 1 / 2 / 3 / 4 | Kick schedule: escalate / escalate + walk / cyclic / escalate on return, de-escalate on divergence (production) |
| `FB_STATS`, `FB_TRACE`, `FB_COSTMIN`, `FB_CGBENCH`, `FB_FLOWCAL`, `FB_NEWTEST` | | Instrumentation, probes and self-tests |

Production switches (`solver-merged/main.cpp`, ablation only): `FB_CG=<0..3>` (closure target
rule), `FB_CGFB=0` (no fixpoint fallback construction), `FB_RESTART=<digits>` (target rules cycled by
the ILS restarts; default `20`, `2` = exact only), `FB_VNS=0` (baseline kicks), and the
instrumentation switches `FB_TRACE`, `FB_STATS`, `FB_COSTMIN`, `FB_CGBENCH`, `FB_FLOWCAL`, `FB_NEWTEST`.
