# Agent 4 — directed collaboration and risk solver

Build the standalone submission with `g++ -std=c++17 -O3 -Wall -Wextra -Wpedantic main.cpp -o directed`. It reads an instance from standard input and prints a 1-based permutation.

The solver tries propagated earliest-deadline, Smith and directed construction. Each biased constructor considers released jobs with no residual predecessors and rejects jobs due after the first saturated deadline prefix. A feasible set of remaining intervals stays matchable after this choice. Hall interval conditions away from the first slot stay unchanged. Conditions on intervals starting there are protected by the saturated-prefix restriction. The tightened windows retain the precedence implication for EDF, so interval feasibility gives a legal suffix. Every constructed and saved permutation is also checked by full evaluation. The cost-repair loop uses legal relocation descent and seeded perturbations. Tight-budget search can still fail to find an order before timeout.

After finding a feasible seed, the solver ranks up to twelve neighbors per node separately for incoming and outgoing arcs. It refreshes rankings when quality changes by at least one eighth, or when quality crosses zero. Zero-quality rankings seek positive gain. Candidate-list proposals relocate intact blocks of lengths one to four using the incoming and outgoing endpoints. Exact log-score checks are applied to all accepted moves. Unrestricted insertion and block passes follow candidate sweeps, allowing moves driven by global token cost. Legal perturbation restarts retain the best feasible order independently.

## Checks

- The pinned reference scorer accepted both examples with points 14.0714859355 and 0.1836316438.
- Independent exhaustive enumeration matched the solver on 48 generated cases with four to eight agents. The move build checked 3,548 proposals for legality, cost, gain and risk against full reconstruction.
- A full-duration run on one 500-agent conflicting case took 4.439 seconds, with measured child peak RSS 8,448 KiB. The scorer accepted its order at cost 16,234,240,802,898 / 17,015,058,534,833 and awarded 30.9727700018.

## Paired experiment

Both builds received 0.65 seconds of internal search time. The unrestricted build uses the same move code and cost repair, with candidate-list sweeps and the directed seed disabled. This is a joint ablation. The generator used seeds 4200–4202 at N of 80, 180 and 500 in each family. All 30 outputs were scorer-valid.

| Family | Directed points minus unrestricted points | Change at N=500 |
|---|---:|---:|
| Strong chains with flat risk | +3.9689560 | +2.3562269 |
| Informative risk with flat gain | +2.6347521 | +2.4504420 |
| High-gain planted chains also carry high risk | +1.1140208 | +1.6196458 |
| Budget tight to planted order | +1.2222010 | +1.2720352 |
| Mixed | +17.0048857 | +17.6921254 |
| Total | **+25.9448156** | |

Directed search won 11 of 15 pairs and was ahead on all five of the 500-agent fixtures. The largest loss was 0.5891948 on the 180-agent conflicting case. At smaller sizes the cost of ranking and scanning extra proposals can compete with exhaustive sweeps, and a directed ranking may overlook moves whose main benefit is token savings. The large mixed-case result deserves replication across more seeds and longer caps. These synthetic data are tight to the planted order where indicated, and the results do not establish hidden-test performance or separate the effects of construction and proposal ranking.

## Reproduce

From this directory, using the repository reference scorer.

```sh
g++ -std=c++17 -O2 ../files/local_scorer.cpp -o scorer
g++ -std=c++17 -O3 -DTEST_MOVES main.cpp -o moves
g++ -std=c++17 -O3 -DSEARCH_SECONDS=0.65 main.cpp -o directed-short
g++ -std=c++17 -O3 -DSEARCH_SECONDS=0.65 -DUNRESTRICTED_BASELINE main.cpp -o unrestricted
python3 benchmark.py --scorer ./scorer --moves ./moves --directed ./directed-short --baseline ./unrestricted
```
